// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/catalogue_search.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include <unicode/normalizer2.h>
#include <unicode/uchar.h>
#include <unicode/unistr.h>
#include <unicode/utf8.h>

namespace macha {
namespace {

const icu::Normalizer2& decomposition() {
    UErrorCode status = U_ZERO_ERROR;
    const auto* found = icu::Normalizer2::getNFKDInstance(status);
    if (U_FAILURE(status) || !found)
        throw std::runtime_error(std::string("cannot open ICU's decomposition: ") +
                                 u_errorName(status));
    return *found;
}

// Text as words of letters, digits and symbols, one space between them: case
// folded, compatibility forms and accents taken off.
class Folding {
    const icu::Normalizer2& decomposition_;
    std::string out_;
    bool space_{true};

    void separate() {
        if (!space_)
            out_.push_back(' ');
        space_ = true;
    }

    void add(UChar32 c) {
        const auto type = u_charType(c);
        // An accent, or a mark such as a joiner that shows nothing.
        if (u_getCombiningClass(c) != 0 || type == U_FORMAT_CHAR)
            return;
        if (u_ispunct(c) || u_isUWhiteSpace(c) || type == U_CONTROL_CHAR)
            return separate();
        icu::UnicodeString(c).toUTF8String(out_);
        space_ = false;
    }

    void add_decomposed(UChar32 c) {
        icu::UnicodeString parts;
        if (!decomposition_.getDecomposition(c, parts))
            parts.setTo(c);
        parts.foldCase();
        for (int32_t at = 0; at < parts.length(); at = parts.moveIndex32(at, 1))
            add(parts.char32At(at));
    }

  public:
    explicit Folding(const icu::Normalizer2& decomposition) : decomposition_(decomposition) {}

    std::string operator()(std::string_view text) {
        out_.clear();
        out_.reserve(text.size());
        space_ = true;
        const auto size = static_cast<int32_t>(
            std::min<size_t>(text.size(), std::numeric_limits<int32_t>::max()));
        for (int32_t at = 0; at < size;) {
            const auto byte = static_cast<unsigned char>(text[static_cast<size_t>(at)]);
            if (byte < 0x80) { // most text, and it needs no tables
                ++at;
                if ((byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9')) {
                    out_.push_back(static_cast<char>(byte));
                    space_ = false;
                } else if (byte >= 'A' && byte <= 'Z') {
                    out_.push_back(static_cast<char>(byte - 'A' + 'a'));
                    space_ = false;
                } else {
                    separate();
                }
                continue;
            }
            UChar32 c = 0;
            U8_NEXT(text.data(), at, size, c);
            if (c < 0)
                separate(); // not UTF-8
            else
                add_decomposed(c);
        }
        while (out_.ends_with(' '))
            out_.pop_back();
        return out_;
    }
};

// Folded text without its first word when that is an article, unless it is the
// only one.
std::string_view without_article(std::string_view text, const std::vector<std::string>& articles) {
    const auto space = text.find(' ');
    if (space == std::string_view::npos ||
        std::ranges::find(articles, text.substr(0, space)) == articles.end())
        return text;
    return text.substr(space + 1);
}

struct Query {
    std::string text;
    std::string_view bare; // without its article
    std::vector<std::string> articles;
};

// How well the query matches; zero for not at all.
double score(const Query& query, const CatalogueItem& item, Folding& folded) {
    const auto title = folded(item.title);
    const auto bare = without_article(title, query.articles);
    if (title == query.text || bare == query.bare)
        return 1.0;
    // The query's article is dropped only against the start of a title: within
    // one, "a s" would find every title with an s in it.
    if (title.starts_with(query.text) || bare.starts_with(query.bare))
        return 0.95;
    if (title.find(query.text) != std::string::npos)
        return 0.85;
    for (const auto& alias : item.aliases) {
        const auto name = folded(alias);
        if (name == query.text || without_article(name, query.articles) == query.bare)
            return 0.93;
        if (name.find(query.text) != std::string::npos)
            return 0.78;
    }
    for (const auto& [_, external] : item.external_ids)
        if (folded(external) == query.text)
            return 0.90;
    return folded(item.synopsis).find(query.text) != std::string::npos ? 0.55 : 0.0;
}

} // namespace

std::vector<const CatalogueItem*>
search_catalogue(const CatalogueView& view, std::string_view text,
                 const std::function<bool(const CatalogueItem&)>& keep) {
    Folding folded(decomposition());
    Query query;
    query.text = folded(text);
    if (query.text.empty())
        return {};
    for (const auto& word : view.article_words())
        query.articles.push_back(folded(word));
    query.bare = without_article(query.text, query.articles);

    std::vector<std::pair<double, const CatalogueItem*>> ranked;
    for (const auto& [_, item] : view.items())
        if (!keep || keep(item))
            if (const auto matched = score(query, item, folded); matched > 0.0)
                ranked.emplace_back(matched, &item);
    std::ranges::sort(ranked, [](const auto& a, const auto& b) {
        return std::tie(b.first, a.second->title, a.second->id) <
               std::tie(a.first, b.second->title, b.second->id);
    });
    std::vector<const CatalogueItem*> out;
    out.reserve(ranked.size());
    for (const auto& [_, item] : ranked)
        out.push_back(item);
    return out;
}

} // namespace macha
