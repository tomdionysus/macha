// SPDX-License-Identifier: GPL-3.0-or-later
#include "crypto.hpp"
#include "json.hpp"
#include "live/live_api.hpp"
#include "live_fakes.hpp"
#include "stepped_time.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <chrono>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

constexpr std::string_view collection = "/api/v1/live/sessions";

LiveChannel channel(std::string id) {
    LiveChannel out;
    out.name = "Channel " + id;
    out.id = std::move(id);
    return out;
}

Json json(const HttpResponse& response) {
    return Json::parse({reinterpret_cast<const char*>(response.body.data()), response.body.size()});
}

std::string text(const Json& in, std::string_view key) {
    const auto* found = in.find(key);
    return found && found->isString() ? found->asString() : std::string();
}

std::string code(const HttpResponse& response) {
    const auto body = json(response);
    const auto* error = body.find("error");
    return error ? text(*error, "code") : std::string();
}

std::string sent(const HttpResponse& response) {
    if (!response.stream)
        return {response.body.begin(), response.body.end()};
    std::string out(response.stream->size(), '\0');
    const auto read =
        response.stream->read(0, {reinterpret_cast<uint8_t*>(out.data()), out.size()});
    CHECK(read == out.size());
    return out;
}

struct Rig {
    explicit Rig(LiveApiLimits limits = {.sessions = 3, .sessions_per_account = 2})
        : api(
              &sessions, limits,
              [this](size_t size) { return Bytes(size, static_cast<uint8_t>(++drawn)); }, time,
              {[this] { after_sweep(); }}) {
        channels.set_available("quay", true);
        channels.set_channels("quay", {channel("a"), channel("b")});
        channels.set_channels("pier", {channel("a")});
    }

    HttpResponse ask(std::string method, std::string path, std::string_view body = {},
                     std::string account = "one") {
        HttpRequest request;
        request.method = std::move(method);
        request.path = std::move(path);
        request.body = bytes(body);
        if (!account.empty())
            request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = account};
        return api.handle(request);
    }
    HttpResponse create(std::string_view id, std::string account = "one") {
        return ask("POST", std::string(collection),
                   R"({"channel_id":")" + std::string(id) + R"("})", std::move(account));
    }
    // As a native player asks: no bearer token.
    HttpResponse play(const std::string& path) {
        return ask("GET", path, {}, "");
    }
    // The session's connection, of which the test says what comes.
    void connected(std::function<void(LiveIngestSink&)> connection) {
        ingest.connection = [this, connection = std::move(connection)](LiveIngestSink& sink,
                                                                       const std::stop_token&) {
            connection(sink);
            stop.request_stop();
            return LiveIngestEnd{};
        };
        CHECK(sessions.run_next(stop.get_token()));
    }

    uint8_t drawn{};
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    RetainedMemoryLedger ledger{1 << 20, 1, 1, 1, 1};
    LiveChannels channels{{"pier", "quay"}, 1 << 20};
    FakeSource pier;
    FakeSource quay;
    FakeIngest ingest;
    std::stop_source stop;
    // The api's moment, for a test to put an act there.
    std::function<void()> after_sweep = [] {};
    LiveSessions sessions{{{2s, 6s, 3000}, {}, 4, 30s},
                          channels,
                          {{"pier", pier}, {"quay", quay}},
                          ingest,
                          ledger,
                          time,
                          logger,
                          LiveSessionMoments{[] {}, [] {}}};
    LiveApi api;
};

// Where the parts of one answer are.
struct Made {
    explicit Made(const HttpResponse& response) {
        CHECK(response.status == 201);
        const auto body = json(response);
        path = std::string(collection) + "/" + text(body, "session_id");
        if (const auto* stream = body.find("stream")) {
            url = text(*stream, "url");
            close_url = text(*stream, "close_url");
        }
        base = url.substr(0, url.rfind('/') + 1);
    }
    std::string path;
    std::string url;
    std::string close_url;
    std::string base;
};

