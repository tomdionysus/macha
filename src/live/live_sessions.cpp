// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_sessions.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace macha {

using Why = LiveNotWatched::Why;

namespace {

LiveSessionsLimits checked(LiveSessionsLimits limits) {
    if (limits.channels == 0)
        throw std::invalid_argument("live sessions for no channels");
    return limits;
}

} // namespace

LiveSessions::LiveSessions(LiveSessionsLimits limits, const LiveChannels& channels, Sources sources,
                           LiveIngest& ingest, RetainedMemoryLedger& ledger, const TimeSource& time,
                           Logger& logger)
    : limits_(checked(limits)), channels_(channels), sources_(std::move(sources)), ingest_(ingest),
      ledger_(ledger), time_(time), logger_(logger) {}

LiveWatch LiveSessions::watch(std::string_view id, MediaContainer container) {
    {
        // A channel that has left the list plays on for those who watch it.
        Lock lock(mutex_);
        if (auto answer = known(id, container))
            return std::move(*answer);
    }
    const auto entry = channels_.find(id);
    if (!entry)
        return LiveNotWatched{Why::unknown, "there is no such channel"};
    if (!entry->available)
        return LiveNotWatched{Why::later, "the channel's source is down"};
    // Asked with no lock held: the ledger may have others give memory back.
    if (!room())
        return LiveNotWatched{Why::later, "the node's retained memory is full"};
    auto session = std::make_shared<LiveSession>(
        entry->channel.name, entry->channel.id, sources_.at(entry->source).get(), ingest_,
        limits_.window, ledger_, time_, logger_, limits_.times);
    session->join(container);
    {
        Lock lock(mutex_);
        // Another viewer may have come first.
        if (auto answer = known(id, container))
            return std::move(*answer);
        if (running_ + waiting_.size() >= limits_.channels)
            return LiveNotWatched{Why::later, "the node has " + std::to_string(limits_.channels) +
                                                  " channels open already"};
        waiting_.push_back({std::string(id), session});
        watched_.insert_or_assign(std::string(id), Watched{session, std::nullopt});
    }
    changed_.notify_one();
    return session;
}

std::optional<LiveWatch> LiveSessions::known(std::string_view id, MediaContainer container) {
    const auto now = time_.now();
    std::erase_if(watched_, [&](const auto& item) {
        const auto& until = item.second.refused_until;
        return until && now >= *until;
    });
    const auto found = watched_.find(id);
    if (found == watched_.end())
        return std::nullopt;
    const auto& session = found->second.session;
    if (session->join(container))
        return session;
    if (const auto status = session->status(container); status.refused)
        return LiveNotWatched{Why::refused, status.reason,
                              session->status().state != LiveSessionStatus::State::ended};
    return std::nullopt;
}

// For the shortest window, at the most bytes its limits allow it.
bool LiveSessions::room() const {
    const auto& window = limits_.window;
    const uint64_t shortest =
        window.max_bytes / static_cast<uint64_t>(window.listed / window.target) * 3;
    return ledger_
        .try_acquire(WorkClass::foreground, MemoryOwner::playback_segment,
                     std::max<uint64_t>(shortest, 1))
        .has_value();
}

void LiveSessions::run(const std::stop_token& stop) {
    while (true) {
        if (run_next(stop))
            continue;
        Lock lock(mutex_);
        const bool more = changed_.wait(
            lock.native(), stop, [this]() MACHA_REQUIRES(mutex_) { return !waiting_.empty(); });
        if (!more)
            return;
    }
}

bool LiveSessions::run_next(const std::stop_token& stop) {
    Waiting next;
    {
        Lock lock(mutex_);
        if (waiting_.empty())
            return false;
        next = std::move(waiting_.front());
        waiting_.pop_front();
        ++running_;
    }
    try {
        next.session->run(stop);
    } catch (...) {
        ended(next);
        throw;
    }
    ended(next);
    return true;
}

void LiveSessions::ended(const Waiting& done) {
    const bool refused = done.session->status().refused;
    Lock lock(mutex_);
    --running_;
    const auto found = watched_.find(done.id);
    // A viewer may have started another since this one ended.
    if (found == watched_.end() || found->second.session != done.session)
        return;
    if (refused)
        found->second.refused_until = time_.now() + limits_.refusal;
    else
        watched_.erase(found);
}

} // namespace macha
