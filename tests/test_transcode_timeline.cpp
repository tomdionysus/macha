// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/V timeline checks against the real libav transcode pipeline, over a
// deterministic source longer than 90 seconds with non-zero starts, audio
// priming and a seek. From the fragments actually published it measures where
// each stream starts, how much media each carries, and whether they stay
// together. It cannot measure pitch. The same generated sources drive the
// remux (stream copy) path and WebVTT extraction from a SubRip stream.

#include "synthesized_media.hpp"
#include "test_backend_support.hpp"

#include "media/media_engine.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
}

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace macha;
using namespace macha::test_support;

namespace {

constexpr auto kSegmentDuration = std::chrono::milliseconds{4000};

// How far the two streams may disagree about how much media they carry: bounded
// correction adds or drops whole audio frames (~21 ms at 48 kHz) and the
// encoders flush on different boundaries, so it cannot be zero.
constexpr double kDurationGapToleranceSeconds = 0.25;

// How far a fragment's declared length may differ from the media it carries.
constexpr double kFragmentDurationToleranceSeconds = 0.10;

// How far the playlist's accumulated timeline (a player's seek map) may drift
// from the media across the whole generation.
constexpr double kTimelineDriftToleranceSeconds = 0.25;

// How far apart the two streams may begin: a frame, not a one-sided offset.
constexpr double kStartGapToleranceSeconds = 0.15;

// Keyframe times with irregular gaps, several longer than kSegmentDuration, B-frames
// alongside: the shape of a real encode that a one-second GOP hides.
std::vector<double> irregular_keyframes(double seconds) {
    static constexpr double kGaps[] = {1.0, 6.0, 2.0, 9.0, 1.5, 7.0, 3.0, 4.5, 8.0, 2.5};
    std::vector<double> keyframes{0.0};
    for (size_t i = 0;; ++i) {
        const double next = keyframes.back() + kGaps[i % std::size(kGaps)];
        if (next >= seconds)
            return keyframes;
        keyframes.push_back(next);
    }
}

// The source as bytes in memory: no filesystem, no DHT.

class MemoryInput final : public MediaInput {
    const Bytes& bytes_;

