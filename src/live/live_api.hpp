// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "contract/time_source.hpp"
#include "http/http.hpp"
#include "live/live_session.hpp"
#include "live/live_sessions.hpp"
#include "media/media_engine.hpp"

#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace macha {

struct LiveApiLimits {
    // Viewers on this node, and of one account; for the account 0 is no limit.
    size_t sessions{64};
    size_t sessions_per_account{32};
    // How long a request for what is not there yet is held; 0 is for ever.
    std::chrono::milliseconds hold{6000};
    // The longest a request for a session waits for its stream. Under the time a
    // channel is kept without being asked for, so that waiting never ends it.
    std::chrono::milliseconds longest_wait{std::chrono::seconds(20)};
    // A viewer who asks for nothing for this long has gone.
    std::chrono::milliseconds idle{std::chrono::seconds(120)};
    // How long an ended session still says why it ended.
    std::chrono::milliseconds remembered{std::chrono::minutes(5)};
};

// /api/v1/live/sessions: one session for each viewer of a channel, pinned to
// this node, and the channel's stream under it. Thread-safe. It has no thread:
// what has ended is found when the next request comes.
// A moment a test observes, to put another thread's act there. The composition root
// hands in a function that does nothing.
struct LiveApiMoments {
    // In a request for one session, once the viewers are swept and before its
    // stream is looked at.
    std::function<void()> after_sweep;
};

class LiveApi {
  public:
    // `sessions` is null on a node with no live source; it and `time` outlive
    // this. Session ids and stream capabilities are drawn from `entropy`.
    LiveApi(LiveSessions* sessions, LiveApiLimits limits, Entropy entropy, const TimeSource& time,
            LiveApiMoments moments);

    HttpResponse handle(const HttpRequest& request);
    // For the requests that come after; nobody watching is ended by a lower limit.
    void reconfigure(LiveApiLimits limits);
    // The stream is authorised by the capability in its path, not by a bearer
    // token: native players send no headers.
    static bool capability_request(const HttpRequest& request);

  private:
    struct Ended {
        Clock::time_point at;
        std::string reason;
    };
    struct Viewer {
        std::string account;
        std::string channel;
        MediaContainer container{MediaContainer::fmp4};
        std::string capability;
        std::shared_ptr<LiveSession> session; // null once ended
        Clock::time_point asked;
        std::optional<Ended> ended;
    };
    using Viewers = std::map<std::string, Viewer, std::less<>>;

    HttpResponse create(const HttpRequest& request);
    HttpResponse list(const HttpRequest& request);
    HttpResponse one(const HttpRequest& request, std::string_view id);
    HttpResponse close(std::string_view id, std::string_view capability);
    HttpResponse stream(const HttpRequest& request, std::string_view id,
                        std::string_view capability, std::string_view name);

    void sweep() MACHA_REQUIRES(mutex_);
    // The viewer watches its session no longer.
    void leave(Viewer& viewer) MACHA_REQUIRES(mutex_);
    // How many are watching: of everybody without an account.
    size_t watching(std::optional<std::string_view> account) const MACHA_REQUIRES(mutex_);
    Json session_json(const std::string& id, const Viewer& viewer) const MACHA_REQUIRES(mutex_);
    HttpResponse serve(const HttpRequest& request, std::shared_ptr<const Bytes> bytes,
                       std::string_view name) const;

    LiveSessions* const sessions_;
    const Entropy entropy_;
    const TimeSource& time_;
    const LiveApiMoments moments_;

    Mutex mutex_; // taken before a session's own
    LiveApiLimits limits_ MACHA_GUARDED_BY(mutex_);
    Viewers viewers_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
