// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "json.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace macha {

// What a live-input plugin and Macha say to each other: one JSON object a line,
// its "type" naming the message. A plugin is a separate program and not
// trusted: what it says is bounded and checked here, and one bad line ends it.
inline constexpr uint64_t live_protocol_version = 1;
inline constexpr size_t live_line_max_bytes = size_t{8} * 1024 * 1024;
inline constexpr size_t live_channels_max = 20'000;
inline constexpr size_t live_programmes_max = 2'000; // of one channel
inline constexpr size_t live_graphics_max = 64;      // of one channel
inline constexpr size_t live_id_max_bytes = 256;
inline constexpr size_t live_name_max_bytes = 512;
inline constexpr size_t live_text_max_bytes = 4096;
inline constexpr size_t live_url_max_bytes = 8192;
inline constexpr size_t live_headers_max = 32;

struct LiveChannel {
    std::string id; // the plugin's own
    std::string name;
    std::string number; // as shown, "5.1" included
    std::string group;
    std::string logo_url;
    bool operator==(const LiveChannel&) const = default;
};

struct LiveProgramme {
    int64_t start_unix_ms{};
    int64_t end_unix_ms{};
    std::string title;
    std::string description;
    std::string category;
    std::string artwork_url;
    std::string id{}; // the plugin's own, or empty
    std::string subtitle{};
    std::string episode{}; // as shown
    // Unset where the plugin does not say.
    std::optional<bool> live{};
    std::optional<bool> repeat{};
    bool operator==(const LiveProgramme&) const = default;
};

// Drawn by the client over the picture: a text or an image, never both.
struct LiveGraphic {
    std::string id;
    std::string kind; // the plugin's word for it: "score", "ticker"
    std::string text;
    std::string image_url;
    // When it is shown; unset is from now on, or until it is replaced.
    std::optional<int64_t> start_unix_ms;
    std::optional<int64_t> end_unix_ms;
    bool operator==(const LiveGraphic&) const = default;
};

// The plugin's messages. Each list replaces the one before it.
struct LiveHello {
    std::string name;
};
struct LiveChannelsUpdate {
    std::vector<LiveChannel> channels;
};
struct LiveGuideUpdate {
    std::string channel;
    std::vector<LiveProgramme> programmes; // by start
};
struct LiveGraphicsUpdate {
    std::string channel;
    std::vector<LiveGraphic> graphics;
};
// The answers to open(), by its request number.
struct LiveStreamOpened {
    uint64_t request{};
    std::string url;
    std::map<std::string, std::string> headers; // sent when it is fetched
};
struct LiveStreamRefused {
    uint64_t request{};
    std::string reason;
};
using LiveMessage = std::variant<LiveHello, LiveChannelsUpdate, LiveGuideUpdate, LiveGraphicsUpdate,
                                 LiveStreamOpened, LiveStreamRefused>;

class LiveProtocolError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// One line without its newline. Throws LiveProtocolError for anything that is
// not a whole, bounded message of this version; fields it does not know are
// passed over.
LiveMessage parse_live_message(std::string_view line);

// What a plugin checks its own words with, since one bad line ends it.
bool live_image_url(std::string_view url) noexcept;
bool live_stream_url(std::string_view url) noexcept;
// `text` as UTF-8 of at most `max` bytes: what is ill-formed becomes U+FFFD, and
// what is too long is cut between two characters.
std::string live_fitting_text(std::string_view text, size_t max);

// Macha's messages, newline included. `config` is the source's own, which
// Macha hands on unread: a plugin has no file to read it from.
std::string live_hello_line(const Json::Object& config);
std::string live_open_line(uint64_t request, std::string_view channel);
std::string live_close_line(uint64_t request);

} // namespace macha
