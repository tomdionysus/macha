// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live ingest against real streams: libav makes them, a local server sends
// them, and libav reads back what the ingest gives.

#include "live/libav_ingest.hpp"
#include "media/ffmpeg_log.hpp"
#include "one_answer_server.hpp"
#include "synthesized_media.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <functional>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

using namespace macha;
using namespace macha::test;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

using Why = LiveIngestEnd::Why;
using std::chrono::milliseconds;

constexpr int64_t started_at = 1'700'000'000'000;

struct Kept final : LiveIngestSink {
    struct Segment {
        Bytes bytes;
        milliseconds duration{};
        int64_t start_unix_ms{};
    };
    void init(Bytes init) override {
        inits.push_back(std::move(init));
    }
    void segment(Bytes bytes, milliseconds duration, int64_t start_unix_ms) override {
        segments.push_back({std::move(bytes), duration, start_unix_ms});
        if (on_segment)
            on_segment();
    }

    // One segment as a player that joins there reads it.
    Timeline alone(size_t number) const {
        Bytes joined = inits.at(0);
        const auto& bytes = segments.at(number).bytes;
        joined.insert(joined.end(), bytes.begin(), bytes.end());
        return measure(joined);
    }
    Timeline whole() const {
        Bytes joined = inits.at(0);
        for (const auto& segment : segments)
            joined.insert(joined.end(), segment.bytes.begin(), segment.bytes.end());
        return measure(joined);
    }
    milliseconds length() const {
        milliseconds sum{};
        for (const auto& segment : segments)
            sum += segment.duration;
        return sum;
    }

    std::vector<Bytes> inits;
    std::vector<Segment> segments;
    std::function<void()> on_segment;
};

struct Rig {
    TempDir directory;
    SteadyTimeSource time;
    CapturingLogger logger{LogLevel::info};
    LibavIngestLimits limits{4s, 20s, 64ULL * 1024 * 1024};
    Kept sink;
    std::stop_source stop;

    Rig() {
        std::signal(SIGPIPE, SIG_IGN); // the server's, when a reader leaves early
    }
    std::string transport_stream(const SourceShape& shape) const {
        const auto made = synthesize_source(directory.path() / "source.ts", "mpegts", shape);
        return {made.bytes.begin(), made.bytes.end()};
    }
    LiveIngestEnd read(const LiveStream& stream) {
        LibavIngest ingest(limits, time, [] { return started_at; }, logger);
        return ingest.read(stream, sink, stop.get_token());
    }
    LiveIngestEnd serve(const std::string& body) {
        OneAnswerServer server({answer("200 OK", "Content-Type: video/mp2t\r\n", body)});
        return read({server.url + "/quay.ts?token=secret", {}});
    }
};

SourceShape camera(double seconds) {
    SourceShape shape;
    shape.seconds = seconds;
    shape.h264 = true;
    shape.b_frames = 2;
    return shape;
}

bool near(double a, double b, double within = 0.15) {
    return std::abs(a - b) <= within;
}

} // namespace

MACHA_FAST_TEST("libav_ingest", test_a_stream_is_cut_at_its_keyframes) {
    Rig rig;
    const auto end = rig.serve(rig.transport_stream(camera(10)));
    CHECK(end.why == Why::lost);
    CHECK(end.reason == "it ended");
    REQUIRE(rig.sink.inits.size() == 1);
    // A keyframe a second and a target of four: cut at the first from half of it on.
    REQUIRE(rig.sink.segments.size() == 5);
    double from = 0;
    for (size_t i = 0; i < rig.sink.segments.size(); ++i) {
        const auto& segment = rig.sink.segments[i];
        CHECK(near(segment.duration.count() / 1000.0, 2.0, 0.05));
        CHECK(segment.start_unix_ms == started_at + std::llround(from * 1000));
        const auto read = rig.sink.alone(i);
        CHECK(read.video.present && read.audio.present);
        CHECK(read.video.first_key);
        CHECK(near(read.video.first_seconds, from));
        CHECK(near(read.audio.first_seconds, from));
        from += segment.duration.count() / 1000.0;
    }
    const auto whole = rig.sink.whole();
    CHECK(whole.video.packets == 250);
    CHECK(near(whole.video.end_seconds, 10.0));
    CHECK(near(whole.audio.end_seconds, 10.0));
}

MACHA_FAST_TEST("libav_ingest", test_no_segment_is_longer_than_the_target) {
    Rig rig;
    auto shape = camera(14);
    shape.keyframe_seconds = {0.0, 9.0};
    rig.serve(rig.transport_stream(shape));
    REQUIRE(rig.sink.segments.size() >= 4);
    for (const auto& segment : rig.sink.segments)
        CHECK(segment.duration <= 4s);
    CHECK(near(rig.sink.length().count() / 1000.0, 14.0));
    CHECK(rig.sink.whole().video.packets == 350);
}

MACHA_FAST_TEST("libav_ingest", test_sound_alone_is_a_stream) {
    Rig rig;
    auto shape = camera(9);
    shape.sound_alone = true;
    rig.serve(rig.transport_stream(shape));
    REQUIRE(rig.sink.segments.size() >= 3);
    const auto whole = rig.sink.whole();
    CHECK(!whole.video.present);
    CHECK(near(whole.audio.span_seconds(), 9.0));
    CHECK(near(rig.sink.length().count() / 1000.0, 9.0));
}

