// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/catalogue_order.hpp"
#include "codec.hpp"
#include "test_framework.hpp"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace macha;

namespace {

const std::vector<std::string> english{"the", "a", "an"};

struct Entry {
    std::string id;
    std::string title;
    std::optional<int32_t> year;
    std::string sort_title{};
    CatalogueKind kind{CatalogueKind::movie};
    int64_t added_ns{};
};

std::shared_ptr<const CatalogueView> view_of(const std::vector<Entry>& entries) {
    CatalogueSnapshot snapshot;
    for (const auto& entry : entries) {
        CatalogueItem item;
        item.id = entry.id;
        item.kind = entry.kind;
        item.title = entry.title;
        item.sort_title = entry.sort_title;
        item.year = entry.year;
        item.added_ns = entry.added_ns;
        snapshot.items.emplace(entry.id, std::move(item));
    }
    return std::make_shared<const CatalogueView>(CatalogueView::of(snapshot));
}

std::vector<std::string> ids(const CatalogueListPage& page) {
    std::vector<std::string> out;
    for (const auto* item : page.items)
        out.push_back(item->id);
    return out;
}

CatalogueListQuery whole(CatalogueSort sort, std::string prefix = {}) {
    CatalogueListQuery query;
    query.sort = sort;
    query.title_prefix = std::move(prefix);
    query.limit = 1000;
    return query;
}

using Ids = std::vector<std::string>;

std::shared_ptr<const CatalogueView> view_of_items(const std::vector<CatalogueItem>& items) {
    CatalogueSnapshot snapshot;
    for (const auto& item : items)
        snapshot.items.emplace(item.id, item);
    return std::make_shared<const CatalogueView>(CatalogueView::of(snapshot));
}

CatalogueItem child(std::string id, CatalogueKind kind, std::string parent, std::string title) {
    CatalogueItem item;
    item.id = std::move(id);
    item.kind = kind;
    item.parent_id = std::move(parent);
    item.title = std::move(title);
    return item;
}

CatalogueItem track(std::string id, std::optional<int32_t> disc, std::optional<int32_t> number,
                    std::string title = "Song") {
    auto item = child(std::move(id), CatalogueKind::track, "album", std::move(title));
    item.disc_number = disc;
    item.track_number = number;
    return item;
}

// Every page of `query`, two items at a time.
Ids walk(const CatalogueOrder& order, CatalogueListQuery query) {
    Ids walked;
    query.limit = 2;
    while (true) {
        const auto page = order.page(query);
        for (const auto& id : ids(page))
            walked.push_back(id);
        if (!page.next)
            return walked;
        REQUIRE(walked.size() < page.total);
        // As a client carries it.
        query.after = decode_catalogue_cursor(encode_catalogue_cursor(*page.next, query.sort, "v"),
                                              query.sort, "v");
    }
}

} // namespace

MACHA_FAST_TEST("catalogue_order", test_leading_article_is_the_first_whole_word) {
    CHECK(without_leading_article("The Copper Lantern", english) == "Copper Lantern");
    CHECK(without_leading_article("THE Copper Lantern", english) == "Copper Lantern");
    CHECK(without_leading_article("An Orchard", english) == "Orchard");
    // Part of a word is not an article, and only one is dropped.
    CHECK(without_leading_article("Theatre Lights", english) == "Theatre Lights");
    CHECK(without_leading_article("The A Road", english) == "A Road");
    // Never the last word.
    CHECK(without_leading_article("The", english) == "The");
    CHECK(without_leading_article("The ", english) == "The ");
    CHECK(without_leading_article("", english) == "");
    CHECK(without_leading_article("The Copper Lantern", {}) == "The Copper Lantern");
}

MACHA_FAST_TEST("catalogue_order", test_an_article_with_an_apostrophe_needs_no_space) {
    const std::vector<std::string> articles{"l'", "l\u2019", "\u00e9l"};
    CHECK(without_leading_article("L'Orme gris", articles) == "Orme gris");
    CHECK(without_leading_article("L\u2019Orme gris", articles) == "Orme gris");
    CHECK(without_leading_article("L'", articles) == "L'");
    // Case is folded beyond ASCII; accents are not.
    CHECK(without_leading_article("\u00c9l Farol", articles) == "Farol");
    CHECK(without_leading_article("El Farol", articles) == "El Farol");
}

