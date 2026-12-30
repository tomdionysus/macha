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
#include <cstdint>
#include <cstdio>
#include <functional>
#include <set>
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

// What the ingest gave in one container.
struct Given {
    struct Segment {
        Bytes bytes;
        milliseconds duration{};
        int64_t start_unix_ms{};
    };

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
    std::string refused;
};

struct Kept final : LiveIngestSink {
    void tracks(std::vector<LiveTrack> tracks) override {
        described = std::move(tracks);
    }
    bool wants(MediaContainer container) override {
        return wanted.contains(container);
    }
    void cannot(MediaContainer container, std::string reason) override {
        in(container).refused = std::move(reason);
        if (on_refusal)
            on_refusal();
    }
    void init(MediaContainer container, Bytes init) override {
        in(container).inits.push_back(std::move(init));
    }
    void segment(MediaContainer container, Bytes bytes, milliseconds duration,
                 int64_t start_unix_ms) override {
        in(container).segments.push_back({std::move(bytes), duration, start_unix_ms});
        if (on_segment)
            on_segment();
    }
    Given& in(MediaContainer container) {
        return container == MediaContainer::mpegts ? ts : mp4;
    }

    std::set<MediaContainer> wanted{MediaContainer::fmp4};
    std::vector<LiveTrack> described;
    Given mp4;
    Given ts;
    std::function<void()> on_segment;
    std::function<void()> on_refusal;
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

// Whether an MPEG-TS segment can be decoded by a player that begins at it: a
// PAT, then the PMT at the PID it names, before any packet of media. Empty when
// it can; otherwise why not, with the PIDs read up to there. The SDT may come
// first: libav writes it before the PAT, and a player that reads it first loses
// nothing, as it names the service and not the streams.
std::string opens_with_tables(const Bytes& bytes) {
    constexpr size_t packet = 188;
    constexpr int pat_pid = 0x0000;
    constexpr int sdt_pid = 0x0011;
    std::string pids;
    int pmt_pid = -1;
    for (size_t at = 0; at + packet <= bytes.size(); at += packet) {
        const auto* p = bytes.data() + at;
        if (p[0] != 0x47)
            return "no sync byte at " + std::to_string(at) + "; PIDs" + pids;
        const int pid = (p[1] & 0x1f) << 8 | p[2];
        pids += " " + std::to_string(pid);
        // A table's section begins after the header, any adaptation field and its pointer.
        size_t start = 4;
        if (p[3] & 0x20)
            start += 1 + p[4];
        const bool unit_start = (p[1] & 0x40) != 0;
        const auto table = [&](uint8_t id) {
            return unit_start && start < packet && start + 1 + p[start] + 3 < packet &&
                   p[start + 1 + p[start]] == id;
        };
        if (pid == pat_pid && table(0x00)) {
            // The programs follow the section's 8-byte header; program 0 names the NIT.
            const size_t section = start + 1 + p[start];
            const size_t length = (p[section + 1] & 0x0f) << 8 | p[section + 2];
            // The section's last 4 bytes are its CRC.
            const size_t end = std::min(section + 3 + std::max<size_t>(length, 4) - 4, packet);
            for (size_t entry = section + 8; entry + 4 <= end; entry += 4)
                if ((p[entry] << 8 | p[entry + 1]) != 0)
                    pmt_pid = (p[entry + 2] & 0x1f) << 8 | p[entry + 3];
        } else if (pmt_pid >= 0 && pid == pmt_pid && table(0x02)) {
            return {};
        } else if (pid != pat_pid && pid != sdt_pid && pid != pmt_pid) {
            return std::string(pmt_pid < 0 ? "media before a PAT" : "media before the PMT") +
                   "; PIDs" + pids;
        }
    }
    return "no PAT and PMT; PIDs" + pids;
}

// Checks each MPEG-TS segment against opens_with_tables, naming those that fail.
// libav writes the tables of itself only before a video keyframe, so a segment
// cut without one, or a stream of sound alone, has them only by the ingest's
// resend_headers at each cut.
// alone() is no check of the tables: the reader probes ahead and finds the PAT
// and PMT the muxer repeats later in the segment.
void each_opens_with_tables(const Given& given) {
    for (size_t i = 0; i < given.segments.size(); ++i) {
        const auto tables = opens_with_tables(given.segments[i].bytes);
        if (!tables.empty())
            std::fprintf(stderr, "segment %zu: %s\n", i, tables.c_str());
        CHECK(tables.empty());
    }
}

} // namespace

