// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Deterministic media made by libav for tests, and what libav reads back from
// fragmented MP4.

#include "types.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
}

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace macha::test_support {

constexpr int kWidth = 160;
constexpr int kHeight = 90;
constexpr int kFrameRate = 25;
constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;

// Long, because drift is a rate: a short case cannot tell rounding from a defect.
constexpr double kSourceSeconds = 100.0;

// Audio starts after video, as is ordinary; the offset must be applied exactly once.
constexpr double kAudioStartSeconds = 0.05;

inline void require_av(int rc, const char* what) {
    if (rc < 0) {
        char message[AV_ERROR_MAX_STRING_SIZE] = {};
        av_strerror(rc, message, sizeof(message));
        throw std::runtime_error(std::string(what) + ": " + message);
    }
}

// A deterministic source, generated rather than committed as a fixture.

struct Synthesized {
    Bytes bytes;
    double duration_seconds{};
    int video_stream{-1};
    int audio_stream{-1};
    int subtitle_stream{-1};
};

struct SubtitleCue {
    int64_t start_ms{};
    int64_t duration_ms{};
    std::string text;
};

// What to generate. Cues, in start order, add a SubRip stream after audio.
struct SourceShape {
    double seconds{kSourceSeconds};
    double audio_start_seconds{kAudioStartSeconds};
    std::vector<SubtitleCue> cues;
    // Keyframe times, in order, instead of one a second: irregular GOPs, some
    // longer than the segment target, as real encodes have.
    std::vector<double> keyframe_seconds;
    // B-frames reorder decode against presentation, so the packet before a
    // keyframe in decode order belongs to the previous GOP.
    int b_frames{};
    // Audio stored this far behind the video it accompanies, as many real files
    // do; written without interleaving so the file keeps that order.
    double audio_lag_seconds{};
    // Audio that goes on this long after the last picture.
    double audio_past_picture_seconds{};
    // AC-3 or MP3 rather than AAC.
    bool ac3{};
    bool mp3{};
    // H.264 or MPEG-2 rather than MPEG-4 part 2.
    bool h264{};
    bool mpeg2{};
    bool sound_alone{};
    // Audio written as fixed-size chunks that ignore frame boundaries, timed by byte
    // as a CBR AVI is, so a seek lands mid-frame. For the avi muxer only.
    int audio_chunk_bytes{};
};

// Re-cuts encoded audio into fixed-size packets, timed by byte position.
struct AudioRechunker {
    int chunk_bytes{};
    int64_t bytes_per_second{};
    Bytes pending;
    int64_t written{};
};

inline void write_audio_chunk(AVFormatContext* out, AVStream* stream, AudioRechunker& rechunk,
                              size_t size) {
    AVPacket* packet = av_packet_alloc();
    if (!packet)
        throw std::runtime_error("allocate audio chunk");
    const std::unique_ptr<AVPacket, void (*)(AVPacket*)> guard(
        packet, [](AVPacket* p) { av_packet_free(&p); });
    require_av(av_new_packet(packet, static_cast<int>(size)), "allocate audio chunk payload");
    std::memcpy(packet->data, rechunk.pending.data(), size);
    rechunk.pending.erase(rechunk.pending.begin(),
                          rechunk.pending.begin() + static_cast<std::ptrdiff_t>(size));
    packet->stream_index = stream->index;
    const AVRational byte_time{1, static_cast<int>(rechunk.bytes_per_second)};
    packet->pts = av_rescale_q(rechunk.written, byte_time, stream->time_base);
    packet->dts = packet->pts;
    packet->flags |= AV_PKT_FLAG_KEY;
    rechunk.written += static_cast<int64_t>(size);
    require_av(av_interleaved_write_frame(out, packet), "write audio chunk");
}

inline void put_le(Bytes& bytes, size_t at, uint32_t value, int width) {
    if (at + static_cast<size_t>(width) > bytes.size())
        throw std::runtime_error("AVI header field past the end");
    for (int i = 0; i < width; ++i)
        bytes[at + static_cast<size_t>(i)] = static_cast<uint8_t>(value >> (8 * i));
}

// The avi muxer times AC-3 by frame and writes nBlockAlign 3840; a byte-timed
// CBR AVI (as VirtualDub writes one) has scale 1, rate = bytes per second and
// nBlockAlign 1, so each chunk's time is its byte offset.
inline void make_audio_byte_timed(Bytes& avi, int64_t bytes_per_second) {
    // The audio stream header's body starts with its fccType, "auds".
    static constexpr std::string_view kAudioType{"auds"};
    const auto strh = std::search(avi.begin(), avi.end(), kAudioType.begin(), kAudioType.end(),
                                  [](uint8_t b, char c) { return b == static_cast<uint8_t>(c); });
    if (strh == avi.end())
        throw std::runtime_error("no audio stream header in the AVI");
    // dwScale at +20 of the body, dwRate at +24.
    const auto body = static_cast<size_t>(strh - avi.begin());
    put_le(avi, body + 20, 1, 4);
    put_le(avi, body + 24, static_cast<uint32_t>(bytes_per_second), 4);
    static constexpr std::string_view kFormat{"strf"};
    const auto strf = std::search(strh, avi.end(), kFormat.begin(), kFormat.end(),
                                  [](uint8_t b, char c) { return b == static_cast<uint8_t>(c); });
    if (strf == avi.end())
        throw std::runtime_error("no audio stream format in the AVI");
    // WAVEFORMATEX: nBlockAlign at +12 of the chunk body.
    put_le(avi, static_cast<size_t>(strf - avi.begin()) + 8 + 12, 1, 2);
}

inline void write_cue(AVFormatContext* out, AVStream* stream, const SubtitleCue& cue) {
    AVPacket* packet = av_packet_alloc();
    if (!packet)
        throw std::runtime_error("allocate subtitle packet");
    const std::unique_ptr<AVPacket, void (*)(AVPacket*)> guard(
        packet, [](AVPacket* p) { av_packet_free(&p); });
    require_av(av_new_packet(packet, static_cast<int>(cue.text.size())),
               "allocate subtitle payload");
    std::memcpy(packet->data, cue.text.data(), cue.text.size());
    packet->stream_index = stream->index;
    packet->pts = av_rescale_q(cue.start_ms, AVRational{1, 1000}, stream->time_base);
    packet->dts = packet->pts;
    packet->duration = av_rescale_q(cue.duration_ms, AVRational{1, 1000}, stream->time_base);
    packet->flags |= AV_PKT_FLAG_KEY;
    require_av(av_interleaved_write_frame(out, packet), "write subtitle packet");
}

struct EncoderContext {
    AVCodecContext* ctx{};
    ~EncoderContext() {
        avcodec_free_context(&ctx);
    }
};

// Drains one encoder into the muxer; a null frame flushes what it still holds
// (for AAC, the priming tail).
inline void drain_encoder(AVFormatContext* out, AVCodecContext* enc, AVStream* stream,
                          AVFrame* frame, bool interleave = true,
                          AudioRechunker* rechunk = nullptr) {
    require_av(avcodec_send_frame(enc, frame), "send frame to source encoder");
    AVPacket* packet = av_packet_alloc();
    if (!packet)
        throw std::runtime_error("allocate source packet");
    while (true) {
        const int rc = avcodec_receive_packet(enc, packet);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
            break;
        if (rc < 0) {
            av_packet_free(&packet);
            require_av(rc, "receive source packet");
        }
        if (rechunk) {
            rechunk->pending.insert(rechunk->pending.end(), packet->data,
                                    packet->data + packet->size);
            av_packet_unref(packet);
            while (rechunk->pending.size() >= static_cast<size_t>(rechunk->chunk_bytes))
                write_audio_chunk(out, stream, *rechunk, static_cast<size_t>(rechunk->chunk_bytes));
            continue;
        }
        packet->stream_index = stream->index;
        av_packet_rescale_ts(packet, enc->time_base, stream->time_base);
        // av_interleaved_write_frame takes the packet's reference, av_write_frame
        // does not; unreferencing a blank packet is a no-op.
        const int written =
            interleave ? av_interleaved_write_frame(out, packet) : av_write_frame(out, packet);
        av_packet_unref(packet);
        if (written < 0) {
            av_packet_free(&packet);
            require_av(written, "write source packet");
        }
    }
    av_packet_free(&packet);
    if (rechunk && !frame && !rechunk->pending.empty())
        write_audio_chunk(out, stream, *rechunk, rechunk->pending.size());
}

inline Synthesized synthesize_source(const std::filesystem::path& path,
                                     const char* muxer = "matroska",
                                     const SourceShape& shape = {}) {
    // mpeg4: in every ordinary build, and fast, for tests the source codec is nothing to.
    const auto* video_codec =
        shape.h264 ? avcodec_find_encoder_by_name("libx264")
                   : avcodec_find_encoder(shape.mpeg2 ? AV_CODEC_ID_MPEG2VIDEO : AV_CODEC_ID_MPEG4);
    const auto* audio_codec = avcodec_find_encoder(shape.ac3   ? AV_CODEC_ID_AC3
                                                   : shape.mp3 ? AV_CODEC_ID_MP3
                                                               : AV_CODEC_ID_AAC);
    if (!video_codec || !audio_codec)
        throw std::runtime_error("source encoders unavailable");

    AVFormatContext* out = nullptr;
    require_av(avformat_alloc_output_context2(&out, nullptr, muxer, path.c_str()),
               "allocate source container");
    const std::unique_ptr<AVFormatContext, void (*)(AVFormatContext*)> out_guard(
        out, [](AVFormatContext* c) {
            if (c && c->pb)
                avio_closep(&c->pb);
            avformat_free_context(c);
        });

    EncoderContext video;
    video.ctx = avcodec_alloc_context3(video_codec);
    if (!video.ctx)
        throw std::runtime_error("allocate source video encoder");
    video.ctx->width = kWidth;
    video.ctx->height = kHeight;
    video.ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    video.ctx->time_base = AVRational{1, kFrameRate};
    video.ctx->framerate = AVRational{kFrameRate, 1};
    // A keyframe every second, so a seek can land past the start, unless the
    // shape names its own keyframes.
    video.ctx->gop_size = shape.keyframe_seconds.empty() ? kFrameRate : kFrameRate * 600;
    video.ctx->max_b_frames = shape.b_frames;
    video.ctx->bit_rate = 200000;
    if (out->oformat->flags & AVFMT_GLOBALHEADER)
        video.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (shape.h264) {
        require_av(av_opt_set(video.ctx->priv_data, "preset", "veryfast", 0), "set the preset");
        require_av(av_opt_set(video.ctx->priv_data, "forced-idr", "1", 0), "force IDR frames");
        // Otherwise a change of scene adds a keyframe and moves those after it.
        require_av(av_opt_set(video.ctx->priv_data, "x264-params", "scenecut=0", 0),
                   "keep keyframes where the shape puts them");
    }
    require_av(avcodec_open2(video.ctx, video_codec, nullptr), "open source video encoder");

    EncoderContext audio;
    audio.ctx = avcodec_alloc_context3(audio_codec);
    if (!audio.ctx)
        throw std::runtime_error("allocate source audio encoder");
    audio.ctx->sample_rate = kSampleRate;
    audio.ctx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    audio.ctx->time_base = AVRational{1, kSampleRate};
    audio.ctx->bit_rate = 128000;
    require_av(av_channel_layout_from_string(&audio.ctx->ch_layout, "stereo"),
               "set source audio layout");
    if (out->oformat->flags & AVFMT_GLOBALHEADER)
        audio.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    require_av(avcodec_open2(audio.ctx, audio_codec, nullptr), "open source audio encoder");

    AVStream* video_stream = shape.sound_alone ? nullptr : avformat_new_stream(out, nullptr);
    AVStream* audio_stream = avformat_new_stream(out, nullptr);
    if ((!video_stream && !shape.sound_alone) || !audio_stream)
        throw std::runtime_error("allocate source streams");
    if (video_stream) {
        require_av(avcodec_parameters_from_context(video_stream->codecpar, video.ctx),
                   "copy source video parameters");
        video_stream->time_base = video.ctx->time_base;
    }
    require_av(avcodec_parameters_from_context(audio_stream->codecpar, audio.ctx),
               "copy source audio parameters");
    audio_stream->time_base = audio.ctx->time_base;
    // Byte-timed CBR audio: one-byte samples; the stream header is patched after muxing.
    std::optional<AudioRechunker> rechunk;
    if (shape.audio_chunk_bytes > 0) {
        audio_stream->codecpar->block_align = 1;
        rechunk = AudioRechunker{shape.audio_chunk_bytes, audio.ctx->bit_rate / 8, {}, 0};
    }
    AudioRechunker* rechunk_audio = rechunk ? &*rechunk : nullptr;

    // SubRip needs no encoder: a packet's payload is the cue's text.
    AVStream* subtitle_stream = nullptr;
    if (!shape.cues.empty()) {
        subtitle_stream = avformat_new_stream(out, nullptr);
        if (!subtitle_stream)
            throw std::runtime_error("allocate source subtitle stream");
        subtitle_stream->codecpar->codec_type = AVMEDIA_TYPE_SUBTITLE;
        subtitle_stream->codecpar->codec_id = AV_CODEC_ID_SUBRIP;
        subtitle_stream->time_base = AVRational{1, 1000};
        require_av(av_dict_set(&subtitle_stream->metadata, "language", "eng", 0),
                   "set source subtitle language");
    }

    require_av(avio_open(&out->pb, path.c_str(), AVIO_FLAG_WRITE), "open source file");
    require_av(avformat_write_header(out, nullptr), "write source header");

    AVFrame* video_frame = av_frame_alloc();
    AVFrame* audio_frame = av_frame_alloc();
    if (!video_frame || !audio_frame)
        throw std::runtime_error("allocate source frames");
    const std::unique_ptr<AVFrame, void (*)(AVFrame*)> video_frame_guard(
        video_frame, [](AVFrame* f) { av_frame_free(&f); });
    const std::unique_ptr<AVFrame, void (*)(AVFrame*)> audio_frame_guard(
        audio_frame, [](AVFrame* f) { av_frame_free(&f); });

    video_frame->format = video.ctx->pix_fmt;
    video_frame->width = kWidth;
    video_frame->height = kHeight;
    require_av(av_frame_get_buffer(video_frame, 0), "allocate source video buffer");

    const int audio_frame_size = audio.ctx->frame_size > 0 ? audio.ctx->frame_size : 1024;
    audio_frame->format = audio.ctx->sample_fmt;
    audio_frame->nb_samples = audio_frame_size;
    require_av(av_channel_layout_copy(&audio_frame->ch_layout, &audio.ctx->ch_layout),
               "copy source frame layout");
    require_av(av_frame_get_buffer(audio_frame, 0), "allocate source audio buffer");

    const int64_t total_video_frames = static_cast<int64_t>(shape.seconds * kFrameRate);
    const int64_t total_audio_samples =
        static_cast<int64_t>((shape.seconds + shape.audio_past_picture_seconds) * kSampleRate);
    const int64_t audio_start_sample =
        static_cast<int64_t>(shape.audio_start_seconds * kSampleRate);

    // Cheap deterministic content: a moving luma ramp and a fixed tone, the
    // same bytes on every run and machine.
    int64_t audio_sample = 0;
    size_t next_cue = 0;
    size_t next_keyframe = 0;
    const int64_t lag_samples = static_cast<int64_t>(shape.audio_lag_seconds * kSampleRate);
    const bool interleave = lag_samples == 0;
    for (int64_t frame_index = 0; frame_index < total_video_frames; ++frame_index) {
        // Cues go in at their time, so the muxer sees every stream in order.
        const int64_t frame_ms = frame_index * 1000 / kFrameRate;
        while (subtitle_stream && next_cue < shape.cues.size() &&
               shape.cues[next_cue].start_ms <= frame_ms)
            write_cue(out, subtitle_stream, shape.cues[next_cue++]);
        require_av(av_frame_make_writable(video_frame), "make source video frame writable");
        const auto luma = static_cast<uint8_t>(frame_index & 0xff);
        for (int y = 0; y < kHeight; ++y)
            std::memset(video_frame->data[0] + y * video_frame->linesize[0],
                        static_cast<int>((luma + y) & 0xff), static_cast<size_t>(kWidth));
        for (int y = 0; y < kHeight / 2; ++y) {
            std::memset(video_frame->data[1] + y * video_frame->linesize[1], 128,
                        static_cast<size_t>(kWidth / 2));
            std::memset(video_frame->data[2] + y * video_frame->linesize[2], 128,
                        static_cast<size_t>(kWidth / 2));
        }
        video_frame->pts = frame_index;
        video_frame->pict_type = AV_PICTURE_TYPE_NONE;
        while (next_keyframe < shape.keyframe_seconds.size() &&
               std::llround(shape.keyframe_seconds[next_keyframe] * kFrameRate) <= frame_index) {
            if (std::llround(shape.keyframe_seconds[next_keyframe] * kFrameRate) == frame_index)
                video_frame->pict_type = AV_PICTURE_TYPE_I;
            ++next_keyframe;
        }
        if (video_stream)
            drain_encoder(out, video.ctx, video_stream, video_frame, interleave);

        // Keep audio just ahead of video so the interleaver never buffers a whole
        // stream, or the shape's lag behind it.
        const int64_t audio_target =
            av_rescale(frame_index + 1, kSampleRate, kFrameRate) - lag_samples;
        while (audio_sample < audio_target && audio_sample < total_audio_samples) {
            require_av(av_frame_make_writable(audio_frame), "make source audio frame writable");
            for (int channel = 0; channel < kChannels; ++channel) {
                auto* samples = reinterpret_cast<float*>(audio_frame->data[channel]);
                for (int i = 0; i < audio_frame_size; ++i) {
                    const double t = static_cast<double>(audio_sample + i) / kSampleRate;
                    samples[i] = static_cast<float>(0.25 * std::sin(2.0 * M_PI * 440.0 * t));
                }
            }
            audio_frame->pts = audio_start_sample + audio_sample;
            drain_encoder(out, audio.ctx, audio_stream, audio_frame, interleave, rechunk_audio);
            audio_sample += audio_frame_size;
        }
    }
    // The tail of audio that lags the picture or outlasts it.
    const bool audio_tail = lag_samples > 0 || shape.audio_past_picture_seconds > 0.0;
    while (audio_tail && audio_sample < total_audio_samples) {
        require_av(av_frame_make_writable(audio_frame), "make source audio frame writable");
        for (int channel = 0; channel < kChannels; ++channel) {
            auto* samples = reinterpret_cast<float*>(audio_frame->data[channel]);
            for (int i = 0; i < audio_frame_size; ++i) {
                const double t = static_cast<double>(audio_sample + i) / kSampleRate;
                samples[i] = static_cast<float>(0.25 * std::sin(2.0 * M_PI * 440.0 * t));
            }
        }
        audio_frame->pts = audio_start_sample + audio_sample;
        drain_encoder(out, audio.ctx, audio_stream, audio_frame, interleave, rechunk_audio);
        audio_sample += audio_frame_size;
    }

    // Flush both encoders; AAC still holds priming samples.
    if (video_stream)
        drain_encoder(out, video.ctx, video_stream, nullptr, interleave);
    drain_encoder(out, audio.ctx, audio_stream, nullptr, interleave, rechunk_audio);
    // Cues past the end of the A/V media.
    while (subtitle_stream && next_cue < shape.cues.size())
        write_cue(out, subtitle_stream, shape.cues[next_cue++]);
    require_av(av_write_trailer(out), "write source trailer");
    avio_closep(&out->pb);

    Synthesized result;
    result.duration_seconds = shape.seconds;
    result.video_stream = video_stream ? video_stream->index : -1;
    result.audio_stream = audio_stream->index;
    result.subtitle_stream = subtitle_stream ? subtitle_stream->index : -1;

    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("reopen synthesized source");
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    if (size <= 0)
        throw std::runtime_error("synthesized source is empty");
    result.bytes.resize(static_cast<size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(result.bytes.data()), size);
    if (!in)
        throw std::runtime_error("read synthesized source");
    if (rechunk)
        make_audio_byte_timed(result.bytes, rechunk->bytes_per_second);
    return result;
}

// Published fragments are read back through libav, not taken from the
// pipeline's own bookkeeping, which is what is under test.

struct StreamTimeline {
    bool present{};
    int64_t packets{};
    double first_seconds{};
    double last_seconds{};
    double end_seconds{}; // last presentation time plus that packet's duration
    bool first_key{};     // the first packet read is a sync sample
    // Media actually carried, start to end: the number drift moves.
    double span_seconds() const {
        return end_seconds - first_seconds;
    }
};

struct Timeline {
    StreamTimeline video;
    StreamTimeline audio;
    std::string describe() const {
        auto one = [](const char* label, const StreamTimeline& s) {
            if (!s.present)
                return std::string(label) + "=absent ";
            return std::string(label) + "={packets=" + std::to_string(s.packets) +
                   " first=" + std::to_string(s.first_seconds) +
                   " end=" + std::to_string(s.end_seconds) +
                   " span=" + std::to_string(s.span_seconds()) + "} ";
        };
        return one("video", video) + one("audio", audio);
    }
};

struct ReadCursor {
    const Bytes* bytes{};
    size_t offset{};
};

inline int read_packet(void* opaque, uint8_t* buffer, int size) {
    auto* cursor = static_cast<ReadCursor*>(opaque);
    if (cursor->offset >= cursor->bytes->size())
        return AVERROR_EOF;
    const auto available = cursor->bytes->size() - cursor->offset;
    const auto n = std::min(static_cast<size_t>(size), available);
    std::memcpy(buffer, cursor->bytes->data() + cursor->offset, n);
    cursor->offset += n;
    return static_cast<int>(n);
}

inline int64_t seek_packet(void* opaque, int64_t offset, int whence) {
    auto* cursor = static_cast<ReadCursor*>(opaque);
    const auto size = static_cast<int64_t>(cursor->bytes->size());
    if (whence == AVSEEK_SIZE)
        return size;
    int64_t target = offset;
    if (whence == SEEK_CUR)
        target = static_cast<int64_t>(cursor->offset) + offset;
    else if (whence == SEEK_END)
        target = size + offset;
    if (target < 0 || target > size)
        return AVERROR(EINVAL);
    cursor->offset = static_cast<size_t>(target);
    return target;
}

inline Timeline measure(const Bytes& fragmented_mp4) {
    ReadCursor cursor{&fragmented_mp4, 0};
    constexpr int kBufferSize = 32768;
    auto* buffer = static_cast<uint8_t*>(av_malloc(kBufferSize));
    if (!buffer)
        throw std::runtime_error("allocate demuxer buffer");
    AVIOContext* io =
        avio_alloc_context(buffer, kBufferSize, 0, &cursor, &read_packet, nullptr, &seek_packet);
    if (!io) {
        av_free(buffer);
        throw std::runtime_error("allocate demuxer io");
    }
    AVFormatContext* in = avformat_alloc_context();
    if (!in) {
        av_freep(&io->buffer);
        avio_context_free(&io);
        throw std::runtime_error("allocate demuxer");
    }
    in->pb = io;
    const std::unique_ptr<AVFormatContext, void (*)(AVFormatContext*)> guard(
        in, [](AVFormatContext* c) {
            if (c && c->pb) {
                av_freep(&c->pb->buffer);
                avio_context_free(&c->pb);
            }
            avformat_close_input(&c);
        });

    require_av(avformat_open_input(&in, nullptr, nullptr, nullptr), "open published fragments");
    require_av(avformat_find_stream_info(in, nullptr), "read published stream information");

    Timeline timeline;
    AVPacket* packet = av_packet_alloc();
    if (!packet)
        throw std::runtime_error("allocate measurement packet");
    const std::unique_ptr<AVPacket, void (*)(AVPacket*)> packet_guard(
        packet, [](AVPacket* p) { av_packet_free(&p); });

    while (av_read_frame(in, packet) >= 0) {
        const AVStream* stream = in->streams[packet->stream_index];
        StreamTimeline* target = nullptr;
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
            target = &timeline.video;
        else if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            target = &timeline.audio;
        if (!target) {
            av_packet_unref(packet);
            continue;
        }
        const auto pts = packet->pts != AV_NOPTS_VALUE ? packet->pts : packet->dts;
        if (pts == AV_NOPTS_VALUE) {
            av_packet_unref(packet);
            continue;
        }
        const double seconds = static_cast<double>(pts) * av_q2d(stream->time_base);
        const double duration =
            packet->duration > 0 ? static_cast<double>(packet->duration) * av_q2d(stream->time_base)
                                 : 0.0;
        if (!target->present) {
            target->present = true;
            target->first_seconds = seconds;
            target->last_seconds = seconds;
            target->end_seconds = seconds + duration;
            target->first_key = (packet->flags & AV_PKT_FLAG_KEY) != 0;
        }
        // Packets are not monotonic with B-frames: take the maximum, not the last.
        target->last_seconds = std::max(target->last_seconds, seconds);
        target->end_seconds = std::max(target->end_seconds, seconds + duration);
        ++target->packets;
        av_packet_unref(packet);
    }
    return timeline;
}

// Each track's tfdt (baseMediaDecodeTime) in one fMP4 fragment, by track id:
// where a player appends the fragment.
inline std::map<uint32_t, uint64_t> fragment_decode_times(const Bytes& fragment) {
    const auto be32 = [](const uint8_t* p) {
        return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | p[3];
    };
    std::map<uint32_t, uint64_t> out;
    const auto boxes = [&](const uint8_t* begin, const uint8_t* end, auto&& visit) {
        for (const auto* p = begin; end - p >= 8;) {
            const auto size = be32(p);
            if (size < 8 || size > static_cast<size_t>(end - p))
                break;
            visit(std::string(reinterpret_cast<const char*>(p + 4), 4), p + 8, p + size);
            p += size;
        }
    };
    boxes(fragment.data(), fragment.data() + fragment.size(),
          [&](const std::string& type, const uint8_t* body, const uint8_t* end) {
              if (type != "moof")
                  return;
              boxes(body, end, [&](const std::string& t, const uint8_t* traf, const uint8_t* e) {
                  if (t != "traf")
                      return;
                  uint32_t track = 0;
                  std::optional<uint64_t> time;
                  boxes(traf, e, [&](const std::string& b, const uint8_t* p, const uint8_t*) {
                      if (b == "tfhd")
                          track = be32(p + 4);
                      else if (b == "tfdt")
                          time = p[0] == 1 ? (uint64_t{be32(p + 4)} << 32) | be32(p + 8)
                                           : uint64_t{be32(p + 4)};
                  });
                  if (time)
                      out[track] = *time;
              });
          });
    return out;
}

// Whether an MPEG-TS segment can be decoded by a player that begins at it: a
// PAT, then the PMT at the PID it names, before any packet of media. Empty when
// it can; otherwise why not, with the PIDs read up to there. The SDT may come
// first: libav writes it before the PAT, and a player that reads it first loses
// nothing, as it names the service and not the streams.
inline std::string opens_with_tables(const Bytes& bytes) {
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

} // namespace macha::test_support
