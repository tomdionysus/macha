// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace macha {

// What a clear does with an owned or importable source, as the request said.
// `as_configured` follows the job's delete_source_on_clear, except that it
// refuses when an owned source would go with files that failed to import.
enum class ClearSource : uint8_t {
    as_configured = 0,
    keep = 1,
    remove = 2,
};

// The request body's word for it: "keep" or "delete". Anything else: nullopt.
inline std::optional<ClearSource> parse_clear_source(std::string_view word) {
    if (word == "keep")
        return ClearSource::keep;
    if (word == "delete")
        return ClearSource::remove;
    return std::nullopt;
}

inline std::string_view clear_source_name(ClearSource source) noexcept {
    switch (source) {
    case ClearSource::keep:
        return "keep";
    case ClearSource::remove:
        return "delete";
    case ClearSource::as_configured:
        break;
    }
    return "as_configured";
}

} // namespace macha
