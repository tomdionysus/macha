// SPDX-License-Identifier: GPL-3.0-or-later
#include "media/media_engine.hpp"

#include "media/media_vod.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace macha {
namespace {
// Keep in step with media_engine.cpp: a short first fragment so a generation
// answers sooner.
constexpr double kStartupFragmentSeconds = 2.0;

std::vector<double> fixed_vod_durations(double duration_seconds, double seek_seconds,
                                        double segment_seconds) {
    const double remaining = std::max(0.0, duration_seconds - seek_seconds);
    if (!(remaining > 0.001) || !(segment_seconds > 0.001))
        throw std::runtime_error("media duration is unavailable for VOD planning");
    std::vector<double> durations;
    double left = remaining;
    const double first = std::min(segment_seconds, kStartupFragmentSeconds);
    if (left > first + 0.001) {
        durations.push_back(first);
        left -= first;
    }
    while (left > segment_seconds + 0.001) {
        durations.push_back(segment_seconds);
        left -= segment_seconds;
    }
    durations.push_back(std::max(0.001, left));
    return durations;
}
} // namespace

std::optional<HlsVodPlan> reseek_hls_vod(const HlsVodPlan& prepared,
                                         std::chrono::milliseconds requested_seek,
                                         std::string* declined_reason) {
    const auto decline = [&](const char* reason) {
        if (declined_reason)
            *declined_reason = reason;
        return std::nullopt;
    };
    if (!prepared.reusable_seek)
        return decline("plan-not-reusable");
    if (!(prepared.source_duration_seconds > 0.001))
        return decline("source-duration-unknown");
    if (!(prepared.seek_segment_seconds > 0.001))
        return decline("segment-length-unknown");

    HlsVodPlan result = prepared;
    const int64_t requested_ms =
        media_vod::clamp_seek_ms(requested_seek.count(), prepared.source_duration_seconds);
    const double requested_seconds = requested_ms / 1000.0;
    result.playback.seek_requested = std::chrono::milliseconds(requested_ms);

    // The plan follows what happens to the video, not the mode: a session that
    // transcodes only its audio still copies video, which is cut on the source's
    // keyframes and must be planned from them.
    if (prepared.playback.video == MediaTransform::copy) {
        if (prepared.video_random_access_points.empty())
            return decline("no-keyframe-index");
        auto indexed = media_vod::indexed_plan(prepared.video_random_access_points,
                                               prepared.source_duration_seconds, requested_ms,
                                               prepared.seek_segment_seconds);
        // The density bounds are whole-file, so a sparser GOP elsewhere can reject a
        // playable seek point; name that rather than decline silently.
        if (!indexed)
            return decline("keyframe-density-bounds");
        result.playback.seek = std::chrono::milliseconds(indexed->seek_ms);
        result.playback.seek_offset = std::chrono::milliseconds(indexed->seek_offset_ms);
        result.segment_durations = std::move(indexed->segment_durations);
    } else {
        // Transcoded video: the encoder starts exactly at the request, offset zero,
        // and lays down its own GOP via fixed_vod_durations, so no keyframe or density
        // check applies. Audio alone takes the same plan.
        result.playback.seek = std::chrono::milliseconds(requested_ms);
        result.playback.seek_offset = {};
        result.segment_durations = fixed_vod_durations(
            prepared.source_duration_seconds, requested_seconds, prepared.seek_segment_seconds);
    }
    return result;
}

std::string hls_codec_string(std::string_view codec, const MediaStreamInfo* stream,
                             bool transcoded) {
    if (transcoded) {
        // libx264 output: High profile; level 4.1 covers up to 1080p30/720p60.
        if (codec == "h264")
            return "avc1.640029";
        if (codec == "aac")
            return "mp4a.40.2";
    }
    if (codec == "h264") {
        // avc1.PPCCLL: profile_idc, constraint flags, level_idc, in hex.
        std::string profile = "64", constraints = "00";
        if (stream) {
            if (stream->profile.find("Baseline") != std::string::npos) {
                profile = "42";
                constraints = "C0";
            } else if (stream->profile.find("Main") != std::string::npos) {
                profile = "4D";
                constraints = "40";
            } else if (stream->profile.find("High 10") != std::string::npos)
                profile = "6E";
            else if (stream->profile.find("High 4:2:2") != std::string::npos)
                profile = "7A";
        }
        const int level = std::clamp(stream && stream->level > 0 ? stream->level : 41, 0, 255);
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%02X", static_cast<unsigned>(level));
        return "avc1." + profile + constraints + buffer;
    }
    if (codec == "hevc") {
        // hvc1.P.C.Lxxx.B0: general_profile_idc, compatibility flags, tier + level.
        // Main = 1 (flags 6), Main 10 = 2 (flags 4).
        const bool main10 =
            stream && (stream->bit_depth > 8 || stream->profile.find("10") != std::string::npos);
        const int level = stream && stream->level > 0 ? stream->level : 153;
        return std::string("hvc1.") + (main10 ? "2.4" : "1.6") + ".L" + std::to_string(level) +
               ".B0";
    }
    if (codec == "av1")
        return "av01.0.08M.08";
    if (codec == "aac")
        return "mp4a.40.2";
    if (codec == "ac3")
        return "ac-3";
    if (codec == "eac3")
        return "ec-3";
    if (codec == "mp3")
        return "mp4a.40.34";
    if (codec == "opus")
        return "opus";
    if (codec == "flac")
        return "flac";
    return std::string(codec);
}

