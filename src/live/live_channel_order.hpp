// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/catalogue_order.hpp"
#include "live/live_channels.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

enum class LiveChannelSort : uint8_t {
    listed, // as the sources gave them
    listed_descending,
    number,
    number_descending,
    name,
    name_descending
};
inline constexpr size_t live_channel_sort_count = 6;

// The parts of a channel's number, most significant first: {5, 10} for "5.10"
// or "5-10". Empty for what does not begin with a digit.
std::vector<uint64_t> live_channel_number(std::string_view number);

// A place in one sort: that of a channel with these values, there or not.
struct LiveChannelPosition {
    bool numbered{true}; // whether it has what the sort goes by
    std::string key;
    uint32_t listed{}; // its place in the listing, which settles ties
};

// A position as clients carry it: opaque text, good for its sort and for one
// version of the collation.
class StaleLiveCursor : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};
std::string encode_live_cursor(const LiveChannelPosition& position, LiveChannelSort sort,
                               std::string_view collation);
// Throws StaleLiveCursor for another version's cursor, and DecodeError for what
// is no cursor, or another sort's.
LiveChannelPosition decode_live_cursor(std::string_view cursor, LiveChannelSort sort,
                                       std::string_view collation);

struct LiveChannelQuery {
    LiveChannelSort sort{LiveChannelSort::listed};
    std::string source; // empty is every one, as for the two below
    std::optional<std::string> group;
    std::string name_prefix;       // accents and case ignored
    std::vector<uint64_t> number;  // this number and those under it: 5 finds 5.1
    std::optional<bool> available; // only those whose source is up, or is not
    // The page starts after `after` when it is set, else it is the page, of
    // those `limit` long, that holds the channel `around`, else at `offset`.
    std::optional<LiveChannelPosition> after;
    std::string around;
    size_t offset{};
    size_t limit{};
};

struct LiveChannelPage {
    std::vector<const LiveChannelEntry*> channels; // in the order's listing
    size_t total{};                                // channels the filters keep
    size_t offset{};                               // the first one's place among them
    std::optional<LiveChannelPosition> next;       // the last one's place, when more follow
};

struct LiveChannelGroup {
    std::string name;
    size_t channels{};
};

// One listing in every sort. Ties go by the listed place, ascending in every
// sort, and a channel without a number is last under both number sorts.
class LiveChannelOrder {
  public:
    LiveChannelOrder(LiveListing listing, const TitleCollator& collator);
    LiveChannelOrder(const LiveChannelOrder&) = delete;
    LiveChannelOrder& operator=(const LiveChannelOrder&) = delete;

    const LiveListing& listing() const noexcept {
        return listing_;
    }
    // Nothing when `around` names a channel that the filters do not keep.
    std::optional<LiveChannelPage> page(const LiveChannelQuery& query) const;
    // In the order they are first listed; a channel in no group is in none.
    std::vector<LiveChannelGroup> groups(std::string_view source) const;

  private:
    struct Entry {
        std::string name_key;
        std::string name_literal; // what a name prefix is compared with
        std::vector<uint64_t> number;
    };
    LiveChannelPosition position(LiveChannelSort sort, uint32_t listed) const;
    bool keeps(const LiveChannelQuery& query, std::string_view literal, uint32_t listed) const;

    const LiveListing listing_;
    const TitleCollator& collator_;
    std::vector<Entry> entries_; // beside listing_.channels
    std::array<std::vector<uint32_t>, live_channel_sort_count> orders_;
};

} // namespace macha
