// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/libav_ingest.hpp"

#include "media/libav_support.hpp"
#include "media/media_containers.hpp"
#include "media/media_timestamps.hpp"

extern "C" {
#include <libavcodec/bsf.h>
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>
}

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

namespace macha {
namespace {

using std::chrono::milliseconds;
using Why = LiveIngestEnd::Why;

constexpr const char* protocols = "http,https,tls,tcp,crypto,srt,rtmp,rtmps";
constexpr const char* containers = "hls,mpegts,mov,flv,aac,mp3";
constexpr const char* decoders = "h264,hevc,av1,libdav1d,aac,ac3,eac3,opus,libopus";

// A clock may step back this far, as badly made streams do, and be mended.
constexpr int64_t mendable_us = 1'000'000;

struct Unusable : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Lost : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// When libav must give up waiting for the network.
struct Watch {
    const std::stop_token& stop;
    const TimeSource& time;
    Clock::time_point deadline;
    int (*open)(AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**){};

    bool late() const {
        return time.now() >= deadline;
    }
    static int interrupted(void* opaque) {
        const auto& watch = *static_cast<const Watch*>(opaque);
        return watch.stop.stop_requested() || watch.late() ? 1 : 0;
    }
};

// Every connection of a stream is opened here. The HLS demuxer does not pass
// tls_verify on to those it opens for playlists, segments and keys.
int open_verified(AVFormatContext* format, AVIOContext** io, const char* url, int flags,
                  AVDictionary** options) {
    AvDictionaryOwner own;
    auto** used = options ? options : own.put();
    if (const int rc = av_dict_set(used, "tls_verify", "1", 0); rc < 0)
        return rc;
    return static_cast<const Watch*>(format->opaque)->open(format, io, url, flags, used);
}

class Input {
  public:
    Input(const LiveStream& stream, Watch& watch) : format_(avformat_alloc_context()) {
        if (!format_)
            throw std::bad_alloc();
        format_->interrupt_callback = {&Watch::interrupted, &watch};
        format_->opaque = &watch;
        watch.open = std::exchange(format_->io_open, &open_verified);

        AvDictionaryOwner options;
        const auto set = [&](const char* name, const char* value) {
            if (av_dict_set(options.put(), name, value, 0) < 0)
                throw std::bad_alloc();
        };
        std::string headers;
        for (const auto& [name, value] : stream.headers) {
            if ((name + value).find_first_of("\r\n") != std::string::npos)
                throw Unusable("a header of the stream holds a line break");
            headers += name + ": " + value + "\r\n";
        }
        try {
            set("protocol_whitelist", protocols);
            set("format_whitelist", containers);
            set("codec_whitelist", decoders);
            if (!headers.empty())
                set("headers", headers.c_str());
        } catch (...) {
            avformat_close_input(&format_);
            throw;
        }
        // It frees and clears `format_` when it fails.
        const int rc = avformat_open_input(&format_, stream.url.c_str(), nullptr, options.put());
        if (rc == AVERROR(EINVAL) || rc == AVERROR_PROTOCOL_NOT_FOUND)
            throw Unusable("its address or container is of a kind that is not read");
        if (rc < 0)
            throw Lost("it could not be opened: " + av_error(rc));
    }
    ~Input() {
        avformat_close_input(&format_);
    }
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    AVFormatContext* get() const {
        return format_;
    }

