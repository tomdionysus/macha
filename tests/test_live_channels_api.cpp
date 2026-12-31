// SPDX-License-Identifier: GPL-3.0-or-later
#include "json.hpp"
#include "live/live_channel_order.hpp"
#include "live/live_channels_api.hpp"
#include "stepped_time.hpp"
#include "test_framework.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace macha;
using namespace std::chrono_literals;

namespace {

constexpr std::string_view channels_path = "/api/v1/live/channels";
constexpr std::string_view guide_path = "/api/v1/live/guide";
constexpr std::string_view changes_path = "/api/v1/live/changes";

using Texts = std::vector<std::string>;
using Parameters = std::vector<std::pair<std::string, std::string>>;

LiveProgramme programme(int64_t start, int64_t end, std::string title) {
    LiveProgramme out;
    out.start_unix_ms = start;
    out.end_unix_ms = end;
    out.title = std::move(title);
    return out;
}

Json json(const HttpResponse& response) {
    return Json::parse({reinterpret_cast<const char*>(response.body.data()), response.body.size()});
}

const Json& at(const Json& in, std::string_view key) {
    const auto* found = in.find(key);
    REQUIRE(found != nullptr);
    return *found;
}

std::string text(const Json& in, std::string_view key) {
    const auto& value = at(in, key);
    return value.isString() ? value.asString() : std::string();
}

std::string code(const HttpResponse& response) {
    const auto body = json(response);
    return text(at(body, "error"), "code");
}

// One field of every item, in order.
Texts each(const Json& body, std::string_view list, std::string_view key) {
    Texts out;
    for (const auto& item : at(body, list).asArray())
        out.push_back(text(item, key));
    return out;
}

// "quay" is up and has three channels; "harbour" is not, and has one. "quay:c" has no group.
struct Rig {
    Rig() {
        channels.set_available("quay", true);
        channels.set_channels("quay",
                              {{"a/1", "Pier 10", "5.10", "Sea", "http://pictures.example/a.png"},
                               {"b", "Pier 9", "5", "Land", ""},
                               {"c", "Ferry", "", "", ""}});
        channels.set_channels("harbour", {{"a", "Buoy", "12", "Sea", ""}});
        auto tides = programme(900, 1100, "Tides");
        tides.id = "t1";
        tides.subtitle = "Spring";
        tides.episode = "E2";
        tides.live = true;
        CHECK(channels.set_guide(
            "quay", {"b", {programme(1100, 1300, "Knots"), programme(500, 900, "Dawn"), tides}}));
    }

    HttpResponse ask(std::string_view path, const Parameters& parameters = {},
                     std::string method = "GET", bool signed_in = true) {
        HttpRequest request;
        request.method = std::move(method);
        request.path = std::string(path);
        for (const auto& [name, value] : parameters) {
            request.query[name] = value;
            request.query_all[name].push_back(value);
        }
        if (signed_in)
            request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = "one"};
        return api.handle(request);
    }
    Json good(std::string_view path, const Parameters& parameters = {}) {
        const auto response = ask(path, parameters);
        REQUIRE(response.status == 200);
        return json(response);
    }
    Texts ids(const Parameters& parameters) {
        return each(good(channels_path, parameters), "items", "channel_id");
    }
    std::string refused(std::string_view path, const Parameters& parameters) {
        const auto response = ask(path, parameters);
        CHECK(response.status == 400);
        return code(response);
    }

    // As a client that has read everything asks what is new.
    Parameters since_now(const std::string& wait_ms) const {
        return {{"since", "e." + std::to_string(channels.revision())}, {"wait_ms", wait_ms}};
    }

    int64_t now{1000};
    test_support::SteppedTime time;
    TitleCollator collator;
    LiveChannels channels{{"quay", "harbour"}, 1 << 20};
    LiveChannelsApi api{&channels, collator, [this] { return now; }, time, "node", "e"};
};

} // namespace