MACHA_FAST_TEST("libav_ingest", test_a_stream_is_cut_at_its_keyframes) {
    Rig rig;
    const auto end = rig.serve(rig.transport_stream(camera(10)));
    CHECK(end.why == Why::lost);
    CHECK(end.reason == "it ended");
    REQUIRE(rig.sink.mp4.inits.size() == 1);
    // A keyframe a second and a target of four: cut at the first from half of it on.
    REQUIRE(rig.sink.mp4.segments.size() == 5);
    double from = 0;
    for (size_t i = 0; i < rig.sink.mp4.segments.size(); ++i) {
        const auto& segment = rig.sink.mp4.segments[i];
        CHECK(near(segment.duration.count() / 1000.0, 2.0, 0.05));
        CHECK(segment.start_unix_ms == started_at + std::llround(from * 1000));
        const auto read = rig.sink.mp4.alone(i);
        CHECK(read.video.present && read.audio.present);
        CHECK(read.video.first_key);
        CHECK(near(read.video.first_seconds, from));
        CHECK(near(read.audio.first_seconds, from));
        from += segment.duration.count() / 1000.0;
    }
    const auto whole = rig.sink.mp4.whole();
    CHECK(whole.video.packets == 250);
    CHECK(near(whole.video.end_seconds, 10.0));
    CHECK(near(whole.audio.end_seconds, 10.0));
}

MACHA_FAST_TEST("libav_ingest", test_both_containers_come_from_one_connection) {
    Rig rig;
    rig.sink.wanted = {MediaContainer::fmp4, MediaContainer::mpegts};
    rig.serve(rig.transport_stream(camera(10)));
    CHECK(rig.sink.described == (std::vector<LiveTrack>{{true, "h264", 160, 90, false, 0},
                                                        {false, "aac", 0, 0, false, 2}}));
    const auto& mp4 = rig.sink.mp4;
    const auto& ts = rig.sink.ts;
    REQUIRE(ts.inits.size() == 1);
    CHECK(ts.inits[0].empty());
    REQUIRE(ts.segments.size() == 5);
    REQUIRE(mp4.segments.size() == 5);
    for (size_t i = 0; i < ts.segments.size(); ++i) {
        CHECK(ts.segments[i].duration == mp4.segments[i].duration);
        CHECK(ts.segments[i].start_unix_ms == mp4.segments[i].start_unix_ms);
        const auto& bytes = ts.segments[i].bytes;
        REQUIRE(bytes.size() > 188);
        CHECK(bytes.size() % 188 == 0);
        const auto read = ts.alone(i);
        CHECK(read.video.present && read.audio.present);
        CHECK(read.video.first_key);
        CHECK(near(read.video.first_seconds, 2.0 * static_cast<double>(i)));
        CHECK(near(read.audio.first_seconds, 2.0 * static_cast<double>(i)));
    }
    // Each opens with its tables, so a player may begin at any of them.
    each_opens_with_tables(ts);
    const auto whole = ts.whole();
    CHECK(whole.video.packets == 250);
    CHECK(near(whole.video.end_seconds, 10.0));
    CHECK(near(whole.audio.end_seconds, 10.0));
    CHECK(mp4.whole().video.packets == 250);
}

MACHA_FAST_TEST("libav_ingest", test_a_container_wanted_later_starts_at_a_keyframe) {
    for (const auto late : {MediaContainer::mpegts, MediaContainer::fmp4}) {
        Rig rig;
        const auto first =
            late == MediaContainer::mpegts ? MediaContainer::fmp4 : MediaContainer::mpegts;
        rig.sink.wanted = {first};
        const auto& before = rig.sink.in(first);
        const auto& after = rig.sink.in(late);
        // The first cut falls at the target, between the keyframes at 0 and 5.
        auto shape = camera(12);
        shape.keyframe_seconds = {0.0, 5.0, 8.0};
        rig.sink.on_segment = [&] { rig.sink.wanted.insert(late); };
        rig.serve(rig.transport_stream(shape));
        REQUIRE(!after.segments.empty());
        REQUIRE(before.segments.size() > after.segments.size());
        const auto skipped = before.segments.size() - after.segments.size();
        CHECK(
            near(static_cast<double>(after.segments[0].start_unix_ms - started_at) / 1000.0, 8.0));
        for (size_t i = 0; i < after.segments.size(); ++i) {
            CHECK(after.segments[i].start_unix_ms == before.segments[i + skipped].start_unix_ms);
            CHECK(after.segments[i].duration == before.segments[i + skipped].duration);
        }
        const auto read = after.whole();
        CHECK(read.video.first_key);
        CHECK(near(read.video.first_seconds, 8.0));
        CHECK(near(read.audio.first_seconds, 8.0));
        CHECK(near(read.video.end_seconds, 12.0));
        CHECK(before.whole().video.packets == 300);
    }
}

