// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_session.hpp"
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

// Answers an open at once with `next`, or holds it for the test when unset.
struct FakeSource final : LiveSource {
    uint64_t open(std::string channel, Opened opened) override {
        channels.push_back(std::move(channel));
        if (next)
            opened(*next);
        else
            held.push_back(std::move(opened));
        return channels.size();
    }
    void close(uint64_t request) override {
        closed.push_back(request);
    }

    std::optional<LiveOpenResult> next{quay};
    std::vector<std::string> channels;
    std::vector<Opened> held;
    std::vector<uint64_t> closed;
};

// Each connection is what the test says it is.
struct FakeIngest final : LiveIngest {
    LiveIngestEnd read(const LiveStream& stream, LiveIngestSink& sink,
                       const std::stop_token& stop) override {
        streams.push_back(stream);
        return connection(sink, stop);
    }

    std::function<LiveIngestEnd(LiveIngestSink&, const std::stop_token&)> connection;
    std::vector<LiveStream> streams;
};

Bytes bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

void one_segment(LiveIngestSink& sink) {
    sink.init(bytes("init"));
    sink.segment(bytes("abc"), 2s, 0);
}

struct Rig {
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    RetainedMemoryLedger ledger{1 << 20, 1, 1, 1, 1};
    FakeSource source;
    FakeIngest ingest;
    LiveSessionTimes times;
    std::stop_source stop;
    LiveSession session{"Quay",         "a",    source, ingest, MediaContainer::fmp4,
                        {2s, 6s, 1000}, ledger, time,   logger, times};

    Rig() {
        ingest.connection = [](LiveIngestSink& sink, const std::stop_token&) {
            one_segment(sink);
            return LiveIngestEnd{LiveIngestEnd::Why::lost, "the tide went out"};
        };
    }
    std::optional<std::chrono::milliseconds> step() {
        return session.step(stop.get_token());
    }
    std::string playlist() {
        const auto got = session.playlist([] {}).object;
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
        CHECK(rig.session.join());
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
    CHECK(!refused.session.join());
    CHECK(refused.session.playlist([] {}).ended);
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
        sink.init(bytes("init"));
        while (!stop.stop_requested() && sent < 100) {
            // One viewer, who last asks for something after the tenth.
            if (sent == 10)
                rig.session.object("segment-000009.m4s", [] {});
            rig.time.advance(2s);
            sink.segment(bytes("abc"), 2s, 0);
            ++sent;
        }
        return LiveIngestEnd{};
    };
    rig.step();
    CHECK(sent == 25); // 30 s after the tenth
    CHECK(rig.session.status().state == State::ended);
    CHECK(!rig.session.status().refused);
    CHECK(!rig.session.join());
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
        sink.init(bytes("init"));
        sink.segment(bytes("abc"), 3s, 0); // over the window's target
        return LiveIngestEnd{};
    };
    CHECK(rig.step() == 0ms);
    CHECK(rig.session.status().state == State::connecting);
    CHECK(!rig.session.status().reason.empty());
    CHECK(rig.source.closed == std::vector<uint64_t>{1});
}

MACHA_FAST_TEST("live_session", test_an_answer_may_come_after_the_session) {
    FakeSource source;
    source.next.reset();
    {
        Rig rig;
        LiveSession session("Quay", "a", source, rig.ingest, MediaContainer::fmp4, {2s, 6s, 1000},
                            rig.ledger, rig.time, rig.logger, rig.times);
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
