// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/live_protocol.hpp"

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace macha {

struct M3uChannel {
    // Its id is the list's tvg-id, or else its name, never its address, which may
    // hold a password. The second of an id is "id#2", and so on.
    LiveChannel channel;
    std::string guide_id; // tvg-id: what a guide knows it by
    std::string url;
    std::map<std::string, std::string> headers; // the list's User-Agent and Referer
};

struct M3uChannelList {
    std::vector<M3uChannel> channels; // in the list's order
    std::string guide_url;            // of an XMLTV guide, when the list names one
    size_t passed_over{};             // entries with no name or no address Macha may open
};

class M3uError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// Reads an M3U list of channels. All it gives fits the live protocol. Throws
// M3uError for a text that is no such list, an HLS stream's own playlist included.
M3uChannelList parse_m3u_channels(std::string_view text);

} // namespace macha