MACHA_FAST_TEST("live_channels_api", test_the_list_says_what_is_on_each_channel) {
    Rig rig;
    const auto response = rig.ask(channels_path);
    REQUIRE(response.status == 200);
    CHECK(response.headers.at("Cache-Control") == "no-store");
    const auto body = json(response);
    CHECK(text(body, "node_id") == "node");
    CHECK(text(body, "revision") == "e." + std::to_string(rig.channels.revision()));
    CHECK(at(body, "time_ms").asInt64() == 1000);
    CHECK(at(body, "total").asUInt64() == 4);
    CHECK(at(body, "next_cursor").isNull());
    CHECK(each(body, "sources", "source") == (Texts{"quay", "harbour"}));
    CHECK(at(at(body, "sources").asArray()[0], "available").asBool());
    CHECK(!at(at(body, "sources").asArray()[1], "available").asBool());
    CHECK(each(body, "items", "channel_id") ==
          (Texts{"quay:a/1", "quay:b", "quay:c", "harbour:a"}));

    const auto& items = at(body, "items").asArray();
    CHECK(text(at(items[0], "logo"), "source_url") == "http://pictures.example/a.png");
    CHECK(at(items[0], "now").isNull());
    CHECK(items[0].find("exact") == nullptr);
    CHECK(at(items[2], "number").isNull());
    CHECK(at(items[2], "logo").isNull());
    CHECK(at(items[2], "group").isNull());
    CHECK(!at(items[3], "available").asBool());

    const auto& on = at(items[1], "now");
    CHECK(text(on, "programme_id") == "quay:b/t1");
    CHECK(text(on, "subtitle") == "Spring");
    CHECK(text(on, "episode") == "E2");
    CHECK(at(on, "start_ms").asInt64() == 900);
    CHECK(at(on, "end_ms").asInt64() == 1100);
    CHECK(at(on, "live").asBool());
    CHECK(at(on, "repeat").isNull());
    CHECK(text(at(items[1], "next"), "programme_id").starts_with("quay:b@"));
    CHECK(text(at(items[1], "next"), "programme_id") == "quay:b@1100");

    // One programme's end is the next one's beginning.
    rig.now = 1100;
    const auto later = rig.good(channels_path);
    const auto& moved = at(later, "items").asArray()[1];
    CHECK(text(at(moved, "now"), "title") == "Knots");
    CHECK(at(moved, "next").isNull());

    // A programme is over at its end.
    rig.now = 1300;
    CHECK(at(at(rig.good(channels_path), "items").asArray()[1], "now").isNull());
}

MACHA_FAST_TEST("live_channels_api", test_the_list_is_filtered_sorted_and_paged) {
    Rig rig;
    CHECK(rig.ids({{"source", "harbour"}}) == (Texts{"harbour:a"}));
    CHECK(rig.ids({{"group", "Land"}}) == (Texts{"quay:b"}));
    CHECK(rig.ids({{"available", "false"}}) == (Texts{"harbour:a"}));
    CHECK(rig.ids({{"name_prefix", "pier"}, {"sort", "name"}}) == (Texts{"quay:b", "quay:a/1"}));
    CHECK(rig.ids({{"offset", "3"}}) == (Texts{"harbour:a"}));
    CHECK(rig.ids({{"around", "quay:c"}, {"limit", "2"}}) == (Texts{"quay:c", "harbour:a"}));

    const auto numbered = rig.good(channels_path, {{"number", "5"}});
    CHECK(each(numbered, "items", "channel_id") == (Texts{"quay:b", "quay:a/1"}));
    CHECK(at(at(numbered, "items").asArray()[0], "exact").asBool());
    CHECK(!at(at(numbered, "items").asArray()[1], "exact").asBool());

    const auto first = rig.good(channels_path, {{"limit", "3"}, {"sort", "-name"}});
    CHECK(at(first, "total").asUInt64() == 4);
    const auto rest = rig.good(
        channels_path, {{"limit", "3"}, {"sort", "-name"}, {"cursor", text(first, "next_cursor")}});
    CHECK(each(first, "items", "channel_id") == (Texts{"quay:a/1", "quay:b", "quay:c"}));
    CHECK(each(rest, "items", "channel_id") == (Texts{"harbour:a"}));
    CHECK(at(rest, "offset").asUInt64() == 3);
    CHECK(at(rest, "next_cursor").isNull());
    // A cursor is of the sort it was given for.
    CHECK(rig.refused(channels_path, {{"cursor", text(first, "next_cursor")}}) == "bad_cursor");
}

