// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "contract/time_source.hpp"
#include "live/live_channels.hpp"
#include "live/live_ingest.hpp"
#include "live/live_session.hpp"
#include "live/live_source.hpp"
#include "live/live_window.hpp"
#include "log.hpp"
#include "retained_memory.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <variant>

namespace macha {

struct LiveSessionsLimits {
    LiveWindowLimits window;
    LiveSessionTimes times;
    // The most channels at once: run() is called on this many threads.
    size_t channels{4};
    // How long a refused channel's reason is given again before its source is
    // asked again.
    std::chrono::milliseconds refusal{std::chrono::seconds(30)};
};

// Why a channel cannot be watched now.
struct LiveNotWatched {
    enum class Why {
        unknown, // there is no such channel
        refused, // its source says no, or its stream cannot be served
        later,   // the source is down or this node is full: ask again
    };
    Why why{Why::later};
    std::string reason;
    bool other_container{}; // refused in this one, not in the other
};
using LiveWatch = std::variant<std::shared_ptr<LiveSession>, LiveNotWatched>;

// The channels being watched on this node, one session for each whatever the
// number of its viewers. Thread-safe.
class LiveSessions {
  public:
    using Sources = std::map<std::string, std::reference_wrapper<LiveSource>, std::less<>>;

    // `sources` are by the names `channels` lists them under. `ingest` reads for
    // every session, several at a time. All it is handed by reference outlives
    // it and every session it gives out.
    // Throws std::invalid_argument for no channels.
    LiveSessions(LiveSessionsLimits limits, const LiveChannels& channels, Sources sources,
                 LiveIngest& ingest, RetainedMemoryLedger& ledger, const TimeSource& time,
                 Logger& logger, LiveSessionMoments moments);

    // The session of the channel with this global id, started if there is none,
    // joined in this container. Never waits for the source. A session given out
    // has one viewer more, until left() is told of it. With every place taken,
    // the channel longest without a viewer is ended for the new one; one that
    // has a viewer never is.
    LiveWatch watch(std::string_view id, MediaContainer container);
    // A viewer of this session of the channel has gone.
    void left(std::string_view id, const std::shared_ptr<LiveSession>& session);

    // Runs sessions, one after another, on the calling thread. When asked to
    // stop it ends the one it runs and any still waiting, then returns.
    void run(const std::stop_token& stop);
    // One turn of run(): the longest waiting session, to its end. False when
    // none waits.
    bool run_next(const std::stop_token& stop);

  private:
    struct Watched {
        std::shared_ptr<LiveSession> session;
        std::optional<Clock::time_point> refused_until; // set once it has ended refused
        size_t viewers{};
        Clock::time_point unwatched_since; // when the last of them left
    };
    struct Waiting {
        std::string id;
        std::shared_ptr<LiveSession> session;
    };

    // What there is to say of a channel without starting a session for it.
    std::optional<LiveWatch> known(std::string_view id, MediaContainer container)
        MACHA_REQUIRES(mutex_);
    // Whether there is a place, once `displaced` is closed if it was set.
    bool place(std::shared_ptr<LiveSession>& displaced) MACHA_REQUIRES(mutex_);
    bool room() const;
    void ended(const Waiting& done);

    const LiveSessionsLimits limits_;
    const LiveChannels& channels_;
    const Sources sources_;
    LiveIngest& ingest_;
    RetainedMemoryLedger& ledger_;
    const TimeSource& time_;
    Logger& logger_;
    const LiveSessionMoments moments_; // handed to each session

    Mutex mutex_;
    std::condition_variable_any changed_;
    std::map<std::string, Watched, std::less<>> watched_ MACHA_GUARDED_BY(mutex_);
    std::deque<Waiting> waiting_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
