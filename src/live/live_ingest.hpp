// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/live_source.hpp"
#include "media/media_engine.hpp"
#include "types.hpp"

#include <chrono>
#include <cstdint>
#include <stop_token>
#include <string>
#include <vector>

namespace macha {

// One track of a stream, as it is served in every container that carries it.
struct LiveTrack {
    bool video{};
    std::string codec;
    int width{}; // of a picture, as is the next
    int height{};
    bool interlaced{};
    int channels{}; // of sound

    bool operator==(const LiveTrack&) const = default;
};

// What one connection to a stream gives, in order. Any call may throw, which
// ends the connection.
class LiveIngestSink {
  public:
    virtual ~LiveIngestSink() = default;

    // Once, before anything else: the picture, if there is one, then the sound.
    virtual void tracks(std::vector<LiveTrack> tracks) = 0;
    // Whether the stream is wanted in this container. Asked at each segment that
    // begins on a keyframe, until the answer is yes: it is given from there on.
    virtual bool wants(MediaContainer container) = 0;
    // The stream cannot be put in a container that was wanted. It is read on for
    // the others, and for those that may yet be wanted.
    virtual void cannot(MediaContainer container, std::string reason) = 0;
    // Once for each container, before its segments. Empty for MPEG-TS.
    virtual void init(MediaContainer container, Bytes init) = 0;
    // `start_unix_ms` is the wall-clock time of its first sample.
    virtual void segment(MediaContainer container, Bytes segment,
                         std::chrono::milliseconds duration, int64_t start_unix_ms) = 0;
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
