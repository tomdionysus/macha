// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/http_fetch.hpp"
#include "live/m3u_channels.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace macha {

// What the operator gives one source of the live HTTP plugin:
//   {"name": "...",
//    "channels": {"url": "...", "headers": {...}, "refresh_seconds": 3600},
//    "guide":    {"url": "...", "headers": {...}, "refresh_seconds": 21600},
//    "streams":  {"headers": {...}}}
// Only the name and the channels' url must be there. With no guide url, the one
// the channel list names is read.
struct LiveHttpConfig {
    struct Document {
        std::string url;
        std::map<std::string, std::string> headers;
        std::chrono::seconds refresh{};
    };
    std::string name;
    Document channels;
    Document guide;
    std::map<std::string, std::string> stream_headers;
};

// Its words never hold an address or a header, which may hold a password.
class LiveHttpConfigError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// From Macha's hello line. Throws LiveHttpConfigError.
LiveHttpConfig live_http_config(std::string_view hello);

// One source read over HTTP: an M3U list of channels and their XMLTV guide.
// Says only what has changed, and keeps what it has when a read fails.
// refresh() may run on one thread while hear() runs on another.
class LiveHttpSource {
  public:
    using Clock = std::chrono::steady_clock;
    using Say = std::function<void(const std::string& line)>; // one call at a time
    using Note = std::function<void(const std::string& what)>;

    LiveHttpSource(LiveHttpConfig config, HttpFetcher& fetcher, Say say, Note note);

    void greet(); // before all else
    // Reads what is due, and gives when to call it next.
    Clock::time_point refresh(Clock::time_point now, int64_t now_unix_ms);
    // One line from Macha. Throws JsonError for one that is not Macha's.
    void hear(std::string_view line);

  private:
    struct Reading {
        HttpValidators known;
        Clock::time_point due{Clock::time_point::min()};
        std::chrono::seconds retry{};
    };
    struct Stream {
        std::string url;
        std::map<std::string, std::string> headers;
    };
    using Read = std::function<void()>;

    void attempt(Reading& reading, std::chrono::seconds every, std::string_view what,
                 Clock::time_point now, const Read& read);
    void read_channels();
    void read_guide(Clock::time_point now, int64_t now_unix_ms);
    void take_channels(M3uChannelList list);
    [[nodiscard]] const std::string& guide_url() const;
    void say(const std::string& line);

    const LiveHttpConfig config_;
    HttpFetcher& fetcher_;
    const Say say_;
    const Note note_;

    // refresh()'s own
    Reading channels_;
    Reading guide_;
    Clock::time_point guide_whole_due_{Clock::time_point::min()};
    M3uChannelList list_;
    std::string said_channels_;
    std::map<std::string, size_t> said_guides_; // the hash of each channel's line

    std::mutex streams_mutex_;
    std::map<std::string, Stream, std::less<>> streams_; // by channel id
    std::mutex say_mutex_;
};

} // namespace macha
