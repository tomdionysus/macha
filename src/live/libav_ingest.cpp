// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/libav_ingest.hpp"

#include "media/libav_support.hpp"
#include "media/media_containers.hpp"
#include "media/media_timestamps.hpp"

extern "C" {
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
}

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace macha {
namespace {

using std::chrono::milliseconds;
using Why = LiveIngestEnd::Why;

constexpr const char* protocols = "http,https,tls,tcp,crypto,srt,rtmp,rtmps";
constexpr const char* containers = "hls,mpegts,mov,flv,aac,mp3";
constexpr const char* decoders = "h264,hevc,av1,libdav1d,aac,ac3,eac3,opus,libopus";

// The first segments of a connection may be this short, so that a viewer sees a picture soon.
constexpr int quick_cuts = 3;
constexpr int64_t quick_us = 1'000'000;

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

struct Track {
    AVStream* from{};
    std::optional<int64_t> last_us;
};

LiveTrack described(const AVStream* stream) {
    const auto* codec = stream->codecpar;
    LiveTrack out;
    out.video = codec->codec_type == AVMEDIA_TYPE_VIDEO;
    out.codec = avcodec_get_name(codec->codec_id);
    if (out.video) {
        out.width = codec->width;
        out.height = codec->height;
        out.interlaced =
            codec->field_order != AV_FIELD_UNKNOWN && codec->field_order != AV_FIELD_PROGRESSIVE;
    } else {
        out.channels = codec->ch_layout.nb_channels;
    }
    return out;
}

const char* title(MediaContainer container) {
    return container == MediaContainer::mpegts ? "MPEG-TS" : "MP4";
}

// The containers a live stream is copied into.
constexpr std::array copy_containers{MediaContainer::fmp4, MediaContainer::mpegts};

bool carries(MediaContainer container, const AVStream* stream) {
    const auto* codec = stream->codecpar;
    const std::string_view name = avcodec_get_name(codec->codec_id);
    const bool mpegts = container == MediaContainer::mpegts;
    if (codec->codec_type == AVMEDIA_TYPE_VIDEO)
        return codec->width > 0 && codec->height > 0 &&
               (mpegts ? mpegts_video_copy_supported(name) : fmp4_video_copy_supported(name));
    return codec->codec_type == AVMEDIA_TYPE_AUDIO && codec->sample_rate > 0 &&
           (mpegts ? mpegts_audio_copy_supported(name) : fmp4_audio_copy_supported(name));
}

// How many containers it can be copied into.
std::ptrdiff_t carriers(const AVStream* stream) {
    return std::ranges::count_if(
        copy_containers, [&](MediaContainer container) { return carries(container, stream); });
}

// The sound that goes with `video`, or of the whole stream without one: of those
// the most containers carry, the best. Null, and a warning, if there is sound but
// none that can be copied.
AVStream* choose_audio(AVFormatContext* in, const AVStream* video, Logger& logger) {
    const int best =
        av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, video ? video->index : -1, nullptr, 0);
    if (best < 0)
        return nullptr;
    auto* chosen = in->streams[best];
    const auto* program = video ? av_find_program_from_stream(in, nullptr, video->index) : nullptr;
    const unsigned count = program ? program->nb_stream_indexes : in->nb_streams;
    for (unsigned i = 0; i < count; ++i) {
        auto* stream = in->streams[program ? program->stream_index[i] : i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO &&
            carriers(stream) > carriers(chosen))
            chosen = stream;
    }
    if (carriers(chosen))
        return chosen;
    logger.warn(std::string("a live stream's sound is left out: ") +
                avcodec_get_name(in->streams[best]->codecpar->codec_id) + " cannot be copied");
    return nullptr;
}

// The stream in one container, muxed into memory from a keyframe on.
class Output {
  public:
    explicit Output(MediaContainer container)
        : container_(container), mpegts_(container == MediaContainer::mpegts) {
        AVFormatContext* raw = nullptr;
        av_require(
            avformat_alloc_output_context2(&raw, nullptr, mpegts_ ? "mpegts" : "mp4", nullptr),
            "create the live muxer");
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

    MediaContainer container() const {
        return container_;
    }

    // Tracks are written by the order they are added in.
    void add(const AVStream* from) {
        auto* to = avformat_new_stream(format_.get(), nullptr);
        if (!to)
            throw std::bad_alloc();
        av_require(avcodec_parameters_copy(to->codecpar, from->codecpar), "copy stream parameters");
        to->codecpar->codec_tag = !mpegts_ && from->codecpar->codec_id == AV_CODEC_ID_HEVC
                                      ? MKTAG('h', 'v', 'c', '1')
                                      : 0;
        to->time_base = from->time_base;
        to->sample_aspect_ratio = from->sample_aspect_ratio;
        // The MPEG-TS muxer wants AAC as a transport stream has it.
        lanes_.push_back({from, to, mpegts_ ? AvFilterOwner{} : aac_filter(from), {}});
    }
    // For a track this container does not carry.
    void leave_out() {
        lanes_.emplace_back();
    }

    void start() {
        AvDictionaryOwner options;
        if (mpegts_) {
            if (const int rc = avformat_write_header(format_.get(), options.put()); rc < 0)
                throw Unusable("it cannot be put in MPEG-TS: " + av_error(rc));
            return;
        }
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

    // Times are from `origin_us` on. The packet is left as it was.
    void write(size_t track, const AVPacket* source, int64_t origin_us) {
        auto& lane = lanes_[track];
        if (!lane.to)
            return;
        const auto packet = make_av_packet();
        av_require(av_packet_ref(packet.get(), source), "take a packet");
        if (lane.filter) {
            av_require(av_bsf_send_packet(lane.filter.get(), packet.get()), "filter a packet");
            // A damaged frame is left out: one is no reason to connect again.
            if (av_bsf_receive_packet(lane.filter.get(), packet.get()) < 0)
                return;
        }
        const auto origin = av_rescale_q(origin_us, AV_TIME_BASE_Q, lane.from->time_base);
        for (auto* time : {&packet->pts, &packet->dts})
            if (*time != AV_NOPTS_VALUE)
                *time = std::max<int64_t>(0, *time - origin);
        av_packet_rescale_ts(packet.get(), lane.from->time_base, lane.to->time_base);
        static_assert(AV_NOPTS_VALUE == kNoMediaTimestamp);
        MediaPacketTimestamps times{packet->pts, packet->dts, packet->duration};
        normalize_media_timestamps(lane.timestamps, times);
        packet->pts = times.pts;
        packet->dts = times.dts;
        packet->duration = times.duration;
        packet->stream_index = lane.to->index;
        packet->pos = -1;
        av_require(av_interleaved_write_frame(format_.get(), packet.get()), "mux a packet");
    }

    // Ends the segment. The first one also gives the init segment.
    Bytes cut(std::optional<Bytes>& init) {
        av_require(av_interleaved_write_frame(format_.get(), nullptr), "drain the interleaver");
        if (mpegts_) {
            av_require(av_write_frame(format_.get(), nullptr), "end a segment");
            avio_flush(io_);
            if (bytes_.empty())
                throw Lost("it gave a segment without media");
            // A player may begin at any segment, so each opens with the tables.
            av_require(av_opt_set(format_->priv_data, "mpegts_flags", "+resend_headers", 0),
                       "repeat the tables");
            if (!init)
                init.emplace();
            return std::exchange(bytes_, {});
        }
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

    struct Lane {
        const AVStream* from{};
        AVStream* to{}; // null for a track that is left out
        AvFilterOwner filter;
        MediaTimestampRepairState timestamps;
    };

    const MediaContainer container_;
    const bool mpegts_;
    AvOutputContextOwner format_;
    AVIOContext* io_{};
    std::vector<Lane> lanes_;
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
            if (!carriers(video))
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
        std::vector<LiveTrack> tracks;
        for (auto* stream : {video, audio}) {
            if (!stream)
                continue;
            stream->discard = AVDISCARD_DEFAULT;
            tracks_.push_back({stream, {}});
            tracks.push_back(described(stream));
        }
        sink_.tracks(std::move(tracks));
    }

    // Begins the containers that have come to be wanted. The next packet of the
    // reference track is a keyframe.
    void open_wanted() {
        for (const auto container : copy_containers) {
            if (std::ranges::find(asked_, container) != asked_.end() || !sink_.wants(container))
                continue;
            asked_.push_back(container);
            try {
                open(container);
            } catch (const Unusable& error) {
                sink_.cannot(container, error.what());
            }
        }
    }

    void open(MediaContainer container) {
        Opened opened{std::make_unique<Output>(container), {}};
        for (const auto& track : tracks_) {
            if (carries(container, track.from)) {
                opened.output->add(track.from);
                continue;
            }
            const std::string codec = avcodec_get_name(track.from->codecpar->codec_id);
            if (&track == &tracks_.front())
                throw Unusable("it is " + codec + ", which " + title(container) +
                               " does not carry");
            logger_.warn("a live stream's sound is left out of " + std::string(title(container)) +
                         ", which does not carry " + codec);
            opened.output->leave_out();
        }
        opened.output->start();
        outputs_.push_back(std::move(opened));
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
                open_wanted();
            }
            if (us < *origin_us_)
                return;
            if (reference)
                follow(us - *origin_us_, av_rescale_q(packet->duration, base, AV_TIME_BASE_Q),
                       (packet->flags & AV_PKT_FLAG_KEY) != 0);
        }
        if (stop_.stop_requested())
            return;
        held_ += static_cast<uint64_t>(packet->size);
        if (held_ > limits_.max_segment_bytes)
            throw Unusable("a segment of it is over " +
                           std::to_string(limits_.max_segment_bytes / (1024 * 1024)) + " MiB");
        for (auto& opened : outputs_)
            opened.output->write(static_cast<size_t>(&track - tracks_.data()), packet, *origin_us_);
    }

    // Cuts before the reference packet at `at_us` where a segment ends there.
    void follow(int64_t at_us, int64_t duration_us, bool key) {
        const auto into = at_us - segment_us_;
        const bool full = into + duration_us > target_us_;
        const auto least = cuts_ < quick_cuts ? std::min(quick_us, target_us_ / 2) : target_us_ / 2;
        if (into > 0 && (full || (key && into >= least))) {
            cut(at_us);
            ++cuts_;
            if (key)
                open_wanted();
        }
        end_us_ = std::max(end_us_, at_us + std::max<int64_t>(duration_us, 0));
    }

    void cut(int64_t at_us) {
        // From the rounded ends, so that rounding never adds up. A gap in the
        // stream may reach past the target.
        const milliseconds duration{at_us / 1000 - segment_us_ / 1000};
        for (auto& [output, init] : outputs_) {
            const bool first = !init;
            auto segment = output->cut(init);
            if (first)
                sink_.init(output->container(), *init);
            sink_.segment(output->container(), std::move(segment),
                          std::clamp<milliseconds>(duration, milliseconds{1}, limits_.target),
                          start_unix_ms_ + segment_us_ / 1000);
        }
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

    struct Opened {
        std::unique_ptr<Output> output;
        std::optional<Bytes> init;
    };

    std::vector<Track> tracks_; // the first is the one segments are cut by
    std::vector<Opened> outputs_;
    std::vector<MediaContainer> asked_; // open, or refused
    std::optional<int64_t> origin_us_;  // the stream's time of the first keyframe
    int64_t start_unix_ms_{};           // and the wall clock's
    int64_t segment_us_{};              // where the open segment begins, from the origin
    int64_t end_us_{};                  // where what was read ends
    int cuts_{};                        // segments ended so far
    uint64_t held_{};                   // bytes in the open segment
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
