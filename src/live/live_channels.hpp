// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "live/live_protocol.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

// Whether a source may have this name: letters a-z, digits and '-'.
bool live_source_name(std::string_view name) noexcept;

// A channel as this node lists it.
struct LiveChannelEntry {
    std::string id; // "source:channel", unique over every source
    std::string source;
    bool available{}; // whether its source is up
    LiveChannel channel;
};

// What every live source last said: its channels, their guides and graphics.
// A source that goes down keeps what it said, marked not available, so a
// viewer's list does not empty while its plugin starts again.
//
// Each reader gets a whole snapshot that later messages do not change.
class LiveChannels {
  public:
    using Guide = std::vector<LiveProgramme>;
    using Graphics = std::vector<LiveGraphic>;

    // The sources in the order they are listed; each has a
    // live_source_name(), and no two the same. `detail_max_bytes` bounds the
    // guides and graphics kept for each source. Throws std::invalid_argument.
    LiveChannels(const std::vector<std::string>& sources, size_t detail_max_bytes);

    // `source` is one of the names given at construction; any other throws
    // std::out_of_range.
    void set_available(std::string_view source, bool available);
    // Replaces the source's channels. The guide and graphics of a channel no
    // longer there go with it.
    void set_channels(std::string_view source, std::vector<LiveChannel> channels);
    // False, and what was there stays, for a channel the source does not have
    // or when the source would keep more than detail_max_bytes.
    bool set_guide(std::string_view source, LiveGuideUpdate update);
    bool set_graphics(std::string_view source, LiveGraphicsUpdate update);

    // Every channel: by source, then in the order the source gave them.
    std::vector<LiveChannelEntry> list() const;
    std::optional<LiveChannelEntry> find(std::string_view id) const;
    // By a channel's global id; null for a channel that is not there, empty
    // for one its source has said nothing of.
    std::shared_ptr<const Guide> guide(std::string_view id) const;
    std::shared_ptr<const Graphics> graphics(std::string_view id) const;

  private:
    struct Detail {
        std::shared_ptr<const Guide> guide;
        std::shared_ptr<const Graphics> graphics;
        size_t guide_bytes{};
        size_t graphics_bytes{};
    };
    struct Source {
        std::string name;
        bool available{};
        std::shared_ptr<const std::vector<LiveChannel>> channels;
        std::map<std::string, size_t, std::less<>> position; // in channels, by its id
        std::map<std::string, Detail, std::less<>> detail;   // by the channel's id
        size_t detail_bytes{};
    };
    struct Found {
        const Source& source;
        const LiveChannel& channel;
    };

    Source& source_named(std::string_view name) MACHA_REQUIRES(mutex_);
    std::optional<Found> found(std::string_view id) const MACHA_REQUIRES(mutex_);
    const Detail* detail_of(const Found&) const MACHA_REQUIRES(mutex_);

    const size_t detail_max_bytes_;
    mutable Mutex mutex_;
    std::vector<Source> sources_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
