// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What every user of libav needs: owners for its objects, and its error codes
// as exceptions. Only for sources of the targets that link libav.

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

#include <array>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace macha {

struct AvPacketDeleter {
    void operator()(AVPacket* value) const noexcept {
        av_packet_free(&value);
    }
};
struct AvOutputContextDeleter {
    void operator()(AVFormatContext* value) const noexcept {
        if (value)
            avformat_free_context(value);
    }
};
struct AvFilterDeleter {
    void operator()(AVBSFContext* value) const noexcept {
        av_bsf_free(&value);
    }
};
using AvPacketOwner = std::unique_ptr<AVPacket, AvPacketDeleter>;
using AvOutputContextOwner = std::unique_ptr<AVFormatContext, AvOutputContextDeleter>;
using AvFilterOwner = std::unique_ptr<AVBSFContext, AvFilterDeleter>;

class AvDictionaryOwner {
    AVDictionary* value_{};

  public:
    ~AvDictionaryOwner() {
        av_dict_free(&value_);
    }
    AVDictionary** put() noexcept {
        return &value_;
    }
    AvDictionaryOwner(const AvDictionaryOwner&) = delete;
    AvDictionaryOwner& operator=(const AvDictionaryOwner&) = delete;
    AvDictionaryOwner() = default;
};

inline AvPacketOwner make_av_packet() {
    AvPacketOwner value(av_packet_alloc());
    if (!value)
        throw std::bad_alloc();
    return value;
}

inline std::string av_error(int code) {
    std::array<char, AV_ERROR_MAX_STRING_SIZE> text{};
    av_strerror(code, text.data(), text.size());
    return text.data();
}

inline void av_require(int rc, std::string_view operation) {
    if (rc < 0)
        throw std::runtime_error(std::string(operation) + ": " + av_error(rc));
}

// For AAC copied into MP4. In a transport stream AAC has a header on every frame,
// which MP4 does not take. The muxer adds this filter itself, but not with
// delay_moov. It leaves other AAC as it is. Null for any other codec.
inline AvFilterOwner aac_filter(const AVStream* from) {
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

} // namespace macha
