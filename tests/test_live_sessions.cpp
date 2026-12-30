// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_sessions.hpp"
#include "live_fakes.hpp"
#include "stepped_time.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <chrono>
#include <latch>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

using State = LiveSessionStatus::State;
using Why = LiveNotWatched::Why;

LiveChannel channel(std::string id) {
    LiveChannel out;
    out.name = "Channel " + id;
    out.id = std::move(id);
    return out;
}

struct Rig {
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    RetainedMemoryLedger ledger{1 << 20, 1, 1, 1, 1};
    LiveChannels channels{{"pier", "quay"}, 1 << 20};
    FakeSource pier;
    FakeSource quay;
    FakeIngest ingest;
    std::stop_source stop;
    LiveSessions sessions;

    explicit Rig(size_t most = 4)
        : sessions({{2s, 6s, 3000}, {}, most, 30s}, channels, {{"pier", pier}, {"quay", quay}},
                   ingest, ledger, time, logger) {
        channels.set_available("quay", true);
        channels.set_channels("quay", {channel("a"), channel("b")});
        channels.set_channels("pier", {channel("a")});
        // One segment, after which nobody asks for anything more.
        ingest.connection = [this](LiveIngestSink& sink, const std::stop_token&) {
            sink.init(MediaContainer::fmp4, bytes("init"));
            time.advance(30s);
            sink.segment(MediaContainer::fmp4, bytes("abc"), 2s, 0);
            return LiveIngestEnd{};
        };
    }
    std::shared_ptr<LiveSession> session(const LiveWatch& watch) {
        const auto* got = std::get_if<std::shared_ptr<LiveSession>>(&watch);
        return got ? *got : nullptr;
    }
    std::shared_ptr<LiveSession> watch(const std::string& id) {
        return session(sessions.watch(id, MediaContainer::fmp4));
    }
    std::optional<Why> why_not(const std::string& id) {
        const auto got = sessions.watch(id, MediaContainer::fmp4);
        const auto* no = std::get_if<LiveNotWatched>(&got);
        CHECK(!no || !no->reason.empty());
        return no ? std::optional(no->why) : std::nullopt;
    }
    bool run_next() {
        return sessions.run_next(stop.get_token());
    }
};

} // namespace

MACHA_FAST_TEST("live_sessions", test_every_viewer_of_a_channel_shares_its_session) {
    Rig rig;
    const auto first = rig.watch("quay:a");
    REQUIRE(first != nullptr);
    CHECK(rig.watch("quay:a") == first);
    CHECK(rig.watch("quay:b") != first);
    CHECK(rig.run_next());
    CHECK(rig.quay.channels == std::vector<std::string>{"a"});
    CHECK(rig.pier.channels.empty());
    CHECK(first->status().state == State::ended);
    // A viewer who comes after the end starts another.
    const auto second = rig.watch("quay:a");
    REQUIRE(second != nullptr);
    CHECK(second != first);
    CHECK(rig.run_next()); // nobody has watched "b" for 30 s, so it is not asked for
    CHECK(rig.run_next());
    CHECK(rig.quay.channels == (std::vector<std::string>{"a", "a"}));
    CHECK(!rig.run_next());
}

MACHA_FAST_TEST("live_sessions", test_a_channel_that_cannot_be_watched_says_why) {
    Rig rig(1);
    CHECK(rig.why_not("quay:z") == Why::unknown);
    CHECK(rig.why_not("harbour:a") == Why::unknown);
    CHECK(rig.why_not("pier:a") == Why::later); // its source is down
    {
        const auto other = rig.ledger.restore(WorkClass::foreground, MemoryOwner::cache, 1 << 20);
        CHECK(rig.why_not("quay:a") == Why::later);
    }
    REQUIRE(rig.watch("quay:a") != nullptr);
    CHECK(rig.why_not("quay:b") == Why::later); // one channel at once
    CHECK(rig.watch("quay:a") != nullptr);
    CHECK(rig.run_next());
    CHECK(rig.watch("quay:b") != nullptr);
    CHECK(rig.ledger.stats().used_bytes < 100); // nothing was kept of the room asked for
}

