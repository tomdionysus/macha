// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/V timeline checks against the real libav transcode pipeline, over a
// deterministic source longer than 90 seconds with non-zero starts, audio
// priming and a seek. From the fragments actually published it measures where
// each stream starts, how much media each carries, and whether they stay
// together. It cannot measure pitch. The same generated sources drive the
// remux (stream copy) path and WebVTT extraction from a SubRip stream.

#include "test_backend_support.hpp"

#include "media/fingerprint_alignment.hpp"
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

constexpr int kWidth = 160;
constexpr int kHeight = 90;
constexpr int kFrameRate = 25;
constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;

// Long, because drift is a rate: a short case cannot tell rounding from a defect.
constexpr double kSourceSeconds = 100.0;

// Audio starts after video, as is ordinary; the offset must be applied exactly once.
constexpr double kAudioStartSeconds = 0.05;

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

void require_av(int rc, const char* what) {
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
    // AC-3 rather than AAC.
    bool ac3{};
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

void write_audio_chunk(AVFormatContext* out, AVStream* stream, AudioRechunker& rechunk,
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

void put_le(Bytes& bytes, size_t at, uint32_t value, int width) {
    if (at + static_cast<size_t>(width) > bytes.size())
        throw std::runtime_error("AVI header field past the end");
    for (int i = 0; i < width; ++i)
        bytes[at + static_cast<size_t>(i)] = static_cast<uint8_t>(value >> (8 * i));
}

// The avi muxer times AC-3 by frame and writes nBlockAlign 3840; a byte-timed
// CBR AVI (as VirtualDub writes one) has scale 1, rate = bytes per second and
// nBlockAlign 1, so each chunk's time is its byte offset.
void make_audio_byte_timed(Bytes& avi, int64_t bytes_per_second) {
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

void write_cue(AVFormatContext* out, AVStream* stream, const SubtitleCue& cue) {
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
void drain_encoder(AVFormatContext* out, AVCodecContext* enc, AVStream* stream, AVFrame* frame,
                   bool interleave = true, AudioRechunker* rechunk = nullptr) {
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

Synthesized synthesize_source(const std::filesystem::path& path, const char* muxer = "matroska",
                              const SourceShape& shape = {}) {
    // mpeg4: in every ordinary build, and fast; the source codec is not under test.
    const auto* video_codec = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
    const auto* audio_codec = avcodec_find_encoder(shape.ac3 ? AV_CODEC_ID_AC3 : AV_CODEC_ID_AAC);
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

    AVStream* video_stream = avformat_new_stream(out, nullptr);
    AVStream* audio_stream = avformat_new_stream(out, nullptr);
    if (!video_stream || !audio_stream)
        throw std::runtime_error("allocate source streams");
    require_av(avcodec_parameters_from_context(video_stream->codecpar, video.ctx),
               "copy source video parameters");
    require_av(avcodec_parameters_from_context(audio_stream->codecpar, audio.ctx),
               "copy source audio parameters");
    video_stream->time_base = video.ctx->time_base;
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
    const int64_t total_audio_samples = static_cast<int64_t>(shape.seconds * kSampleRate);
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
    // The lagging audio's tail.
    while (lag_samples > 0 && audio_sample < total_audio_samples) {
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
    drain_encoder(out, video.ctx, video_stream, nullptr, interleave);
    drain_encoder(out, audio.ctx, audio_stream, nullptr, interleave, rechunk_audio);
    // Cues past the end of the A/V media.
    while (subtitle_stream && next_cue < shape.cues.size())
        write_cue(out, subtitle_stream, shape.cues[next_cue++]);
    require_av(av_write_trailer(out), "write source trailer");
    avio_closep(&out->pb);

    Synthesized result;
    result.duration_seconds = shape.seconds;
    result.video_stream = video_stream->index;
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

int read_packet(void* opaque, uint8_t* buffer, int size) {
    auto* cursor = static_cast<ReadCursor*>(opaque);
    if (cursor->offset >= cursor->bytes->size())
        return AVERROR_EOF;
    const auto available = cursor->bytes->size() - cursor->offset;
    const auto n = std::min(static_cast<size_t>(size), available);
    std::memcpy(buffer, cursor->bytes->data() + cursor->offset, n);
    cursor->offset += n;
    return static_cast<int>(n);
}

int64_t seek_packet(void* opaque, int64_t offset, int whence) {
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

Timeline measure(const Bytes& fragmented_mp4) {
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
std::map<uint32_t, uint64_t> fragment_decode_times(const Bytes& fragment) {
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

std::string fragment_name(size_t index) {
    std::ostringstream name;
    name << "segment-" << std::setfill('0') << std::setw(6) << index << ".m4s";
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
// index, consumed in order until the store stops producing.
RemuxRun remux(MediaEngine& engine, const Synthesized& synthesized,
               const std::filesystem::path& spill, std::chrono::milliseconds segment_duration) {
    const auto source = memory_source(synthesized, "remux");
    const auto probe = engine.probe(source, std::chrono::milliseconds{30000});

    PlaybackPlan plan;
    plan.mode = PlaybackMode::remux;
    plan.container = MediaContainer::fmp4;
    plan.video_stream = synthesized.video_stream;
    plan.audio_stream = synthesized.audio_stream;
    plan.subtitle_stream = -1;
    plan.video = MediaTransform::copy;
    plan.audio = MediaTransform::copy;
    plan.video_codec = "mpeg4";
    plan.audio_codec = "aac";

    auto vod = engine.prepare_hls_vod(source, plan, probe.duration_seconds, segment_duration, false,
                                      std::chrono::milliseconds{60000});
    REQUIRE(!vod.segment_durations.empty());
    // Still a copy: the planner used the keyframe index rather than refusing it.
    REQUIRE(vod.playback.video == MediaTransform::copy);
    REQUIRE(vod.playback.audio == MediaTransform::copy);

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
    const auto init = store->object("init.mp4");
    REQUIRE(init.has_value());
    run.init = *init;
    for (size_t i = 0; i <= run.planned.size(); ++i) {
        session->note_segment_requested(i);
        auto fragment = store->wait_object(fragment_name(i), std::chrono::milliseconds{60000});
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

namespace {

// A mono 16-bit WAV of `samples` at `rate`.
Bytes wav_bytes(const std::vector<int16_t>& samples, uint32_t rate) {
    Bytes out;
    const auto put = [&](uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    };
    const auto data_bytes = static_cast<uint32_t>(samples.size() * 2);
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    put(36 + data_bytes, 4);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put(16, 4);
    put(1, 2); // PCM
    put(1, 2); // mono
    put(rate, 4);
    put(rate * 2, 4);
    put(2, 2);
    put(16, 2);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    put(data_bytes, 4);
    for (const auto sample : samples)
        put(static_cast<uint16_t>(sample), 2);
    return out;
}

// A run of notes, a quarter second each, chosen by `seed`: audio whose chroma
// changes as music does, the same every time for the same seed.
std::vector<int16_t> notes(uint64_t seed, double seconds, uint32_t rate) {
    std::vector<int16_t> out;
    const auto note_samples = static_cast<size_t>(rate / 4);
    const auto count = static_cast<size_t>(seconds * 4);
    for (size_t n = 0; n < count; ++n) {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        const double frequency = 220.0 * std::pow(2.0, static_cast<double>(seed % 24) / 12.0);
        for (size_t i = 0; i < note_samples; ++i) {
            const double t = static_cast<double>(i) / rate;
            const double v = 0.4 * std::sin(2 * M_PI * frequency * t) +
                             0.2 * std::sin(2 * M_PI * frequency * 1.5 * t);
            out.push_back(static_cast<int16_t>(v * 32767 * 0.8));
        }
    }
    return out;
}

} // namespace

MACHA_HEAVY_TEST("transcode_timeline", test_episodes_sharing_an_intro_fingerprint_to_it) {
    // Episodes of a season whose cold opens differ in length before the same 20 s
    // intro: each one's fingerprint finds the intro where it lies, within a
    // second, and a little short of its length (the words at its edges depend on
    // the audio around it); an episode without it finds nothing.
    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);
    constexpr uint32_t rate = 22050;
    const auto intro = notes(0x1234567, 20.0, rate);
    const std::vector<double> cold_opens{5.0, 0.0, 12.0, 30.0};
    std::vector<Bytes> clips;
    for (size_t e = 0; e < cold_opens.size(); ++e) {
        auto samples = notes(0xabc0 + e, cold_opens[e], rate);
        samples.insert(samples.end(), intro.begin(), intro.end());
        const auto tail = notes(0xdef0 + e, 40.0, rate);
        samples.insert(samples.end(), tail.begin(), tail.end());
        clips.push_back(wav_bytes(samples, rate));
    }
    clips.push_back(wav_bytes(notes(0x777, 90.0, rate), rate));

    std::vector<AudioFingerprint> season;
    double item_ms = 0;
    for (size_t e = 0; e < clips.size(); ++e) {
        Synthesized clip;
        clip.bytes = clips[e];
        auto source = memory_source(clip, "macha:fingerprint-" + std::to_string(e));
        source.logical_path = "/TV/Show/Season 01/Show S01E0" + std::to_string(e + 1) + ".wav";
        const auto fingerprint = engine->audio_fingerprint(source, 0, 600'000);
        if (!fingerprint) {
            std::cout << "skipped: this build has no Chromaprint\n";
            return;
        }
        CHECK(fingerprint->start_ms == 0);
        item_ms = fingerprint->item_ms;
        season.push_back(fingerprint->words);
    }
    REQUIRE(item_ms > 100.0);
    REQUIRE(item_ms < 150.0);
    const auto min_items = static_cast<size_t>(15'000 / item_ms);
    const auto ranges = season_shared_ranges(season, min_items);
    for (size_t e = 0; e < cold_opens.size(); ++e) {
        REQUIRE(ranges[e].has_value());
        const double start_s = ranges[e]->start * item_ms / 1000.0;
        const double length_s = ranges[e]->length * item_ms / 1000.0;
        std::cout << "episode " << e + 1 << ": intro at " << start_s << " s for " << length_s
                  << " s (cold open " << cold_opens[e] << " s)\n";
        CHECK(std::fabs(start_s - cold_opens[e]) <= 1.0);
        CHECK(std::fabs(length_s - 20.0) <= 2.0);
    }
    CHECK(!ranges[4].has_value());

    // A window later in a file starts where its first fed audio lay.
    Synthesized later;
    later.bytes = clips[3];
    const auto window =
        engine->audio_fingerprint(memory_source(later, "macha:fingerprint-window"), 30'000, 20'000);
    REQUIRE(window.has_value());
    CHECK(std::llabs(window->start_ms - 30'000) <= 100);
    // Chromaprint's filters span several items, so a window yields a little less
    // than its length in words.
    const double covered_ms = static_cast<double>(window->words.size()) * window->item_ms;
    std::cout << "a 20 s window: " << window->words.size() << " words, " << covered_ms << " ms\n";
    CHECK(covered_ms >= 16'000.0);
    CHECK(covered_ms <= 20'200.0);
}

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
           test_a_remux_boundary_before_every_stream_has_started_carries_its_length_forward) {
    // Audio begins 2.5 s in, after the planned boundaries at 1 s and 2 s. A cut
    // there finds nothing the muxer can fragment yet, so the boundary passes
    // without a fragment and its length is carried into a later one. The
    // generation still ends clean, carries all the media, and publishes the
    // plan's length exactly once: no planned second lost, none counted twice.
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
    REQUIRE(run.planned.size() >= 10);
    REQUIRE(!run.fragments.empty());
    // A boundary passed without a fragment.
    CHECK(run.fragments.size() < run.planned.size());

    // The first fragment holds the media of more than its own planned entry.
    const auto first = measure(joined(run.init, run.fragments.front()));
    REQUIRE(first.video.present);
    CHECK(first.video.first_seconds < 0.002);
    CHECK(first.video.end_seconds > run.planned.front() + 0.5);

    const auto whole = measure(run.whole());
    REQUIRE(whole.video.present);
    REQUIRE(whole.audio.present);
    CHECK(whole.video.span_seconds() > shape.seconds - 0.5);
    // Late, less the AAC priming frame, but not shifted to zero.
    CHECK(whole.audio.first_seconds > shape.audio_start_seconds - 0.1);

    CHECK(std::llabs(static_cast<int64_t>(run.state.produced_media_ms) -
                     std::llround(run.planned_seconds() * 1000.0)) <= 2);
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