MACHA_FAST_TEST("libav_ingest", test_a_refused_container_leaves_the_stream_to_the_other) {
    Rig rig;
    auto shape = camera(6);
    shape.h264 = false;
    shape.mpeg2 = true;
    shape.mp3 = true;
    rig.sink.on_refusal = [&] { rig.sink.wanted.insert(MediaContainer::mpegts); };
    const auto end = rig.serve(rig.transport_stream(shape));
    CHECK(end.reason == "it ended");
    CHECK(rig.sink.mp4.refused.find("mpeg2video") != std::string::npos);
    CHECK(rig.sink.mp4.segments.empty());
    REQUIRE(!rig.sink.ts.segments.empty());
    const auto whole = rig.sink.ts.whole();
    CHECK(whole.video.packets == 150);
    CHECK(near(whole.audio.end_seconds, 6.0));
}

MACHA_FAST_TEST("libav_ingest", test_no_segment_is_longer_than_the_target) {
    Rig rig;
    rig.sink.wanted = {MediaContainer::fmp4, MediaContainer::mpegts};
    auto shape = camera(14);
    shape.keyframe_seconds = {0.0, 9.0};
    rig.serve(rig.transport_stream(shape));
    REQUIRE(rig.sink.mp4.segments.size() >= 4);
    // A segment cut without a keyframe opens with its tables too.
    REQUIRE(rig.sink.ts.segments.size() == rig.sink.mp4.segments.size());
    each_opens_with_tables(rig.sink.ts);
    for (const auto& segment : rig.sink.mp4.segments)
        CHECK(segment.duration <= 4s);
    CHECK(near(rig.sink.mp4.length().count() / 1000.0, 14.0));
    CHECK(rig.sink.mp4.whole().video.packets == 350);
}

MACHA_FAST_TEST("libav_ingest", test_sound_alone_is_a_stream) {
    Rig rig;
    auto shape = camera(9);
    shape.sound_alone = true;
    rig.sink.wanted = {MediaContainer::fmp4, MediaContainer::mpegts};
    rig.serve(rig.transport_stream(shape));
    REQUIRE(rig.sink.mp4.segments.size() >= 3);
    // With no keyframe at all, each segment opens with its tables.
    REQUIRE(rig.sink.ts.segments.size() == rig.sink.mp4.segments.size());
    each_opens_with_tables(rig.sink.ts);
    const auto whole = rig.sink.mp4.whole();
    CHECK(!whole.video.present);
    CHECK(near(whole.audio.span_seconds(), 9.0));
    CHECK(near(rig.sink.mp4.length().count() / 1000.0, 9.0));
}

MACHA_FAST_TEST("libav_ingest", test_sound_that_cannot_be_copied_is_left_out) {
    Rig rig;
    auto shape = camera(5);
    shape.mp3 = true;
    rig.serve(rig.transport_stream(shape));
    REQUIRE(!rig.sink.mp4.segments.empty());
    const auto whole = rig.sink.mp4.whole();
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
    CHECK(rig.sink.mp4.segments.empty());
}

MACHA_FAST_TEST("libav_ingest", test_a_clock_that_jumps_ends_the_connection) {
    Rig rig;
    const auto stream = rig.transport_stream(camera(6));
    const auto end = rig.serve(stream + stream);
    CHECK(end.why == Why::lost);
    CHECK(end.reason == "its clock jumped");
    // What came before the jump is shown, and nothing from after it.
    CHECK(near(rig.sink.mp4.length().count() / 1000.0, 6.0));
    CHECK(rig.sink.mp4.whole().video.packets <= 150);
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
    CHECK(rig.sink.mp4.whole().video.packets == 150);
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
    CHECK(rig.sink.mp4.segments.empty());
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
    CHECK(rig.sink.mp4.segments.size() == 1);
}

MACHA_FAST_TEST("libav_ingest", test_a_segment_too_large_is_unusable) {
    Rig rig;
    rig.limits.max_segment_bytes = 20'000;
    CHECK(rig.serve(rig.transport_stream(camera(5))).why == Why::unusable);
    CHECK(rig.sink.mp4.segments.empty());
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