  public:
    explicit MemoryInput(const Bytes& bytes) : bytes_(bytes) {}
    uint64_t size() const override {
        return bytes_.size();
    }
    size_t read(uint64_t offset, std::span<uint8_t> destination, Clock::time_point,
                std::shared_ptr<std::atomic_bool>) override {
        if (offset >= bytes_.size())
            return 0;
        const auto available = static_cast<size_t>(bytes_.size() - offset);
        const auto n = std::min(destination.size(), available);
        std::copy_n(bytes_.begin() + static_cast<ptrdiff_t>(offset), n, destination.begin());
        return n;
    }
};

struct TranscodeRun {
    Timeline timeline;
    size_t segments{};
    size_t planned_segments{};
    double planned_seconds{};
    double probed_seconds{};
    // Set when fewer fragments were published than planned; reported, not
    // thrown, so it cannot hide a timeline defect.
    std::string production_error;
    std::vector<double> fragment_media_seconds;
    std::vector<double> fragment_declared_seconds;
    std::string playlist;
    // The engine's start progress when the first fragment was ready.
    uint64_t start_bytes_read{};
    int64_t start_preroll_total_us{-1};
    int64_t start_preroll_decoded_us{};
    int64_t start_output_media_us{};
    // The generation's published seek fields.
    int64_t seek_ms{};
    int64_t seek_offset_ms{};
    int64_t seek_requested_ms{};
    // Whether each fragment, read alone after the init segment, opens on a video
    // sync sample: what a player seeking into it needs.
    std::vector<bool> fragment_opens_on_sync;
    // Each fragment's first video and audio presentation time, read alone after
    // the init segment, from the first fragment produced.
    std::vector<double> fragment_video_starts;
    std::vector<double> fragment_audio_starts;
    size_t first_fragment{};
    std::optional<MediaTimeline> media_timeline;
    Bytes init;
    std::vector<std::map<uint32_t, uint64_t>> fragment_decode_times;
};

// A generation with transcoded audio. Video is transcoded unless `video` says
// copy. With `prepared_at`, the plan is prepared there and re-seeked to `seek`,
// as a plan-cache hit or a seek-only PATCH does.
// With `resume_segment`, the generation's pipeline is resumed there with
// `timeline_shift_us`, as after an idle reclaim.
TranscodeRun transcode(MediaEngine& engine, const Synthesized& synthesized,
                       const std::filesystem::path& spill, std::chrono::milliseconds seek,
                       MediaTransform video = MediaTransform::transcode,
                       std::optional<std::chrono::milliseconds> prepared_at = std::nullopt,
                       size_t resume_segment = 0, MediaTimeline resume_timeline = {},
                       std::optional<Bytes> resume_init = std::nullopt) {
    MediaSource source;
    source.media_id = "macha:transcode-timeline";
    source.logical_path = "/Movies/timeline.mkv";
    source.size = synthesized.bytes.size();
    source.open = [&synthesized](MediaReadPurpose) {
        return std::make_shared<MemoryInput>(synthesized.bytes);
    };

    // Plan from the engine's own probe, as production does, not from what the
    // synthesizer intended.
    const auto probe = engine.probe(source, std::chrono::milliseconds{30000});

    PlaybackPlan plan;
    plan.mode = PlaybackMode::transcode;
    plan.container = MediaContainer::fmp4;
    plan.video_stream = synthesized.video_stream;
    plan.audio_stream = synthesized.audio_stream;
    plan.subtitle_stream = -1;
    plan.video = video;
    plan.audio = MediaTransform::transcode;
    plan.video_codec = video == MediaTransform::copy ? "mpeg4" : "h264";
    plan.audio_codec = "aac";
    plan.seek = prepared_at.value_or(seek);

    auto vod = engine.prepare_hls_vod(source, plan, probe.duration_seconds, kSegmentDuration, false,
                                      std::chrono::milliseconds{60000});
    REQUIRE(!vod.segment_durations.empty());
    REQUIRE(vod.playback.video == video);
    if (prepared_at) {
        std::string declined;
        auto reseeked = reseek_hls_vod(vod, seek, &declined);
        if (!reseeked)
            std::cout << "re-seek declined: " << declined << "\n";
        REQUIRE(reseeked.has_value());
        vod = std::move(*reseeked);
    }
    vod.resume_segment = resume_segment;
    vod.resume_timeline = std::move(resume_timeline);
    vod.resume_init = std::move(resume_init);

    auto session = engine.start_hls(source, vod, kSegmentDuration, 8, 64ULL * 1024 * 1024, spill);
    REQUIRE(session != nullptr);
    auto store = session->segments();
    REQUIRE(store != nullptr);
    REQUIRE(store->wait_ready(std::chrono::milliseconds{60000}));
    const auto* progress = session->start_progress();
    REQUIRE(progress != nullptr);

    // Consume in order as a client does: the store bounds production ahead of
    // the consumer, so an idle consumer stalls the pipeline.
    Bytes collected;
    const auto init = store->object("init.mp4");
    REQUIRE(init.has_value());
    collected.insert(collected.end(), init->begin(), init->end());
    std::vector<Bytes> fragments;

    TranscodeRun run;
    run.start_bytes_read = progress->source_bytes_read.load();
    run.start_preroll_total_us = progress->preroll_total_us.load();
    run.start_preroll_decoded_us = progress->preroll_decoded_us.load();
    run.start_output_media_us = progress->output_media_us.load();
    run.probed_seconds = probe.duration_seconds;
    run.planned_segments = vod.segment_durations.size();
    run.seek_ms = vod.playback.seek.count();
    run.seek_offset_ms = vod.playback.seek_offset.count();
    run.seek_requested_ms = vod.playback.seek_requested.count();
    run.planned_seconds = 0.0;
    for (double d : vod.segment_durations)
        run.planned_seconds += d;

    // Consume until the store stops producing rather than demanding one fragment
    // per planned entry.
    run.first_fragment = resume_segment;
    for (size_t i = resume_segment; i < vod.segment_durations.size(); ++i) {
        session->note_segment_requested(i);
        std::ostringstream name;
        name << "segment-" << std::setfill('0') << std::setw(6) << i << ".m4s";
        const auto fragment = store->wait_object(name.str(), std::chrono::milliseconds{60000});
        if (!fragment)
            break;
        collected.insert(collected.end(), fragment->begin(), fragment->end());
        fragments.push_back(*fragment);
        ++run.segments;
        // The store withholds the playlist once an error is set; keep the last one served.
        if (auto text = store->playlist(); !text.empty())
            run.playlist = std::move(text);
    }
    if (auto text = store->playlist(); !text.empty())
        run.playlist = std::move(text);
    run.production_error = store->snapshot().error;

    for (size_t at = run.playlist.find("#EXTINF:"); at != std::string::npos;
         at = run.playlist.find("#EXTINF:", at + 1)) {
        run.fragment_declared_seconds.push_back(
            std::strtod(run.playlist.c_str() + at + 8, nullptr));
    }

    run.media_timeline = session->timeline();
    run.init = *init;
    session->stop();
    run.timeline = measure(collected);

    // Per-fragment spans measured from the fragments, since the playlist is
    // under test. A span is the distance to the next fragment's start, which is
    // what a player accumulates and what EXTINF must equal.
    std::vector<double> starts;
    for (const auto& fragment : fragments) {
        Bytes one(init->begin(), init->end());
        one.insert(one.end(), fragment.begin(), fragment.end());
        const auto alone = measure(one);
        starts.push_back(alone.video.first_seconds);
        run.fragment_opens_on_sync.push_back(alone.video.first_key);
        run.fragment_video_starts.push_back(alone.video.first_seconds);
        run.fragment_decode_times.push_back(fragment_decode_times(fragment));
        run.fragment_audio_starts.push_back(alone.audio.first_seconds);
    }
    for (size_t i = 0; i < starts.size(); ++i) {
        const double next = i + 1 < starts.size() ? starts[i + 1] : run.timeline.video.end_seconds;
        run.fragment_media_seconds.push_back(next - starts[i]);
    }
    return run;
}

bool transcode_available(MediaEngine& engine) {
    const auto status = engine.status();
    return status.available && status.h264_encoder && status.aac_encoder;
}

// Each declared EXTINF must match the media its fragment carries, since a
// player builds its seek map by accumulating them.
// A transcoded video plan opens with a short startup fragment; a copied one
// follows the source's GOPs.
void check_playlist_describes_the_media(const TranscodeRun& run, bool startup_fragment = true) {
    // One fragment per planned entry, so a playlist built from the plan is right.
    CHECK(run.segments == run.planned_segments);
    // The first fragment is the short startup fragment it was planned as.
    if (startup_fragment && !run.fragment_media_seconds.empty())
        CHECK(run.fragment_media_seconds.front() < 2.0 * kSegmentDuration.count() / 1000.0);
    REQUIRE(run.fragment_declared_seconds.size() == run.fragment_media_seconds.size());
    double declared_total = 0.0;
    double measured_total = 0.0;
    for (size_t i = 0; i < run.fragment_media_seconds.size(); ++i) {
        const double declared = run.fragment_declared_seconds[i];
        const double measured = run.fragment_media_seconds[i];
        declared_total += declared;
        measured_total += measured;
        CHECK(std::fabs(declared - measured) <= kFragmentDurationToleranceSeconds);
    }
    // Cumulatively too: per-fragment tolerance does not bound the last fragment.
    CHECK(std::fabs(declared_total - measured_total) <= kTimelineDriftToleranceSeconds);
}

void report(const char* label, const TranscodeRun& run) {
    std::cout << label << ": " << run.timeline.describe() << "probed=" << run.probed_seconds
              << "s fragments=" << run.segments << " for a " << run.planned_segments
              << "-entry plan of " << run.planned_seconds << "s\n";
    if (!run.production_error.empty())
        std::cout << "  production error: " << run.production_error << "\n";
    for (size_t i = 0; i < run.fragment_media_seconds.size(); ++i)
        std::cout << "  fragment " << i << " media=" << run.fragment_media_seconds[i]
                  << "s declared="
                  << (i < run.fragment_declared_seconds.size() ? run.fragment_declared_seconds[i]
                                                               : -1.0)
                  << "s\n";
}

} // namespace

