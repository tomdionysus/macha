// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "contract/time_source.hpp"
#include "live/live_ingest.hpp"
#include "live/live_source.hpp"
#include "live/live_window.hpp"
#include "log.hpp"
#include "retained_memory.hpp"
#include "retry_policy.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

struct LiveSessionTimes {
    // How long the stream is kept after a viewer last asked for something.
    std::chrono::milliseconds linger{std::chrono::seconds(30)};
    // Between connections. It never gives up: what ends a session whose source
    // stays away is that nobody watches it.
    RetryPolicy reconnect{.max_failures_in_window = std::numeric_limits<size_t>::max(),
                          .max_backoff = std::chrono::seconds(15),
                          .max_failing_duration = std::chrono::milliseconds{0}};
};

// Moments a test observes, to put another thread's act there. The composition root
// hands in functions that do nothing.
struct LiveSessionMoments {
    // In the first segment of a connection, once it is published and before the
    // session's lock is taken.
    std::function<void()> before_segment_lock;
    // In close(), once the session has ended and before its connection is told to stop.
    std::function<void()> before_stop_request;
};

struct LiveSessionStatus {
    enum class State {
        connecting, // for the first time or again; what the window holds still plays
        live,
        ended,
    };
    State state{State::connecting};
    // Ended because the source refuses the channel or its stream cannot be
    // served: a new session would end the same way.
    bool refused{};
    std::string reason; // why it is not live, when something went wrong
};

// One channel being watched: a single connection to its source, whatever the
// number of viewers. It starts for its first viewer, connects again when the
// stream is lost, and ends when nobody has asked for anything for a while.
//
// A viewer names the container they take. Each has a window of its own, filled
// from the first keyframe after somebody asks for it until the session ends.
class LiveSession {
  public:
    // `name` is the channel's in the log and `channel` its id at the source.
    // All it is handed by reference outlives it.
    LiveSession(std::string name, std::string channel, LiveSource& source, LiveIngest& ingest,
                LiveWindowLimits limits, RetainedMemoryLedger& ledger, const TimeSource& time,
                Logger& logger, LiveSessionTimes times, LiveSessionMoments moments);

    // Viewer side, from any thread. HLS viewers hold no connection, so each of
    // these counts as a sign of one.
    // False when the session has ended, and a new viewer needs a new one, or
    // when its stream cannot be put in the container: status() says which.
    bool join(MediaContainer container);
    // As LiveWindow's.
    LiveWindow::Awaited object(MediaContainer container, std::string_view name,
                               std::function<void()> wake);
    LiveWindow::Awaited playlist(MediaContainer container, std::function<void()> wake);

    LiveSessionStatus status() const;
    // For the viewers of one container: ended and refused when the stream
    // cannot be put in it, whatever the session does for others.
    LiveSessionStatus status(MediaContainer container) const;
    // The playlist lists something to play. It stays so while the source is
    // connected again.
    bool ready(MediaContainer container) const;
    // What the stream is, once it has been read; none before.
    std::vector<LiveTrack> tracks() const;
    uint64_t held_bytes() const;
    // Ends it whoever watches, and its connection soon after.
    void close(const std::string& reason);

    // Runs the session on the calling thread until it ends or is asked to stop.
    // Called once.
    void run(const std::stop_token& stop);
    // One turn of run(): does what is due, which can be a whole connection, and
    // says how long nothing more is. Unset once the session has ended.
    std::optional<std::chrono::milliseconds> step(const std::stop_token& stop);

  private:
    class Sink;
    // Shared with the answers still on their way, which can outlive the session.
    struct Mailbox {
        Mutex mutex;
        std::condition_variable_any changed;
        uint64_t attempt MACHA_GUARDED_BY(mutex){};
        std::optional<LiveOpenResult> answer MACHA_GUARDED_BY(mutex);
    };

    LiveWindow& window(MediaContainer container);
    const LiveWindow& window(MediaContainer container) const;
    void finish_windows();
    void ask();
    void connect(const LiveStream& stream, const std::stop_token& stop);
    void lost(const std::string& why);
    void end(bool refused, const std::string& reason);
    bool end_if_unwatched();
    std::chrono::milliseconds until(Clock::time_point due) const;
    void close_request();

    const std::string name_;
    const std::string channel_;
    LiveSource& source_;
    LiveIngest& ingest_;
    const TimeSource& time_;
    Logger& logger_;
    const LiveSessionTimes times_;
    const LiveSessionMoments moments_;
    LiveWindow fmp4_;
    LiveWindow mpegts_;
    const std::shared_ptr<Mailbox> mailbox_;
    std::stop_source closing_; // by close()

    mutable Mutex mutex_;
    LiveSessionStatus status_ MACHA_GUARDED_BY(mutex_);
    std::set<MediaContainer> wanted_ MACHA_GUARDED_BY(mutex_);
    std::map<MediaContainer, std::string> refused_ MACHA_GUARDED_BY(mutex_); // and why
    std::vector<LiveTrack> tracks_ MACHA_GUARDED_BY(mutex_);
    Clock::time_point watched_ MACHA_GUARDED_BY(mutex_); // when a viewer last asked

    // The rest is the running thread's.
    std::optional<uint64_t> request_; // at the source, asked or open
    Clock::time_point due_{};         // the next connection
    RetryState retry_;
};

} // namespace macha
