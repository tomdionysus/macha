// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_inputs.hpp"

#include "supervised.hpp"

#include <cstddef>
#include <stop_token>

namespace macha {
namespace {

// The guides and graphics kept for each source.
constexpr size_t detail_max_bytes = size_t{8} * 1024 * 1024;

std::vector<std::string> names(const std::vector<LiveInput>& inputs) {
    std::vector<std::string> out;
    for (const auto& input : inputs)
        out.push_back(input.name);
    return out;
}

std::deque<LivePluginSource> make_sources(const std::vector<LiveInput>& inputs,
                                          LiveChannels& channels, const TimeSource& time,
                                          Logger& logger) {
    std::deque<LivePluginSource> out;
    for (const auto& input : inputs)
        out.emplace_back(input.name, input.settings, input.process.get(), channels, time, logger,
                         LivePluginTimes{});
    return out;
}

LiveSessions::Sources by_name(const std::vector<LiveInput>& inputs,
                              std::deque<LivePluginSource>& sources) {
    LiveSessions::Sources out;
    for (size_t at = 0; at < inputs.size(); ++at)
        out.emplace(inputs[at].name, sources[at]);
    return out;
}

} // namespace

LiveInputs::LiveInputs(const std::vector<LiveInput>& inputs, LiveSessionsLimits limits,
                       LiveIngest& ingest, RetainedMemoryLedger& ledger, const TimeSource& time,
                       Logger& logger, LiveSessionMoments moments)
    : watched_at_once_(limits.channels), channels_(names(inputs), detail_max_bytes),
      sources_(make_sources(inputs, channels_, time, logger)),
      sessions_(limits, channels_, by_name(inputs, sources_), ingest, ledger, time, logger,
                std::move(moments)) {}

LiveInputs::~LiveInputs() {
    stop();
}

void LiveInputs::start() {
    for (auto& source : sources_)
        source_threads_.emplace_back([&source](const std::stop_token& stop) {
            run_supervised_loop("live-source", stop, [&] { source.run(stop); });
        });
    for (size_t at = 0; at < watched_at_once_; ++at)
        session_threads_.emplace_back([this](const std::stop_token& stop) {
            run_supervised_loop("live-session", stop, [&] { sessions_.run(stop); });
        });
}

void LiveInputs::request_stop() {
    for (auto& thread : session_threads_)
        thread.request_stop();
}

void LiveInputs::stop() {
    request_stop();
    session_threads_.clear();
    for (auto& thread : source_threads_)
        thread.request_stop();
    source_threads_.clear();
    // Here and not on its thread, which may have been waiting out a fault.
    for (auto& source : sources_)
        source.finish();
}

} // namespace macha
