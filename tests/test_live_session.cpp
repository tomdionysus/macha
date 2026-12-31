// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_session.hpp"
#include "live_fakes.hpp"
#include "stepped_time.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

using State = LiveSessionStatus::State;

const LiveOpenResult quay = LiveStream{"https://quay.example/a.m3u8", {{"Referer", "r"}}};

LiveOpenResult failure(LiveOpenFailed::Why why, std::string reason) {
    return LiveOpenFailed{why, std::move(reason)};
}

void one_segment(LiveIngestSink& sink) {
    sink.init(MediaContainer::fmp4, bytes("init"));
    sink.segment(MediaContainer::fmp4, bytes("abc"), 2s, 0);
}

struct Rig {
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    RetainedMemoryLedger ledger{1 << 20, 1, 1, 1, 1};
    FakeSource source;
    FakeIngest ingest;
    LiveSessionTimes times;
    std::stop_source stop;
    LiveSession session{"Quay", "a", source, ingest, {2s, 6s, 1000}, ledger, time, logger, times,
                        LiveSessionMoments{[] {}, [] {}}};

    Rig() {
        session.join(MediaContainer::fmp4);
        ingest.connection = [](LiveIngestSink& sink, const std::stop_token&) {
            one_segment(sink);
            return LiveIngestEnd{LiveIngestEnd::Why::lost, "the tide went out"};
        };
    }
    std::optional<std::chrono::milliseconds> step() {
        return session.step(stop.get_token());
    }
    std::string playlist() {
        const auto got = session.playlist(MediaContainer::fmp4, [] {}).object;
        return got ? std::string(got->begin(), got->end()) : std::string();
    }
    size_t logged(LogLevel level) const {
        return static_cast<size_t>(
            std::ranges::count(logger.records, level, &std::pair<LogLevel, std::string>::first));
    }
};

} // namespace

MACHA_FAST_TEST("live_session", test_a_viewer_gets_the_stream_of_the_channel) {
    Rig rig;
    CHECK(rig.session.status().state == State::connecting);
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token&) {
        CHECK(rig.session.status().state == State::connecting);
        one_segment(sink);
        CHECK(rig.session.status().state == State::live);
        CHECK(rig.source.closed.empty()); // held open while it is read
        return LiveIngestEnd{};
    };
    rig.step();
    CHECK(rig.source.channels == std::vector<std::string>{"a"});
    REQUIRE(rig.ingest.streams.size() == 1);
    CHECK(rig.ingest.streams[0].url == "https://quay.example/a.m3u8");
    CHECK(rig.ingest.streams[0].headers.at("Referer") == "r");
    CHECK(rig.playlist().find("segment-000000.m4s") != std::string::npos);
    CHECK(rig.session.held_bytes() == 7);
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
}

MACHA_FAST_TEST("live_session", test_a_lost_stream_is_connected_again_as_a_new_run) {
    Rig rig;
    CHECK(rig.step() == 0ms);
    CHECK(rig.session.status().state == State::connecting);
    CHECK(rig.session.status().reason == "the tide went out");
    CHECK(rig.logged(LogLevel::warn) == 1);
    // What it holds still plays while it waits its turn.
    CHECK(rig.playlist().find("#EXT-X-ENDLIST") == std::string::npos);
    CHECK(rig.step() == rig.times.reconnect.initial_backoff);
    CHECK(rig.source.channels.size() == 1);
    rig.time.advance(rig.times.reconnect.initial_backoff);
    rig.step();
    CHECK(rig.source.channels.size() == 2);
    CHECK(rig.source.closed == (std::vector<uint64_t>{1, 2}));
    CHECK(rig.playlist().find("#EXT-X-DISCONTINUITY\n") != std::string::npos);
    // It was live in between, so the wait starts from the beginning.
    CHECK(rig.step() == rig.times.reconnect.initial_backoff);
}

MACHA_FAST_TEST("live_session", test_a_source_that_stays_away_is_asked_ever_more_slowly) {
    Rig rig;
    rig.source.next = failure(LiveOpenFailed::Why::unavailable, "the harbour is shut");
    std::vector<std::chrono::milliseconds> waits;
    for (int turn = 0; turn < 8; ++turn) {
        CHECK(rig.step() == 0ms);
        CHECK(rig.session.join(MediaContainer::fmp4));
        waits.push_back(rig.step().value_or(0ms));
        rig.time.advance(waits.back());
    }
    CHECK(waits == (std::vector<std::chrono::milliseconds>{1s, 2s, 4s, 8s, 15s, 15s, 15s, 15s}));
    CHECK(rig.session.status().reason == "the harbour is shut");
    CHECK(rig.ingest.streams.empty());
    CHECK(rig.source.closed.empty()); // nothing was opened
}

