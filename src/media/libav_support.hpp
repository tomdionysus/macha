// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What every user of libav needs: owners for its objects, and its error codes
// as exceptions. Only for sources of the targets that link libav.

extern "C" {
#include <libavcodec/avcodec.h>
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
using AvPacketOwner = std::unique_ptr<AVPacket, AvPacketDeleter>;
using AvOutputContextOwner = std::unique_ptr<AVFormatContext, AvOutputContextDeleter>;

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

} // namespace macha