bool ready(const HttpResponse& response) {
    const auto body = json(response);
    const auto* stream = body.find("stream");
    const auto* value = stream ? stream->find("ready") : nullptr;
    return value && value->asBool();
}

// The refusal says that another node may do it.
bool another_node(const HttpResponse& response) {
    const auto body = json(response);
    const auto* error = body.find("error");
    return error && text(*error, "scope") == "node" &&
           error->find("alternative_may_succeed")->asBool();
}

} // namespace

MACHA_FAST_TEST("live_api", test_a_viewer_is_given_the_channel_and_its_stream) {
    Rig rig;
    const auto answer = rig.create("quay:a");
    const Made made(answer);
    const auto first = json(answer);
    CHECK(text(first, "channel_id") == "quay:a");
    CHECK(text(first, "container") == "fmp4");
    CHECK(text(first, "state") == "connecting");
    CHECK(!ready(answer));
    CHECK(first.find("stream")->find("hold_ms")->asUInt64() == 6000);
    rig.connected([&](LiveIngestSink& sink) {
        // Held, with no thread, until there is something to send.
        const auto held = rig.play(made.url);
        REQUIRE(held.defer.has_value());
        CHECK(held.defer->deadline == rig.time.now() + 6s);
        size_t woken = 0;
        held.defer->waker->arm([&] { ++woken; });
        sink.tracks({{true, "h264", 1280, 720, true, 0}, {false, "aac", 0, 0, false, 2}});
        sink.init(MediaContainer::fmp4, bytes("init"));
        sink.segment(MediaContainer::fmp4, bytes("abc"), 2s, 0);
        CHECK(woken == 1);

        const auto now = rig.ask("GET", made.path);
        CHECK(now.status == 200);
        CHECK(ready(now));
        const auto body = json(now);
        CHECK(text(body, "state") == "live");
        const auto& tracks = body.find("tracks")->asArray();
        REQUIRE(tracks.size() == 2);
        CHECK(text(tracks[0], "codec") == "h264");
        CHECK(tracks[0].find("height")->asInt64() == 720);
        CHECK(tracks[0].find("interlaced")->asBool());
        CHECK(tracks[1].find("channels")->asInt64() == 2);

        const auto playlist = rig.play(made.url);
        CHECK(playlist.status == 200);
        CHECK(playlist.content_type == "application/vnd.apple.mpegurl");
        CHECK(playlist.headers.at("Cache-Control") == "no-store");
        CHECK(sent(playlist).find("segment-000000.m4s") != std::string::npos);
        const auto segment = rig.play(made.base + "segment-000000.m4s");
        CHECK(segment.content_type == "video/mp4");
        CHECK(sent(segment) == "abc");
        // One it was never told of is not waited for.
        CHECK(rig.play(made.base + "segment-000007.m4s").status == 404);
    });
}

MACHA_FAST_TEST("live_api", test_a_hold_ends_at_its_deadline_and_never_with_503) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    HttpRequest request;
    request.method = "GET";
    request.path = made.url;
    auto response = rig.api.handle(request);
    REQUIRE(response.defer.has_value());
    request.resumed = true;
    request.resume_deadline = response.defer->deadline;
    rig.time.advance(3s);
    response = rig.api.handle(request);
    // Woken early, it keeps the deadline it had.
    REQUIRE(response.defer.has_value());
    CHECK(response.defer->deadline == request.resume_deadline);
    rig.time.advance(3s);
    response = rig.api.handle(request);
    CHECK(response.status == 500);
    CHECK(code(response) == "segment_not_ready");
    CHECK(response.headers.at("Retry-After") == "1");
}

