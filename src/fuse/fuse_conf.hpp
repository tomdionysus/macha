// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace macha {

// Why a FUSE mount with allow_other cannot be made, or nothing when it can. A process that is not
// root may pass allow_other only when /etc/fuse.conf says user_allow_other; without it libfuse
// refuses after the mount point is set up, with a message that does not name the file. `fuse_conf`
// is that file's text, or nothing when it cannot be read. Macha never edits the file: it belongs to
// the fuse package.
inline std::optional<std::string> allow_other_refusal(bool allow_other, bool root,
                                                      std::optional<std::string_view> fuse_conf) {
    if (!allow_other || root)
        return std::nullopt;
    if (fuse_conf) {
        std::string_view rest = *fuse_conf;
        while (!rest.empty()) {
            const auto end = rest.find('\n');
            auto line = rest.substr(0, end);
            rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
            if (const auto hash = line.find('#'); hash != std::string_view::npos)
                line = line.substr(0, hash);
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
                line.remove_prefix(1);
            while (!line.empty() &&
                   (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
                line.remove_suffix(1);
            if (line == "user_allow_other")
                return std::nullopt;
        }
    }
    return std::string(
        "fuse.allow_other needs user_allow_other in /etc/fuse.conf when Macha does not run as "
        "root: add that line to /etc/fuse.conf, or set fuse.allow_other: false");
}

} // namespace macha