MACHA_FAST_TEST("live_channels_api", test_a_list_asked_again_has_what_changed) {
    Rig rig;
    CHECK(rig.ids({}).size() == 4);
    rig.channels.set_channels("harbour", {});
    CHECK(rig.ids({}) == (Texts{"quay:a/1", "quay:b", "quay:c"}));
    rig.channels.set_available("quay", false);
    CHECK(rig.ids({{"available", "true"}}).empty());
}

MACHA_FAST_TEST("live_channels_api", test_channels_are_asked_for_by_id) {
    Rig rig;
    // In the order asked, without those that are not there.
    CHECK(rig.ids({{"ids", "harbour:a"}, {"ids", "quay:gone"}, {"ids", "quay:a/1"}}) ==
          (Texts{"harbour:a", "quay:a/1"}));
    CHECK(at(rig.good(channels_path, {{"ids", "harbour:a"}, {"ids", "quay:gone"}}), "total")
              .asUInt64() == 1);
    CHECK(rig.refused(channels_path, {{"ids", "quay:b"}, {"sort", "name"}}) == "bad_query");
    CHECK(rig.refused(channels_path, {{"ids", "quay:b"}, {"ids", "quay:c"}, {"limit", "1"}}) ==
          "bad_limit");
    const Parameters hundred(100, {"ids", "quay:b"});
    CHECK(rig.ids(hundred).size() == 100);
    auto over = hundred;
    over.emplace_back("ids", "quay:b");
    CHECK(rig.refused(channels_path, over) == "bad_query");
}

MACHA_FAST_TEST("live_channels_api", test_a_question_that_cannot_be_answered_is_refused) {
    Rig rig;
    CHECK(rig.refused(channels_path, {{"sort", "colour"}}) == "bad_sort");
    CHECK(rig.refused(channels_path, {{"number", "5"}, {"sort", "name"}}) == "bad_sort");
    CHECK(rig.refused(channels_path, {{"number", "HD"}}) == "bad_query");
    CHECK(rig.refused(channels_path, {{"available", "yes"}}) == "bad_query");
    CHECK(rig.refused(channels_path,
                      {{"name_prefix", std::string(live_name_max_bytes + 1, 'a')}}) == "bad_query");
    CHECK(rig.refused(channels_path, {{"offset", "-1"}}) == "bad_offset");
    CHECK(rig.refused(channels_path, {{"offset", "1"}, {"around", "quay:b"}}) == "bad_query");
    CHECK(rig.refused(channels_path, {{"cursor", "00"}}) == "bad_cursor");
    // Made under another order of names.
    CHECK(rig.refused(channels_path,
                      {{"cursor", encode_live_cursor({false, "", 1}, LiveChannelSort::listed,
                                                     rig.collator.version() + "x")}}) ==
          "stale_cursor");
    CHECK(rig.refused(channels_path, {{"limit", "0"}}) == "bad_limit");
    const auto around = rig.ask(channels_path, {{"around", "quay:gone"}});
    CHECK(around.status == 404);
    CHECK(code(around) == "live_channel_not_found");

    CHECK(rig.refused(guide_path, {{"limit", "101"}}) == "bad_limit");
    CHECK(rig.ask(guide_path, {{"limit", "100"}}).status == 200);
    const auto guide_around = rig.ask(guide_path, {{"around", "quay:gone"}});
    CHECK(guide_around.status == 404);
    CHECK(code(guide_around) == "live_channel_not_found");
    CHECK(rig.refused(guide_path, {{"from_ms", "soon"}}) == "bad_query");
    CHECK(rig.refused(guide_path, {{"from_ms", "20"}, {"until_ms", "20"}}) == "bad_query");
}

