// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "contract/time_source.hpp"
#include "live/live_channels.hpp"
#include "live/live_source.hpp"
#include "live/plugin_process.hpp"
#include "log.hpp"
#include "retry_policy.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

struct LivePluginTimes {
    std::chrono::milliseconds hello{std::chrono::seconds(10)}; // from its start to its hello
    std::chrono::milliseconds open{std::chrono::seconds(15)};  // from open() to its answer
    // A plugin that uses up the policy's budget rests for its failure_window
    // and is then tried again.
    RetryPolicy restart{};
};

// A live source that is a plugin's program: keeps it running, hands what it
// says of its channels to LiveChannels and asks it for streams. A plugin that
// ends, hangs or breaks the protocol costs only its own channels.
class LivePluginSource final : public LiveSource {
  public:
    // `name` is the source's in `channels`, and `config` goes to the plugin with
    // each hello. All it is handed by reference outlives it.
    LivePluginSource(std::string name, const Json::Object& config, PluginProcess& process,
                     LiveChannels& channels, const TimeSource& time, Logger& logger,
                     LivePluginTimes times);

    uint64_t open(std::string channel, Opened opened) override;
    void close(uint64_t request) override;

    // Runs the plugin on the calling thread until asked to stop. After a throw
    // it may be called again and goes on from there.
    void run(const std::stop_token& stop);
    // One turn of run(): starts the plugin when that is due, or waits for the
    // next event and acts on it.
    void step();
    // Ends the plugin, once no thread is in run(); every request, then and
    // after, is answered unavailable.
    void finish();

  private:
    enum class State { down, greeting, ready };
    struct Request {
        std::string channel;
        Opened opened;
        Clock::time_point deadline;
    };

    void start_plugin();
    void take_requests();
    void expire_requests();
    std::optional<std::chrono::milliseconds> time_to_next() const;
    void take_output(std::string_view bytes);
    void take_message(LiveMessage message);
    void send(const std::string& line);
    void fail(const std::string& why);
    void end_plugin(const std::string& why);
    void not_kept(std::string_view what);

    const std::string name_;
    const std::string hello_;
    PluginProcess& process_;
    LiveChannels& channels_;
    const TimeSource& time_;
    Logger& logger_;
    const LivePluginTimes times_;

    Mutex mutex_;
    uint64_t last_request_ MACHA_GUARDED_BY(mutex_){};
    bool finished_ MACHA_GUARDED_BY(mutex_){};
    std::map<uint64_t, Request> asked_ MACHA_GUARDED_BY(mutex_);
    std::vector<uint64_t> closed_ MACHA_GUARDED_BY(mutex_);

    // The rest is the running thread's.
    State state_{State::down};
    RetryState retry_;
    Clock::time_point due_{};             // the next start when down, the hello when greeting
    std::map<uint64_t, Request> waiting_; // sent to the plugin, not answered
    std::set<uint64_t> streams_;          // opened by this run of the plugin
    std::string line_;                    // what came since the last newline
    bool told_not_kept_{};                // in this run of the plugin
};

} // namespace macha
