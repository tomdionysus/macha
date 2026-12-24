// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/live_source.hpp"
#include "types.hpp"

#include <chrono>
#include <cstdint>
#include <stop_token>
#include <string>

namespace macha {

// What one connection to a stream gives, in order. Either call may throw, which
// ends the connection.
class LiveIngestSink {
  public:
    virtual ~LiveIngestSink() = default;

    // Once, before any segment. Empty for MPEG-TS.
    virtual void init(Bytes init) = 0;
    // `start_unix_ms` is the wall-clock time of its first sample.
    virtual void segment(Bytes segment, std::chrono::milliseconds duration,
                         int64_t start_unix_ms) = 0;
};

struct LiveIngestEnd {
    enum class Why {
        lost,     // it ended, broke off or stalled: connecting again may help
        unusable, // it holds nothing that can be served: connecting again does not help
    };
    Why why{Why::lost};
    std::string reason; // shown to viewers and logged, so never with the stream's address
};

// Reads a live stream and cuts it into segments.
class LiveIngest {
  public:
    virtual ~LiveIngest() = default;

    // Connects and feeds `sink` on the calling thread until the stream ends or
    // `stop` is requested. A stream that gives no segment for the ingest's own
    // timeout has stalled and is ended too, so this never waits for ever.
    virtual LiveIngestEnd read(const LiveStream& stream, LiveIngestSink& sink,
                               const std::stop_token& stop) = 0;
};

} // namespace macha
