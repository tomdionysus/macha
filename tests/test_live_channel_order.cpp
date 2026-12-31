// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec.hpp"
#include "live/live_channel_order.hpp"
#include "test_framework.hpp"

#include <string>
#include <vector>

using namespace macha;

namespace {

using Ids = std::vector<std::string>;
using Parts = std::vector<uint64_t>;
using enum LiveChannelSort;

// "quay" is up and "harbour" is not.
LiveListing listing() {
    LiveListing out;
    out.sources = {{"quay", true}, {"harbour", false}};
    const auto add = [&](const std::string& source, const std::string& id, const std::string& name,
                         const std::string& number, const std::string& group) {
        out.channels.push_back(
            {source + ":" + id, source, source == "quay", {id, name, number, group, ""}});
    };
    add("quay", "a", "Pier 10", "5.10", "Sea");
    add("quay", "b", "pier 9", "5.2", "Land");
    add("quay", "c", "\u00c9cluse", "", "Sea");
    add("harbour", "a", "Buoy", "5", "");
    add("harbour", "b", "Buoy", "12", "Sea");
    return out;
}

struct Rig {
    TitleCollator collator;
    LiveChannelOrder order{listing(), collator};

    Ids ids(LiveChannelQuery query) const {
        if (!query.limit)
            query.limit = 100;
        const auto page = order.page(query);
        REQUIRE(page.has_value());
        Ids out;
        for (const auto* entry : page->channels)
            out.push_back(entry->id);
        return out;
    }
    Ids sorted(LiveChannelSort sort) const {
        LiveChannelQuery query;
        query.sort = sort;
        return ids(query);
    }
};

template <class Error> bool refused(std::string_view cursor, LiveChannelSort sort) {
    try {
        (void)decode_live_cursor(cursor, sort, "v1");
    } catch (const Error&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_FAST_TEST("live_channel_order", test_a_channel_number_is_read_in_parts) {
    CHECK(live_channel_number("5") == (Parts{5}));
    CHECK(live_channel_number("5.10") == (Parts{5, 10}));
    CHECK(live_channel_number("5-1") == (Parts{5, 1}));
    CHECK(live_channel_number("007") == (Parts{7}));
    CHECK(live_channel_number("12a.3") == (Parts{12}));
    CHECK(live_channel_number("5.") == (Parts{5}));
    CHECK(live_channel_number("99999999999999999999999") == (Parts{UINT64_MAX}));
    CHECK(live_channel_number("").empty());
    CHECK(live_channel_number("HD 5").empty());
}

MACHA_FAST_TEST("live_channel_order", test_each_sort_has_its_order) {
    const Rig rig;
    CHECK(rig.sorted(listed) == (Ids{"quay:a", "quay:b", "quay:c", "harbour:a", "harbour:b"}));
    CHECK(rig.sorted(listed_descending) ==
          (Ids{"harbour:b", "harbour:a", "quay:c", "quay:b", "quay:a"}));
    // No number is last both ways.
    CHECK(rig.sorted(number) == (Ids{"harbour:a", "quay:b", "quay:a", "harbour:b", "quay:c"}));
    CHECK(rig.sorted(number_descending) ==
          (Ids{"harbour:b", "quay:a", "quay:b", "harbour:a", "quay:c"}));
    // One name twice keeps its listed order both ways.
    CHECK(rig.sorted(name) == (Ids{"harbour:a", "harbour:b", "quay:c", "quay:b", "quay:a"}));
    CHECK(rig.sorted(name_descending) ==
          (Ids{"quay:a", "quay:b", "quay:c", "harbour:a", "harbour:b"}));
}

MACHA_FAST_TEST("live_channel_order", test_filters_keep_what_they_name) {
    const Rig rig;
    const auto kept = [&](const auto& set) {
        LiveChannelQuery query;
        set(query);
        return rig.ids(query);
    };
    CHECK(kept([](auto& q) { q.source = "harbour"; }) == (Ids{"harbour:a", "harbour:b"}));
    CHECK(kept([](auto& q) { q.group = "Sea"; }) == (Ids{"quay:a", "quay:c", "harbour:b"}));
    CHECK(kept([](auto& q) { q.group = ""; }) == (Ids{"harbour:a"}));
    CHECK(kept([](auto& q) { q.available = true; }) == (Ids{"quay:a", "quay:b", "quay:c"}));
    CHECK(kept([](auto& q) { q.available = false; }) == (Ids{"harbour:a", "harbour:b"}));
    CHECK(kept([](auto& q) { q.name_prefix = "ecl"; }) == (Ids{"quay:c"}));
    CHECK(kept([](auto& q) { q.name_prefix = "PIER 1"; }) == (Ids{"quay:a"}));
    CHECK(kept([](auto& q) { q.name_prefix = "ier"; }).empty());
    // The number itself comes first, then those under it.
    CHECK(kept([](auto& q) {
              q.number = {5};
              q.sort = number;
          }) == (Ids{"harbour:a", "quay:b", "quay:a"}));
    CHECK(kept([](auto& q) { q.number = {5, 1}; }).empty());
    CHECK(kept([](auto& q) {
              q.source = "quay";
              q.group = "Land";
          }) == (Ids{"quay:b"}));
}

MACHA_FAST_TEST("live_channel_order", test_pages_join_without_a_gap_in_every_sort) {
    const Rig rig;
    for (const auto sort :
         {listed, listed_descending, number, number_descending, name, name_descending}) {
        LiveChannelQuery query;
        query.sort = sort;
        query.limit = 2;
        Ids joined;
        for (size_t pages = 0; pages < 3; ++pages) {
            const auto page = rig.order.page(query);
            REQUIRE(page.has_value());
            CHECK(page->total == 5);
            CHECK(page->offset == joined.size());
            for (const auto* entry : page->channels)
                joined.push_back(entry->id);
            CHECK(page->next.has_value() == (pages < 2));
            if (!page->next)
                break;
            query.after =
                decode_live_cursor(encode_live_cursor(*page->next, sort, "v1"), sort, "v1");
        }
        CHECK(joined == rig.sorted(sort));
    }
}

MACHA_FAST_TEST("live_channel_order", test_a_page_is_found_by_the_channel_it_holds) {
    const Rig rig;
    LiveChannelQuery query;
    query.limit = 2;
    query.around = "harbour:a";
    auto page = rig.order.page(query);
    REQUIRE(page.has_value());
    CHECK(page->offset == 2);
    REQUIRE(page->channels.size() == 2);
    CHECK(page->channels[1]->id == "harbour:a");
    query.available = true;
    CHECK(!rig.order.page(query).has_value());

    LiveChannelQuery beyond;
    beyond.limit = 2;
    beyond.offset = 9;
    page = rig.order.page(beyond);
    REQUIRE(page.has_value());
    CHECK(page->channels.empty());
    CHECK(page->total == 5);
    CHECK(!page->next.has_value());
}

MACHA_FAST_TEST("live_channel_order", test_a_cursor_is_good_for_its_sort_and_version) {
    const auto cursor = encode_live_cursor({true, "k", 3}, name, "v1");
    const auto read = decode_live_cursor(cursor, name, "v1");
    CHECK(read.numbered);
    CHECK(read.key == "k");
    CHECK(read.listed == 3);
    CHECK(refused<DecodeError>(cursor, number));
    CHECK(refused<DecodeError>("", name));
    CHECK(refused<DecodeError>("zz", name));
    CHECK(refused<DecodeError>(cursor + "00", name));
    // Of another format.
    CHECK(cursor.starts_with("01"));
    CHECK(refused<DecodeError>("02" + cursor.substr(2), name));
    CHECK(refused<StaleLiveCursor>(encode_live_cursor({true, "k", 3}, name, "v2"), name));
}

MACHA_FAST_TEST("live_channel_order", test_groups_are_counted_as_first_listed) {
    const Rig rig;
    const auto groups = rig.order.groups("");
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].name == "Sea");
    CHECK(groups[0].channels == 3);
    CHECK(groups[1].name == "Land");
    CHECK(groups[1].channels == 1);
    const auto harbour = rig.order.groups("harbour");
    REQUIRE(harbour.size() == 1);
    CHECK(harbour[0].channels == 1);
}
