// SPDX-License-Identifier: GPL-3.0-or-later
#include "media/fingerprint_alignment.hpp"

#include <algorithm>
#include <bit>
#include <unordered_map>

namespace macha {
namespace {

// The longest run along one offset (`b` index = `a` index + shift), bridging gaps
// of at most `max_gap_items` unmatched items. A run starts and ends on a match.
std::optional<SharedRun> longest_run_at_shift(std::span<const uint32_t> a,
                                              std::span<const uint32_t> b, std::ptrdiff_t shift,
                                              const FingerprintAlignmentLimits& limits) {
    const auto a_size = static_cast<std::ptrdiff_t>(a.size());
    const auto b_size = static_cast<std::ptrdiff_t>(b.size());
    const auto first = std::max<std::ptrdiff_t>(0, -shift);
    const auto last = std::min<std::ptrdiff_t>(a_size, b_size - shift);
    std::optional<SharedRun> best;
    std::ptrdiff_t run_start = -1;
    std::ptrdiff_t last_match = -1;
    const auto close = [&] {
        if (run_start < 0)
            return;
        const auto length = static_cast<size_t>(last_match - run_start + 1);
        if (!best || length > best->length)
            best = SharedRun{static_cast<size_t>(run_start), static_cast<size_t>(run_start + shift),
                             length};
        run_start = -1;
    };
    for (auto i = first; i < last; ++i) {
        const auto differing =
            std::popcount(a[static_cast<size_t>(i)] ^ b[static_cast<size_t>(i + shift)]);
        if (static_cast<unsigned>(differing) <= limits.max_bit_errors) {
            if (run_start < 0)
                run_start = i;
            last_match = i;
        } else if (run_start >= 0 && static_cast<size_t>(i - last_match) > limits.max_gap_items) {
            close();
        }
    }
    close();
    return best;
}

} // namespace

std::optional<SharedRun> longest_shared_run(std::span<const uint32_t> a,
                                            std::span<const uint32_t> b,
                                            const FingerprintAlignmentLimits& limits) {
    if (a.empty() || b.empty())
        return {};
    // Offsets supported by exact matches: shared audio repeats words exactly often
    // enough, and a full search of every offset would cost a.size() * b.size().
    std::unordered_map<uint32_t, std::vector<size_t>> positions;
    positions.reserve(b.size());
    for (size_t j = 0; j < b.size(); ++j)
        positions[b[j]].push_back(j);
    std::unordered_map<std::ptrdiff_t, size_t> support;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto found = positions.find(a[i]);
        if (found == positions.end())
            continue;
        for (const auto j : found->second)
            ++support[static_cast<std::ptrdiff_t>(j) - static_cast<std::ptrdiff_t>(i)];
    }
    std::vector<std::pair<std::ptrdiff_t, size_t>> shifts;
    for (const auto& [shift, count] : support)
        if (count >= limits.min_shift_support)
            shifts.emplace_back(shift, count);
    std::sort(shifts.begin(), shifts.end(), [](const auto& x, const auto& y) {
        return x.second != y.second ? x.second > y.second : x.first < y.first;
    });
    if (shifts.size() > limits.max_candidate_shifts)
        shifts.resize(limits.max_candidate_shifts);

    std::optional<SharedRun> best;
    for (const auto& [shift, _] : shifts) {
        const auto run = longest_run_at_shift(a, b, shift, limits);
        if (run && (!best || run->length > best->length ||
                    (run->length == best->length && run->a_start < best->a_start)))
            best = run;
    }
    return best;
}

std::vector<std::optional<ItemRange>>
season_shared_ranges(const std::vector<AudioFingerprint>& season, size_t min_items,
                     size_t min_siblings, const FingerprintAlignmentLimits& limits) {
    std::vector<std::optional<ItemRange>> out(season.size());
    if (min_siblings == 0 || season.size() < min_siblings + 1)
        return out;
    for (size_t e = 0; e < season.size(); ++e) {
        // How many siblings share each item of this episode.
        std::vector<size_t> shared_by(season[e].size(), 0);
        for (size_t s = 0; s < season.size(); ++s) {
            if (s == e)
                continue;
            const auto run = longest_shared_run(season[e], season[s], limits);
            if (!run || run->length < min_items)
                continue;
            for (size_t i = run->a_start; i < run->a_start + run->length; ++i)
                ++shared_by[i];
        }
        // The longest stretch enough siblings share.
        size_t start = 0;
        for (size_t i = 0; i <= shared_by.size(); ++i) {
            const bool shared = i < shared_by.size() && shared_by[i] >= min_siblings;
            if (shared)
                continue;
            const auto length = i - start;
            if (length >= min_items && (!out[e] || length > out[e]->length))
                out[e] = ItemRange{start, length};
            start = i + 1;
        }
    }
    return out;
}

} // namespace macha