MACHA_FAST_TEST("live_api", test_a_session_is_its_accounts_and_its_stream_the_capabilitys) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    CHECK(rig.ask("GET", made.path, {}, "two").status == 404);
    CHECK(rig.ask("DELETE", made.path, {}, "two").status == 404);
    CHECK(rig.ask("GET", made.path, {}, "").status == 401);
    CHECK(rig.ask("POST", std::string(collection), "{}", "").status == 401);
    CHECK(
        json(rig.ask("GET", std::string(collection), {}, "two")).find("items")->asArray().empty());
    CHECK(json(rig.ask("GET", std::string(collection))).find("items")->asArray().size() == 1);

    CHECK(rig.play(made.path + "/stream/" + std::string(48, '0') + "/live.m3u8").status == 404);
    CHECK(rig.ask("POST", made.path + "/stream/wrong/close", {}, "").status == 404);
    // A session is one step below the collection, and nothing else names it.
    const auto id = made.path.substr(collection.size() + 1);
    CHECK(rig.ask("GET", std::string(collection) + "x" + id).status == 404);
    CHECK(rig.ask("GET", made.path + "/x").status == 404);
    CHECK(rig.ask("GET", made.path + "/").status == 404);
    CHECK(rig.ask("GET", std::string(collection) + "/").status == 404);
    const auto exempt = [](std::string path) {
        HttpRequest request;
        request.path = std::move(path);
        return LiveApi::capability_request(request);
    };
    CHECK(exempt(made.url));
    CHECK(exempt(made.close_url));
    for (const auto& path :
         {std::string(collection), made.path, made.path + "/stream/", made.path + "/stream/x",
          made.path + "/stream/x/", std::string(collection) + "//stream/x/live.m3u8",
          std::string("/api/v1/live/sessionsx/a/stream/x/y")})
        CHECK(!exempt(path));

    CHECK(rig.ask("GET", made.close_url, {}, "").status == 405);
    CHECK(rig.ask("POST", made.close_url, {}, "").status == 204);
    CHECK(rig.ask("POST", made.close_url, {}, "").status == 204);
    CHECK(rig.ask("GET", made.path).status == 404);
    const Made second(rig.create("quay:a"));
    CHECK(rig.ask("DELETE", second.path).status == 204);
    CHECK(rig.ask("GET", second.path).status == 404);
}

MACHA_FAST_TEST("live_api", test_each_reason_not_to_watch_has_its_code) {
    Rig rig;
    const auto post = [&](std::string_view body) {
        return rig.ask("POST", std::string(collection), body);
    };
    for (const auto* body : {"", "[]", "{}", R"({"channel_id":7})", R"({"channel_id":""})",
                             R"({"channel_id":"quay:a","container":"webm"})",
                             R"({"channel_id":"quay:a","container":1})"}) {
        CHECK(post(body).status == 400);
        CHECK(code(post(body)) == "bad_live_request");
    }
    CHECK(rig.create("quay:z").status == 404);
    CHECK(code(rig.create("quay:z")) == "live_channel_not_found");
    CHECK(another_node(rig.create("quay:z")));
    const auto later = rig.create("pier:a");
    CHECK(later.status == 503);
    CHECK(code(later) == "live_try_later");
    CHECK(another_node(later));
    CHECK(later.headers.contains("Retry-After"));

    const Made made(rig.create("quay:a"));
    rig.connected([&](LiveIngestSink& sink) {
        sink.cannot(MediaContainer::fmp4, "it is mpeg2video");
        const auto refused = rig.create("quay:a");
        CHECK(refused.status == 422);
        CHECK(code(refused) == "live_channel_refused");
        const auto body = json(refused);
        CHECK(text(*body.find("error"), "reason") == "it is mpeg2video");
        CHECK(body.find("error")->find("alternative_may_succeed")->asBool());
        // Whoever was watching in it learns why, and may take the other.
        CHECK(text(json(rig.ask("GET", made.path)), "reason") == "it is mpeg2video");
        const Made other(post(R"({"channel_id":"quay:a","container":"mpegts"})"));
        CHECK(sink.wants(MediaContainer::mpegts));
    });

    LiveApi none(nullptr, {}, random_bytes, rig.time, LiveApiMoments{[] {}});
    HttpRequest request;
    request.method = "GET";
    request.path = collection;
    CHECK(none.handle(request).status == 503);
    CHECK(code(none.handle(request)) == "live_disabled");
    CHECK(another_node(none.handle(request)));
}

