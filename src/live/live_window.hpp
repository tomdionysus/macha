// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "media/media_engine.hpp"
#include "types.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

struct LiveWindowLimits {
    // The playlist's target duration, in whole seconds: no segment is longer.
    std::chrono::seconds target{6};
    // How far back the playlist goes; at least three targets.
    std::chrono::seconds listed{60};
    // The window shortens to stay within this, but never below three targets.
    uint64_t max_bytes{64ULL * 1024 * 1024};
};

// The newest part of a channel's stream, held once for every viewer, and the
// HLS live playlist over it. Thread-safe: one producer, any number of readers.
//
// The stream is a series of runs, one for each time the source was connected.
// Timestamps and codecs may change between runs, so each is marked as a
// discontinuity and has its own init segment.
class LiveWindow {
  public:
    // Throws std::invalid_argument for limits outside what they say above.
    LiveWindow(MediaContainer container, LiveWindowLimits limits);

    // Producer side.
    // The source is connected (again). `init` is the run's init segment, empty
    // for MPEG-TS, which has none.
    void start_run(Bytes init);
    // `start_unix_ms` is the wall-clock time of the segment's first sample.
    // Throws std::invalid_argument for a duration that does not fit the target,
    // and std::logic_error before the first run or after finish().
    void publish(Bytes segment, std::chrono::milliseconds duration, int64_t start_unix_ms);
    // Nothing more will come: the playlist is closed.
    void finish();

    // Reader side. An object that is there is returned. Otherwise `ended` says
    // it never will be; if it may still come, `wake` is called once when
    // something changes: ask again then. `wake` is called with no lock held, on
    // the producer's thread, and must not throw or wait.
    struct Awaited {
        std::shared_ptr<const Bytes> object;
        bool ended{};
    };
    // Every init segment and segment named in a playlist, for as long as a
    // viewer who read that playlist may ask for it.
    Awaited object(std::string_view name, std::function<void()> wake);
    // There from the first segment on.
    Awaited playlist(std::function<void()> wake);

    uint64_t held_bytes() const;

  private:
    struct Run {
        uint64_t number{};
        std::shared_ptr<const Bytes> init;
    };
    struct Segment {
        uint64_t number{};
        std::shared_ptr<const Run> run;
        bool first_of_run{};
        std::shared_ptr<const Bytes> bytes;
        std::chrono::milliseconds duration{};
        int64_t start_unix_ms{};
    };
    using Wakers = std::vector<std::function<void()>>;

    std::string segment_name(uint64_t number) const;
    std::string playlist_text() const MACHA_REQUIRES(mutex_);
    void trim() MACHA_REQUIRES(mutex_);
    void drop_oldest() MACHA_REQUIRES(mutex_);

    const MediaContainer container_;
    const LiveWindowLimits limits_;

    mutable Mutex mutex_;
    std::shared_ptr<const Run> run_ MACHA_GUARDED_BY(mutex_); // the producer's
    std::deque<Segment> segments_ MACHA_GUARDED_BY(mutex_);
    size_t unlisted_ MACHA_GUARDED_BY(mutex_){}; // held, but no longer in the playlist
    std::chrono::milliseconds listed_ MACHA_GUARDED_BY(mutex_){}; // what the playlist holds
    std::chrono::milliseconds held_ MACHA_GUARDED_BY(mutex_){};
    uint64_t bytes_ MACHA_GUARDED_BY(mutex_){};
    uint64_t next_ MACHA_GUARDED_BY(mutex_){};
    bool finished_ MACHA_GUARDED_BY(mutex_){};
    Wakers wakers_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
