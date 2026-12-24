// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/catalogue_order.hpp"

#include "codec.hpp"
#include "crypto.hpp"
#include "types.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <unicode/coll.h>
#include <unicode/locid.h>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

namespace macha {

namespace {

icu::UnicodeString unicode(std::string_view utf8) {
    // Longer than ICU can index is no title; what is not UTF-8 becomes U+FFFD.
    const auto length = std::min<size_t>(utf8.size(), std::numeric_limits<int32_t>::max());
    return icu::UnicodeString::fromUTF8(
        icu::StringPiece(utf8.data(), static_cast<int32_t>(length)));
}

bool same_folded(std::string_view a, std::string_view b) {
    return unicode(a).foldCase() == unicode(b).foldCase();
}

std::unique_ptr<icu::Collator> root_collator(icu::Collator::ECollationStrength strength,
                                             bool numeric) {
    UErrorCode status = U_ZERO_ERROR;
    std::unique_ptr<icu::Collator> collator(
        icu::Collator::createInstance(icu::Locale::getRoot(), status));
    if (U_FAILURE(status) || !collator)
        throw std::runtime_error(std::string("cannot open ICU's root collation: ") +
                                 u_errorName(status));
    collator->setStrength(strength);
    collator->setAttribute(UCOL_NUMERIC_COLLATION, numeric ? UCOL_ON : UCOL_OFF, status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("cannot set ICU's numeric collation: ") +
                                 u_errorName(status));
    return collator;
}

std::string sort_key(const icu::Collator& collator, std::string_view text) {
    const auto source = unicode(text);
    std::string key(static_cast<size_t>(source.length()) * 3 + 16, '\0');
    auto fill = [&] {
        return collator.getSortKey(source, reinterpret_cast<uint8_t*>(key.data()),
                                   static_cast<int32_t>(key.size()));
    };
    auto length = fill();
    if (static_cast<size_t>(length) > key.size()) {
        key.resize(static_cast<size_t>(length));
        length = fill();
    }
    if (length <= 0)
        throw std::runtime_error("ICU made no sort key");
    key.resize(static_cast<size_t>(length) - 1); // its terminating zero
    return key;
}

// The part of `text` before its first digit.
std::string_view before_digits(std::string_view text) {
    const auto source = unicode(text);
    for (int32_t at = 0; at < source.length(); at = source.moveIndex32(at, 1))
        if (u_isdigit(source.char32At(at))) {
            std::string head;
            source.tempSubString(0, at).toUTF8String(head);
            // Equal in length to the original wherever that was valid UTF-8.
            return text.substr(0, std::min(head.size(), text.size()));
        }
    return text;
}

// `title` cut to what is sorted, at a character's start.
std::string_view sorted_part(std::string_view title) {
    if (title.size() <= catalogue_sorted_title_bytes)
        return title;
    auto end = catalogue_sorted_title_bytes;
    while (end > 0 && (static_cast<unsigned char>(title[end]) & 0xc0) == 0x80)
        --end;
    return title.substr(0, end);
}

struct Place {
    std::optional<int64_t> value;
    std::string_view title_key;
    std::string_view id;
    CatalogueNumbers numbers{};
};

constexpr double no_number = std::numeric_limits<double>::infinity();

CatalogueNumbers numbers_of(const CatalogueItem& item, const std::optional<std::string>& series) {
    if (series) {
        for (const auto& ref : item.series)
            if (ref.series_id == *series && ref.index && std::isfinite(*ref.index))
                return {*ref.index, no_number, no_number, no_number};
        return {no_number, no_number, no_number, no_number};
    }
    const auto number = [](const std::optional<int32_t>& value) {
        return value ? static_cast<double>(*value) : no_number;
    };
    return {number(item.season_number), static_cast<double>(item.disc_number.value_or(1)),
            number(item.episode_number), number(item.track_number)};
}

std::optional<int64_t> sort_value(CatalogueSort sort, const CatalogueItem& item) {
    switch (sort) {
    case CatalogueSort::title:
    case CatalogueSort::title_descending:
    case CatalogueSort::number:
        break;
    case CatalogueSort::year:
    case CatalogueSort::year_descending:
        return item.year;
    case CatalogueSort::added:
    case CatalogueSort::added_descending:
        return item.added_ns;
    }
    return std::nullopt;
}

bool precedes(CatalogueSort sort, const Place& a, const Place& b) {
    const auto by_title = [](const Place& x, const Place& y) {
        return std::tie(x.title_key, x.id) < std::tie(y.title_key, y.id);
    };
    switch (sort) {
    case CatalogueSort::title:
        break;
    case CatalogueSort::title_descending:
        return by_title(b, a);
    case CatalogueSort::year:
    case CatalogueSort::year_descending:
    case CatalogueSort::added:
    case CatalogueSort::added_descending:
        if (a.value.has_value() != b.value.has_value())
            return a.value.has_value();
        if (a.value != b.value)
            return (*a.value < *b.value) ==
                   (sort == CatalogueSort::year || sort == CatalogueSort::added);
        break;
    case CatalogueSort::number:
        if (a.numbers != b.numbers)
            return a.numbers < b.numbers;
        break;
    }
    return by_title(a, b);
}

} // namespace

std::string_view without_leading_article(std::string_view title,
                                         std::span<const std::string> articles) {
    const auto word = title.substr(0, title.find(' '));
    for (const auto& article : articles) {
        if (article.empty())
            continue;
        std::string_view rest;
        if (article.ends_with('\'') || article.ends_with("\u2019")) {
            const std::string_view mark = article.ends_with('\'') ? "'" : "\u2019";
            const auto at = word.find(mark);
            if (at == std::string_view::npos ||
                !same_folded(word.substr(0, at + mark.size()), article))
                continue;
            rest = title.substr(at + mark.size());
        } else {
            if (!same_folded(word, article))
                continue;
            rest = title.substr(word.size());
        }
        const auto start = rest.find_first_not_of(' ');
        return start == std::string_view::npos ? title : rest.substr(start);
    }
    return title;
}

namespace {
constexpr uint8_t cursor_format = 1;
}

std::string encode_catalogue_cursor(const CataloguePosition& position, CatalogueSort sort,
                                    std::string_view order_version) {
    Writer w;
    w.u8(cursor_format);
    w.string(std::string(order_version));
    w.u8(static_cast<uint8_t>(sort));
    w.u8(position.value.has_value());
    if (position.value)
        w.i64(*position.value);
    w.string(position.title_key);
    w.string(position.id);
    if (sort == CatalogueSort::number)
        for (const auto number : position.numbers)
            w.i64(std::bit_cast<int64_t>(number));
    return hex(w.take());
}

CataloguePosition decode_catalogue_cursor(std::string_view cursor, CatalogueSort sort,
                                          std::string_view order_version) {
    if (cursor.empty() || cursor.size() > catalogue_cursor_max_bytes)
        throw DecodeError("bad catalogue cursor length");
    const auto data = unhex(std::string(cursor));
    if (!data)
        throw DecodeError("catalogue cursor is not hexadecimal");
    Reader r(*data);
    if (r.u8() != cursor_format)
        throw DecodeError("unknown catalogue cursor format");
    if (r.string(catalogue_cursor_max_bytes) != order_version)
        throw StaleCatalogueCursor("the catalogue's order has changed since this cursor was made");
    if (r.u8() != static_cast<uint8_t>(sort))
        throw DecodeError("catalogue cursor belongs to another sort");
    CataloguePosition position;
    if (r.u8())
        position.value = r.i64();
    position.title_key = r.string(catalogue_cursor_max_bytes);
    position.id = r.string(catalogue_cursor_max_bytes);
    if (sort == CatalogueSort::number)
        for (auto& number : position.numbers) {
            number = std::bit_cast<double>(r.i64());
            if (std::isnan(number))
                throw DecodeError("catalogue cursor holds no number");
        }
    r.finish();
    return position;
}

struct TitleCollator::Collators {
    std::unique_ptr<icu::Collator> key{root_collator(icu::Collator::TERTIARY, true)};
    std::unique_ptr<icu::Collator> stem{root_collator(icu::Collator::PRIMARY, true)};
    std::unique_ptr<icu::Collator> literal{root_collator(icu::Collator::PRIMARY, false)};
};

TitleCollator::TitleCollator() : collators_(std::make_unique<Collators>()) {
    UVersionInfo version{};
    collators_->key->getVersion(version);
    char text[2 * U_MAX_VERSION_LENGTH + 1]{};
    std::snprintf(text, sizeof(text), "%02x%02x%02x%02x", version[0], version[1], version[2],
                  version[3]);
    version_ = text;
}

TitleCollator::~TitleCollator() = default;

std::string TitleCollator::key(std::string_view text) const {
    return sort_key(*collators_->key, text);
}

std::string TitleCollator::stem(std::string_view text) const {
    return sort_key(*collators_->stem, text);
}

std::string TitleCollator::literal_stem(std::string_view text) const {
    return sort_key(*collators_->literal, text);
}

CatalogueOrder::CatalogueOrder(std::shared_ptr<const CatalogueView> view,
                               std::optional<CatalogueKind> kind,
                               std::span<const std::string> articles, const TitleCollator& collator)
    : view_(std::move(view)), collator_(collator) {
    for (const auto& [_, item] : view_->items()) {
        if (kind && item.kind != *kind)
            continue;
        const auto title = sorted_part(
            without_leading_article(item.sort_title.empty() ? item.title : item.sort_title, articles));
        entries_.push_back({&item, title, collator_.key(title)});
    }
    const auto place = [](CatalogueSort sort, const Entry& entry) {
        return Place{sort_value(sort, *entry.item), entry.key, entry.item->id};
    };
    std::sort(entries_.begin(), entries_.end(), [&](const Entry& a, const Entry& b) {
        return precedes(CatalogueSort::title, place(CatalogueSort::title, a),
                        place(CatalogueSort::title, b));
    });
    for (size_t slot = 0; slot < catalogue_kept_sort_count; ++slot) {
        const auto sort = static_cast<CatalogueSort>(slot);
        auto& order = orders_[slot];
        order.resize(entries_.size());
        std::iota(order.begin(), order.end(), uint32_t{0});
        std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
            return precedes(sort, place(sort, entries_[a]), place(sort, entries_[b]));
        });
    }
}

