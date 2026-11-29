// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace macha {

// Chromaprint's raw fingerprint: one 32-bit word per item of audio (about 124 ms
// at its default algorithm), in time order.
using AudioFingerprint = std::vector<uint32_t>;

struct FingerprintAlignmentLimits {
    // Two items match when they differ in at most this many bits.
    unsigned max_bit_errors{6};
    // A run survives this many unmatched items in a row: a cough, a dropped frame.
    size_t max_gap_items{4};
    // Offsets tried between two fingerprints, the best supported first.
    size_t max_candidate_shifts{8};
    // Exact word matches an offset needs before its diagonal is walked.
    size_t min_shift_support{4};
};

// A stretch two fingerprints share: from `a_start` in one and `b_start` in the
// other, `length` items long.
struct SharedRun {
    size_t a_start{};
    size_t b_start{};
    size_t length{};
    auto operator<=>(const SharedRun&) const = default;
};

// The longest stretch the two fingerprints share, if any.
std::optional<SharedRun> longest_shared_run(std::span<const uint32_t> a,
                                            std::span<const uint32_t> b,
                                            const FingerprintAlignmentLimits& limits = {});

// A stretch of one fingerprint, in items.
struct ItemRange {
    size_t start{};
    size_t length{};
    auto operator<=>(const ItemRange&) const = default;
};

// For each fingerprint of a season, the longest stretch it shares with at least
// `min_siblings` of the others, at least `min_items` long; nothing for one that
// shares none. Episodes of one season share their intro (or their credits, given
// their closing windows), and rarely anything else that long.
std::vector<std::optional<ItemRange>>
season_shared_ranges(const std::vector<AudioFingerprint>& season, size_t min_items,
                     size_t min_siblings = 2, const FingerprintAlignmentLimits& limits = {});

} // namespace macha
