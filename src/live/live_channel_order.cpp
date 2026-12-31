// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_channel_order.hpp"

#include "codec.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <span>
#include <unordered_map>
#include <utility>

namespace macha {
namespace {

constexpr uint8_t cursor_format = 1;
constexpr size_t cursor_max_bytes = 4096;
// A name is sorted by this much of its key, which bounds a cursor.
constexpr size_t name_key_max_bytes = 512;

bool descending(LiveChannelSort sort) {
    return sort == LiveChannelSort::listed_descending ||
           sort == LiveChannelSort::number_descending || sort == LiveChannelSort::name_descending;
}

// Big-endian, so that keys compared by bytes compare as the numbers do.
void append(std::string& key, uint64_t value) {
    for (int shift = 56; shift >= 0; shift -= 8)
        key += static_cast<char>((value >> shift) & 0xff);
}

bool precedes(LiveChannelSort sort, const LiveChannelPosition& a, const LiveChannelPosition& b) {
    if (a.numbered != b.numbered)
        return a.numbered;
    if (const auto order = a.key.compare(b.key); order != 0)
        return (order < 0) != descending(sort);
    return a.listed < b.listed;
}

} // namespace

std::vector<uint64_t> live_channel_number(std::string_view number) {
    constexpr auto most = std::numeric_limits<uint64_t>::max();
    std::vector<uint64_t> parts;
    size_t at = 0;
    const auto digit = [&] { return at < number.size() && number[at] >= '0' && number[at] <= '9'; };
    while (digit()) {
        uint64_t part = 0;
        for (; digit(); ++at) {
            const auto next = static_cast<uint64_t>(number[at] - '0');
            part = part > (most - next) / 10 ? most : part * 10 + next;
        }
        parts.push_back(part);
        if (at < number.size() && (number[at] == '.' || number[at] == '-'))
            ++at;
        else
            break;
    }
    return parts;
}

std::string encode_live_cursor(const LiveChannelPosition& position, LiveChannelSort sort,
                               std::string_view collation) {
    Writer w;
    w.u8(cursor_format);
    w.string(std::string(collation));
    w.u8(static_cast<uint8_t>(sort));
    w.u8(position.numbered);
    w.string(position.key);
    w.u32(position.listed);
    return hex(w.take());
}

LiveChannelPosition decode_live_cursor(std::string_view cursor, LiveChannelSort sort,
                                       std::string_view collation) {
    if (cursor.empty() || cursor.size() > cursor_max_bytes)
        throw DecodeError("bad live cursor length");
    const auto data = unhex(std::string(cursor));
    if (!data)
        throw DecodeError("live cursor is not hexadecimal");
    Reader r(*data);
    if (r.u8() != cursor_format)
        throw DecodeError("unknown live cursor format");
    if (r.string(cursor_max_bytes) != collation)
        throw StaleLiveCursor("the order of names has changed since this cursor was made");
    if (r.u8() != static_cast<uint8_t>(sort))
        throw DecodeError("live cursor belongs to another sort");
    LiveChannelPosition position;
    position.numbered = r.u8() != 0;
    position.key = r.string(cursor_max_bytes);
    position.listed = r.u32();
    r.finish();
    return position;
}

LiveChannelOrder::LiveChannelOrder(LiveListing listing, const TitleCollator& collator)
    : listing_(std::move(listing)), collator_(collator) {
    entries_.reserve(listing_.channels.size());
    for (const auto& listed : listing_.channels) {
        auto key = collator_.key(listed.channel.name);
        key.resize(std::min(key.size(), name_key_max_bytes));
        entries_.push_back({std::move(key), collator_.literal_stem(listed.channel.name),
                            live_channel_number(listed.channel.number)});
    }
    for (size_t slot = 0; slot < live_channel_sort_count; ++slot) {
        const auto sort = static_cast<LiveChannelSort>(slot);
        std::vector<LiveChannelPosition> positions;
        positions.reserve(entries_.size());
        for (uint32_t listed = 0; listed < entries_.size(); ++listed)
            positions.push_back(position(sort, listed));
        auto& order = orders_[slot];
        order.resize(entries_.size());
        std::iota(order.begin(), order.end(), uint32_t{0});
        std::ranges::sort(order, [&](uint32_t a, uint32_t b) {
            return precedes(sort, positions[a], positions[b]);
        });
    }
}

LiveChannelPosition LiveChannelOrder::position(LiveChannelSort sort, uint32_t listed) const {
    const auto& entry = entries_[listed];
    LiveChannelPosition out;
    out.listed = listed;
    switch (sort) {
    case LiveChannelSort::listed:
    case LiveChannelSort::listed_descending:
        append(out.key, listed);
        break;
    case LiveChannelSort::number:
    case LiveChannelSort::number_descending:
        out.numbered = !entry.number.empty();
        for (const auto part : entry.number)
            append(out.key, part);
        break;
    case LiveChannelSort::name:
    case LiveChannelSort::name_descending:
        out.key = entry.name_key;
        break;
    }
    return out;
}

bool LiveChannelOrder::keeps(const LiveChannelQuery& query, std::string_view literal,
                             uint32_t listed) const {
    const auto& channel = listing_.channels[listed];
    const auto& entry = entries_[listed];
    return (query.source.empty() || channel.source == query.source) &&
           (!query.group || channel.channel.group == *query.group) &&
           (!query.available || channel.available == *query.available) &&
           entry.name_literal.starts_with(literal) && query.number.size() <= entry.number.size() &&
           std::ranges::equal(query.number, std::span(entry.number).first(query.number.size()));
}

std::optional<LiveChannelPage> LiveChannelOrder::page(const LiveChannelQuery& query) const {
    const auto literal =
        query.name_prefix.empty() ? std::string{} : collator_.literal_stem(query.name_prefix);
    std::vector<uint32_t> kept;
    for (const auto listed : orders_[static_cast<size_t>(query.sort)])
        if (keeps(query, literal, listed))
            kept.push_back(listed);

    size_t first = std::min(query.offset, kept.size());
    if (query.after) {
        first = static_cast<size_t>(
            std::ranges::partition_point(kept,
                                         [&](uint32_t listed) {
                                             return !precedes(query.sort, *query.after,
                                                              position(query.sort, listed));
                                         }) -
            kept.begin());
    } else if (!query.around.empty()) {
        const auto at = std::ranges::find_if(
            kept, [&](uint32_t listed) { return listing_.channels[listed].id == query.around; });
        if (at == kept.end())
            return std::nullopt;
        const auto rank = static_cast<size_t>(at - kept.begin());
        first = query.limit ? rank - rank % query.limit : rank;
    }

    LiveChannelPage out;
    out.total = kept.size();
    out.offset = first;
    const auto last = first + std::min(query.limit, kept.size() - first);
    for (auto at = first; at < last; ++at)
        out.channels.push_back(&listing_.channels[kept[at]]);
    if (last > first && last < kept.size())
        out.next = position(query.sort, kept[last - 1]);
    return out;
}

std::vector<LiveChannelGroup> LiveChannelOrder::groups(std::string_view source) const {
    std::vector<LiveChannelGroup> out;
    std::unordered_map<std::string_view, size_t> place;
    for (const auto& listed : listing_.channels) {
        const auto& group = listed.channel.group;
        if (group.empty() || (!source.empty() && listed.source != source))
            continue;
        const auto [at, added] = place.emplace(group, out.size());
        if (added)
            out.push_back({group, 0});
        ++out[at->second].channels;
    }
    return out;
}

} // namespace macha