MACHA_HEAVY_TEST("transcode_timeline", test_transcoded_audio_and_video_carry_the_same_timeline) {
    // A hundred seconds of real transcode, measured from the published
    // fragments: audio drift or lost audio shows as a span difference.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!transcode_available(*engine)) {
        std::cout << "skipped: this build has no H.264/AAC encoder\n";
        return;
    }

    TempDir temp;
    const auto source_path = temp.path() / "source.mkv";
    const auto synthesized = synthesize_source(source_path);
    REQUIRE(synthesized.bytes.size() > 0);

    const auto run =
        transcode(*engine, synthesized, temp.path() / "spill", std::chrono::milliseconds{0});
    report("transcode timeline", run);

    // A generation that produced all of its media finishes clean.
    CHECK(run.production_error.empty());
    check_playlist_describes_the_media(run);

    REQUIRE(run.timeline.video.present);
    REQUIRE(run.timeline.audio.present);

    // Both streams begin together: no one-sided priming or start offset.
    const double start_gap =
        std::fabs(run.timeline.audio.first_seconds - run.timeline.video.first_seconds);
    CHECK(start_gap <= kStartGapToleranceSeconds);

    // Both streams carry the same amount of media: the drift gate.
    const double span_gap =
        std::fabs(run.timeline.audio.span_seconds() - run.timeline.video.span_seconds());
    CHECK(span_gap <= kDurationGapToleranceSeconds);

    // And that amount is the source's, not a fraction of it.
    CHECK(run.timeline.video.span_seconds() > kSourceSeconds * 0.95);
    CHECK(run.timeline.audio.span_seconds() > kSourceSeconds * 0.95);
}

MACHA_TEST("transcode_timeline", test_sound_past_the_picture_belongs_to_the_last_fragment) {
    // Fragments are cut at pictures, and none follows 10 s: a boundary there would
    // promise a fragment that is never made.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    REQUIRE(transcode_available(*engine));

    TempDir temp;
    SourceShape shape;
    shape.seconds = 10.0;
    shape.audio_past_picture_seconds = 3.0;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    const auto run =
        transcode(*engine, synthesized, temp.path() / "spill", std::chrono::milliseconds{0});
    report("sound past the picture", run);
    CHECK(run.production_error.empty());
    CHECK(run.probed_seconds > 12.9);
    CHECK(run.segments == run.planned_segments);
    CHECK(std::fabs(run.planned_seconds - run.probed_seconds) < 0.002);
    // All of the sound is carried.
    CHECK(run.timeline.audio.end_seconds > run.probed_seconds - 0.25);
}

MACHA_HEAVY_TEST("transcode_timeline", test_transcoded_seek_starts_both_streams_at_the_origin) {
    // A seek generation's timeline is relative to zero for both streams; one
    // stream honouring the seek offset and not the other is silent in the playlist.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!transcode_available(*engine)) {
        std::cout << "skipped: this build has no H.264/AAC encoder\n";
        return;
    }

    TempDir temp;
    const auto source_path = temp.path() / "source.mkv";
    const auto synthesized = synthesize_source(source_path);

    constexpr auto kSeek = std::chrono::milliseconds{60000};
    const auto run = transcode(*engine, synthesized, temp.path() / "spill", kSeek);
    report("seek timeline", run);
    CHECK(run.production_error.empty());
    check_playlist_describes_the_media(run);

    REQUIRE(run.timeline.video.present);
    REQUIRE(run.timeline.audio.present);

    // Relative to zero, not to the seek target.
    CHECK(run.timeline.video.first_seconds < 1.0);
    CHECK(run.timeline.audio.first_seconds < 1.0);

    const double start_gap =
        std::fabs(run.timeline.audio.first_seconds - run.timeline.video.first_seconds);
    CHECK(start_gap <= kStartGapToleranceSeconds);

    const double span_gap =
        std::fabs(run.timeline.audio.span_seconds() - run.timeline.video.span_seconds());
    CHECK(span_gap <= kDurationGapToleranceSeconds);

    // The generation covers only what remains after the seek.
    const double remaining = kSourceSeconds - static_cast<double>(kSeek.count()) / 1000.0;
    CHECK(run.timeline.video.span_seconds() < remaining + 5.0);
}

MACHA_HEAVY_TEST("transcode_timeline", test_a_seek_into_split_ac3_frames_still_plays) {
    // An AVI whose audio chunks cut across AC-3 frames: after a seek the decoder's
    // first packet is a partial frame. It is dropped, and the generation plays.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!transcode_available(*engine) || !avcodec_find_encoder(AV_CODEC_ID_AC3)) {
        std::cout << "skipped: this build has no H.264/AAC or AC-3 encoder\n";
        return;
    }

    TempDir temp;
    SourceShape shape;
    shape.audio_start_seconds = 0.0;
    shape.ac3 = true;
    shape.audio_chunk_bytes = 700;
    const auto synthesized = synthesize_source(temp.path() / "source.avi", "avi", shape);

    constexpr auto kSeek = std::chrono::milliseconds{60000};
    const auto run = transcode(*engine, synthesized, temp.path() / "spill", kSeek);
    report("split AC-3 seek", run);
    CHECK(run.production_error.empty());
    REQUIRE(run.segments > 0);
    REQUIRE(run.timeline.video.present);
    REQUIRE(run.timeline.audio.present);
    const double span_gap =
        std::fabs(run.timeline.audio.span_seconds() - run.timeline.video.span_seconds());
    CHECK(span_gap <= kDurationGapToleranceSeconds);
}