std::string hls_variant_stream_inf(const PlaybackPlan& plan, const MediaStreamInfo* video,
                                   const MediaStreamInfo* audio, uint64_t source_bitrate) {
    std::string codecs;
    if (plan.video != MediaTransform::omit)
        codecs = hls_codec_string(plan.video_codec, video, plan.video == MediaTransform::transcode);
    if (plan.audio != MediaTransform::omit) {
        if (!codecs.empty())
            codecs += ',';
        codecs +=
            hls_codec_string(plan.audio_codec, audio, plan.audio == MediaTransform::transcode);
    }
    int width = video ? video->width : 0;
    int height = video ? video->height : 0;
    if (plan.video == MediaTransform::transcode && plan.target_height && video &&
        video->height > 0 && *plan.target_height < video->height) {
        height = *plan.target_height;
        width = std::max(2, static_cast<int>(std::llround(static_cast<double>(video->width) *
                                                          static_cast<double>(height) /
                                                          static_cast<double>(video->height))) &
                                ~1);
    }
    uint64_t bandwidth = source_bitrate;
    if (plan.video == MediaTransform::transcode) {
        bandwidth = plan.target_video_bitrate ? *plan.target_video_bitrate + 192000
                                              : (height >= 1080  ? 8000000
                                                 : height >= 720 ? 5000000
                                                                 : 2500000);
    }
    if (!bandwidth)
        bandwidth = 8000000;
    std::string out =
        "#EXT-X-STREAM-INF:BANDWIDTH=" + std::to_string(bandwidth) + ",CODECS=\"" + codecs + "\"";
    if (width > 0 && height > 0)
        out += ",RESOLUTION=" + std::to_string(width) + "x" + std::to_string(height);
    return out;
}

const char* media_container_name(MediaContainer container) noexcept {
    return container == MediaContainer::mpegts ? "mpegts" : "fmp4";
}

// AAC's standard configurations (1-6 and 8 channels) put the surround pair at
// the back. Any other layout (commonly 5.1(side), as E-AC-3 decodes) makes the
// encoder write a Program Config Element with channelConfiguration 0, which
// Chrome's MP4 parser refuses, failing the whole title in Chromium. The
// resampler maps channels into the standard layout, so only the surround
// labelling moves. Seven channels have no standard configuration: 7.1
// carries them with the eighth silent.
const char* aac_standard_channel_layout(int channels) noexcept {
    switch (channels) {
    case 1:
        return "mono";
    case 2:
        return "stereo";
    case 3:
        return "3.0";
    case 4:
        return "4.0";
    case 5:
        return "5.0";
    case 6:
        return "5.1";
    case 7:
        return "7.1";
    default:
        break;
    }
    return channels >= 8 ? "7.1" : "stereo";
}

std::string playback_mode_name(PlaybackMode mode) {
    switch (mode) {
    case PlaybackMode::direct:
        return "direct";
    case PlaybackMode::remux:
        return "remux";
    case PlaybackMode::transcode:
        return "transcode";
    }
    return "unknown";
}

std::string_view media_failure_name(MediaFailure failure) noexcept {
    switch (failure) {
    case MediaFailure::unreadable:
        return "source_unreadable";
    case MediaFailure::unsupported:
        return "source_unsupported";
    case MediaFailure::timed_out:
        return "source_read_timed_out";
    case MediaFailure::unusable_keyframe_index:
        return "unusable_keyframe_index";
    }
    return "source_unreadable";
}

FailureAxes media_failure_axes(MediaFailure failure) noexcept {
    FailureAxes axes;
    // No other instruction to this node can succeed.
    axes.alternative_may_succeed = false;
    // One title's failure says nothing about the node's fitness for other work.
    axes.node_healthy = true;
    switch (failure) {
    case MediaFailure::unsupported:
        // Every node holds the same bytes.
        axes.scope = FailureScope::content;
        break;
    case MediaFailure::unreadable:
    case MediaFailure::timed_out:
        // This node's view of the bytes; another node may read them fine.
        axes.scope = FailureScope::node;
        break;
    case MediaFailure::unusable_keyframe_index:
        // The same index on every node; a video transcode plays it.
        axes.scope = FailureScope::request;
        axes.alternative_may_succeed = true;
        break;
    }
    return axes;
}

std::string media_stream_type_name(MediaStreamType type) {
    switch (type) {
    case MediaStreamType::video:
        return "video";
    case MediaStreamType::audio:
        return "audio";
    case MediaStreamType::subtitle:
        return "subtitle";
    case MediaStreamType::other:
        return "other";
    }
    return "other";
}

namespace {
MediaEngineFactory g_media_engine_factory = nullptr;
}

void set_media_engine_factory(MediaEngineFactory factory) {
    g_media_engine_factory = factory;
}

std::unique_ptr<MediaEngine> make_libav_media_engine(const StreamingConfig& config) {
    return g_media_engine_factory ? g_media_engine_factory(config) : nullptr;
}

} // namespace macha
