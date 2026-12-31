// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "contract/thread_safety.hpp"
#include "live/live_protocol.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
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

struct LiveSourceState {
    std::string name;
    bool available{};
};

// Every source and channel, as they stood at `revision`.
struct LiveListing {
    uint64_t revision{};
    uint64_t changed{}; // the revision that last changed any of this
    std::vector<LiveSourceState> sources;
    std::vector<LiveChannelEntry> channels; // by source, then in the order it gave them
};

// What is not as it was at an earlier revision.
struct LiveChanges {
    uint64_t revision{};               // now
    bool channels{};                   // the list, or whether a source is up
    std::vector<std::string> guides;   // the ids of the channels whose guide changed
    std::vector<std::string> graphics; // and of those whose graphics did
};

// What every live source last said: its channels, their guides and graphics.
// A source that goes down keeps what it said, marked not available, so a
// viewer's list does not empty while its plugin starts again.
//
// Each reader gets a whole snapshot that later messages do not change. Every
// change moves the revision on by one, and what a source says again unchanged
// moves nothing. A reader that takes the revision first, and what it wants
// after, misses no change by asking for those since.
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

    // 0 until a source says something.
    uint64_t revision() const;
    // The revision that last changed the listing.
    uint64_t listing_changed() const;
    LiveListing listing() const;
    // The revision that last changed a channel's guide; 0 for no such channel.
    uint64_t guide_changed(std::string_view id) const;
    // A channel new to the list counts as changed in all it has. With `ids`,
    // guides and graphics are of those channels only.
    LiveChanges changes_since(uint64_t revision,
                              std::optional<std::span<const std::string>> ids = {}) const;

    // Calls `wake` once, when the revision is next moved past `revision`: on the
    // thread that moved it, with nothing locked. It is not called once what is
    // returned has been let go. Null, and never called, when the revision is
    // past it already.
    using Wake = std::function<void()>;
    std::shared_ptr<const Wake> wake_after(uint64_t revision, Wake wake) const;

  private:
    struct Detail {
        std::shared_ptr<const Guide> guide;
        std::shared_ptr<const Graphics> graphics;
        size_t guide_bytes{};
        size_t graphics_bytes{};
    };
    // Where a channel is, and the revisions of its last changes.
    struct Place {
        size_t index{};
        uint64_t guide_changed{};
        uint64_t graphics_changed{};
    };
    struct Source {
        std::string name;
        bool available{};
        std::shared_ptr<const std::vector<LiveChannel>> channels;
        std::map<std::string, Place, std::less<>> places;  // in channels, by its id
        std::map<std::string, Detail, std::less<>> detail; // by the channel's id
        size_t detail_bytes{};
    };
    struct Found {
        const Source& source;
        const LiveChannel& channel;
        const Place& place;
    };

    using Woken = std::vector<std::shared_ptr<const Wake>>;

    // Moves the revision on; who waited is to be woken once unlocked.
    Woken move_on() MACHA_REQUIRES(mutex_);
    static void wake_all(const Woken& woken);
    Source& source_named(std::string_view name) MACHA_REQUIRES(mutex_);
    std::optional<Found> found(std::string_view id) const MACHA_REQUIRES(mutex_);
    const Detail* detail_of(const Found&) const MACHA_REQUIRES(mutex_);

    const size_t detail_max_bytes_;
    mutable Mutex mutex_;
    std::vector<Source> sources_ MACHA_GUARDED_BY(mutex_);
    uint64_t revision_ MACHA_GUARDED_BY(mutex_){};
    uint64_t list_changed_ MACHA_GUARDED_BY(mutex_){};
    // Waiting changes nothing that a reader sees.
    mutable std::vector<std::weak_ptr<const Wake>> waiting_ MACHA_GUARDED_BY(mutex_);
};

} // namespace macha
