// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "media/media_engine.hpp"
#include "types.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

// A stretch of a media a viewer may skip: data only, each client presents its own
// skip button. `credits` also marks where an "up next" prompt may show.
enum class SkipSegmentKind { intro, recap, credits, preview };

// Where a segment came from, in rising precedence: chapter, fingerprint, manual.
enum class SkipSegmentSource { chapter, fingerprint, manual };

struct SkipSegment {
    SkipSegmentKind kind{};
    int64_t start_ms{};
    int64_t end_ms{};
    SkipSegmentSource source{};
    auto operator<=>(const SkipSegment&) const = default;
};

std::string_view skip_segment_kind_name(SkipSegmentKind) noexcept;
std::string_view skip_segment_source_name(SkipSegmentSource) noexcept;

// The kind a container chapter's title names, if any: intro, opening, OP; recap,
// previously; credits, end credits, ending, ED; preview, next time. Whole words, in
// any case.
std::optional<SkipSegmentKind> skip_segment_kind_for_chapter(std::string_view title);

// The segments a media's chapters name, in start order: adjacent chapters of one
// kind join, and a chapter with no positive length names nothing.
std::vector<SkipSegment> chapter_skip_segments(const std::vector<MediaChapter>& chapters);

// A media's opening-window fingerprint as the immutable DATA object it is stored
// as; decoding refuses anything else.
Bytes encode_media_fingerprint(const MediaAudioFingerprint&);
MediaAudioFingerprint decode_media_fingerprint(std::span<const uint8_t>);

// The shortest run of shared audio a season's matching names an intro.
inline constexpr int64_t skip_segment_min_shared_ms = 15'000;

// Each media of a season, by its opening-window fingerprint: the intro it shares
// with at least two of the others, else no segments. Every media named gets an
// entry, so a match that no longer holds is cleared.
std::map<std::string, std::vector<SkipSegment>, std::less<>>
season_intro_segments(const std::map<std::string, MediaAudioFingerprint, std::less<>>& season);

// The order a node sweeps seasons in: by the hash of its key (the node id), a
// newline and the season id, so each node starts where the others do not and
// skips what another has stored.
std::vector<std::string> season_walk_order(std::vector<std::string> season_ids,
                                           std::string_view walk_key);

// The segments a media answers with: its chapters', and a fingerprint segment
// only of a kind no chapter names. In start order.
std::vector<SkipSegment> merge_skip_segments(std::vector<SkipSegment> chapters,
                                             const std::vector<SkipSegment>& fingerprints);

} // namespace macha