MACHA_FAST_TEST("live_channels_api", test_groups_are_listed_with_their_sizes) {
    Rig rig;
    const auto body = rig.good("/api/v1/live/groups");
    CHECK(each(body, "items", "group") == (Texts{"Sea", "Land"}));
    // "quay:c" has no group, and is in none.
    CHECK(at(at(body, "items").asArray()[0], "channels").asUInt64() == 2);
    CHECK(each(rig.good("/api/v1/live/groups", {{"source", "harbour"}}), "items", "group") ==
          (Texts{"Sea"}));
}

MACHA_FAST_TEST("live_channels_api", test_a_guide_is_of_the_span_asked_for) {
    Rig rig;
    // A change after the guide's own leaves its revision.
    rig.channels.set_available("harbour", true);
    // From now on, unless said.
    const auto body = rig.good("/api/v1/live/channels/quay:b/guide");
    CHECK(text(body, "channel_id") == "quay:b");
    CHECK(each(body, "programmes", "title") == (Texts{"Tides", "Knots"}));
    CHECK(at(body, "known_until_ms").asInt64() == 1300);
    CHECK(text(body, "revision") == "e." + std::to_string(rig.channels.guide_changed("quay:b")));
    CHECK(each(rig.good("/api/v1/live/channels/quay:b/guide",
                        {{"from_ms", "0"}, {"until_ms", "900"}}),
               "programmes", "title") == (Texts{"Dawn"}));
    CHECK(each(rig.good("/api/v1/live/channels/quay:b/guide", {{"from_ms", "900"}}), "programmes",
               "title") == (Texts{"Tides", "Knots"}));

    const auto silent = rig.good("/api/v1/live/channels/quay:c/guide");
    CHECK(at(silent, "programmes").asArray().empty());
    CHECK(at(silent, "known_until_ms").isNull());

    const auto page = rig.good(guide_path, {{"limit", "2"}});
    CHECK(each(page, "items", "channel_id") == (Texts{"quay:a/1", "quay:b"}));
    CHECK(at(page, "total").asUInt64() == 4);
    const auto rest = rig.good(guide_path, {{"limit", "2"}, {"cursor", text(page, "next_cursor")}});
    CHECK(each(rest, "items", "channel_id") == (Texts{"quay:c", "harbour:a"}));
    const auto named = rig.good(
        guide_path, {{"ids", "quay:b"}, {"ids", "quay:gone"}, {"from_ms", "0"}, {"limit", "2"}});
    CHECK(each(named, "items", "channel_id") == (Texts{"quay:b"}));
    CHECK(at(at(named, "items").asArray()[0], "programmes").asArray().size() == 3);
}

MACHA_FAST_TEST("live_channels_api", test_a_guide_is_paged_fifty_channels_at_a_time_unless_asked) {
    Rig rig;
    std::vector<LiveChannel> many;
    for (int i = 0; i < 60; ++i)
        many.push_back({std::to_string(i), "One", "", "", ""});
    rig.channels.set_channels("harbour", many);
    const auto first = rig.good(guide_path);
    CHECK(at(first, "items").asArray().size() == 50);
    CHECK(at(first, "total").asUInt64() == 63);
    CHECK(at(first, "offset").asUInt64() == 0);
    const auto rest = rig.good(guide_path, {{"cursor", text(first, "next_cursor")}});
    CHECK(at(rest, "items").asArray().size() == 13);
    CHECK(at(rest, "offset").asUInt64() == 50);
    CHECK(at(rest, "next_cursor").isNull());
}

MACHA_FAST_TEST("live_channels_api", test_a_guide_keeps_its_revision_until_it_changes) {
    Rig rig;
    const auto before = rig.channels.guide_changed("quay:b");
    CHECK(before > 0);
    CHECK(rig.channels.guide_changed("quay:gone") == 0);
    rig.channels.set_available("harbour", true);
    CHECK(rig.channels.guide_changed("quay:b") == before);
    CHECK(rig.channels.set_guide("quay", {"b", {programme(1000, 2000, "Fog")}}));
    CHECK(rig.channels.guide_changed("quay:b") == rig.channels.revision());
    CHECK(rig.channels.guide_changed("quay:b") > before);
}

