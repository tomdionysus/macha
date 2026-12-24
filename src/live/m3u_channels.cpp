// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/m3u_channels.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace macha {
namespace {

constexpr std::string_view blanks = " \t\r";

std::string_view trimmed(std::string_view text) {
    const auto first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

// What follows `prefix` in `line`, when it starts with it.
bool take_prefix(std::string_view& line, std::string_view prefix) {
    if (!line.starts_with(prefix))
        return false;
    line.remove_prefix(prefix.size());
    return true;
}

using Attributes = std::map<std::string, std::string_view, std::less<>>;

// Reads key="value" pairs from the front of `text` and leaves it at the first
// comma outside quotes, or at its end.
Attributes take_attributes(std::string_view& text) {
    Attributes out;
    while (!text.empty() && text.front() != ',') {
        const auto end = text.find_first_of(" \t,=");
        if (end == std::string_view::npos || text[end] != '=') {
            // The length, or a stray word.
            text.remove_prefix(end == std::string_view::npos ? text.size() : end);
            text.remove_prefix(std::min(text.find_first_not_of(" \t"), text.size()));
            continue;
        }
        const auto key = text.substr(0, end);
        text.remove_prefix(end + 1);
        std::string_view value;
        if (text.starts_with('"')) {
            const auto close = text.find('"', 1);
            value = text.substr(1, close == std::string_view::npos ? close : close - 1);
            text.remove_prefix(close == std::string_view::npos ? text.size() : close + 1);
        } else {
            value = text.substr(0, text.find_first_of(" \t,"));
            text.remove_prefix(value.size());
        }
        out.emplace(key, trimmed(value));
        text.remove_prefix(std::min(text.find_first_not_of(" \t"), text.size()));
    }
    return out;
}

std::string_view attribute(const Attributes& attributes, std::string_view key) {
    const auto found = attributes.find(key);
    return found == attributes.end() ? std::string_view{} : found->second;
}

// What the lines before an address say of it.
struct Entry {
    Attributes attributes;
    std::string_view name;
    std::string_view group;
    std::map<std::string, std::string> headers;
};

void take_option(Entry& entry, std::string_view option) {
    const auto header = [&](const char* name) {
        const auto value = live_fitting_text(trimmed(option), live_text_max_bytes);
        if (!value.empty() &&
            std::ranges::none_of(value, [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
            entry.headers.insert_or_assign(name, value);
    };
    if (take_prefix(option, "http-user-agent="))
        header("User-Agent");
    else if (take_prefix(option, "http-referrer=") || take_prefix(option, "http-referer="))
        header("Referer");
}

std::string own_id(std::string_view wanted, std::set<std::string, std::less<>>& seen,
                   std::map<std::string, size_t, std::less<>>& times) {
    const auto base = live_fitting_text(wanted, live_id_max_bytes - 8); // room for its number
    auto& count = times[base];
    for (;;) {
        ++count;
        auto id = count == 1 ? base : base + "#" + std::to_string(count);
        if (seen.insert(id).second)
            return id;
    }
}

} // namespace

M3uChannelList parse_m3u_channels(std::string_view text) {
    take_prefix(text, "\xEF\xBB\xBF");
    M3uChannelList out;
    std::set<std::string, std::less<>> seen;
    std::map<std::string, size_t, std::less<>> times;
    Entry entry;
    bool a_list = false;
    while (!text.empty()) {
        const auto end = std::min(text.find('\n'), text.size());
        auto line = trimmed(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.empty())
            continue;
        if (line.starts_with("#EXT-X-"))
            throw M3uError("it is one stream's playlist, not a list of channels");
        if (take_prefix(line, "#EXTM3U")) {
            a_list = true;
            line = trimmed(line);
            const auto attributes = take_attributes(line);
            // Some lists name several, separated by commas; the first is taken.
            for (const auto* key : {"x-tvg-url", "url-tvg"}) {
                const auto urls = attribute(attributes, key);
                if (const auto url = urls.substr(0, urls.find(',')); live_image_url(url))
                    out.guide_url = url;
            }
        } else if (take_prefix(line, "#EXTINF:")) {
            a_list = true;
            entry.attributes = take_attributes(line);
            entry.name = line.empty() ? line : trimmed(line.substr(1));
        } else if (take_prefix(line, "#EXTGRP:")) {
            entry.group = trimmed(line);
        } else if (take_prefix(line, "#EXTVLCOPT:")) {
            take_option(entry, line);
        } else if (line.front() != '#') {
            if (!a_list)
                throw M3uError("it is not an M3U list");
            const auto said = std::exchange(entry, {});
            const auto of = [&](std::string_view key) { return attribute(said.attributes, key); };
            const auto name = said.name.empty() ? of("tvg-name") : said.name;
            if (name.empty() || !live_stream_url(line)) {
                ++out.passed_over;
                continue;
            }
            if (out.channels.size() == live_channels_max)
                throw M3uError("it has too many channels");
            const auto guide_id = of("tvg-id");
            const auto group = of("group-title");
            const auto logo = of("tvg-logo");
            M3uChannel channel;
            channel.channel = {
                own_id(guide_id.empty() ? name : guide_id, seen, times),
                live_fitting_text(name, live_name_max_bytes),
                live_fitting_text(of("tvg-chno"), live_id_max_bytes),
                live_fitting_text(group.empty() ? said.group : group, live_name_max_bytes),
                live_image_url(logo) ? std::string(logo) : std::string{}};
            channel.guide_id = guide_id;
            channel.url = line;
            channel.headers = said.headers;
            out.channels.push_back(std::move(channel));
        }
    }
    if (!a_list)
        throw M3uError("it is not an M3U list");
    return out;
}

} // namespace macha