MACHA_FAST_TEST("catalogue_order", test_titles_sort_as_a_reader_expects) {
    const TitleCollator collator;
    const auto view = view_of({{"i1", "Zinc Harbour", {}},
                               {"i2", "\u00c9tude in Slate", {}},
                               {"i3", "The Copper Lantern", {}},
                               {"i4", "Part 10", {}},
                               {"i5", "Part 2", {}},
                               {"i6", "etching", {}},
                               {"i7", "Shown Last", {}, "Aardwolf"}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    // Accents and case do not move a letter, 2 precedes 10, a sort title wins over the title.
    CHECK(ids(order.page(whole(CatalogueSort::title))) ==
          (Ids{"i7", "i3", "i6", "i2", "i5", "i4", "i1"}));
}

MACHA_FAST_TEST("catalogue_order", test_only_the_descending_title_reverses_its_ties) {
    const TitleCollator collator;
    const auto view = view_of({{"b", "Same", 1990},
                               {"a", "Same", 1990},
                               {"c", "Other", 1990},
                               {"d", "Early", 1950},
                               {"e", "Undated B", {}},
                               {"f", "Undated A", {}}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    CHECK(ids(order.page(whole(CatalogueSort::title))) == (Ids{"d", "c", "a", "b", "f", "e"}));
    CHECK(ids(order.page(whole(CatalogueSort::title_descending))) ==
          (Ids{"e", "f", "b", "a", "c", "d"}));
    // No year comes last both ways, and ties ascend both ways.
    CHECK(ids(order.page(whole(CatalogueSort::year))) == (Ids{"d", "c", "a", "b", "f", "e"}));
    CHECK(ids(order.page(whole(CatalogueSort::year_descending))) ==
          (Ids{"c", "a", "b", "d", "f", "e"}));
}

MACHA_FAST_TEST("catalogue_order", test_an_order_holds_one_kind_or_all) {
    const TitleCollator collator;
    const auto view = view_of({{"m", "Moth", {}}, {"s", "Kite", {}, {}, CatalogueKind::show}});
    CHECK(ids(CatalogueOrder(view, CatalogueKind::show, english, collator)
                  .page(whole(CatalogueSort::title))) == (Ids{"s"}));
    CHECK(ids(CatalogueOrder(view, std::nullopt, english, collator)
                  .page(whole(CatalogueSort::title))) == (Ids{"s", "m"}));
}

MACHA_FAST_TEST("catalogue_order", test_a_title_prefix_filters_and_counts) {
    const TitleCollator collator;
    const auto view = view_of({{"i1", "The Copper Lantern", 1980},
                               {"i2", "copse", 1970},
                               {"i3", "C\u00f4p Out", 1990},
                               {"i4", "Cordial", 1960},
                               {"i5", "Bracken", 1950}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    auto page = order.page(whole(CatalogueSort::title, "cop"));
    CHECK(page.total == 3);
    CHECK(ids(page) == (Ids{"i3", "i1", "i2"}));
    CHECK(ids(order.page(whole(CatalogueSort::year, "COP"))) == (Ids{"i2", "i1", "i3"}));
    CHECK(order.page(whole(CatalogueSort::title, "the c")).total == 0);
    CHECK(order.page(whole(CatalogueSort::title, "zz")).total == 0);
}

// Numeric order puts 1, 10 and 100 apart, with 2 to 9 between them.
MACHA_FAST_TEST("catalogue_order", test_a_prefix_with_digits_matches_them_as_written) {
    const TitleCollator collator;
    const auto view = view_of({{"i1", "1 Lamp", {}},
                               {"i2", "2 Lamps", {}},
                               {"i3", "10 Lamps", {}},
                               {"i4", "100 Lamps", {}},
                               {"i5", "Part 1", {}},
                               {"i6", "Part 2", {}},
                               {"i7", "Part 12", {}},
                               {"i8", "01 Lamp", {}}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    CHECK(ids(order.page(whole(CatalogueSort::title, "1"))) == (Ids{"i1", "i3", "i4"}));
    CHECK(ids(order.page(whole(CatalogueSort::title, "part 1"))) == (Ids{"i5", "i7"}));
    CHECK(ids(order.page(whole(CatalogueSort::title, "10 l"))) == (Ids{"i3"}));
    CHECK(ids(order.page(whole(CatalogueSort::title, "0"))) == (Ids{"i8"}));
}

MACHA_FAST_TEST("catalogue_order", test_pages_follow_one_another_in_every_sort) {
    const TitleCollator collator;
    std::vector<Entry> entries;
    for (int i = 0; i < 25; ++i)
        entries.push_back({"id" + std::to_string(i), "Title " + std::to_string(i % 7),
                           i % 4 ? std::optional<int32_t>(1990 + i % 3) : std::nullopt,
                           {},
                           CatalogueKind::movie,
                           i % 5});
    const CatalogueOrder order(view_of(entries), CatalogueKind::movie, english, collator);
    for (const auto sort : {CatalogueSort::title, CatalogueSort::title_descending,
                            CatalogueSort::year, CatalogueSort::year_descending,
                            CatalogueSort::added, CatalogueSort::added_descending}) {
        const auto all = ids(order.page(whole(sort)));
        REQUIRE(all.size() == 25);
        Ids walked;
        auto query = whole(sort);
        query.limit = 4;
        while (true) {
            const auto page = order.page(query);
            CHECK(page.total == 25);
            CHECK(page.offset == walked.size());
            for (const auto& id : ids(page))
                walked.push_back(id);
            if (!page.next)
                break;
            REQUIRE(walked.size() < 25);
            query.after = page.next;
        }
        CHECK(walked == all);
    }
}

// A cursor names a place in the order, not an item that must still exist.
MACHA_FAST_TEST("catalogue_order", test_a_cursor_survives_the_removal_of_its_item) {
    const TitleCollator collator;
    std::vector<Entry> entries{{"a", "Alder", {}}, {"b", "Birch", {}}, {"c", "Cedar", {}}};
    auto query = whole(CatalogueSort::title);
    query.limit = 2;
    const auto first =
        CatalogueOrder(view_of(entries), CatalogueKind::movie, english, collator).page(query);
    REQUIRE(first.next.has_value());
    entries.erase(entries.begin() + 1);
    query.after = first.next;
    const CatalogueOrder shorter(view_of(entries), CatalogueKind::movie, english, collator);
    const auto second = shorter.page(query);
    CHECK(ids(second) == (Ids{"c"}));
    CHECK(second.offset == 1);
    CHECK(!second.next);
}

MACHA_FAST_TEST("catalogue_order", test_an_offset_opens_a_window_anywhere) {
    const TitleCollator collator;
    const auto view = view_of({{"a", "Alder", {}}, {"b", "Birch", {}}, {"c", "Cedar", {}}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    auto query = whole(CatalogueSort::title);
    query.offset = 1;
    query.limit = 1;
    const auto page = order.page(query);
    CHECK(ids(page) == (Ids{"b"}));
    CHECK(page.offset == 1);
    CHECK(page.next.has_value());
    // Past the end is an empty page that still counts the list.
    query.offset = 9;
    const auto past = order.page(query);
    CHECK(past.items.empty());
    CHECK(past.total == 3);
    CHECK(!past.next);
}

MACHA_FAST_TEST("catalogue_order", test_a_window_opens_at_the_end_of_a_large_library) {
    const TitleCollator collator;
    constexpr size_t library = 100000;
    constexpr size_t from = 99900;
    std::vector<Entry> entries;
    entries.reserve(library);
    for (size_t i = 0; i < library; ++i)
        entries.push_back({"m" + std::to_string(i), "Reel " + std::to_string(i), {}});
    const CatalogueOrder order(view_of(entries), CatalogueKind::movie, english, collator);
    auto query = whole(CatalogueSort::title);
    query.offset = from;
    query.limit = 60;
    const auto page = order.page(query);
    CHECK(page.total == library);
    CHECK(page.offset == from);
    Ids expected;
    for (size_t i = from; i < from + query.limit; ++i)
        expected.push_back("m" + std::to_string(i));
    CHECK(ids(page) == expected);
    // The cursor goes on from the window to the last item.
    REQUIRE(page.next.has_value());
    query.after = page.next;
    const auto rest = order.page(query);
    CHECK(rest.offset == from + 60);
    REQUIRE(rest.items.size() == 40);
    CHECK(rest.items.back()->id == "m99999");
    CHECK(!rest.next);
}

MACHA_FAST_TEST("catalogue_order", test_the_newest_come_first_and_ties_still_ascend) {
    const TitleCollator collator;
    const auto movie = CatalogueKind::movie;
    const auto view = view_of({{"a", "Birch", {}, {}, movie, 20},
                               {"b", "Alder", {}, {}, movie, 20},
                               {"c", "Cedar", {}, {}, movie, 30},
                               {"d", "Dogwood", {}, {}, movie, 10}});
    const CatalogueOrder order(view, movie, english, collator);
    CHECK(ids(order.page(whole(CatalogueSort::added))) == (Ids{"d", "b", "a", "c"}));
    CHECK(ids(order.page(whole(CatalogueSort::added_descending))) == (Ids{"c", "b", "a", "d"}));
}

MACHA_FAST_TEST("catalogue_order", test_a_title_list_opens_at_a_title) {
    const TitleCollator collator;
    const auto view = view_of({{"a", "Alder", {}},
                               {"m1", "Maple", {}},
                               {"m2", "The Moss", {}},
                               {"z", "Zinnia", {}}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    const auto from = [&](CatalogueSort sort, std::string title) {
        auto query = whole(sort);
        query.title_from = std::move(title);
        return order.page(query);
    };
    const auto page = from(CatalogueSort::title, "m");
    CHECK(ids(page) == (Ids{"m1", "m2", "z"}));
    CHECK(page.offset == 1);
    CHECK(page.total == 4);
    CHECK(ids(from(CatalogueSort::title, "N")) == (Ids{"z"}));
    // Backwards, the titles that begin with it still come first.
    CHECK(ids(from(CatalogueSort::title_descending, "m")) == (Ids{"m2", "m1", "a"}));
    CHECK(ids(from(CatalogueSort::title_descending, "N")) == (Ids{"m2", "m1", "a"}));
    bool refused = false;
    try {
        (void)from(CatalogueSort::year, "m");
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    CHECK(refused);
}

// The key a cursor carries is bounded whatever the title's length.
MACHA_FAST_TEST("catalogue_order", test_a_very_long_title_has_a_bounded_key) {
    const TitleCollator collator;
    std::string huge;
    while (huge.size() < 100000)
        huge += "\u00e9";
    const auto view = view_of({{"a", huge + "b", {}}, {"b", huge + "a", {}}, {"c", "Zinnia", {}}});
    const CatalogueOrder order(view, CatalogueKind::movie, english, collator);
    auto query = whole(CatalogueSort::title);
    query.limit = 1;
    const auto page = order.page(query);
    CHECK(ids(page) == (Ids{"a"})); // alike in what is sorted, so by id
    REQUIRE(page.next.has_value());
    CHECK(page.next->title_key.size() < 4096);
}

MACHA_FAST_TEST("catalogue_order", test_a_cursor_is_good_for_its_own_sort_and_version) {
    const auto year = CatalogueSort::year;
    const CataloguePosition position{1984, std::string("k\0\xffy", 4), "movie:a"};
    const auto cursor = encode_catalogue_cursor(position, year, "v1");
    const auto back = decode_catalogue_cursor(cursor, year, "v1");
    CHECK(back.value == position.value);
    CHECK(back.title_key == position.title_key);
    CHECK(back.id == position.id);
    const auto undated = decode_catalogue_cursor(
        encode_catalogue_cursor({std::nullopt, "k", "movie:b"}, year, "v1"), year, "v1");
    CHECK(!undated.value.has_value());

    const auto answer = [](std::string_view text, CatalogueSort sort, std::string_view version) {
        try {
            (void)decode_catalogue_cursor(text, sort, version);
            return "read";
        } catch (const StaleCatalogueCursor&) {
            return "stale";
        } catch (const DecodeError&) {
            return "bad";
        }
    };
    CHECK(answer(cursor, year, "v2") == std::string("stale"));
    CHECK(answer(cursor, CatalogueSort::title, "v1") == std::string("bad"));
    CHECK(answer("", year, "v1") == std::string("bad"));
    CHECK(answer("not a cursor", year, "v1") == std::string("bad"));
    CHECK(answer(cursor + "00", year, "v1") == std::string("bad"));
    CHECK(answer(std::string(catalogue_cursor_max_bytes + 2, '0'), year, "v1") ==
          std::string("bad"));
    for (size_t size = 2; size < cursor.size(); size += 2)
        CHECK(answer(std::string_view(cursor).substr(0, size), year, "v1") != std::string("read"));
}

MACHA_FAST_TEST("catalogue_order", test_tracks_go_by_disc_and_number) {
    const TitleCollator collator;
    auto stray = track("stray", 1, 1);
    stray.parent_id = "another";
    const auto view =
        view_of_items({track("d2t1", 2, 1), track("d1t10", 1, 10), track("t2", {}, 2),
                       track("d1t1", 1, 1), track("none-b", 1, {}, "Reprise"),
                       track("none-a", {}, {}, "Overture"), track("d2none", 2, {}), stray});
    const CatalogueOrder order(view, CatalogueKind::track, english, collator);
    auto query = whole(CatalogueSort::number);
    query.parent = "album";
    // No disc is disc 1; no track number is last on its disc, then by title.
    const Ids expected{"d1t1", "t2", "d1t10", "none-a", "none-b", "d2t1", "d2none"};
    const auto page = order.page(query);
    CHECK(ids(page) == expected);
    CHECK(page.total == 7);
    CHECK(walk(order, query) == expected);
}

MACHA_FAST_TEST("catalogue_order", test_seasons_start_at_the_specials_and_end_unnumbered) {
    const TitleCollator collator;
    std::vector<CatalogueItem> seasons;
    for (const auto& [id, number] : std::vector<std::pair<std::string, std::optional<int32_t>>>{
             {"s10", 10}, {"none", {}}, {"s2", 2}, {"s0", 0}}) {
        seasons.push_back(child(id, CatalogueKind::season, "show", "Season"));
        seasons.back().season_number = number;
    }
    const CatalogueOrder order(view_of_items(seasons), std::nullopt, english, collator);
    auto query = whole(CatalogueSort::number);
    query.parent = "show";
    CHECK(ids(order.page(query)) == (Ids{"s0", "s2", "s10", "none"}));
}

MACHA_FAST_TEST("catalogue_order", test_books_go_by_their_index_in_the_series_listed) {
    const TitleCollator collator;
    const auto book = [](std::string id, std::vector<CatalogueSeriesRef> series) {
        CatalogueItem item;
        item.id = id;
        item.kind = CatalogueKind::book;
        item.title = std::move(id);
        item.series = std::move(series);
        return item;
    };
    const auto view = view_of_items({book("two", {{"long", 2.0}, {"short", 1.0}}),
                                     book("novella", {{"long", 1.5}}), book("one", {{"long", 1.0}}),
                                     book("unplaced", {{"long", {}}, {"short", 0.0}}),
                                     book("apart", {})});
    const CatalogueOrder order(view, CatalogueKind::book, english, collator);
    auto query = whole(CatalogueSort::number);
    query.refers_to = "long";
    CHECK(ids(order.page(query)) == (Ids{"one", "novella", "two", "unplaced"}));
    CHECK(walk(order, query) == (Ids{"one", "novella", "two", "unplaced"}));
    query.refers_to = "short";
    CHECK(ids(order.page(query)) == (Ids{"unplaced", "two"}));
}

MACHA_FAST_TEST("catalogue_order", test_a_set_takes_every_sort_and_filter) {
    const TitleCollator collator;
    std::vector<CatalogueItem> albums;
    for (const auto& [id, title, year] :
         std::vector<std::tuple<std::string, std::string, std::optional<int32_t>>>{
             {"a", "The Kiln", 1990}, {"b", "Kindling", 1980}, {"c", "Ash", {}}}) {
        albums.push_back(child(id, CatalogueKind::album, "artist", title));
        albums.back().year = year;
    }
    albums.push_back(child("d", CatalogueKind::album, "another", "Kite"));
    const CatalogueOrder order(view_of_items(albums), CatalogueKind::album, english, collator);
    auto query = whole(CatalogueSort::year);
    query.parent = "artist";
    CHECK(ids(order.page(query)) == (Ids{"b", "a", "c"}));
    query.sort = CatalogueSort::title;
    CHECK(ids(order.page(query)) == (Ids{"c", "a", "b"}));
    query.title_prefix = "ki";
    const auto page = order.page(query);
    CHECK(ids(page) == (Ids{"a", "b"}));
    CHECK(page.total == 2);
    query.parent = "nobody";
    CHECK(order.page(query).total == 0);

    // A number places an item in its set, so without one there is no such order.
    bool refused = false;
    try {
        (void)order.page(whole(CatalogueSort::number));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    CHECK(refused);
}

MACHA_FAST_TEST("catalogue_order", test_an_order_is_built_once_for_a_view) {
    const TitleCollator collator;
    CatalogueOrders orders(collator);
    CHECK(orders.resident_bytes() == 0);
    const auto view = view_of({{"a", "Alder", {}}, {"s", "Kite", {}, {}, CatalogueKind::show}});
    const auto movies = orders.order(view, CatalogueKind::movie, english);
    const auto one = orders.resident_bytes();
    CHECK(one == movies->resident_bytes());
    const auto shows = orders.order(view, CatalogueKind::show, english);
    CHECK(ids(shows->page(whole(CatalogueSort::title))) == (Ids{"s"}));
    CHECK(orders.resident_bytes() == one + shows->resident_bytes());
    CHECK(orders.order(view, CatalogueKind::movie, english) == movies);
    CHECK(orders.order(view, CatalogueKind::show, english) == shows);
}

MACHA_FAST_TEST("catalogue_order", test_a_new_view_or_new_articles_replace_the_orders) {
    const TitleCollator collator;
    CatalogueOrders orders(collator);
    const auto movie = CatalogueKind::movie;
    auto view = view_of({{"a", "The Moth", {}}, {"b", "Otter", {}}});
    const std::weak_ptr<const CatalogueView> first = view;
    CHECK(ids(orders.order(view, movie, english)->page(whole(CatalogueSort::title))) ==
          (Ids{"a", "b"}));
    CHECK(ids(orders.order(view, movie, {})->page(whole(CatalogueSort::title))) ==
          (Ids{"b", "a"}));
    view = view_of({{"c", "Cedar", {}}});
    CHECK(ids(orders.order(view, movie, {})->page(whole(CatalogueSort::title))) == (Ids{"c"}));
    // Nothing keeps the catalogue it replaced.
    CHECK(first.expired());
}

MACHA_FAST_TEST("catalogue_order", test_the_order_version_names_the_articles) {
    const TitleCollator collator;
    const CatalogueOrders orders(collator);
    const std::vector<std::string> joined{"thea", "an"};
    const std::vector<std::string> fewer{"the"};
    CHECK(orders.version(english) == orders.version(std::vector<std::string>(english)));
    CHECK(orders.version(english) != orders.version(joined));
    CHECK(orders.version(english) != orders.version(fewer));
    CHECK(orders.version(english) != orders.version({}));
}