  private:
    AVFormatContext* format_;
};

struct AvFilterDeleter {
    void operator()(AVBSFContext* value) const noexcept {
        av_bsf_free(&value);
    }
};
using AvFilterOwner = std::unique_ptr<AVBSFContext, AvFilterDeleter>;

// Broadcast AAC has a header on every frame, which MP4 does not take. The muxer
// adds this filter itself, but not with delay_moov. It leaves other AAC as it is.
AvFilterOwner aac_filter(const AVStream* from) {
    if (from->codecpar->codec_id != AV_CODEC_ID_AAC)
        return nullptr;
    const auto* kind = av_bsf_get_by_name("aac_adtstoasc");
    if (!kind)
        throw std::runtime_error("libav has no aac_adtstoasc filter");
    AVBSFContext* raw = nullptr;
    av_require(av_bsf_alloc(kind, &raw), "create the AAC filter");
    AvFilterOwner filter(raw);
    av_require(avcodec_parameters_copy(filter->par_in, from->codecpar), "copy AAC parameters");
    filter->time_base_in = from->time_base;
    av_require(av_bsf_init(filter.get()), "start the AAC filter");
    return filter;
}

struct Track {
    AVStream* from{};
    AVStream* to{};
    AvFilterOwner filter;
    std::optional<int64_t> last_us;
    MediaTimestampRepairState timestamps;
};

bool copied(const AVStream* stream) {
    const auto* codec = stream->codecpar;
    const std::string_view name = avcodec_get_name(codec->codec_id);
    if (codec->codec_type == AVMEDIA_TYPE_VIDEO)
        return codec->width > 0 && codec->height > 0 && fmp4_video_copy_supported(name);
    return codec->codec_type == AVMEDIA_TYPE_AUDIO && codec->sample_rate > 0 &&
           fmp4_audio_copy_supported(name);
}

// The best sound that goes with `video`, or of the whole stream without one.
// Null, and a warning, if there is sound but none that can be copied.
AVStream* choose_audio(AVFormatContext* in, const AVStream* video, Logger& logger) {
    const int best =
        av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, video ? video->index : -1, nullptr, 0);
    if (best < 0)
        return nullptr;
    if (copied(in->streams[best]))
        return in->streams[best];
    const auto* program = video ? av_find_program_from_stream(in, nullptr, video->index) : nullptr;
    const unsigned count = program ? program->nb_stream_indexes : in->nb_streams;
    for (unsigned i = 0; i < count; ++i) {
        auto* stream = in->streams[program ? program->stream_index[i] : i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && copied(stream))
            return stream;
    }
    logger.warn(std::string("a live stream's sound is left out: ") +
                avcodec_get_name(in->streams[best]->codecpar->codec_id) + " cannot be copied");
    return nullptr;
}

// An fMP4 muxer that writes into memory.
class Output {
  public:
    Output() {
        AVFormatContext* raw = nullptr;
        av_require(avformat_alloc_output_context2(&raw, nullptr, "mp4", nullptr),
                   "create the fragmented MP4 muxer");
        format_.reset(raw);
        constexpr int size = 64 * 1024;
        auto* buffer = static_cast<uint8_t*>(av_malloc(size));
        if (!buffer)
            throw std::bad_alloc();
        io_ = avio_alloc_context(buffer, size, 1, this, nullptr, &Output::write, nullptr);
        if (!io_) {
            av_free(buffer);
            throw std::bad_alloc();
        }
        format_->pb = io_;
        format_->flags |= AVFMT_FLAG_CUSTOM_IO;
        // Every track is timed from the same origin, so none is ever shifted.
        format_->avoid_negative_ts = 0;
    }
    ~Output() {
        format_.reset();
        av_freep(static_cast<void*>(&io_->buffer));
        avio_context_free(&io_);
    }
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    AVStream* add(const AVStream* from) {
        auto* to = avformat_new_stream(format_.get(), nullptr);
        if (!to)
            throw std::bad_alloc();
        av_require(avcodec_parameters_copy(to->codecpar, from->codecpar), "copy stream parameters");
        to->codecpar->codec_tag =
            from->codecpar->codec_id == AV_CODEC_ID_HEVC ? MKTAG('h', 'v', 'c', '1') : 0;
        to->time_base = from->time_base;
        to->sample_aspect_ratio = from->sample_aspect_ratio;
        return to;
    }

    void start() {
        AvDictionaryOwner options;
        // delay_moov: some init segments can only be written from a packet.
        // frag_discont and no edit list: a fragment says its own time, and the
        // tracks need no edit list to agree.
        av_require(av_dict_set(options.put(), "movflags",
                               "frag_custom+empty_moov+default_base_moof+negative_cts_offsets+"
                               "delay_moov+frag_discont",
                               0),
                   "set fragmented MP4 options");
        av_require(av_dict_set(options.put(), "use_editlist", "0", 0),
                   "set fragmented MP4 options");
        if (const int rc = avformat_write_header(format_.get(), options.put()); rc < 0)
            throw Unusable("it cannot be put in MP4: " + av_error(rc));
    }

    void write(AVPacket* packet) {
        av_require(av_interleaved_write_frame(format_.get(), packet), "mux a packet");
    }

    // Ends the fragment. The first one also gives the init segment.
    Bytes cut(std::optional<Bytes>& init) {
        av_require(av_interleaved_write_frame(format_.get(), nullptr), "drain the interleaver");
        // The first flush may write the delayed moov alone.
        for (int flush = 0; flush < 2 && !moof(); ++flush) {
            av_require(av_write_frame(format_.get(), nullptr), "end a fragment");
            avio_flush(io_);
        }
        const auto at = moof();
        if (!at)
            throw Lost("it gave a segment without media");
        if (!init)
            init.emplace(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(*at));
        bytes_.erase(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(*at));
        return std::exchange(bytes_, {});
    }

