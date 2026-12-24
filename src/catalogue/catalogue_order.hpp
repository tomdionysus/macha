// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/catalogue.hpp"
#include "contract/thread_safety.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

// `title` without its leading article: the first whole word, compared with case
// folded and accents kept. An article ending in an apostrophe needs no space
// after it. One word at most is dropped, and never the only one.
std::string_view without_leading_article(std::string_view title,
                                         std::span<const std::string> articles);

// ICU's root collation with digits compared as numbers. Its keys compare
// bytewise, and mean the same only under the same version().
class TitleCollator {
  public:
    TitleCollator();
    ~TitleCollator();
    TitleCollator(const TitleCollator&) = delete;
    TitleCollator& operator=(const TitleCollator&) = delete;

    // The whole order: letters, then accents, then case.
    std::string key(std::string_view text) const;
    // Letters alone, accents and case ignored. A text's stem leads the key of
    // every text it begins, unless it ends within a number.
    std::string stem(std::string_view text) const;
    // As stem, with each digit a character of its own.
    std::string literal_stem(std::string_view text) const;
    // The data the keys were made from.
    const std::string& version() const noexcept {
        return version_;
    }

  private:
    struct Collators;
    std::unique_ptr<Collators> collators_;
    std::string version_;
};

enum class CatalogueSort : uint8_t {
    title,
    title_descending,
    year,
    year_descending,
    added,
    added_descending,
    number // an item's place in its set; only a list of one set has it
};
// The sorts kept for a whole view: every one but number.
inline constexpr size_t catalogue_kept_sort_count = 6;
// A title is sorted by this much of itself, which bounds its key.
inline constexpr size_t catalogue_sorted_title_bytes = 256;

// What the number sort goes by, most significant first; infinity for none.
using CatalogueNumbers = std::array<double, 4>;

// A place in an order: that of an item with these values, there or not.
struct CataloguePosition {
    std::optional<int64_t> value; // the year or time added the sort goes by, if any
    std::string title_key;
    std::string id;
    CatalogueNumbers numbers{}; // under the number sort only
};

// A position as clients carry it: opaque text, good for the sort and the order
// version it was made under. The version names all that decides the order beside
// the items: the collation's version and the articles.
inline constexpr size_t catalogue_cursor_max_bytes = 8192;
// The cursor was made under another version: the list must be started again.
class StaleCatalogueCursor : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};
std::string encode_catalogue_cursor(const CataloguePosition& position, CatalogueSort sort,
                                    std::string_view order_version);
// Throws StaleCatalogueCursor for another version's cursor, and DecodeError for
// what is no cursor, or another sort's.
CataloguePosition decode_catalogue_cursor(std::string_view cursor, CatalogueSort sort,
                                          std::string_view order_version);

struct CatalogueListQuery {
    CatalogueSort sort{CatalogueSort::title};
    // Matched against the title as sorted: its article dropped.
    std::string title_prefix;
    // Only the children of this item, and only the books that name this author
    // or series. The number sort needs one of them.
    std::optional<std::string> parent;
    std::optional<std::string> refers_to;
    // The page starts after `after` when it is set, else at `title_from` when
    // that is not empty, else at `offset`.
    std::optional<CataloguePosition> after;
    // Title sorts only: the first item, in the sort's direction, whose title
    // begins with this or lies beyond it.
    std::string title_from;
    size_t offset{};
    size_t limit{};
};

struct CatalogueListPage {
    std::vector<const CatalogueItem*> items; // in the order's view
    size_t total{};                          // items the filter keeps
    size_t offset{};                         // the first item's place among them
    std::optional<CataloguePosition> next;   // the last item's place, when more follow
};

// One kind's items (or every kind's) in each sort, built once for a catalogue
// view. Ties go by title and then id, ascending in every sort but
// title_descending, which reverses throughout. An item without a year is last
// in both year sorts. The number sort goes by season, disc, episode and track,
// or by the index in the series the list is of; no number is last, but no disc
// is disc 1.
class CatalogueOrder {
  public:
    CatalogueOrder(std::shared_ptr<const CatalogueView> view, std::optional<CatalogueKind> kind,
                   std::span<const std::string> articles, const TitleCollator& collator);

    // The items point into the view this order holds.
    CatalogueListPage page(const CatalogueListQuery& query) const;
    // What the order holds in memory beside its view.
    uint64_t resident_bytes() const;

  private:
    struct Entry {
        const CatalogueItem* item{};
        std::string_view title; // as sorted, in the item
        std::string key;
    };
    using Ranks = std::vector<uint32_t>;

    // The entries the query's filters keep, in its sort's order.
    Ranks matching(const CatalogueListQuery& query) const;

    std::shared_ptr<const CatalogueView> view_;
    const TitleCollator& collator_;
    std::vector<Entry> entries_; // ascending by title: an entry's index is its rank
    std::array<Ranks, catalogue_kept_sort_count> orders_;
};

// The orders of the catalogue view last asked for, each kind's built on its
// first request and kept until another view or other articles are asked for.
class CatalogueOrders {
  public:
    // `collator` outlives this and every order it gives.
    explicit CatalogueOrders(const TitleCollator& collator) : collator_(collator) {}

    std::shared_ptr<const CatalogueOrder> order(const std::shared_ptr<const CatalogueView>& view,
                                                std::optional<CatalogueKind> kind,
                                                const std::vector<std::string>& articles);
    // The order version of cursors made under `articles`.
    std::string version(std::span<const std::string> articles) const;
    // What the kept orders hold beside their view.
    uint64_t resident_bytes() const;

  private:
    const TitleCollator& collator_;
    mutable Mutex mutex_;
    std::shared_ptr<const CatalogueView> view_ MACHA_GUARDED_BY(mutex_);
    std::vector<std::string> articles_ MACHA_GUARDED_BY(mutex_);
    std::map<std::optional<CatalogueKind>, std::shared_ptr<const CatalogueOrder>>
        orders_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
