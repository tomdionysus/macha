// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <variant>

namespace macha {

// Where a channel's stream is read from.
struct LiveStream {
    std::string url;
    std::map<std::string, std::string> headers; // sent when it is fetched
};
struct LiveOpenFailed {
    enum class Why {
        refused,     // the source said no: asking again changes nothing
        unavailable, // the source is down or did not answer: try later
    };
    Why why{Why::unavailable};
    std::string reason;
};
using LiveOpenResult = std::variant<LiveStream, LiveOpenFailed>;

// One source of live channels, as a channel's session sees it. What it says of
// its channels goes to LiveChannels.
class LiveSource {
  public:
    using Opened = std::function<void(LiveOpenResult)>;

    virtual ~LiveSource() = default;

    // Asks for a channel, by the source's own id, and returns the request's
    // number. `opened` is called once, on any thread and perhaps before this
    // returns; it must not throw or wait.
    virtual uint64_t open(std::string channel, Opened opened) = 0;
    // The stream is not wanted any more. A request not yet answered is dropped,
    // unless its answer is already on its way.
    virtual void close(uint64_t request) = 0;
};

} // namespace macha