MACHA_HEAVY_TEST("transcode_timeline", test_a_transcode_start_reports_its_preroll) {
    // A seek decodes from the preceding keyframe and discards those frames; the
    // engine reports that pre-roll. Keyframes are 1 s apart; the seek is 0.5 s past one.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!transcode_available(*engine)) {
        std::cout << "skipped: this build has no H.264/AAC encoder\n";
        return;
    }

    TempDir temp;
    const auto source_path = temp.path() / "source.mkv";
    const auto synthesized = synthesize_source(source_path);

    const auto run =
        transcode(*engine, synthesized, temp.path() / "spill", std::chrono::milliseconds{60500});
    std::cout << "start progress: bytes=" << run.start_bytes_read
              << " preroll_total_us=" << run.start_preroll_total_us
              << " preroll_decoded_us=" << run.start_preroll_decoded_us
              << " output_media_us=" << run.start_output_media_us << "\n";
    constexpr int64_t frame_us = 1'000'000 / kFrameRate;
    CHECK(run.start_bytes_read > 0);
    CHECK(run.start_preroll_total_us >= 500'000 - frame_us);
    CHECK(run.start_preroll_total_us <= 500'000 + frame_us);
    // Pre-roll ends one frame before the origin, and all of it was decoded
    // before the first fragment could exist.
    CHECK(run.start_preroll_decoded_us >= run.start_preroll_total_us - frame_us);
    CHECK(run.start_output_media_us > 0);
}

MACHA_HEAVY_TEST("transcode_timeline", test_a_resumed_pipeline_continues_its_generations_timeline) {
    // After an idle reclaim a generation's pipeline resumes at the fragment its
    // client asks for. Its fragments must be the fresh pipeline's: the same
    // numbering and the same presentation times, video and audio, so the
    // player's buffer joins them with no jump. Both video transforms: copied
    // video resumes on the keyframe its planned cut is on, transcoded video on
    // its fixed grid after pre-roll.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!transcode_available(*engine)) {
        std::cout << "skipped: this build has no H.264 or AAC encoder\n";
        return;
    }
    TempDir temp;
    SourceShape shape;
    shape.keyframe_seconds = irregular_keyframes(shape.seconds);
    shape.b_frames = 2;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    for (const auto video : {MediaTransform::copy, MediaTransform::transcode}) {
        const auto label = video == MediaTransform::copy ? "copied video" : "transcoded video";
        const auto fresh = transcode(*engine, synthesized, temp.path() / "fresh", 0ms, video);
        REQUIRE(fresh.media_timeline.has_value());
        REQUIRE(fresh.segments >= 6);
        for (const size_t at : {size_t{3}, fresh.segments - 2}) {
            const auto resumed =
                transcode(*engine, synthesized, temp.path() / "resumed", 0ms, video, std::nullopt,
                          at, *fresh.media_timeline, fresh.init);
            // What a player that keeps its init segment sees, and the same bytes
            // for one that fetches it again.
            CHECK(resumed.init == fresh.init);
            std::cout << label << " resumed at " << at << ": " << resumed.segments
                      << " fragments, shift " << fresh.media_timeline->shift_us << " us\n";
            CHECK(resumed.production_error.empty());
            CHECK(resumed.media_timeline == fresh.media_timeline);
            CHECK(resumed.playlist == fresh.playlist);
            REQUIRE(resumed.segments == fresh.segments - at);
            for (size_t i = 0; i < resumed.segments; ++i) {
                const auto index = at + i;
                const auto& was = fresh.fragment_decode_times[index];
                const auto& now = resumed.fragment_decode_times[i];
                std::cout << "  fragment " << index;
                for (const auto& [track, time] : was)
                    std::cout << " track " << track << " " << time << " -> "
                              << (now.contains(track) ? std::to_string(now.at(track)) : "-");
                std::cout << "\n";
                // Each track is appended where the fresh pipeline put it. Video
                // (track 1) to the tick its time base rounds a shift to. Audio
                // (track 2, timed in samples) to within 64 samples: an AAC
                // encoder started again lays its 1024-sample frames from where it
                // starts, which lands a few samples off the first one's, far
                // below anything a player resolves.
                REQUIRE(now.size() == was.size());
                for (const auto& [track, time] : was) {
                    REQUIRE(now.contains(track));
                    const auto off = std::llabs(static_cast<long long>(now.at(track)) -
                                                static_cast<long long>(time));
                    CHECK(off <= (track == 1 ? 1 : 64));
                }
                CHECK(resumed.fragment_opens_on_sync[i]);
            }
        }
    }
}