MACHA_FAST_TEST("live_api", test_viewers_are_counted_by_account_and_by_node) {
    Rig rig;
    const Made first(rig.create("quay:a"));
    const Made second(rig.create("quay:a"));
    const auto third = rig.create("quay:a");
    REQUIRE(third.status == 429);
    CHECK(code(third) == "account_session_limit");
    CHECK(text(*json(third).find("error"), "kind") == "live");
    CHECK(another_node(third));
    const Made other(rig.create("quay:a", "two"));
    CHECK(code(rig.create("quay:a", "two")) == "resource_limit");
    // One that is closed makes room; so does one that has gone quiet.
    CHECK(rig.ask("DELETE", first.path).status == 204);
    const Made again(rig.create("quay:a"));
    rig.time.advance(119s);
    CHECK(rig.ask("GET", again.path).status == 200);
    rig.time.advance(1s);
    const Made fourth(rig.create("quay:a"));
    CHECK(json(rig.ask("GET", std::string(collection))).find("items")->asArray().size() == 2);
}

MACHA_FAST_TEST("live_api", test_limits_changed_while_running_hold_for_what_comes_after) {
    Rig rig;
    const Made first(rig.create("quay:a"));
    const Made second(rig.create("quay:a"));
    rig.api.reconfigure({.sessions = 3, .sessions_per_account = 1, .hold = 1s});
    // Nobody is ended by it.
    CHECK(rig.ask("GET", first.path).status == 200);
    CHECK(rig.ask("GET", second.path).status == 200);
    const auto held = rig.play(first.url);
    REQUIRE(held.defer.has_value());
    CHECK(held.defer->deadline == rig.time.now() + 1s);
    CHECK(rig.ask("DELETE", first.path).status == 204);
    CHECK(code(rig.create("quay:a")) == "account_session_limit");
    rig.api.reconfigure({.sessions = 3, .sessions_per_account = 0});
    for (int i = 0; i < 2; ++i)
        CHECK(rig.create("quay:a").status == 201);
    CHECK(code(rig.create("quay:a")) == "resource_limit");
}

MACHA_FAST_TEST("live_api", test_an_ended_session_says_why_for_five_minutes) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    // Asking for the session is watching: it outlasts the 120 s and the channel's 30 s.
    for (int i = 0; i < 6; ++i) {
        rig.time.advance(25s);
        CHECK(text(json(rig.ask("GET", made.path)), "state") == "connecting");
    }
    rig.time.advance(120s);
    const auto ended = rig.ask("GET", made.path);
    CHECK(ended.status == 200);
    CHECK(text(json(ended), "state") == "ended");
    CHECK(!text(json(ended), "reason").empty());
    CHECK(!ready(ended));
    const auto stream = rig.play(made.url);
    CHECK(stream.status == 410);
    CHECK(code(stream) == "live_session_ended");
    rig.time.advance(5min - 1s);
    CHECK(rig.ask("GET", made.path).status == 200);
    rig.time.advance(1s);
    CHECK(rig.ask("GET", made.path).status == 404);
}

MACHA_FAST_TEST("live_api", test_channels_may_be_changed_quickly) {
    Rig rig({.sessions = 10, .sessions_per_account = 0});
    const std::vector<std::string> ids{"a", "b", "c", "d", "e", "f"};
    std::vector<LiveChannel> channels;
    for (const auto& id : ids)
        channels.push_back(channel(id));
    rig.channels.set_channels("quay", std::move(channels));
    // More than the node reads at once, each left as the next is wanted.
    for (size_t i = 0; i < ids.size(); ++i) {
        const Made made(rig.create("quay:" + ids[i]));
        CHECK((i % 2 ? rig.ask("DELETE", made.path) : rig.ask("POST", made.close_url, {}, ""))
                  .status == 204);
    }
    for (size_t i = 0; i < 4; ++i)
        CHECK(rig.create("quay:" + ids[i]).status == 201);
    CHECK(code(rig.create("quay:e")) == "live_try_later");
    // Those who have gone quiet have left too.
    rig.time.advance(120s);
    CHECK(rig.create("quay:e").status == 201);
}