  private:
#if LIBAVFORMAT_VERSION_MAJOR >= 61
    using Written = const uint8_t;
#else
    using Written = uint8_t;
#endif
    static int write(void* opaque, Written* data, int size) {
        auto& bytes = static_cast<Output*>(opaque)->bytes_;
        try {
            bytes.insert(bytes.end(), data, data + size);
        } catch (const std::bad_alloc&) {
            return AVERROR(ENOMEM);
        }
        return size;
    }

    // Where the first moof begins.
    std::optional<size_t> moof() const {
        for (size_t at = 0; at + 8 <= bytes_.size();) {
            if (std::memcmp(bytes_.data() + at + 4, "moof", 4) == 0)
                return at;
            const size_t size = (size_t{bytes_[at]} << 24) | (size_t{bytes_[at + 1]} << 16) |
                                (size_t{bytes_[at + 2]} << 8) | bytes_[at + 3];
            if (size < 8)
                break;
            at += size;
        }
        return std::nullopt;
    }

    AvOutputContextOwner format_;
    AVIOContext* io_{};
    Bytes bytes_;
};

// One connection.
class Connection {
  public:
    Connection(const LibavIngestLimits& limits, const TimeSource& time,
               const std::function<int64_t()>& unix_now_ms, Logger& logger, LiveIngestSink& sink,
               const std::stop_token& stop)
        : limits_(limits), unix_now_ms_(unix_now_ms), logger_(logger), sink_(sink), stop_(stop),
          watch_{stop, time, time.now() + limits.stall},
          target_us_(std::chrono::microseconds(limits.target).count()) {}

    void read(const LiveStream& stream) {
        try {
            Input input(stream, watch_);
            choose(input.get());
            output_.start();
            copy(input.get());
        } catch (const Lost&) {
            // Whatever libav made of being interrupted, this is why.
            if (!stop_.stop_requested() && watch_.late())
                throw Lost("it gave nothing for " + std::to_string(limits_.stall.count()) + " ms");
            throw;
        }
    }