MACHA_FAST_TEST("live_channels_api", test_one_channel_is_asked_for_by_its_encoded_id) {
    Rig rig;
    const auto body = rig.good("/api/v1/live/channels/quay%3Aa%2F1");
    CHECK(text(body, "channel_id") == "quay:a/1");
    CHECK(text(body, "node_id") == "node");
    CHECK(text(body, "revision") == "e." + std::to_string(rig.channels.revision()));
    CHECK(at(body, "time_ms").asInt64() == 1000);

    CHECK(rig.channels.set_graphics(
        "quay", {"a/1",
                 {{"g1", "score", "2 to 1", "", std::nullopt, 5000},
                  {"g2", "", "", "http://pictures.example/g.png", std::nullopt, std::nullopt}}}));
    const auto shown = rig.good("/api/v1/live/channels/quay%3Aa%2F1/graphics");
    CHECK(each(shown, "graphics", "id") == (Texts{"g1", "g2"}));
    const auto& graphics = at(shown, "graphics").asArray();
    CHECK(text(graphics[0], "kind") == "score");
    CHECK(text(graphics[0], "text") == "2 to 1");
    CHECK(at(graphics[0], "start_ms").isNull());
    CHECK(at(graphics[0], "end_ms").asInt64() == 5000);
    CHECK(at(graphics[1], "kind").isNull());
    CHECK(text(at(graphics[1], "image"), "source_url") == "http://pictures.example/g.png");

    CHECK(code(rig.ask("/api/v1/live/channels/quay:gone")) == "live_channel_not_found");
    CHECK(code(rig.ask("/api/v1/live/channels/quay:gone/guide")) == "live_channel_not_found");
    CHECK(code(rig.ask("/api/v1/live/channels/quay:b/colour")) == "not_found");
    CHECK(code(rig.ask("/api/v1/live/channels/")) == "not_found");
}

// A request that is held, run again as the HTTP server does: when it is woken
// or its deadline comes.
struct Waiting {
    Waiting(Rig& from, const Parameters& parameters) : rig(from), asked(parameters) {
        take(rig.ask(changes_path, asked));
    }
    void take(HttpResponse response) {
        answer = std::move(response);
        woken = std::make_shared<bool>(false);
        if (answer.defer && answer.defer->waker)
            answer.defer->waker->arm([told = woken] { *told = true; });
    }
    bool held() const {
        return answer.defer.has_value();
    }
    // Runs it again if it is due, and gives whether it was.
    bool run() {
        if (!held() || (!*woken && rig.time.now() < answer.defer->deadline))
            return false;
        HttpRequest request;
        request.method = "GET";
        request.path = std::string(changes_path);
        for (const auto& [name, value] : asked) {
            request.query[name] = value;
            request.query_all[name].push_back(value);
        }
        request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = "one"};
        request.resumed = true;
        request.resumed_state = answer.defer->state;
        request.resume_deadline = answer.defer->deadline;
        take(rig.api.handle(request));
        return true;
    }
    Json body() const {
        REQUIRE(!held());
        REQUIRE(answer.status == 200);
        return json(answer);
    }

    Rig& rig;
    Parameters asked;
    HttpResponse answer;
    std::shared_ptr<bool> woken;
};

Texts strings(const Json& body, std::string_view key) {
    Texts out;
    for (const auto& item : at(body, key).asArray())
        out.push_back(item.asString());
    return out;
}