CatalogueOrder::Ranks CatalogueOrder::matching(const CatalogueListQuery& query) const {
    std::vector<bool> kept(entries_.size(), query.title_prefix.empty());
    if (!query.title_prefix.empty()) {
        // What precedes the prefix's first digit leads a run of neighbouring
        // titles. Titles sharing digits are not neighbours, since 10 sorts
        // after 9, so within that run they are compared as written.
        const auto head = before_digits(query.title_prefix);
        const auto stem = collator_.stem(head);
        const auto first =
            std::partition_point(entries_.begin(), entries_.end(),
                                 [&](const Entry& entry) { return entry.key < stem; });
        const auto last = std::partition_point(first, entries_.end(), [&](const Entry& entry) {
            return entry.key.starts_with(stem);
        });
        const auto literal = head.size() < query.title_prefix.size()
                                 ? collator_.literal_stem(query.title_prefix)
                                 : std::string{};
        for (auto entry = first; entry != last; ++entry)
            kept[static_cast<size_t>(entry - entries_.begin())] =
                literal.empty() || collator_.literal_stem(entry->title).starts_with(literal);
    }
    const auto keeps = [&](uint32_t rank) {
        const auto& item = *entries_[rank].item;
        return kept[rank] && (!query.parent || item.parent_id == query.parent) &&
               (!query.refers_to || item.refers_to(*query.refers_to));
    };
    // By number, the kept entries are sorted here: a set is small.
    const bool by_number = query.sort == CatalogueSort::number;
    const auto kept_sort = by_number ? CatalogueSort::title : query.sort;
    Ranks out;
    for (const auto rank : orders_[static_cast<size_t>(kept_sort)])
        if (keeps(rank))
            out.push_back(rank);
    if (by_number) {
        std::vector<std::pair<CatalogueNumbers, uint32_t>> numbered;
        numbered.reserve(out.size());
        for (const auto rank : out)
            numbered.emplace_back(numbers_of(*entries_[rank].item, query.refers_to), rank);
        // A rank is the title order's, so it settles ties.
        std::sort(numbered.begin(), numbered.end());
        std::transform(numbered.begin(), numbered.end(), out.begin(),
                       [](const auto& entry) { return entry.second; });
    }
    return out;
}

