// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_protocol.hpp"

#include "json.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <span>
#include <unicode/utf8.h>
#include <utility>

namespace macha {
namespace {

[[noreturn]] void refuse(std::string_view field, std::string_view why) {
    throw LiveProtocolError(std::string(field) + " " + std::string(why));
}

bool well_formed_utf8(std::string_view text) {
    const auto size = static_cast<int32_t>(text.size());
    for (int32_t at = 0; at < size;) {
        UChar32 c = 0;
        U8_NEXT(text.data(), at, size, c);
        if (c < 0)
            return false;
    }
    return true;
}

// Absent and null are the empty text.
std::string text_of(const Json& object, std::string_view field, size_t max) {
    const auto* value = object.find(field);
    if (!value || value->isNull())
        return {};
    if (!value->isString())
        refuse(field, "is not a string");
    const auto& text = value->asString();
    if (text.size() > max)
        refuse(field, "is too long");
    if (!well_formed_utf8(text))
        refuse(field, "is not UTF-8");
    return text;
}

std::string required_text(const Json& object, std::string_view field, size_t max) {
    auto text = text_of(object, field, max);
    if (text.empty())
        refuse(field, "is missing");
    return text;
}

constexpr std::array<std::string_view, 2> image_schemes{"http", "https"};
constexpr std::array<std::string_view, 5> stream_schemes{"http", "https", "srt", "rtmp", "rtmps"};

// Why `url` is not an absolute URL of one of `schemes`, free of spaces and
// control characters; empty when it is. Never a file or a bare path: a plugin
// must not name the node's own files.
std::string_view url_fault(std::string_view url,
                           std::span<const std::string_view> schemes) noexcept {
    const auto colon = url.find("://");
    if (colon == std::string_view::npos || colon + 3 == url.size())
        return "is not an absolute URL";
    const auto same = [](char a, char b) {
        return (a >= 'A' && a <= 'Z' ? static_cast<char>(a - 'A' + 'a') : a) == b;
    };
    if (std::ranges::none_of(schemes, [&](std::string_view scheme) {
            return std::ranges::equal(url.substr(0, colon), scheme, same);
        }))
        return "has a scheme that is not allowed";
    if (std::ranges::any_of(url, [](unsigned char c) { return c <= 0x20 || c == 0x7f; }))
        return "holds a space or a control character";
    return {};
}

void check_url(std::string_view url, std::string_view field,
               std::span<const std::string_view> schemes) {
    if (const auto fault = url_fault(url, schemes); !fault.empty())
        refuse(field, fault);
}

std::string image_url(const Json& object, std::string_view field) {
    auto url = text_of(object, field, live_url_max_bytes);
    if (!url.empty())
        check_url(url, field, image_schemes);
    return url;
}

uint64_t whole_number(const Json& object, std::string_view field) {
    const auto* value = object.find(field);
    if (!value || !value->isUInt64())
        refuse(field, "is not a whole number");
    return value->asUInt64();
}

std::optional<int64_t> time_of(const Json& object, std::string_view field) {
    const auto* value = object.find(field);
    if (!value || value->isNull())
        return std::nullopt;
    if (!value->isUInt64() || value->asUInt64() > static_cast<uint64_t>(INT64_MAX))
        refuse(field, "is not a time in milliseconds");
    return value->asInt64();
}

// Absent and null are not known.
std::optional<bool> flag_of(const Json& object, std::string_view field) {
    const auto* value = object.find(field);
    if (!value || value->isNull())
        return std::nullopt;
    if (!value->isBool())
        refuse(field, "is not true or false");
    return value->asBool();
}

const Json::Array& list_of(const Json& object, std::string_view field, size_t max) {
    const auto* value = object.find(field);
    if (!value || !value->isArray())
        refuse(field, "is not a list");
    const auto& list = value->asArray();
    if (list.size() > max)
        refuse(field, "has too many entries");
    if (!std::ranges::all_of(list, [](const Json& entry) { return entry.isObject(); }))
        refuse(field, "has an entry that is not an object");
    return list;
}

LiveMessage hello(const Json& root) {
    if (whole_number(root, "version") != live_protocol_version)
        refuse("version", "is not one this node speaks");
    return LiveHello{required_text(root, "name", live_name_max_bytes)};
}

LiveMessage channels(const Json& root) {
    LiveChannelsUpdate out;
    std::set<std::string, std::less<>> seen;
    for (const auto& entry : list_of(root, "channels", live_channels_max)) {
        LiveChannel channel{required_text(entry, "id", live_id_max_bytes),
                            required_text(entry, "name", live_name_max_bytes),
                            text_of(entry, "number", live_id_max_bytes),
                            text_of(entry, "group", live_name_max_bytes), image_url(entry, "logo")};
        if (!seen.insert(channel.id).second)
            refuse("channels", "names an id twice");
        out.channels.push_back(std::move(channel));
    }
    return out;
}

LiveMessage guide(const Json& root) {
    LiveGuideUpdate out{required_text(root, "channel", live_id_max_bytes), {}};
    for (const auto& entry : list_of(root, "programmes", live_programmes_max)) {
        const auto start = time_of(entry, "start_unix_ms");
        const auto end = time_of(entry, "end_unix_ms");
        if (!start || !end || *end <= *start)
            refuse("programmes", "has an entry that does not end after it starts");
        out.programmes.push_back({*start, *end, required_text(entry, "title", live_name_max_bytes),
                                  text_of(entry, "description", live_text_max_bytes),
                                  text_of(entry, "category", live_name_max_bytes),
                                  image_url(entry, "artwork"),
                                  text_of(entry, "id", live_id_max_bytes),
                                  text_of(entry, "subtitle", live_name_max_bytes),
                                  text_of(entry, "episode", live_id_max_bytes),
                                  flag_of(entry, "live"), flag_of(entry, "repeat")});
    }
    std::ranges::stable_sort(out.programmes, {}, &LiveProgramme::start_unix_ms);
    return out;
}

LiveMessage graphics(const Json& root) {
    LiveGraphicsUpdate out{required_text(root, "channel", live_id_max_bytes), {}};
    std::set<std::string, std::less<>> seen;
    for (const auto& entry : list_of(root, "graphics", live_graphics_max)) {
        LiveGraphic graphic{required_text(entry, "id", live_id_max_bytes),
                            required_text(entry, "kind", live_id_max_bytes),
                            text_of(entry, "text", live_text_max_bytes),
                            image_url(entry, "image"),
                            time_of(entry, "start_unix_ms"),
                            time_of(entry, "end_unix_ms")};
        if (graphic.text.empty() == graphic.image_url.empty())
            refuse("graphics", "has an entry that is not one text or one image");
        if (graphic.start_unix_ms && graphic.end_unix_ms &&
            *graphic.end_unix_ms <= *graphic.start_unix_ms)
            refuse("graphics", "has an entry that does not end after it starts");
        if (!seen.insert(graphic.id).second)
            refuse("graphics", "names an id twice");
        out.graphics.push_back(std::move(graphic));
    }
    return out;
}

// A name is an HTTP token and a value holds no control character, so neither
// can add a header or a request of its own.
bool header_name(std::string_view name) {
    constexpr std::string_view marks = "!#$%&'*+-.^_`|~";
    return !name.empty() && std::ranges::all_of(name, [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               marks.find(c) != std::string_view::npos;
    });
}

LiveMessage stream(const Json& root) {
    LiveStreamOpened out;
    out.request = whole_number(root, "request");
    out.url = required_text(root, "url", live_url_max_bytes);
    check_url(out.url, "url", stream_schemes);
    const auto* headers = root.find("headers");
    if (!headers || headers->isNull())
        return out;
    if (!headers->isObject() || headers->asObject().size() > live_headers_max)
        refuse("headers", "is not a bounded object");
    for (const auto& [name, value] : headers->asObject()) {
        if (name.size() > live_id_max_bytes || !header_name(name))
            refuse("headers", "has a name that is not a header's");
        if (!value.isString() || value.asString().size() > live_text_max_bytes ||
            std::ranges::any_of(value.asString(),
                                [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
            refuse("headers", "has a value that is not a header's");
        out.headers.emplace(name, value.asString());
    }
    return out;
}

LiveMessage refused(const Json& root) {
    return LiveStreamRefused{whole_number(root, "request"),
                             required_text(root, "reason", live_text_max_bytes)};
}

std::string line_of(Json::Object object) {
    return Json(std::move(object)).dump() + "\n";
}

} // namespace

LiveMessage parse_live_message(std::string_view line) {
    if (line.size() > live_line_max_bytes)
        refuse("line", "is too long");
    Json root;
    try {
        root = Json::parse(line);
    } catch (const JsonError& error) {
        refuse("line", error.what());
    }
    if (!root.isObject())
        refuse("line", "is not an object");
    using Reader = LiveMessage (*)(const Json&);
    static constexpr std::array<std::pair<std::string_view, Reader>, 6> readers{{
        {"hello", hello},
        {"channels", channels},
        {"guide", guide},
        {"graphics", graphics},
        {"stream", stream},
        {"refused", refused},
    }};
    const auto type = required_text(root, "type", live_id_max_bytes);
    for (const auto& [name, read] : readers)
        if (name == type)
            return read(root);
    refuse("type", "is not a message this node knows");
}

bool live_image_url(std::string_view url) noexcept {
    return url.size() <= live_url_max_bytes && url_fault(url, image_schemes).empty();
}

bool live_stream_url(std::string_view url) noexcept {
    return url.size() <= live_url_max_bytes && url_fault(url, stream_schemes).empty();
}

std::string live_fitting_text(std::string_view text, size_t max) {
    constexpr std::string_view replacement = "\xEF\xBF\xBD";
    // No more is read than can fit, whatever its size.
    const auto size = static_cast<int32_t>(std::min(text.size(), max + U8_MAX_LENGTH));
    std::string out;
    for (int32_t at = 0; at < size;) {
        const auto begin = at;
        UChar32 c = 0;
        U8_NEXT(text.data(), at, size, c);
        const auto next =
            c < 0 ? replacement
                  : text.substr(static_cast<size_t>(begin), static_cast<size_t>(at - begin));
        if (out.size() + next.size() > max)
            break;
        out += next;
    }
    return out;
}

std::string live_hello_line(const Json::Object& config) {
    return line_of({{"type", "hello"}, {"version", live_protocol_version}, {"config", config}});
}

std::string live_open_line(uint64_t request, std::string_view channel) {
    return line_of({{"type", "open"}, {"request", request}, {"channel", std::string(channel)}});
}

std::string live_close_line(uint64_t request) {
    return line_of({{"type", "close"}, {"request", request}});
}

} // namespace macha
