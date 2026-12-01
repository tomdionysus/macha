// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "media/media_engine.hpp"

#include <cstdint>
#include <optional>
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

} // namespace macha