MACHA_FAST_TEST("live_api", test_a_session_can_be_waited_for) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    HttpRequest request;
    request.method = "GET";
    request.path = made.path;
    request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = "one"};
    for (const auto* bad : {"", "x", "-1", "1.5", "5 "}) {
        request.query["wait_ms"] = bad;
        const auto answer = rig.api.handle(request);
        REQUIRE(!answer.defer.has_value());
        CHECK(code(answer) == "bad_live_request");
    }
    request.query["wait_ms"] = "0";
    CHECK(rig.api.handle(request).status == 200);
    request.query["wait_ms"] = "60000";
    CHECK(rig.api.handle(request).defer->deadline == rig.time.now() + 20s);
    request.query["wait_ms"] = "10000";
    auto held = rig.api.handle(request);
    REQUIRE(held.defer.has_value());
    CHECK(held.defer->deadline == rig.time.now() + 10s);
    // Others are answered meanwhile.
    CHECK(rig.create("quay:b", "two").status == 201);

    auto again = request;
    again.resumed = true;
    again.resume_deadline = held.defer->deadline;
    rig.time.advance(4s);
    held = rig.api.handle(again);
    REQUIRE(held.defer.has_value());
    CHECK(held.defer->deadline == again.resume_deadline);
    rig.time.advance(6s);
    const auto late = rig.api.handle(again);
    CHECK(late.status == 200);
    REQUIRE(!late.defer.has_value());
    CHECK(!ready(late));

    rig.connected([&](LiveIngestSink& sink) {
        held = rig.api.handle(request);
        REQUIRE(held.defer.has_value());
        size_t woken = 0;
        held.defer->waker->arm([&] { ++woken; });
        sink.init(MediaContainer::fmp4, bytes("init"));
        CHECK(woken == 0);
        sink.segment(MediaContainer::fmp4, bytes("abc"), 2s, 0);
        CHECK(woken == 1);
        const auto now = rig.api.handle(request);
        CHECK(now.status == 200);
        CHECK(ready(now));
    });
}

MACHA_FAST_TEST("live_api", test_waiting_ends_when_the_channel_is_refused) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    HttpRequest request;
    request.method = "GET";
    request.path = made.path;
    request.query["wait_ms"] = "10000";
    request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = "one"};
    rig.connected([&](LiveIngestSink& sink) {
        const auto held = rig.api.handle(request);
        REQUIRE(held.defer.has_value());
        size_t woken = 0;
        held.defer->waker->arm([&] { ++woken; });
        sink.cannot(MediaContainer::fmp4, "it is mpeg2video");
        CHECK(woken == 1);
        const auto now = rig.api.handle(request);
        CHECK(text(json(now), "state") == "ended");
        CHECK(text(json(now), "reason") == "it is mpeg2video");
    });
}

MACHA_FAST_TEST("live_api", test_a_session_refused_as_it_is_asked_for_is_not_waited_for) {
    Rig rig;
    const Made made(rig.create("quay:a"));
    HttpRequest request;
    request.method = "GET";
    request.path = made.path;
    request.query["wait_ms"] = "10000";
    request.session = SessionIdentity{.id = "s", .roles = {}, .user_id = "one"};
    bool armed = true;
    bool held = true;
    int status = 0;
    std::string state;
    rig.connected([&](LiveIngestSink& sink) {
        // The run stops however this ends.
        const AtScopeEnd stop_run{[&] { rig.stop.request_stop(); }};
        // Refused once the viewers are swept and before its stream is looked at.
        rig.after_sweep = [&] {
            if (std::exchange(armed, false))
                sink.cannot(MediaContainer::fmp4, "it is mpeg2video");
        };
        const auto now = rig.api.handle(request);
        rig.after_sweep = [] {};
        held = now.defer.has_value();
        status = now.status;
        if (!held)
            state = text(json(now), "state");
    });
    CHECK(!armed);
    CHECK(!held);
    CHECK(status == 200);
    CHECK(state == "ended");
}
