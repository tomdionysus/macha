// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/skip_segments.hpp"

#include <algorithm>
#include <regex>
#include <string>

namespace macha {

std::string_view skip_segment_kind_name(SkipSegmentKind kind) noexcept {
    switch (kind) {
    case SkipSegmentKind::intro:
        return "intro";
    case SkipSegmentKind::recap:
        return "recap";
    case SkipSegmentKind::credits:
        return "credits";
    case SkipSegmentKind::preview:
        return "preview";
    }
    return "intro";
}

std::string_view skip_segment_source_name(SkipSegmentSource source) noexcept {
    switch (source) {
    case SkipSegmentSource::chapter:
        return "chapter";
    case SkipSegmentSource::fingerprint:
        return "fingerprint";
    case SkipSegmentSource::manual:
        return "manual";
    }
    return "chapter";
}

std::optional<SkipSegmentKind> skip_segment_kind_for_chapter(std::string_view title) {
    // A chapter of one of these parts is titled by it, from its first word, with
    // at most a qualifier after: "Opening Credits", "Intro (cont.)", "Ending 2".
    // "The Opening Move" is a chapter of the story.
    static const std::string tail =
        R"((?:[\s:.-]*(?:credits|titles|song|theme|sequence|part\s*[0-9]+|[0-9]+|\([^)]*\)))*[\s.]*$)";
    static const std::regex intro(R"(^\s*(?:opening|intro(?:duction)?))" + tail, std::regex::icase);
    static const std::regex recap(R"(^\s*(?:recap\b.*|previously\b.*)$)", std::regex::icase);
    static const std::regex credits(
        R"(^\s*(?:(?:end(?:ing)?|closing)\s+credits|credits|ending|outro))" + tail,
        std::regex::icase);
    static const std::regex preview(
        R"(^\s*(?:preview|next\s+time\b.*|next\s+episode(?:\s+preview)?))" + tail,
        std::regex::icase);
    // Anime chapters name the opening and ending songs "OP" and "ED", as the whole
    // title ("ED 2"); as words in a longer title they mean other things.
    static const std::regex op_ed(R"(^\s*(op|ed)(?:\s*[0-9]{1,2})?\s*$)", std::regex::icase);
    const std::string owned(title);
    if (std::smatch abbreviation; std::regex_match(owned, abbreviation, op_ed))
        return (abbreviation[1].str()[0] == 'o' || abbreviation[1].str()[0] == 'O')
                   ? SkipSegmentKind::intro
                   : SkipSegmentKind::credits;
    // "Next time" and "previously" before any word inside them is read as another kind.
    if (std::regex_match(owned, preview))
        return SkipSegmentKind::preview;
    if (std::regex_match(owned, recap))
        return SkipSegmentKind::recap;
    if (std::regex_match(owned, intro))
        return SkipSegmentKind::intro;
    if (std::regex_match(owned, credits))
        return SkipSegmentKind::credits;
    return {};
}

std::vector<SkipSegment> chapter_skip_segments(const std::vector<MediaChapter>& chapters) {
    std::vector<MediaChapter> ordered(chapters.begin(), chapters.end());
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& a, const auto& b) { return a.start_ms < b.start_ms; });
    std::vector<SkipSegment> out;
    for (const auto& chapter : ordered) {
        if (chapter.start_ms < 0 || chapter.end_ms <= chapter.start_ms)
            continue;
        const auto kind = skip_segment_kind_for_chapter(chapter.title);
        if (!kind)
            continue;
        if (!out.empty() && out.back().kind == *kind && out.back().end_ms >= chapter.start_ms) {
            out.back().end_ms = std::max(out.back().end_ms, chapter.end_ms);
            continue;
        }
        out.push_back({*kind, chapter.start_ms, chapter.end_ms, SkipSegmentSource::chapter});
    }
    return out;
}

} // namespace macha
