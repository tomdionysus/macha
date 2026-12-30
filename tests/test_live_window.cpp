// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_window.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

constexpr int64_t noon = 1'798'113'600'000; // 2026-12-24T12:00:00Z

Bytes bytes(const std::string& text) {
    return {text.begin(), text.end()};
}
std::string text(const LiveWindow::Awaited& got) {
    return got.object ? std::string(got.object->begin(), got.object->end()) : std::string{};
}
void ignore() {}

// Segments of two seconds, each holding its own number.
struct Rig {
    CapturingLogger logger{LogLevel::info};
    // One byte is control's; a window alone may have the rest.
    RetainedMemoryLedger ledger;
    LiveWindow window;
    int published = 0;

    explicit Rig(LiveWindowLimits limits = {2s, 6s, 1 << 20},
                 MediaContainer container = MediaContainer::fmp4, uint64_t memory = 1 << 20)
        : ledger(memory + 1, 1, 1, 1, 1), window("Quay", container, limits, ledger, logger) {}
    uint64_t charge() const {
        const auto stats = ledger.stats();
        CHECK(stats.owner_bytes[static_cast<size_t>(MemoryOwner::playback_segment)] ==
              stats.used_bytes);
        return stats.used_bytes;
    }
    size_t logged(LogLevel level) const {
        return static_cast<size_t>(
            std::ranges::count(logger.records, level, &std::pair<LogLevel, std::string>::first));
    }
    void publish(int count, size_t size = 0) {
        for (; count > 0; --count, ++published) {
            auto body = bytes(std::to_string(published));
            body.resize(std::max(size, body.size()));
            window.publish(std::move(body), 2s, noon + published * 2000);
        }
    }
    std::string playlist() {
        return text(window.playlist(ignore));
    }
    std::string object(const std::string& name) {
        return text(window.object(name, ignore));
    }
    bool ended(const std::string& name) {
        return window.object(name, ignore).ended;
    }
    bool lists(const std::string& line) {
        return playlist().find(line + "\n") != std::string::npos;
    }
};

