// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/time_source.hpp"
#include "live/live_ingest.hpp"
#include "log.hpp"

#include <chrono>
#include <cstdint>
#include <functional>

namespace macha {

struct LibavIngestLimits {
    // The window's target: no segment is longer.
    std::chrono::seconds target{6};
    // A stream that gives no segment for this long has stalled.
    std::chrono::milliseconds stall{20'000};
    // More than this in one segment is not a stream that can be served.
    uint64_t max_segment_bytes{64ULL * 1024 * 1024};
};

// Reads a live stream with libav and copies it, never re-encoding, into fMP4
// segments. Each begins on a keyframe where the stream has one in time.
//
// The stream is not trusted: only network protocols, live containers and the
// codecs that can be copied are opened, and a TLS server must prove its name.
class LibavIngest final : public LiveIngest {
  public:
    // `unix_now_ms` is the wall clock.
    LibavIngest(LibavIngestLimits limits, const TimeSource& time,
                std::function<int64_t()> unix_now_ms, Logger& logger);

    LiveIngestEnd read(const LiveStream& stream, LiveIngestSink& sink,
                       const std::stop_token& stop) override;

  private:
    const LibavIngestLimits limits_;
    const TimeSource& time_;
    const std::function<int64_t()> unix_now_ms_;
    Logger& logger_;
};

} // namespace macha