MACHA_FAST_TEST("live_channels_api", test_changes_are_gathered_for_a_second) {
    Rig rig;
    Waiting waiting(rig, rig.since_now("10000"));
    REQUIRE(waiting.held());
    CHECK(!waiting.run());
    CHECK(rig.channels.set_guide("quay", {"b", {programme(1000, 2000, "Fog")}}));
    CHECK(waiting.run());
    REQUIRE(waiting.held());
    rig.time.advance(999ms);
    CHECK(!waiting.run());
    CHECK(rig.channels.set_graphics("quay", {"c", {{"g", "score", "1 to 0", "", {}, {}}}}));
    rig.time.advance(1ms);
    CHECK(waiting.run());
    const auto body = waiting.body();
    CHECK(text(body, "node_id") == "node");
    CHECK(text(body, "revision") == "e." + std::to_string(rig.channels.revision()));
    CHECK(!at(body, "reset").asBool());
    CHECK(!at(body, "channels").asBool());
    CHECK(strings(body, "guides") == (Texts{"quay:b"}));
    CHECK(strings(body, "graphics") == (Texts{"quay:c"}));
    CHECK(!at(body, "guides_all").asBool());
}

MACHA_FAST_TEST("live_channels_api", test_a_wait_ends_when_it_was_asked_to) {
    Rig rig;
    const auto before = rig.since_now("0");
    // Nothing new, and no wait.
    CHECK(text(Waiting(rig, before).body(), "revision") == before[0].second);
    // Without wait_ms, the answer comes at once.
    Waiting unasked(rig, {before[0]});
    CHECK(!unasked.held());
    CHECK(text(unasked.body(), "revision") == before[0].second);

    Waiting quiet(rig, rig.since_now("5000"));
    rig.time.advance(4999ms);
    CHECK(!quiet.run());
    rig.time.advance(1ms);
    CHECK(quiet.run());
    CHECK(text(quiet.body(), "revision") == before[0].second);
    CHECK(!at(quiet.body(), "channels").asBool());

    // What comes in the last second is told at the end of the wait.
    Waiting late(rig, rig.since_now("5000"));
    rig.time.advance(4500ms);
    rig.channels.set_available("quay", false);
    CHECK(late.run());
    rig.time.advance(500ms);
    CHECK(late.run());
    CHECK(at(late.body(), "channels").asBool());

    // What is there already is told at once to one who will not wait.
    CHECK(at(Waiting(rig, before).body(), "channels").asBool());

    Waiting longest(rig, rig.since_now("4000000000"));
    REQUIRE(longest.held());
    CHECK(longest.answer.defer->deadline == rig.time.now() + 30s);
}

MACHA_FAST_TEST("live_channels_api", test_a_wait_for_some_channels_is_not_ended_by_others) {
    Rig rig;
    auto asked = rig.since_now("10000");
    asked.emplace_back("ids", "quay:c");
    Waiting waiting(rig, asked);
    CHECK(rig.channels.set_guide("quay", {"b", {programme(1000, 2000, "Fog")}}));
    CHECK(waiting.run());
    rig.time.advance(1s);
    CHECK(waiting.run());
    // Held as before, and no more often than changes come.
    REQUIRE(waiting.held());
    CHECK(!waiting.run());
    CHECK(rig.channels.set_guide("quay", {"c", {programme(1000, 2000, "Rain")}}));
    CHECK(waiting.run());
    rig.time.advance(1s);
    CHECK(waiting.run());
    CHECK(strings(waiting.body(), "guides") == (Texts{"quay:c"}));
}

MACHA_FAST_TEST("live_channels_api",
                test_a_wait_for_some_channels_is_ended_by_a_change_of_the_list) {
    Rig rig;
    auto asked = rig.since_now("10000");
    asked.emplace_back("ids", "quay:c");
    Waiting waiting(rig, asked);
    REQUIRE(waiting.held());
    rig.channels.set_available("quay", false);
    CHECK(waiting.run());
    rig.time.advance(1s);
    CHECK(waiting.run());
    const auto body = waiting.body();
    CHECK(at(body, "channels").asBool());
    CHECK(strings(body, "guides").empty());
}

