// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace macha {

enum class FfmpegLogLevel : unsigned char {
    quiet,
    panic,
    fatal,
    error,
    warning,
    info,
    verbose,
    debug,
    trace,
};

FfmpegLogLevel parse_ffmpeg_log_level(std::string_view);

// Installs the process-wide libav log callback and libav's own threshold.
// Admitted messages bypass Macha's log-level filter and reach the same sink
// at mapped severity, keeping the two verbosities independent. Addresses in
// them are hidden.
void configure_ffmpeg_logging(FfmpegLogLevel);

// `text` with every URL cut to its scheme: a stream's address may hold a
// password or a token.
std::string without_addresses(std::string_view text);

} // namespace macha
