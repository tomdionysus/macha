// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/skip_segments.hpp"

#include "codec.hpp"
#include "crypto.hpp"
#include "media/fingerprint_alignment.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <regex>
#include <set>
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

namespace {
constexpr std::array<uint8_t, 8> fingerprint_magic{'M', 'F', 'P', 'R', '0', '0', '0', '1'};
} // namespace

Bytes encode_media_fingerprint(const MediaAudioFingerprint& fingerprint) {
    Writer w;
    w.raw(fingerprint_magic);
    w.i64(fingerprint.start_ms);
    w.u32(static_cast<uint32_t>(std::llround(std::max(0.0, fingerprint.item_ms) * 1000.0)));
    w.u32(static_cast<uint32_t>(fingerprint.words.size()));
    for (const auto word : fingerprint.words)
        w.u32(word);
    return w.take();
}

MediaAudioFingerprint decode_media_fingerprint(std::span<const uint8_t> data) {
    Reader r(data);
    const auto magic = r.raw(fingerprint_magic.size());
    if (!std::equal(magic.begin(), magic.end(), fingerprint_magic.begin()))
        throw DecodeError("bad media fingerprint");
    MediaAudioFingerprint out;
    out.start_ms = r.i64();
    out.item_ms = r.u32() / 1000.0;
    const auto count = r.u32();
    if (count > 1'000'000 || out.item_ms <= 0.0)
        throw DecodeError("bad media fingerprint length");
    out.words.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
        out.words.push_back(r.u32());
    r.finish();
    return out;
}

std::map<std::string, std::vector<SkipSegment>, std::less<>>
season_intro_segments(const std::map<std::string, MediaAudioFingerprint, std::less<>>& season) {
    std::map<std::string, std::vector<SkipSegment>, std::less<>> out;
    std::vector<std::string> ids;
    std::vector<AudioFingerprint> words;
    double item_ms = 0.0;
    for (const auto& [media_id, fingerprint] : season) {
        out[media_id];
        // One item length across the season: Chromaprint's is fixed per algorithm,
        // so a fingerprint made otherwise is left out of the matching.
        if (item_ms == 0.0)
            item_ms = fingerprint.item_ms;
        if (fingerprint.item_ms <= 0.0 || std::fabs(fingerprint.item_ms - item_ms) > 0.01)
            continue;
        ids.push_back(media_id);
        words.push_back(fingerprint.words);
    }
    if (item_ms <= 0.0 || ids.size() < 3)
        return out;
    const auto min_items = static_cast<size_t>(std::ceil(skip_segment_min_shared_ms / item_ms));
    const auto ranges = season_shared_ranges(words, min_items);
    for (size_t i = 0; i < ids.size(); ++i) {
        if (!ranges[i])
            continue;
        const auto& fingerprint = season.at(ids[i]);
        const auto start =
            fingerprint.start_ms +
            static_cast<int64_t>(std::llround(static_cast<double>(ranges[i]->start) * item_ms));
        const auto end =
            start +
            static_cast<int64_t>(std::llround(static_cast<double>(ranges[i]->length) * item_ms));
        out[ids[i]].push_back({SkipSegmentKind::intro, start, end, SkipSegmentSource::fingerprint});
    }
    return out;
}

std::vector<std::string> season_walk_order(std::vector<std::string> season_ids,
                                           std::string_view walk_key) {
    const auto rank = [&](const std::string& season_id) {
        std::string text(walk_key);
        text += '\n';
        text += season_id;
        return object_id(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    };
    std::vector<std::pair<ObjectId, std::string>> ranked;
    ranked.reserve(season_ids.size());
    for (auto& season_id : season_ids) {
        auto id = rank(season_id);
        ranked.emplace_back(id, std::move(season_id));
    }
    std::sort(ranked.begin(), ranked.end());
    std::vector<std::string> out;
    out.reserve(ranked.size());
    for (auto& [_, season_id] : ranked)
        out.push_back(std::move(season_id));
    return out;
}

std::vector<SkipSegment> merge_skip_segments(std::vector<SkipSegment> chapters,
                                             const std::vector<SkipSegment>& fingerprints) {
    std::set<SkipSegmentKind> named;
    for (const auto& segment : chapters)
        named.insert(segment.kind);
    for (const auto& segment : fingerprints)
        if (!named.contains(segment.kind))
            chapters.push_back(segment);
    std::stable_sort(chapters.begin(), chapters.end(),
                     [](const auto& a, const auto& b) { return a.start_ms < b.start_ms; });
    return chapters;
}

} // namespace macha
