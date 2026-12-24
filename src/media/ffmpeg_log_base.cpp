// SPDX-License-Identifier: GPL-3.0-or-later
#include "media/ffmpeg_log.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>

namespace macha {

FfmpegLogLevel parse_ffmpeg_log_level(std::string_view value) {
    std::string level(value);
    std::transform(level.begin(), level.end(), level.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (level == "QUIET")
        return FfmpegLogLevel::quiet;
    if (level == "PANIC")
        return FfmpegLogLevel::panic;
    if (level == "FATAL")
        return FfmpegLogLevel::fatal;
    if (level == "ERROR")
        return FfmpegLogLevel::error;
    if (level == "WARN" || level == "WARNING")
        return FfmpegLogLevel::warning;
    if (level == "INFO")
        return FfmpegLogLevel::info;
    if (level == "VERBOSE")
        return FfmpegLogLevel::verbose;
    if (level == "DEBUG")
        return FfmpegLogLevel::debug;
    if (level == "TRACE" || level == "ALL")
        return FfmpegLogLevel::trace;
    throw std::runtime_error(
        "invalid FFmpeg log level: " + std::string(value) +
        " (expected QUIET, PANIC, FATAL, ERROR, WARN, INFO, VERBOSE, DEBUG or TRACE)");
}

std::string without_addresses(std::string_view text) {
    static constexpr std::string_view mark{"://"};
    std::string out;
    for (;;) {
        const auto at = text.find(mark);
        if (at == std::string_view::npos)
            return out.append(text);
        out.append(text.substr(0, at + mark.size())).append("...");
        text.remove_prefix(at + mark.size());
        text.remove_prefix(std::min(text.find_first_of(" \t\r\n'\"<>"), text.size()));
    }
}

} // namespace macha