MACHA_FAST_TEST("live_session", test_what_cannot_be_shown_ends_it) {
    Rig refused;
    refused.source.next = failure(LiveOpenFailed::Why::refused, "not for you");
    refused.step();
    CHECK(refused.session.status().refused);
    CHECK(refused.session.status().reason == "not for you");
    CHECK(!refused.step());
    CHECK(!refused.session.join(MediaContainer::fmp4));
    CHECK(refused.session.playlist(MediaContainer::fmp4, [] {}).ended);
    CHECK(refused.source.channels.size() == 1);

    Rig unusable;
    unusable.ingest.connection = [](LiveIngestSink&, const std::stop_token&) {
        return LiveIngestEnd{LiveIngestEnd::Why::unusable, "no video"};
    };
    unusable.step();
    CHECK(unusable.session.status().refused);
    CHECK(unusable.session.status().reason == "no video");
    CHECK(!unusable.step());
    CHECK(unusable.source.closed == std::vector<uint64_t>{1});
}

MACHA_FAST_TEST("live_session", test_it_ends_when_nobody_watches) {
    Rig rig;
    size_t sent = 0;
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token& stop) {
        sink.init(MediaContainer::fmp4, bytes("init"));
        while (!stop.stop_requested() && sent < 100) {
            // One viewer, who last asks for something after the tenth.
            if (sent == 10)
                rig.session.object(MediaContainer::fmp4, "segment-000009.m4s", [] {});
            rig.time.advance(2s);
            sink.segment(MediaContainer::fmp4, bytes("abc"), 2s, 0);
            ++sent;
        }
        return LiveIngestEnd{};
    };
    rig.step();
    CHECK(sent == 25); // 30 s after the tenth
    CHECK(rig.session.status().state == State::ended);
    CHECK(!rig.session.status().refused);
    CHECK(!rig.session.join(MediaContainer::fmp4));
    CHECK(rig.logged(LogLevel::warn) == 0);
    CHECK(!rig.step());
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
}

MACHA_FAST_TEST("live_session", test_a_viewer_who_leaves_before_the_answer_ends_it) {
    Rig rig;
    rig.source.next.reset();
    CHECK(rig.step() == rig.times.linger);
    CHECK(rig.step() == rig.times.linger); // asked once
    CHECK(rig.source.channels.size() == 1);
    rig.time.advance(rig.times.linger);
    CHECK(!rig.step());
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
    CHECK(rig.ingest.streams.empty());
}

MACHA_FAST_TEST("live_session", test_an_ingest_that_throws_is_a_lost_stream) {
    Rig rig;
    rig.ingest.connection = [](LiveIngestSink& sink, const std::stop_token&) {
        sink.init(MediaContainer::fmp4, bytes("init"));
        sink.segment(MediaContainer::fmp4, bytes("abc"), 3s, 0); // over the window's target
        return LiveIngestEnd{};
    };
    CHECK(rig.step() == 0ms);
    CHECK(rig.session.status().state == State::connecting);
    CHECK(!rig.session.status().reason.empty());
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
}

MACHA_FAST_TEST("live_session", test_a_source_that_throws_is_asked_again) {
    Rig rig;
    rig.source.fails = true;
    CHECK(rig.step() == 0ms);
    CHECK(rig.session.status().state == State::connecting);
    CHECK(rig.session.status().reason == "the source fell over");
    CHECK(rig.step() == rig.times.reconnect.initial_backoff);
    rig.source.fails = false;
    rig.time.advance(rig.times.reconnect.initial_backoff);
    rig.step();
    CHECK(rig.source.channels.size() == 1);
    CHECK(!rig.playlist().empty());
}

MACHA_FAST_TEST("live_session", test_an_answer_may_come_after_the_session) {
    FakeSource source;
    source.next.reset();
    {
        Rig rig;
        LiveSession session("Quay", "a", source, rig.ingest, {2s, 6s, 1000}, rig.ledger, rig.time,
                            rig.logger, rig.times, LiveSessionMoments{[] {}, [] {}});
        session.step(rig.stop.get_token());
    }
    REQUIRE(source.held.size() == 1);
    source.held[0](quay);
}