MACHA_FAST_TEST("libav_ingest", test_sound_that_cannot_be_copied_is_left_out) {
    Rig rig;
    auto shape = camera(5);
    shape.mp3 = true;
    rig.serve(rig.transport_stream(shape));
    REQUIRE(!rig.sink.segments.empty());
    const auto whole = rig.sink.whole();
    CHECK(whole.video.present);
    CHECK(!whole.audio.present);
    REQUIRE(rig.logger.records.size() == 1);
    CHECK(rig.logger.records[0].first == LogLevel::warn);
    CHECK(rig.logger.records[0].second.find("mp3") != std::string::npos);
}

MACHA_FAST_TEST("libav_ingest", test_a_picture_that_cannot_be_copied_is_unusable) {
    Rig rig;
    auto shape = camera(3);
    shape.h264 = false;
    const auto end = rig.serve(rig.transport_stream(shape));
    CHECK(end.why == Why::unusable);
    CHECK(end.reason.find("mpeg4") != std::string::npos);
    CHECK(rig.sink.segments.empty());
}

MACHA_FAST_TEST("libav_ingest", test_a_clock_that_jumps_ends_the_connection) {
    Rig rig;
    const auto stream = rig.transport_stream(camera(6));
    const auto end = rig.serve(stream + stream);
    CHECK(end.why == Why::lost);
    CHECK(end.reason == "its clock jumped");
    // What came before the jump is shown, and nothing from after it.
    CHECK(near(rig.sink.length().count() / 1000.0, 6.0));
    CHECK(rig.sink.whole().video.packets <= 150);
}

MACHA_FAST_TEST("libav_ingest", test_a_playlist_is_read_with_the_channels_headers) {
    Rig rig;
    const auto stream = rig.transport_stream(camera(6));
    const auto half = stream.size() / 188 / 2 * 188;
    const std::string playlist = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:4\n"
                                 "#EXTINF:3,\na.ts\n#EXTINF:3,\nb.ts\n#EXT-X-ENDLIST\n";
    const std::string type = "Content-Type: video/mp2t\r\n";
    OneAnswerServer server(
        {answer("200 OK", "Content-Type: application/vnd.apple.mpegurl\r\n", playlist),
         answer("200 OK", type, stream.substr(0, half)),
         answer("200 OK", type, stream.substr(half))});
    const auto end = rig.read({server.url + "/quay.m3u8", {{"X-Quay", "seven"}}});
    CHECK(end.reason == "it ended");
    CHECK(rig.sink.whole().video.packets == 150);
    server.join();
    REQUIRE(server.asked.size() == 3);
    for (const auto& asked : server.asked)
        CHECK(asked.find("X-Quay: seven\r\n") != std::string::npos);
}

MACHA_FAST_TEST("libav_ingest", test_a_stream_never_reads_a_file) {
    Rig rig;
    rig.transport_stream(camera(3));
    const auto file = "file://" + (rig.directory.path() / "source.ts").string();
    CHECK(rig.read({file, {}}).why == Why::unusable);
    OneAnswerServer server(
        {answer("200 OK", "Content-Type: application/vnd.apple.mpegurl\r\n",
                "#EXTM3U\n#EXT-X-TARGETDURATION:4\n#EXTINF:3,\n" + file + "\n#EXT-X-ENDLIST\n")});
    rig.read({server.url + "/quay.m3u8", {}});
    CHECK(rig.sink.segments.empty());
}

MACHA_FAST_TEST("libav_ingest", test_a_silent_server_is_given_up) {
    Rig rig;
    rig.limits.stall = 300ms;
    // It takes the connection, by its backlog, and never answers.
    const int listener = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    REQUIRE(::bind(listener, reinterpret_cast<sockaddr*>(&address), size) == 0);
    REQUIRE(::listen(listener, 4) == 0);
    REQUIRE(::getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size) == 0);
    const auto end =
        rig.read({"http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/a.ts", {}});
    ::close(listener);
    CHECK(end.why == Why::lost);
    CHECK(end.reason == "it gave nothing for 300 ms");
}

MACHA_FAST_TEST("libav_ingest", test_it_stops_when_told) {
    Rig rig;
    rig.sink.on_segment = [&] { rig.stop.request_stop(); };
    rig.serve(rig.transport_stream(camera(10)));
    CHECK(rig.sink.segments.size() == 1);
}

MACHA_FAST_TEST("libav_ingest", test_a_segment_too_large_is_unusable) {
    Rig rig;
    rig.limits.max_segment_bytes = 20'000;
    CHECK(rig.serve(rig.transport_stream(camera(5))).why == Why::unusable);
    CHECK(rig.sink.segments.empty());
}

MACHA_FAST_TEST("libav_ingest", test_an_answer_that_is_no_stream_may_be_tried_again) {
    Rig rig;
    OneAnswerServer server({answer("403 Forbidden", "", "no")});
    const auto end = rig.read({server.url + "/quay.ts?token=secret", {}});
    CHECK(end.why == Why::lost);
    CHECK(end.reason.find("secret") == std::string::npos);
    CHECK(end.reason.find("127.0.0.1") == std::string::npos);
}

MACHA_FAST_TEST("libav_ingest", test_the_log_shows_no_address) {
    CHECK(without_addresses("Opening 'https://a:b@quay.example/x?t=1' for reading") ==
          "Opening 'https://...' for reading");
    CHECK(without_addresses("a://b c://d") == "a://... c://...");
    CHECK(without_addresses("no address: here") == "no address: here");
}