  private:
    void choose(AVFormatContext* in) {
        if (const int rc = avformat_find_stream_info(in, nullptr); rc < 0)
            throw Lost("it could not be read: " + av_error(rc));
        if (watch_.late() || stop_.stop_requested())
            throw Lost("it was interrupted");
        AVStream* video = nullptr;
        if (const int best = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
            best >= 0 && !(in->streams[best]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            video = in->streams[best];
            if (!copied(video))
                throw Unusable(std::string("its picture is ") +
                               avcodec_get_name(video->codecpar->codec_id) +
                               ", which cannot be copied");
        }
        auto* audio = choose_audio(in, video, logger_);
        if (!video && !audio)
            throw Unusable("it has no picture or sound that can be copied");
        // What is not wanted is not fetched either: HLS has a stream for each variant.
        for (unsigned i = 0; i < in->nb_streams; ++i)
            in->streams[i]->discard = AVDISCARD_ALL;
        for (auto* stream : {video, audio}) {
            if (!stream)
                continue;
            stream->discard = AVDISCARD_DEFAULT;
            tracks_.push_back({stream, output_.add(stream), aac_filter(stream), {}, {}});
        }
    }

    void copy(AVFormatContext* in) {
        const auto packet = make_av_packet();
        while (!stop_.stop_requested()) {
            av_packet_unref(packet.get());
            const int rc = watch_.late() ? AVERROR_EXIT : av_read_frame(in, packet.get());
            if (rc < 0) {
                if (stop_.stop_requested())
                    return;
                finish();
                throw Lost(rc == AVERROR_EOF ? "it ended" : "it broke off: " + av_error(rc));
            }
            const auto track = std::ranges::find(tracks_, packet->stream_index,
                                                 [](const Track& t) { return t.from->index; });
            if (track != tracks_.end())
                take(*track, packet.get());
        }
    }

    void take(Track& track, AVPacket* packet) {
        const bool reference = &track == &tracks_.front();
        const auto base = track.from->time_base;
        const auto time = packet->dts != AV_NOPTS_VALUE ? packet->dts : packet->pts;
        if (time == AV_NOPTS_VALUE) {
            if (!origin_us_ || !track.last_us)
                return;
        } else {
            const auto us = av_rescale_q(time, base, AV_TIME_BASE_Q);
            if (track.last_us &&
                (us < *track.last_us - mendable_us || us > *track.last_us + target_us_)) {
                finish();
                throw Lost("its clock jumped");
            }
            track.last_us = us;
            if (!origin_us_) {
                if (!reference || !(packet->flags & AV_PKT_FLAG_KEY))
                    return;
                origin_us_ = us;
                start_unix_ms_ = unix_now_ms_();
            }
            if (us < *origin_us_)
                return;
            if (reference)
                follow(us - *origin_us_, av_rescale_q(packet->duration, base, AV_TIME_BASE_Q),
                       (packet->flags & AV_PKT_FLAG_KEY) != 0);
        }
        if (stop_.stop_requested())
            return;
        if (track.filter) {
            av_require(av_bsf_send_packet(track.filter.get(), packet), "filter a packet");
            // A damaged frame is left out: one is no reason to connect again.
            if (av_bsf_receive_packet(track.filter.get(), packet) < 0)
                return;
        }
        held_ += static_cast<uint64_t>(packet->size);
        if (held_ > limits_.max_segment_bytes)
            throw Unusable("a segment of it is over " +
                           std::to_string(limits_.max_segment_bytes / (1024 * 1024)) + " MiB");
        write(track, packet);
    }

    // Cuts before the reference packet at `at_us` where a segment ends there.
    void follow(int64_t at_us, int64_t duration_us, bool key) {
        const auto into = at_us - segment_us_;
        const bool full = into + duration_us > target_us_;
        if (into > 0 && (full || (key && into >= target_us_ / 2)))
            cut(at_us);
        end_us_ = std::max(end_us_, at_us + std::max<int64_t>(duration_us, 0));
    }

    void write(Track& track, AVPacket* packet) {
        const auto origin = av_rescale_q(*origin_us_, AV_TIME_BASE_Q, track.from->time_base);
        for (auto* time : {&packet->pts, &packet->dts})
            if (*time != AV_NOPTS_VALUE)
                *time = std::max<int64_t>(0, *time - origin);
        av_packet_rescale_ts(packet, track.from->time_base, track.to->time_base);
        static_assert(AV_NOPTS_VALUE == kNoMediaTimestamp);
        MediaPacketTimestamps times{packet->pts, packet->dts, packet->duration};
        normalize_media_timestamps(track.timestamps, times);
        packet->pts = times.pts;
        packet->dts = times.dts;
        packet->duration = times.duration;
        packet->stream_index = track.to->index;
        packet->pos = -1;
        output_.write(packet);
    }

    void cut(int64_t at_us) {
        const bool first = !init_;
        auto segment = output_.cut(init_);
        if (first)
            sink_.init(*init_);
        // From the rounded ends, so that rounding never adds up. A gap in the
        // stream may reach past the target.
        const milliseconds duration{at_us / 1000 - segment_us_ / 1000};
        sink_.segment(std::move(segment),
                      std::clamp<milliseconds>(duration, milliseconds{1}, limits_.target),
                      start_unix_ms_ + segment_us_ / 1000);
        segment_us_ = at_us;
        held_ = 0;
        watch_.deadline = watch_.time.now() + limits_.stall;
    }

    // What came before the end is still shown.
    void finish() {
        if (held_ > 0 && end_us_ > segment_us_)
            cut(end_us_);
    }

    const LibavIngestLimits& limits_;
    const std::function<int64_t()>& unix_now_ms_;
    Logger& logger_;
    LiveIngestSink& sink_;
    const std::stop_token& stop_;
    Watch watch_;
    const int64_t target_us_;

    Output output_;
    std::vector<Track> tracks_; // the first is the one segments are cut by
    std::optional<Bytes> init_;
    std::optional<int64_t> origin_us_; // the stream's time of the first keyframe
    int64_t start_unix_ms_{};          // and the wall clock's
    int64_t segment_us_{};             // where the open segment begins, from the origin
    int64_t end_us_{};                 // where what was read ends
    uint64_t held_{};                  // bytes in the open segment
};

} // namespace

LibavIngest::LibavIngest(LibavIngestLimits limits, const TimeSource& time,
                         std::function<int64_t()> unix_now_ms, Logger& logger)
    : limits_(limits), time_(time), unix_now_ms_(std::move(unix_now_ms)), logger_(logger) {}

LiveIngestEnd LibavIngest::read(const LiveStream& stream, LiveIngestSink& sink,
                                const std::stop_token& stop) {
    try {
        Connection(limits_, time_, unix_now_ms_, logger_, sink, stop).read(stream);
        return {Why::lost, "it was stopped"};
    } catch (const Unusable& error) {
        return {Why::unusable, error.what()};
    } catch (const Lost& error) {
        return {Why::lost, error.what()};
    }
}

} // namespace macha