MACHA_HEAVY_TEST("transcode_timeline",
                 test_copied_video_with_transcoded_audio_keeps_to_its_plan_on_every_path) {
    // Only the audio is encoded, so the video is copied and can be cut only on
    // the source's keyframes. A fresh plan, a plan-cache hit and a seek-only PATCH
    // must all plan from those keyframes: one fragment per entry, each the length
    // its EXTINF says, each opening on a sync sample, and the seek split at the
    // keyframe before the request.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    if (!engine->status().available || !engine->status().aac_encoder) {
        std::cout << "skipped: this build has no AAC encoder\n";
        return;
    }

    TempDir temp;
    SourceShape shape;
    shape.keyframe_seconds = irregular_keyframes(shape.seconds);
    shape.b_frames = 2;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    struct Case {
        const char* label;
        std::chrono::milliseconds seek;
        std::optional<std::chrono::milliseconds> prepared_at;
    };
    const Case cases[] = {
        {"fresh from the start", std::chrono::milliseconds{0}, std::nullopt},
        {"fresh mid-GOP", std::chrono::milliseconds{37'300}, std::nullopt},
        {"plan-cache hit mid-GOP", std::chrono::milliseconds{37'300}, std::chrono::milliseconds{0}},
        {"seek-only PATCH mid-GOP", std::chrono::milliseconds{61'700},
         std::chrono::milliseconds{37'300}},
    };
    for (const auto& c : cases) {
        const auto run = transcode(*engine, synthesized, temp.path() / "spill", c.seek,
                                   MediaTransform::copy, c.prepared_at);
        report(c.label, run);
        CHECK(run.production_error.empty());
        check_playlist_describes_the_media(run, false);
        for (size_t i = 0; i < run.fragment_opens_on_sync.size(); ++i) {
            if (!run.fragment_opens_on_sync[i])
                std::cout << "  " << c.label << ": fragment " << i << " opens off a sync sample\n";
            CHECK(run.fragment_opens_on_sync[i]);
        }

        // The seek: split at the keyframe at or before the request, exactly.
        CHECK(run.seek_requested_ms == c.seek.count());
        CHECK(run.seek_ms + run.seek_offset_ms == run.seek_requested_ms);
        // The source places each keyframe on a whole frame.
        const auto frame_ms = [](double k) {
            return std::llround(k * kFrameRate) * 1000 / kFrameRate;
        };
        const auto keyframe =
            std::find_if(shape.keyframe_seconds.rbegin(), shape.keyframe_seconds.rend(),
                         [&](double k) { return frame_ms(k) <= c.seek.count(); });
        REQUIRE(keyframe != shape.keyframe_seconds.rend());
        CHECK(std::llabs(run.seek_ms - frame_ms(*keyframe)) <= 1);

        // Every remaining second of the source, from the keyframe on.
        REQUIRE(run.timeline.video.present);
        REQUIRE(run.timeline.audio.present);
        const double remaining = shape.seconds - static_cast<double>(run.seek_ms) / 1000.0;
        CHECK(std::fabs(run.timeline.video.span_seconds() - remaining) < 0.5);
        CHECK(std::fabs(run.timeline.audio.span_seconds() - run.timeline.video.span_seconds()) <=
              kDurationGapToleranceSeconds);
    }
}

MACHA_HEAVY_TEST("transcode_timeline", test_a_keyframe_index_places_every_keyframe_by_byte) {
    // Clients map byte ranges to times with this index: keyframes in byte
    // order, inside the file, anchored at the file's end.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    for (const auto* muxer : {"matroska", "mp4"}) {
        const bool mp4 = std::string_view(muxer) == "mp4";
        const auto path = temp.path() / (mp4 ? "source.mp4" : "source.mkv");
        const auto synthesized = synthesize_source(path, muxer);
        MediaSource source;
        source.media_id = std::string("macha:keyframes-") + muxer;
        source.logical_path = path.filename().string();
        source.size = synthesized.bytes.size();
        source.open = [&synthesized](MediaReadPurpose) {
            return std::make_shared<MemoryInput>(synthesized.bytes);
        };
        const auto index = engine->keyframe_index(source, std::chrono::milliseconds{30000});
        REQUIRE(index.has_value());
        std::cout << muxer << ": container=" << index->container
                  << " streams=" << index->streams.size();
        for (const auto& stream : index->streams)
            std::cout << " [" << stream.index << " " << stream.codec << " " << stream.entries.size()
                      << "]";
        std::cout << " duration_ms=" << index->duration_ms << "\n";
        CHECK(index->container == (mp4 ? "mp4" : "matroska"));
        CHECK(index->exact_offsets == mp4);
        CHECK(index->size_bytes == synthesized.bytes.size());
        CHECK(std::llabs(index->duration_ms - static_cast<int64_t>(kSourceSeconds * 1000)) < 1000);
        const auto video =
            std::find_if(index->streams.begin(), index->streams.end(),
                         [](const auto& s) { return s.type == MediaStreamType::video; });
        REQUIRE(video != index->streams.end());
        // One keyframe a second, give or take the ends.
        CHECK(video->entries.size() >= static_cast<size_t>(kSourceSeconds) - 2);
        CHECK(video->entries.size() <= static_cast<size_t>(kSourceSeconds) + 2);
        for (const auto& stream : index->streams) {
            for (size_t i = 0; i < stream.entries.size(); ++i) {
                CHECK(stream.entries[i].second < synthesized.bytes.size());
                CHECK(stream.entries[i].first <= index->duration_ms);
                if (i)
                    CHECK(stream.entries[i].second >= stream.entries[i - 1].second);
            }
        }
        if (mp4) {
            // Every AAC frame is a sync sample; the index keeps one a second.
            const auto audio =
                std::find_if(index->streams.begin(), index->streams.end(),
                             [](const auto& s) { return s.type == MediaStreamType::audio; });
            REQUIRE(audio != index->streams.end());
            CHECK(audio->entries.size() >= static_cast<size_t>(kSourceSeconds) - 2);
            CHECK(audio->entries.size() <= static_cast<size_t>(kSourceSeconds) + 2);
        }
    }
}

namespace {

MediaSource memory_source(const Synthesized& synthesized, std::string media_id) {
    MediaSource source;
    source.media_id = std::move(media_id);
    source.logical_path = "/Movies/" + source.media_id + ".mkv";
    source.size = synthesized.bytes.size();
    source.open = [&synthesized](MediaReadPurpose) {
        return std::make_shared<MemoryInput>(synthesized.bytes);
    };
    return source;
}

std::string fragment_name(size_t index, MediaContainer container = MediaContainer::fmp4) {
    std::ostringstream name;
    name << "segment-" << std::setfill('0') << std::setw(6) << index
         << (container == MediaContainer::mpegts ? ".ts" : ".m4s");
    return name.str();
}

Bytes joined(const Bytes& init, const Bytes& fragment) {
    Bytes out(init.begin(), init.end());
    out.insert(out.end(), fragment.begin(), fragment.end());
    return out;
}

struct RemuxRun {
    std::vector<double> planned;
    Bytes init;
    std::vector<Bytes> fragments;
    MediaSegmentStore::Snapshot state;
    std::optional<int> exit_code;
    std::string diagnostics;

    double planned_seconds() const {
        double total = 0.0;
        for (const double d : planned)
            total += d;
        return total;
    }
    Bytes whole() const {
        Bytes out(init.begin(), init.end());
        for (const auto& fragment : fragments)
            out.insert(out.end(), fragment.begin(), fragment.end());
        return out;
    }
};

// A stream-copy generation planned by the engine from the source's own keyframe
// index, or with its picture transcoded for want of one, consumed in order until the store stops
// producing. With `video` omitted, the sound alone.
RemuxRun remux(MediaEngine& engine, const Synthesized& synthesized,
               const std::filesystem::path& spill, std::chrono::milliseconds segment_duration,
               MediaTransform video = MediaTransform::copy,
               MediaTransform audio = MediaTransform::copy,
               MediaContainer container = MediaContainer::fmp4) {
    const bool may_transcode = video == MediaTransform::transcode;
    const auto source = memory_source(synthesized, "remux");
    const auto probe = engine.probe(source, std::chrono::milliseconds{30000});

    PlaybackPlan plan;
    plan.mode = PlaybackMode::remux;
    plan.container = container;
    plan.video_stream = synthesized.video_stream;
    plan.audio_stream = synthesized.audio_stream;
    plan.subtitle_stream = -1;
    plan.video = video == MediaTransform::omit ? video : MediaTransform::copy;
    plan.audio = audio;
    plan.video_codec = may_transcode ? "h264" : "mpeg4";
    plan.audio_codec = "aac";

    auto vod = engine.prepare_hls_vod(source, plan, probe.duration_seconds, segment_duration,
                                      may_transcode, std::chrono::milliseconds{60000});
    REQUIRE(!vod.segment_durations.empty());
    // A copy still: the planner used the keyframe index rather than refusing it.
    REQUIRE(vod.playback.video == video);
    REQUIRE(vod.playback.audio == audio);

    RemuxRun run;
    run.planned = vod.segment_durations;
    // Look-ahead beyond the plan: the consumer's pace is not under test.
    auto session = engine.start_hls(source, vod, segment_duration, run.planned.size() + 1,
                                    64ULL * 1024 * 1024, spill);
    REQUIRE(session != nullptr);
    auto store = session->segments();
    REQUIRE(store != nullptr);
    const bool ready = store->wait_ready(std::chrono::milliseconds{60000});
    if (!ready)
        std::cout << "remux produced no fragment: " << store->snapshot().error << "\n";
    REQUIRE(ready);
    if (container == MediaContainer::fmp4) {
        const auto init = store->object("init.mp4");
        REQUIRE(init.has_value());
        run.init = *init;
    }
    for (size_t i = 0; i <= run.planned.size(); ++i) {
        session->note_segment_requested(i);
        auto fragment =
            store->wait_object(fragment_name(i, container), std::chrono::milliseconds{60000});
        if (!fragment)
            break;
        run.fragments.push_back(std::move(*fragment));
    }
    REQUIRE(wait_until([&] { return !session->running(); }, std::chrono::milliseconds{60000}));
    run.state = store->snapshot();
    run.exit_code = session->exit_code();
    run.diagnostics = session->diagnostics();
    session->stop();

    std::cout << "remux: fragments=" << run.fragments.size() << " for a " << run.planned.size()
              << "-entry plan of " << run.planned_seconds()
              << "s produced_ms=" << run.state.produced_media_ms
              << " exit=" << (run.exit_code ? *run.exit_code : -1) << " error=" << run.state.error
              << "\n";
    return run;
}

} // namespace

MACHA_TEST("media_engine",
           test_a_remux_copies_every_packet_into_fragments_cut_at_planned_keyframes) {
    // Stream copy into fMP4: one fragment per planned entry, each opening on the
    // video keyframe its entry starts at. An AAC frame is 21.3 ms and the
    // boundaries are whole seconds, so a packet straddles every boundary; each
    // lands in exactly one fragment, neither dropped nor repeated.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 12.0;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    const auto run = remux(*engine, synthesized, temp.path() / "spill", std::chrono::seconds{2});
    CHECK(run.exit_code == 0);
    CHECK(run.state.error.empty());
    REQUIRE(run.planned.size() >= 5);
    REQUIRE(run.fragments.size() == run.planned.size());
    // Published durations are the plan's, once each.
    CHECK(std::llabs(static_cast<int64_t>(run.state.produced_media_ms) -
                     std::llround(run.planned_seconds() * 1000.0)) <= 2);

    const auto whole = measure(run.whole());
    REQUIRE(whole.video.present);
    REQUIRE(whole.audio.present);
    CHECK(whole.video.span_seconds() > shape.seconds - 0.5);
    CHECK(whole.audio.span_seconds() > shape.seconds - 0.5);

    double boundary = 0.0;
    Timeline previous;
    for (size_t i = 0; i < run.fragments.size(); ++i) {
        const auto one = measure(joined(run.init, run.fragments[i]));
        REQUIRE(one.video.present);
        REQUIRE(one.audio.present);
        CHECK(one.video.first_key);
        CHECK(std::fabs(one.video.first_seconds - boundary) <= 0.002);
        if (i) {
            // One 25 fps frame apart, never overlapping.
            CHECK(one.video.first_seconds > previous.video.last_seconds);
            CHECK(one.video.first_seconds - previous.video.last_seconds < 0.05);
            // The straddling AAC packet: carried once, the next one frame on.
            CHECK(one.audio.first_seconds > previous.audio.last_seconds);
            CHECK(one.audio.first_seconds - previous.audio.last_seconds < 0.03);
        }
        boundary += run.planned[i];
        previous = one;
    }
}

MACHA_TEST("media_engine", test_aac_from_a_transport_stream_is_copied_into_fragments) {
    // A transport stream has no keyframe index, so the picture is transcoded. Its
    // AAC frames each carry a header that has to come off on the way into MP4.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 12.0;
    shape.h264 = true;
    const auto synthesized = synthesize_source(temp.path() / "source.ts", "mpegts", shape);

    const auto run = remux(*engine, synthesized, temp.path() / "spill", std::chrono::seconds{2},
                           MediaTransform::transcode);
    CHECK(run.exit_code == 0);
    CHECK(run.state.error.empty());
    REQUIRE(run.fragments.size() == run.planned.size());
    const auto whole = measure(run.whole());
    REQUIRE(whole.video.present);
    REQUIRE(whole.audio.present);
    CHECK(whole.video.span_seconds() > shape.seconds - 0.5);
    CHECK(whole.audio.span_seconds() > shape.seconds - 0.5);
}

MACHA_TEST("media_engine", test_every_remux_fragment_opens_on_a_sync_sample) {
    // With B-frames the packet before a keyframe in decode order belongs to the
    // previous GOP. Every packet written before a cut must land in the fragment it
    // closes, not wait in the muxer's interleaving queue and open the next one.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 40.0;
    shape.keyframe_seconds = irregular_keyframes(shape.seconds);
    shape.b_frames = 2;
    shape.audio_lag_seconds = 0.5;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    const auto run = remux(*engine, synthesized, temp.path() / "spill", std::chrono::seconds{4});
    CHECK(run.exit_code == 0);
    CHECK(run.state.error.empty());
    REQUIRE(run.planned.size() >= 4);
    REQUIRE(run.fragments.size() == run.planned.size());
    double boundary = 0.0;
    for (size_t i = 0; i < run.fragments.size(); ++i) {
        const auto one = measure(joined(run.init, run.fragments[i]));
        REQUIRE(one.video.present);
        if (!one.video.first_key)
            std::cout << "fragment " << i << " opens off a sync sample\n";
        CHECK(one.video.first_key);
        // B-frames delay presentation by a frame or two; the fragment still begins
        // at its planned keyframe.
        CHECK(std::fabs(one.video.first_seconds - boundary) <= 0.1);
        boundary += run.planned[i];
    }
}

MACHA_TEST("media_engine",
           test_a_remux_whose_sound_begins_late_puts_the_time_before_it_in_its_first_segment) {
    // Picture that is not H.264, copied; its sound begins 2.5 s in, after the
    // keyframes at 1 s and 2 s. The plan has no boundary before the sound, so the
    // first segment holds those seconds, and every planned segment is made. The
    // generation publishes the plan's length exactly once.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 12.0;
    shape.audio_start_seconds = 2.5;
    const auto synthesized = synthesize_source(temp.path() / "source.mkv", "matroska", shape);

    const auto run = remux(*engine, synthesized, temp.path() / "spill", std::chrono::seconds{1});
    CHECK(run.exit_code == 0);
    CHECK(run.state.error.empty());
    REQUIRE(run.planned.size() >= 8);
    CHECK(run.planned.front() > shape.audio_start_seconds - 0.1);
    REQUIRE(run.fragments.size() == run.planned.size());

    // The first segment runs from the start to its planned end, past the sound's beginning.
    const auto first = measure(joined(run.init, run.fragments.front()));
    REQUIRE(first.video.present);
    CHECK(first.video.first_seconds < 0.002);
    CHECK(std::fabs(first.video.end_seconds - run.planned.front()) <= 0.1);

    const auto whole = measure(run.whole());
    REQUIRE(whole.video.present);
    REQUIRE(whole.audio.present);
    CHECK(whole.video.span_seconds() > shape.seconds - 0.5);
    // Late, less the AAC priming frame, but not shifted to zero.
    CHECK(whole.audio.first_seconds > shape.audio_start_seconds - 0.1);
    CHECK(std::llabs(static_cast<int64_t>(run.state.produced_media_ms) -
                     std::llround(run.planned_seconds() * 1000.0)) <= 2);
}

MACHA_TEST("media_engine", test_a_plan_has_no_boundary_before_the_sound_begins) {
    // The sound begins 2.5 s in, after the keyframes at 1 s and 2 s. No fragment
    // can end before every stream has begun, so the plan does not say one does:
    // its last entry too is a fragment that comes.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 12.0;
    shape.audio_start_seconds = 2.5;
    shape.h264 = true;

    for (const auto video : {MediaTransform::copy, MediaTransform::transcode}) {
        // MPEG-TS has no keyframe index, so its picture is encoded.
        const bool copied = video == MediaTransform::copy;
        const auto synthesized =
            synthesize_source(temp.path() / (copied ? "source.mkv" : "source.ts"),
                              copied ? "matroska" : "mpegts", shape);
        const auto run =
            remux(*engine, synthesized, temp.path() / "spill", std::chrono::seconds{1}, video);
        CHECK(run.exit_code == 0);
        CHECK(run.state.error.empty());
        REQUIRE(run.planned.size() >= 8);
        CHECK(run.planned.front() > shape.audio_start_seconds - 0.1);
        REQUIRE(run.fragments.size() == run.planned.size());
        double boundary = 0.0;
        for (size_t i = 0; i < run.fragments.size(); ++i) {
            const auto one = measure(joined(run.init, run.fragments[i]));
            REQUIRE(one.video.present);
            CHECK(one.video.first_key);
            CHECK(std::fabs(one.video.first_seconds - boundary) <= 0.05);
            boundary += run.planned[i];
        }

        const auto whole = measure(run.whole());
        REQUIRE(whole.video.present);
        REQUIRE(whole.audio.present);
        CHECK(whole.video.span_seconds() > shape.seconds - 0.5);
        // Late, less the AAC priming frame, but not shifted to zero.
        CHECK(whole.audio.first_seconds > shape.audio_start_seconds - 0.1);
        CHECK(std::llabs(static_cast<int64_t>(run.state.produced_media_ms) -
                         std::llround(run.planned_seconds() * 1000.0)) <= 2);
    }
}

MACHA_TEST("media_engine", test_sound_alone_is_cut_where_its_plan_says) {
    // 11 s is planned as 2, 4, 4 and 1. Cut every 4 s it would make three.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    SourceShape shape;
    shape.seconds = 11.0;
    shape.audio_start_seconds = 0.0;
    shape.sound_alone = true;
    const auto synthesized = synthesize_source(temp.path() / "source.mka", "matroska", shape);

    for (const auto container : {MediaContainer::fmp4, MediaContainer::mpegts})
        for (const auto audio : {MediaTransform::copy, MediaTransform::transcode}) {
            const auto run = remux(*engine, synthesized, temp.path() / "spill",
                                   std::chrono::seconds{4}, MediaTransform::omit, audio, container);
            CHECK(audio != MediaTransform::copy || run.exit_code == 0);
            CHECK(audio != MediaTransform::transcode || run.exit_code == 0);
            CHECK(run.exit_code == 0);
            CHECK(run.state.error.empty());
            // A failed case goes on to the next, so each red shows every case it breaks.
            CHECK(run.planned.size() >= 3);
            CHECK(run.fragments.size() == run.planned.size());
            if (run.planned.size() < 3 || run.fragments.size() != run.planned.size())
                continue;
            double boundary = 0.0;
            std::optional<double> origin;
            for (size_t i = 0; i < run.fragments.size(); ++i) {
                // A player that begins at an MPEG-TS segment needs its tables there: with no
                // picture, libav writes them only when the engine asks at each cut.
                if (container == MediaContainer::mpegts) {
                    const auto tables = opens_with_tables(run.fragments[i]);
                    if (!tables.empty())
                        std::fprintf(stderr, "segment %zu: %s\n", i, tables.c_str());
                    CHECK(tables.empty());
                }
                // Each is read on its own, as a player that seeks to it does.
                const auto one = measure(joined(run.init, run.fragments[i]));
                REQUIRE(one.audio.present);
                // MPEG-TS starts its clock where the muxer likes.
                if (!origin)
                    origin = one.audio.first_seconds;
                CHECK(std::fabs(one.audio.first_seconds - *origin - boundary) <= 0.05);
                boundary += run.planned[i];
            }
            CHECK(std::llabs(static_cast<int64_t>(run.state.produced_media_ms) -
                             std::llround(run.planned_seconds() * 1000.0)) <= 2);
        }
}

namespace {

// Two cues inside a 12 s source and one an hour in, past the A/V media.
Synthesized subtitled_source(const std::filesystem::path& path) {
    SourceShape shape;
    shape.seconds = 12.0;
    shape.cues = {{1'000, 1'500, "First cue"},
                  {5'000, 1'500, "Second cue"},
                  {3'725'500, 1'500, "An hour in"}};
    auto synthesized = synthesize_source(path, "matroska", shape);
    REQUIRE(synthesized.subtitle_stream >= 0);
    return synthesized;
}

std::string webvtt(MediaEngine& engine, const Synthesized& synthesized, int64_t start_ms,
                   int64_t end_ms, int64_t origin_ms = 0, std::optional<int> stream = {}) {
    const auto source = memory_source(synthesized, "subtitled");
    const int chosen = stream.value_or(synthesized.subtitle_stream);
    return engine.extract_webvtt_segment(source, chosen, std::chrono::milliseconds{start_ms},
                                         std::chrono::milliseconds{end_ms},
                                         std::chrono::milliseconds{origin_ms});
}

template <class Exception, class Fn> bool throws(Fn&& fn) {
    try {
        fn();
    } catch (const Exception&) {
        return true;
    }
    return false;
}

} // namespace

MACHA_TEST("media_engine", test_a_webvtt_segment_carries_the_cues_that_start_inside_it) {
    // SubRip in Matroska, decoded and written as WebVTT: a segment holds the
    // cues that start in its range, numbered from one, each with its own end;
    // a later segment seeks to its range and repeats nothing before it.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    const auto synthesized = subtitled_source(temp.path() / "subtitled.mkv");

    CHECK(webvtt(*engine, synthesized, 0, 4'000) ==
          "WEBVTT\n\n1\n00:00:01.000 --> 00:00:02.500\nFirst cue\n\n");
    CHECK(webvtt(*engine, synthesized, 4'000, 8'000) ==
          "WEBVTT\n\n1\n00:00:05.000 --> 00:00:06.500\nSecond cue\n\n");
    CHECK(webvtt(*engine, synthesized, 0, 8'000) ==
          "WEBVTT\n\n1\n00:00:01.000 --> 00:00:02.500\nFirst cue\n\n"
          "2\n00:00:05.000 --> 00:00:06.500\nSecond cue\n\n");
}

MACHA_TEST("media_engine", test_webvtt_cue_times_are_hours_minutes_seconds_and_milliseconds) {
    // Cue times are HH:MM:SS.mmm with every field padded, hours included.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    const auto synthesized = subtitled_source(temp.path() / "subtitled.mkv");

    CHECK(webvtt(*engine, synthesized, 3'720'000, 3'730'000) ==
          "WEBVTT\n\n1\n01:02:05.500 --> 01:02:07.000\nAn hour in\n\n");
}

MACHA_TEST("media_engine", test_webvtt_cue_times_are_relative_to_the_timeline_origin) {
    // A seek generation's timeline starts at its origin: cue times are shifted
    // by it, a cue that began before it shows from zero, and a cue that ended
    // before it is left out.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    const auto synthesized = subtitled_source(temp.path() / "subtitled.mkv");

    CHECK(webvtt(*engine, synthesized, 0, 4'000, 500) ==
          "WEBVTT\n\n1\n00:00:00.500 --> 00:00:02.000\nFirst cue\n\n");
    CHECK(webvtt(*engine, synthesized, 0, 4'000, 1'500) ==
          "WEBVTT\n\n1\n00:00:00.000 --> 00:00:01.000\nFirst cue\n\n");
    CHECK(webvtt(*engine, synthesized, 0, 4'000, 3'000) == "WEBVTT\n\n");
}

MACHA_TEST("media_engine", test_a_webvtt_segment_without_a_cue_is_an_empty_document) {
    // A range no cue starts in is a valid, empty WebVTT document, inside the
    // A/V media or past it; an empty range or a stream that is not a subtitle
    // is refused as the caller's error.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    TempDir temp;
    const auto synthesized = subtitled_source(temp.path() / "subtitled.mkv");

    CHECK(webvtt(*engine, synthesized, 8'000, 12'000) == "WEBVTT\n\n");
    CHECK(webvtt(*engine, synthesized, 12'000, 60'000) == "WEBVTT\n\n");
    CHECK(throws<std::invalid_argument>([&] { webvtt(*engine, synthesized, 4'000, 4'000); }));
    CHECK(throws<std::invalid_argument>(
        [&] { webvtt(*engine, synthesized, 0, 4'000, 0, synthesized.video_stream); }));
}