MACHA_FAST_TEST("live_channels_api", test_a_revision_this_run_did_not_give_asks_to_read_all_again) {
    Rig rig;
    const auto now = std::to_string(rig.channels.revision());
    const auto body = Waiting(rig, {{"since", ""}, {"wait_ms", "10000"}}).body();
    CHECK(at(body, "reset").asBool());
    CHECK(at(body, "channels").asBool());
    CHECK(at(body, "guides_all").asBool());
    CHECK(at(body, "graphics_all").asBool());
    CHECK(text(body, "revision") == "e." + now);
    // Told to read all again, and not held.
    const auto reset = [&](const std::string& since) {
        Waiting asked(rig, {{"since", since}, {"wait_ms", "10000"}});
        return !asked.held() && at(asked.body(), "reset").asBool();
    };
    CHECK(reset("e"));
    CHECK(reset("e."));
    CHECK(reset("e.x"));
    CHECK(reset("d." + now));
    CHECK(reset("e." + now + "0"));
    CHECK(!reset("e." + now));
}

MACHA_FAST_TEST("live_channels_api", test_more_changes_than_a_hundred_are_told_as_all) {
    Rig rig;
    std::vector<LiveChannel> many;
    for (int i = 0; i < 101; ++i)
        many.push_back({std::to_string(i), "One", "", "", ""});
    rig.channels.set_channels("quay", many);
    const auto asked = rig.since_now("0");
    for (int i = 0; i < 100; ++i)
        CHECK(rig.channels.set_guide("quay", {std::to_string(i), {programme(1000, 2000, "Fog")}}));
    const auto hundred = Waiting(rig, asked).body();
    CHECK(strings(hundred, "guides").size() == 100);
    CHECK(!at(hundred, "guides_all").asBool());
    CHECK(rig.channels.set_guide("quay", {"100", {programme(1000, 2000, "Fog")}}));
    const auto more = Waiting(rig, asked).body();
    CHECK(strings(more, "guides").empty());
    CHECK(at(more, "guides_all").asBool());
    CHECK(!at(more, "graphics_all").asBool());

    const auto shown = rig.since_now("0");
    const auto show = [&](int i) {
        return rig.channels.set_graphics(
            "quay", {std::to_string(i), {{"g", "score", "1 to 0", "", {}, {}}}});
    };
    for (int i = 0; i < 100; ++i)
        CHECK(show(i));
    const auto hundred_shown = Waiting(rig, shown).body();
    CHECK(strings(hundred_shown, "graphics").size() == 100);
    CHECK(!at(hundred_shown, "graphics_all").asBool());
    CHECK(show(100));
    const auto more_shown = Waiting(rig, shown).body();
    CHECK(strings(more_shown, "graphics").empty());
    CHECK(at(more_shown, "graphics_all").asBool());

    CHECK(rig.refused(changes_path, {{"wait_ms", "soon"}}) == "bad_query");
    CHECK(rig.ask(changes_path, Parameters(100, {"ids", "quay:1"})).status == 200);
    CHECK(rig.refused(changes_path, Parameters(101, {"ids", "quay:1"})) == "bad_query");
}

MACHA_FAST_TEST("live_channels_api", test_only_a_signed_in_reader_is_answered) {
    Rig rig;
    for (const auto path :
         {channels_path, guide_path, changes_path, std::string_view("/api/v1/live/groups"),
          std::string_view("/api/v1/live/channels/quay:b")})
        CHECK(rig.ask(path, {}, "GET", false).status == 401);
    CHECK(rig.ask(channels_path, {}, "POST").status == 405);
    LiveChannelsApi off(nullptr, rig.collator, [] { return int64_t{0}; }, rig.time, "node", "e");
    HttpRequest request;
    request.method = "GET";
    request.path = std::string(channels_path);
    const auto answer = off.handle(request);
    CHECK(answer.status == 503);
    CHECK(code(answer) == "live_disabled");

    CHECK(LiveChannelsApi::routes("/api/v1/live/guide"));
    CHECK(LiveChannelsApi::routes("/api/v1/live/changes"));
    CHECK(LiveChannelsApi::routes("/api/v1/live/channels/quay:b"));
    CHECK(!LiveChannelsApi::routes("/api/v1/live/channelsx"));
    CHECK(!LiveChannelsApi::routes("/api/v1/live/sessions"));
}