template <class Error, class Act> bool throws(const Act& act) {
    try {
        act();
    } catch (const Error&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_FAST_TEST("live_window", test_the_playlist_slides_with_the_stream) {
    Rig rig;
    rig.window.start_run(bytes("init"));
    rig.publish(5);
    CHECK(rig.playlist() == "#EXTM3U\n"
                            "#EXT-X-VERSION:7\n"
                            "#EXT-X-TARGETDURATION:2\n"
                            "#EXT-X-MEDIA-SEQUENCE:2\n"
                            "#EXT-X-DISCONTINUITY-SEQUENCE:0\n"
                            "#EXT-X-MAP:URI=\"init-0.mp4\"\n"
                            "#EXT-X-PROGRAM-DATE-TIME:2026-12-24T12:00:04.000Z\n"
                            "#EXTINF:2.000,\n"
                            "segment-000002.m4s\n"
                            "#EXT-X-PROGRAM-DATE-TIME:2026-12-24T12:00:06.000Z\n"
                            "#EXTINF:2.000,\n"
                            "segment-000003.m4s\n"
                            "#EXT-X-PROGRAM-DATE-TIME:2026-12-24T12:00:08.000Z\n"
                            "#EXTINF:2.000,\n"
                            "segment-000004.m4s\n");
    CHECK(rig.object("init-0.mp4") == "init");
    CHECK(rig.object("segment-000004.m4s") == "4");
}

MACHA_FAST_TEST("live_window", test_a_short_segment_is_told_to_the_millisecond) {
    Rig rig;
    rig.window.start_run(bytes("init"));
    rig.window.publish(bytes("a"), 1042ms, noon + 7);
    CHECK(rig.lists("#EXTINF:1.042,"));
    CHECK(rig.lists("#EXT-X-PROGRAM-DATE-TIME:2026-12-24T12:00:00.007Z"));
}

MACHA_FAST_TEST("live_window", test_a_new_connection_is_a_discontinuity_with_its_own_init) {
    Rig rig;
    rig.window.start_run(bytes("one"));
    rig.publish(2);
    rig.window.start_run(bytes("never used"));
    rig.window.start_run(bytes("two"));
    rig.publish(1);
    CHECK(rig.lists("segment-000001.m4s\n#EXT-X-DISCONTINUITY\n#EXT-X-MAP:URI=\"init-1.mp4\""));
    CHECK(rig.lists("#EXT-X-DISCONTINUITY-SEQUENCE:0"));
    CHECK(rig.object("init-0.mp4") == "one");
    CHECK(rig.object("init-1.mp4") == "two");
    // The mark is counted once it has left the playlist, not while it leads it.
    rig.publish(2);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:2"));
    CHECK(rig.lists("#EXT-X-DISCONTINUITY-SEQUENCE:0\n#EXT-X-DISCONTINUITY"));
    rig.publish(1);
    CHECK(rig.lists("#EXT-X-DISCONTINUITY-SEQUENCE:1\n#EXT-X-MAP:URI=\"init-1.mp4\""));
}

MACHA_FAST_TEST("live_window", test_a_segment_outlives_its_place_in_the_playlist) {
    Rig rig;
    rig.window.start_run(bytes("one"));
    rig.publish(3);
    rig.window.start_run(bytes("two"));
    // Segment 0 leaves the playlist with the fourth. A viewer may want it for
    // the playlist's six seconds and its own two after that.
    rig.publish(4);
    CHECK(!rig.lists("segment-000000.m4s"));
    CHECK(rig.object("segment-000000.m4s") == "0");
    rig.publish(1);
    CHECK(rig.ended("segment-000000.m4s"));
    CHECK(rig.object("segment-000001.m4s") == "1");
    CHECK(rig.object("init-0.mp4") == "one");
    rig.publish(2);
    CHECK(rig.ended("init-0.mp4"));
    CHECK(rig.window.held_bytes() == 3 + 7);
}

MACHA_FAST_TEST("live_window", test_the_byte_limit_shortens_the_window_to_three_targets) {
    Rig rig({2s, 20s, 5000});
    rig.window.start_run(bytes("init"));
    rig.publish(20, 1000);
    CHECK(rig.window.held_bytes() == 4004);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:16"));
    CHECK(rig.ended("segment-000015.m4s"));
    rig.publish(6, 4000);
    CHECK(rig.window.held_bytes() == 12004);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:23"));
    // What has left the playlist goes before what is in it.
    Rig unlisted({2s, 6s, 4500});
    unlisted.window.start_run(bytes("init"));
    unlisted.publish(9, 1000);
    CHECK(unlisted.lists("#EXT-X-MEDIA-SEQUENCE:6"));
    CHECK(!unlisted.ended("segment-000005.m4s"));
    CHECK(unlisted.ended("segment-000004.m4s"));
}

MACHA_FAST_TEST("live_window", test_what_it_holds_is_charged_to_the_node) {
    Rig rig;
    {
        LiveWindow window("Pier", MediaContainer::fmp4, {2s, 6s, 1 << 20}, rig.ledger, rig.logger);
        std::shared_ptr<const Bytes> reading;
        for (int run = 0; run < 2; ++run) {
            window.start_run(bytes("init"));
            for (int at = 0; at < 9; ++at) {
                window.publish(Bytes(1000), 2s, noon);
                // What a viewer is being sent stays charged after the window drops it.
                const bool dropped = reading && window.object("segment-000008.m4s", ignore).ended;
                CHECK(rig.charge() == window.held_bytes() + (dropped ? 1000 : 0));
            }
            if (run == 0)
                reading = window.object("segment-000008.m4s", ignore).object;
        }
        CHECK(window.object("segment-000008.m4s", ignore).ended);
        CHECK(rig.charge() == window.held_bytes() + 1000);
        reading.reset();
        CHECK(rig.charge() == window.held_bytes());
    }
    CHECK(rig.charge() == 0);
    CHECK(rig.logger.records.empty());
}

MACHA_FAST_TEST("live_window", test_a_full_ledger_shortens_the_window_to_three_targets) {
    Rig rig({2s, 10s, 1 << 20}, MediaContainer::fmp4, 10'000);
    rig.window.start_run(bytes("init"));
    rig.publish(5, 1000);
    CHECK(rig.logged(LogLevel::warn) == 0);
    // Somebody else takes all that is left, and more.
    auto other = rig.ledger.restore(WorkClass::foreground, MemoryOwner::cache, 10'000);
    const auto held = [&] { return rig.ledger.stats().used_bytes - 10'000; };
    rig.publish(1, 1000);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:3"));
    CHECK(rig.window.held_bytes() == 3004);
    CHECK(held() == 3004);
    rig.publish(5, 1000);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:8"));
    CHECK(rig.object("segment-000010.m4s").size() == 1000);
    CHECK(held() == 3004);
    CHECK(rig.logged(LogLevel::warn) == 1);
    CHECK(rig.logged(LogLevel::info) == 0);
    // With room again it grows back, and says so once.
    other.reset();
    rig.publish(10, 1000);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:16"));
    CHECK(rig.logged(LogLevel::warn) == 1);
    CHECK(rig.logged(LogLevel::info) == 1);
}

MACHA_FAST_TEST("live_window", test_a_full_ledger_takes_first_what_has_left_the_playlist) {
    Rig rig({2s, 6s, 1 << 20}, MediaContainer::fmp4, 5500);
    rig.window.start_run(bytes("init"));
    rig.publish(9, 1000);
    CHECK(rig.lists("#EXT-X-MEDIA-SEQUENCE:6"));
    CHECK(rig.object("segment-000004.m4s").size() == 1000);
    CHECK(rig.ended("segment-000003.m4s"));
    CHECK(rig.charge() == 5004);
    CHECK(rig.logger.records.empty()); // it lists all it should
}

MACHA_FAST_TEST("live_window", test_a_reader_ahead_of_the_stream_is_woken_once) {
    Rig rig;
    int woken = 0;
    const auto wake = [&] { ++woken; };
    auto got = rig.window.playlist(wake);
    CHECK(!got.object);
    CHECK(!got.ended);
    rig.window.start_run(bytes("init"));
    got = rig.window.object("segment-000000.m4s", wake);
    CHECK(!got.object);
    CHECK(!got.ended);
    CHECK(woken == 0);
    rig.publish(1);
    CHECK(woken == 2);
    CHECK(rig.object("segment-000000.m4s") == "0");
    rig.publish(1);
    CHECK(woken == 2);
    // A waker may ask again at once.
    std::string next;
    CHECK(!rig.window.object("segment-000002.m4s", [&] { next = rig.object("segment-000002.m4s"); })
               .object);
    rig.publish(1);
    CHECK(next == "2");
}

MACHA_FAST_TEST("live_window", test_a_name_never_to_come_is_ended) {
    Rig rig;
    rig.window.start_run(bytes("init"));
    rig.publish(1);
    for (const auto* name : {"segment-000002.m4s", "segment-1.m4s", "segment-000001.ts",
                             "segment-.m4s", "segment-000000.m4s.m4s", "init-1.mp4", "init.mp4",
                             "segment-99999999999999999999999.m4s", ""})
        CHECK(rig.ended(name));
}

MACHA_FAST_TEST("live_window", test_an_ended_stream_closes_its_playlist) {
    Rig rig;
    rig.window.start_run(bytes("init"));
    rig.publish(2);
    CHECK(!rig.lists("#EXT-X-ENDLIST"));
    int woken = 0;
    CHECK(!rig.window.object("segment-000002.m4s", [&] { ++woken; }).ended);
    rig.window.finish();
    CHECK(woken == 1);
    CHECK(rig.ended("segment-000002.m4s"));
    CHECK(rig.object("segment-000001.m4s") == "1");
    CHECK(rig.lists("segment-000001.m4s\n#EXT-X-ENDLIST"));
    CHECK(throws<std::logic_error>([&] { rig.publish(1); }));
    Rig empty;
    empty.window.finish();
    CHECK(empty.window.playlist(ignore).ended);
}

MACHA_FAST_TEST("live_window", test_mpeg_ts_has_no_init) {
    Rig rig({2s, 6s, 1 << 20}, MediaContainer::mpegts);
    rig.window.start_run({});
    rig.publish(1);
    rig.window.start_run({});
    rig.publish(1);
    CHECK(rig.lists("#EXT-X-VERSION:3"));
    CHECK(rig.lists("segment-000000.ts\n#EXT-X-DISCONTINUITY"));
    CHECK(rig.playlist().find("#EXT-X-MAP") == std::string::npos);
    CHECK(rig.object("segment-000001.ts") == "1");
    CHECK(rig.ended("init-0.mp4"));
}

MACHA_FAST_TEST("live_window", test_refuses_what_breaks_a_playlist) {
    CHECK(throws<std::invalid_argument>([] { Rig rig({0s, 6s, 1}); }));
    CHECK(throws<std::invalid_argument>([] { Rig rig({2s, 5s, 1}); }));
    Rig rig;
    CHECK(throws<std::logic_error>([&] { rig.publish(1); }));
    rig.window.start_run(bytes("init"));
    CHECK(throws<std::invalid_argument>([&] { rig.window.publish(bytes("a"), 2001ms, noon); }));
    CHECK(throws<std::invalid_argument>([&] { rig.window.publish(bytes("a"), 0ms, noon); }));
    CHECK(rig.playlist().empty());
}
