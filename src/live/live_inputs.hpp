// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/time_source.hpp"
#include "json.hpp"
#include "live/live_channels.hpp"
#include "live/live_ingest.hpp"
#include "live/live_plugin_source.hpp"
#include "live/live_sessions.hpp"
#include "live/plugin_process.hpp"
#include "log.hpp"
#include "retained_memory.hpp"

#include <deque>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace macha {

// One plugin of live channels, as the node is configured with it.
struct LiveInput {
    std::string name;      // a live_source_name()
    Json::Object settings; // handed to the plugin unread
    std::reference_wrapper<PluginProcess> process;
};

// A node's live channels: runs the plugin of each input, and the sessions of
// the channels being watched, on threads of its own.
class LiveInputs {
  public:
    // `ingest` reads for every session, several at a time. All it is handed by
    // reference outlives it and every session it gives out.
    // Throws std::invalid_argument for no channels, or for two inputs of a name.
    LiveInputs(const std::vector<LiveInput>& inputs, LiveSessionsLimits limits, LiveIngest& ingest,
               RetainedMemoryLedger& ledger, const TimeSource& time, Logger& logger,
               LiveSessionMoments moments);
    ~LiveInputs();

    // Called once.
    void start();
    // Ends every session without waiting for it. The plugins run until stop().
    void request_stop();
    // Ends the sessions, then the plugins, and waits for both.
    void stop();

    const LiveChannels& channels() const {
        return channels_;
    }
    LiveSessions& sessions() {
        return sessions_;
    }

  private:
    const size_t watched_at_once_;
    LiveChannels channels_;
    std::deque<LivePluginSource> sources_;
    LiveSessions sessions_;
    std::vector<std::jthread> source_threads_;
    std::vector<std::jthread> session_threads_;
};

} // namespace macha