MACHA_FAST_TEST("live_session", test_run_waits_for_the_answer_and_stops_when_told) {
    Rig rig;
    std::stop_source reached;
    rig.source.next.reset();
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token& stop) {
        one_segment(sink);
        reached.request_stop();
        Mutex mutex;
        std::condition_variable_any never;
        Lock lock(mutex);
        never.wait(lock.native(), stop, [] { return false; });
        return LiveIngestEnd{LiveIngestEnd::Why::lost, "stopped"};
    };
    // Asked first, so that the test holds the answer before the thread waits.
    CHECK(rig.step() == rig.times.linger);
    REQUIRE(rig.source.held.size() == 1);
    std::jthread runner([&] { rig.session.run(rig.stop.get_token()); });
    rig.source.held[0](quay);
    {
        Mutex mutex;
        std::condition_variable_any never;
        Lock lock(mutex);
        never.wait(lock.native(), reached.get_token(), [] { return false; });
    }
    rig.stop.request_stop();
    runner.join();
    CHECK(rig.session.status().state == State::ended);
    CHECK(rig.playlist().find("#EXT-X-ENDLIST") != std::string::npos);
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
    CHECK(rig.logged(LogLevel::warn) == 0);
}

MACHA_FAST_TEST("live_session", test_a_container_is_given_once_somebody_asks_for_it) {
    Rig rig;
    const std::vector<LiveTrack> tracks{{true, "h264", 160, 90, true, 0},
                                        {false, "aac", 0, 0, false, 2}};
    CHECK(rig.session.tracks().empty());
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token&) {
        sink.tracks(tracks);
        CHECK(sink.wants(MediaContainer::fmp4));
        CHECK(!sink.wants(MediaContainer::mpegts));
        one_segment(sink);
        size_t woken = 0;
        const auto early = rig.session.playlist(MediaContainer::mpegts, [&] { ++woken; });
        CHECK(!early.object && !early.ended);
        CHECK(sink.wants(MediaContainer::mpegts));
        sink.init(MediaContainer::mpegts, {});
        sink.segment(MediaContainer::mpegts, bytes("defg"), 2s, 0);
        CHECK(woken == 1);
        return LiveIngestEnd{};
    };
    rig.step();
    CHECK(rig.session.tracks() == tracks);
    CHECK(rig.session.held_bytes() == 11);
    const auto segment = rig.session.object(MediaContainer::mpegts, "segment-000000.ts", [] {});
    REQUIRE(segment.object != nullptr);
    CHECK(*segment.object == bytes("defg"));
    CHECK(rig.playlist().find("segment-000000.m4s") != std::string::npos);
    // Both end with the session.
    rig.time.advance(rig.times.linger);
    rig.step();
    for (const auto container : {MediaContainer::fmp4, MediaContainer::mpegts})
        CHECK(rig.session.object(container, "segment-000001.ts", [] {}).ended);
}

MACHA_FAST_TEST("live_session", test_a_container_that_does_not_fit_is_refused_alone) {
    Rig rig;
    rig.ingest.connection = [&](LiveIngestSink& sink, const std::stop_token&) {
        sink.cannot(MediaContainer::fmp4, "it is mpeg2video");
        CHECK(!sink.wants(MediaContainer::fmp4));
        const auto refused = rig.session.status(MediaContainer::fmp4);
        CHECK(refused.state == State::ended);
        CHECK(refused.refused);
        CHECK(refused.reason == "it is mpeg2video");
        CHECK(!rig.session.join(MediaContainer::fmp4));
        CHECK(rig.session.playlist(MediaContainer::fmp4, [] {}).ended);
        // The same viewer then takes the other.
        CHECK(rig.session.join(MediaContainer::mpegts));
        CHECK(!rig.session.status(MediaContainer::mpegts).refused);
        sink.init(MediaContainer::mpegts, {});
        sink.segment(MediaContainer::mpegts, bytes("abc"), 2s, 0);
        return LiveIngestEnd{};
    };
    rig.step();
    CHECK(rig.session.playlist(MediaContainer::mpegts, [] {}).object != nullptr);
    // Asking for what is refused keeps no session open.
    rig.time.advance(rig.times.linger);
    CHECK(!rig.session.join(MediaContainer::fmp4));
    CHECK(!rig.step());
}