MACHA_FAST_TEST("live_sessions", test_a_refused_channel_is_not_asked_for_again_at_once) {
    Rig rig;
    rig.quay.next = LiveOpenFailed{LiveOpenFailed::Why::refused, "not for you"};
    REQUIRE(rig.watch("quay:a") != nullptr);
    CHECK(rig.run_next());
    const auto got = rig.sessions.watch("quay:a", MediaContainer::fmp4);
    const auto* no = std::get_if<LiveNotWatched>(&got);
    REQUIRE(no != nullptr);
    CHECK(no->why == Why::refused);
    CHECK(no->reason == "not for you");
    rig.time.advance(29s);
    CHECK(rig.why_not("quay:a") == Why::refused);
    CHECK(!rig.run_next());
    rig.time.advance(1s);
    CHECK(rig.watch("quay:a") != nullptr);
}

MACHA_FAST_TEST("live_sessions", test_a_watched_channel_outlives_its_place_in_the_list) {
    Rig rig;
    const auto watched = rig.watch("quay:a");
    REQUIRE(watched != nullptr);
    rig.channels.set_channels("quay", {});
    rig.channels.set_available("quay", false);
    CHECK(rig.watch("quay:a") == watched);
    CHECK(rig.run_next());
    CHECK(rig.why_not("quay:a") == Why::unknown);
}

MACHA_FAST_TEST("live_sessions", test_stopping_ends_those_running_and_those_waiting) {
    Rig rig;
    rig.ingest.connection = [&](LiveIngestSink&, const std::stop_token& stop) {
        rig.stop.request_stop();
        CHECK(stop.stop_requested());
        return LiveIngestEnd{};
    };
    const auto running = rig.watch("quay:a");
    const auto waiting = rig.watch("quay:b");
    REQUIRE(running != nullptr);
    REQUIRE(waiting != nullptr);
    rig.sessions.run(rig.stop.get_token());
    CHECK(running->status().state == State::ended);
    CHECK(waiting->status().state == State::ended);
    CHECK(waiting->playlist(MediaContainer::fmp4, [] {}).ended);
    CHECK(rig.quay.channels == std::vector<std::string>{"a"});
}

MACHA_FAST_TEST("live_sessions", test_an_idle_worker_takes_the_next_channel) {
    Rig rig;
    std::latch reached{1};
    rig.ingest.connection = [&](LiveIngestSink&, const std::stop_token&) {
        reached.count_down();
        rig.stop.request_stop();
        return LiveIngestEnd{};
    };
    const std::jthread worker([&] { rig.sessions.run(rig.stop.get_token()); });
    CHECK(rig.watch("quay:a") != nullptr);
    reached.wait();
}

MACHA_FAST_TEST("live_sessions", test_a_session_that_throws_gives_its_place_back) {
    Rig rig(1);
    rig.quay.close_fails = true;
    REQUIRE(rig.watch("quay:a"));
    bool thrown = false;
    try {
        rig.run_next();
    } catch (const std::exception&) {
        thrown = true;
    }
    CHECK(thrown);
    CHECK(rig.watch("quay:b"));
}

MACHA_FAST_TEST("live_sessions", test_a_refused_container_leaves_the_channel_open_in_the_other) {
    Rig rig;
    const auto first = rig.watch("quay:a");
    REQUIRE(first != nullptr);
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token&) {
        sink.cannot(MediaContainer::fmp4, "it is mpeg2video");
        CHECK(rig.why_not("quay:a") == Why::refused);
        CHECK(!sink.wants(MediaContainer::mpegts));
        // Watching is enough to have it made: no playlist is asked for yet.
        CHECK(rig.session(rig.sessions.watch("quay:a", MediaContainer::mpegts)) == first);
        CHECK(sink.wants(MediaContainer::mpegts));
        rig.stop.request_stop();
        return LiveIngestEnd{};
    };
    CHECK(rig.run_next());
    CHECK(rig.quay.channels == std::vector<std::string>{"a"});
}