CatalogueListPage CatalogueOrder::page(const CatalogueListQuery& query) const {
    const bool one_set = query.parent || query.refers_to;
    const bool by_number = query.sort == CatalogueSort::number;
    if (by_number && !one_set)
        throw std::invalid_argument("the number sort needs a parent, author or series");
    Ranks filtered;
    const bool filters = one_set || !query.title_prefix.empty();
    if (filters)
        filtered = matching(query);
    const auto& ranks = filters ? filtered : orders_[static_cast<size_t>(query.sort)];
    const auto numbers = [&](const Entry& entry) {
        return by_number ? numbers_of(*entry.item, query.refers_to) : CatalogueNumbers{};
    };

    CatalogueListPage page;
    page.total = ranks.size();
    page.offset = query.offset;
    if (query.after) {
        const Place after{query.after->value, query.after->title_key, query.after->id,
                          query.after->numbers};
        const auto start = std::partition_point(ranks.begin(), ranks.end(), [&](uint32_t rank) {
            const auto& entry = entries_[rank];
            return !precedes(query.sort, after,
                             {sort_value(query.sort, *entry.item), entry.key, entry.item->id,
                              numbers(entry)});
        });
        page.offset = static_cast<size_t>(start - ranks.begin());
    } else if (!query.title_from.empty()) {
        if (query.sort != CatalogueSort::title && query.sort != CatalogueSort::title_descending)
            throw std::invalid_argument("title_from needs a title sort");
        const auto stem = collator_.stem(query.title_from);
        const auto start = std::partition_point(ranks.begin(), ranks.end(), [&](uint32_t rank) {
            const auto& key = entries_[rank].key;
            return query.sort == CatalogueSort::title ? key < stem
                                                      : key > stem && !key.starts_with(stem);
        });
        page.offset = static_cast<size_t>(start - ranks.begin());
    }
    const auto begin = std::min(page.offset, ranks.size());
    const auto end = begin + std::min(query.limit, ranks.size() - begin);
    page.items.reserve(end - begin);
    for (auto at = begin; at < end; ++at)
        page.items.push_back(entries_[ranks[at]].item);
    if (end > begin && end < ranks.size()) {
        const auto& entry = entries_[ranks[end - 1]];
        page.next = CataloguePosition{sort_value(query.sort, *entry.item), entry.key, entry.item->id,
                                      numbers(entry)};
    }
    return page;
}

uint64_t CatalogueOrder::resident_bytes() const {
    uint64_t total = sizeof(CatalogueOrder) + entries_.capacity() * sizeof(Entry);
    for (const auto& entry : entries_)
        total += entry.key.capacity();
    for (const auto& order : orders_)
        total += order.capacity() * sizeof(uint32_t);
    return total;
}

std::shared_ptr<const CatalogueOrder>
CatalogueOrders::order(const std::shared_ptr<const CatalogueView>& view,
                       std::optional<CatalogueKind> kind,
                       const std::vector<std::string>& articles) {
    {
        Lock lock(mutex_);
        if (view_ == view && articles_ == articles)
            if (const auto found = orders_.find(kind); found != orders_.end())
                return found->second;
    }
    // Built outside the lock: a list of one kind never waits for another's.
    auto built = std::make_shared<const CatalogueOrder>(view, kind, articles, collator_);
    Lock lock(mutex_);
    if (view_ != view || articles_ != articles) {
        orders_.clear();
        view_ = view;
        articles_ = articles;
    }
    return orders_.try_emplace(kind, std::move(built)).first->second;
}

std::string CatalogueOrders::version(std::span<const std::string> articles) const {
    Writer w;
    w.string(collator_.version());
    for (const auto& article : articles)
        w.string(article);
    return hex(sha256(w.take()));
}

uint64_t CatalogueOrders::resident_bytes() const {
    std::vector<std::shared_ptr<const CatalogueOrder>> kept;
    {
        Lock lock(mutex_);
        for (const auto& [_, order] : orders_)
            kept.push_back(order);
    }
    uint64_t total = 0;
    for (const auto& order : kept)
        total += order->resident_bytes();
    return total;
}

} // namespace macha
