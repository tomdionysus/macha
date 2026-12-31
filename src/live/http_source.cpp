// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/http_source.hpp"

#include "live/live_protocol.hpp"
#include "live/xmltv_guide.hpp"

#include <algorithm>
#include <optional>
#include <strings.h>
#include <utility>

namespace macha {
namespace {

using namespace std::chrono_literals;

constexpr uint64_t list_max_bytes = uint64_t{32} * 1024 * 1024;
constexpr uint64_t guide_max_bytes = uint64_t{1024} * 1024 * 1024; // unpacked, never held whole
constexpr auto refresh_min = 60s;
constexpr auto refresh_max = std::chrono::seconds(7 * 24h);
constexpr auto list_refresh = std::chrono::seconds(1h);
constexpr auto guide_refresh = std::chrono::seconds(6h);
// The guide is read a day further than the week it is meant to cover, and read
// whole once a day even when unchanged, since its later days were passed over.
constexpr auto guide_window = std::chrono::milliseconds(8 * 24h);
constexpr auto guide_whole_every = 24h;

[[noreturn]] void refuse(std::string_view field, std::string_view why) {
    throw LiveHttpConfigError(std::string(field) + " " + std::string(why));
}

const Json* section(const Json& config, std::string_view name) {
    const auto* value = config.find(name);
    if (!value || value->isNull())
        return nullptr;
    if (!value->isObject())
        refuse(name, "is not an object");
    return value;
}

// Checked as the protocol will check them, so that none can end the plugin later.
std::map<std::string, std::string> headers_of(const Json* from, const std::string& where) {
    const auto* headers = from ? from->find("headers") : nullptr;
    if (!headers || headers->isNull())
        return {};
    // A channel may bring its own User-Agent and Referer.
    if (!headers->isObject() || headers->asObject().size() > live_headers_max - 2)
        refuse(where + ".headers", "is not a bounded object");
    try {
        const auto line = Json(Json::Object{{"type", "stream"},
                                            {"request", uint64_t{0}},
                                            {"url", "http://localhost/"},
                                            {"headers", *headers}})
                              .dump();
        return std::get<LiveStreamOpened>(parse_live_message(line)).headers;
    } catch (const LiveProtocolError& error) {
        refuse(where, error.what());
    }
}

LiveHttpConfig::Document document(const Json* from, const std::string& where,
                                  std::chrono::seconds refresh) {
    LiveHttpConfig::Document out{{}, headers_of(from, where), refresh};
    if (!from)
        return out;
    if (const auto* url = from->find("url"); url && !url->isNull()) {
        if (!url->isString() || !live_image_url(url->asString()))
            refuse(where + ".url", "is not an http or https address");
        out.url = url->asString();
    }
    if (const auto* every = from->find("refresh_seconds"); every && !every->isNull()) {
        if (!every->isUInt64() || every->asUInt64() < static_cast<uint64_t>(refresh_min.count()) ||
            every->asUInt64() > static_cast<uint64_t>(refresh_max.count()))
            refuse(where + ".refresh_seconds", "is not from 60 to 604800");
        out.refresh = std::chrono::seconds(every->asInt64());
    }
    return out;
}

// `over` wins, a header's name being the same in any case.
std::map<std::string, std::string> merged(std::map<std::string, std::string> headers,
                                          const std::map<std::string, std::string>& over) {
    for (const auto& [name, value] : over) {
        std::erase_if(headers, [&name = name](const auto& header) {
            return ::strcasecmp(header.first.c_str(), name.c_str()) == 0;
        });
        headers.emplace(name, value);
    }
    return headers;
}

std::string line_of(Json::Object object) {
    return Json(std::move(object)).dump() + "\n";
}

void put(Json::Object& object, const char* field, const std::string& text) {
    if (!text.empty())
        object.emplace(field, text);
}

std::string channels_line(const std::vector<M3uChannel>& channels, bool logos) {
    Json::Array out;
    out.reserve(channels.size());
    for (const auto& entry : channels) {
        const auto& channel = entry.channel;
        Json::Object object{{"id", channel.id}, {"name", channel.name}};
        put(object, "number", channel.number);
        put(object, "group", channel.group);
        if (logos)
            put(object, "logo", channel.logo_url);
        out.emplace_back(std::move(object));
    }
    return line_of({{"type", "channels"}, {"channels", std::move(out)}});
}

std::string guide_line(const std::string& channel, const std::vector<LiveProgramme>& programmes,
                       bool details) {
    Json::Array out;
    out.reserve(programmes.size());
    for (const auto& programme : programmes) {
        Json::Object object{{"start_unix_ms", programme.start_unix_ms},
                            {"end_unix_ms", programme.end_unix_ms},
                            {"title", programme.title}};
        put(object, "category", programme.category);
        put(object, "subtitle", programme.subtitle);
        put(object, "episode", programme.episode);
        if (programme.live)
            object.emplace("live", *programme.live);
        if (programme.repeat)
            object.emplace("repeat", *programme.repeat);
        if (details) {
            put(object, "description", programme.description);
            put(object, "artwork", programme.artwork_url);
        }
        out.emplace_back(std::move(object));
    }
    return line_of({{"type", "guide"}, {"channel", channel}, {"programmes", std::move(out)}});
}

// A line too long would end the plugin, so it goes without its larger parts.
template <typename Make> std::string fitting_line(const Make& make) {
    auto line = make(true);
    if (line.size() > live_line_max_bytes)
        line = make(false);
    if (line.size() > live_line_max_bytes)
        throw std::runtime_error("is too large to pass on");
    return line;
}

std::set<std::string, std::less<>> guide_ids(const M3uChannelList& list) {
    std::set<std::string, std::less<>> out;
    for (const auto& entry : list.channels)
        if (!entry.guide_id.empty())
            out.insert(entry.guide_id);
    return out;
}

} // namespace

LiveHttpConfig live_http_config(std::string_view hello) {
    Json root;
    try {
        root = Json::parse(hello);
    } catch (const JsonError&) {
        refuse("hello", "is not JSON");
    }
    const auto* type = root.isObject() ? root.find("type") : nullptr;
    if (!type || !type->isString() || type->asString() != "hello")
        refuse("hello", "is not the first message");
    const auto* version = root.find("version");
    if (!version || !version->isUInt64() || version->asUInt64() != live_protocol_version)
        refuse("version", "is not one this plugin speaks");
    const auto* config = section(root, "config");
    if (!config)
        refuse("config", "is missing");

    LiveHttpConfig out;
    const auto* name = config->find("name");
    if (!name || !name->isString() || name->asString().empty() ||
        live_fitting_text(name->asString(), live_name_max_bytes) != name->asString())
        refuse("name", "is not a name");
    out.name = name->asString();
    out.channels = document(section(*config, "channels"), "channels", list_refresh);
    if (out.channels.url.empty())
        refuse("channels.url", "is missing");
    out.guide = document(section(*config, "guide"), "guide", guide_refresh);
    out.stream_headers = headers_of(section(*config, "streams"), "streams");
    return out;
}

LiveHttpSource::LiveHttpSource(LiveHttpConfig config, HttpFetcher& fetcher, Say say, Note note)
    : config_(std::move(config)), fetcher_(fetcher), say_(std::move(say)), note_(std::move(note)) {}

void LiveHttpSource::greet() {
    say(line_of({{"type", "hello"}, {"version", live_protocol_version}, {"name", config_.name}}));
}

LiveHttpSource::Clock::time_point LiveHttpSource::refresh(Clock::time_point now,
                                                          int64_t now_unix_ms) {
    if (channels_.due <= now)
        attempt(channels_, config_.channels.refresh, "the channel list", now,
                [this] { read_channels(); });
    if (guide_url().empty() || list_.channels.empty())
        return channels_.due;
    if (guide_.due <= now)
        attempt(guide_, config_.guide.refresh, "the guide", now,
                [&] { read_guide(now, now_unix_ms); });
    return std::min(channels_.due, guide_.due);
}

void LiveHttpSource::attempt(Reading& reading, std::chrono::seconds every, std::string_view what,
                             Clock::time_point now, const Read& read) {
    try {
        read();
        reading.retry = {};
        reading.due = now + every;
    } catch (const std::runtime_error& error) {
        reading.retry =
            std::min(every, std::max<std::chrono::seconds>(refresh_min, reading.retry * 2));
        reading.due = now + reading.retry;
        note_(std::string(what) + " was not read: " + error.what());
    }
}

void LiveHttpSource::read_channels() {
    std::string text;
    GunzipStream unpacked(list_max_bytes, [&](std::string_view bytes) { text += bytes; });
    auto result = fetcher_.fetch(
        {config_.channels.url, config_.channels.headers, channels_.known, list_max_bytes},
        [&](std::string_view bytes) { unpacked.feed(bytes); });
    if (!result.changed)
        return;
    unpacked.finish();
    take_channels(parse_m3u_channels(text));
    channels_.known = std::move(result.validators);
}

void LiveHttpSource::take_channels(M3uChannelList list) {
    auto line = fitting_line([&](bool logos) { return channels_line(list.channels, logos); });
    std::map<std::string, Stream, std::less<>> streams;
    for (const auto& entry : list.channels)
        streams.emplace(entry.channel.id,
                        Stream{entry.url, merged(entry.headers, config_.stream_headers)});

    const auto old_guide = std::pair(guide_url(), guide_ids(list_));
    list_ = std::move(list);
    if (old_guide != std::pair(guide_url(), guide_ids(list_))) {
        guide_ = {};
        guide_whole_due_ = Clock::time_point::min();
    }
    // Macha drops the guide of a channel that goes, so it is said again if it returns.
    std::erase_if(said_guides_, [&](const auto& said) { return !streams.contains(said.first); });
    {
        const std::lock_guard lock(streams_mutex_);
        streams_ = std::move(streams);
    }
    if (line != said_channels_) {
        say(line);
        said_channels_ = std::move(line);
        if (list_.passed_over)
            note_("the channel list has " + std::to_string(list_.passed_over) +
                  " entries that cannot be used");
    }
}

void LiveHttpSource::read_guide(Clock::time_point now, int64_t now_unix_ms) {
    const bool whole = guide_whole_due_ <= now;
    XmltvReader reader(guide_ids(list_), now_unix_ms, now_unix_ms + guide_window.count());
    GunzipStream unpacked(guide_max_bytes, [&](std::string_view bytes) { reader.feed(bytes); });
    auto result = fetcher_.fetch({guide_url(), config_.guide.headers,
                                  whole ? HttpValidators{} : guide_.known, guide_max_bytes},
                                 [&](std::string_view bytes) { unpacked.feed(bytes); });
    if (!result.changed)
        return;
    unpacked.finish();
    const auto guide = reader.finish();
    for (const auto& entry : list_.channels) {
        const auto& id = entry.channel.id;
        const auto found = guide.find(entry.guide_id);
        if (found == guide.end() || found->second.empty()) {
            if (said_guides_.erase(id))
                say(guide_line(id, {}, false));
            continue;
        }
        const auto line =
            fitting_line([&](bool details) { return guide_line(id, found->second, details); });
        const auto hash = std::hash<std::string>{}(line);
        const auto [said, added] = said_guides_.try_emplace(id, hash);
        if (added || said->second != hash)
            say(line);
        said->second = hash;
    }
    guide_.known = std::move(result.validators);
    guide_whole_due_ = now + guide_whole_every;
}

const std::string& LiveHttpSource::guide_url() const {
    return config_.guide.url.empty() ? list_.guide_url : config_.guide.url;
}

void LiveHttpSource::hear(std::string_view line) {
    const auto message = Json::parse(line);
    const auto* type = message.find("type");
    // Nothing is held for an open stream, so a close needs no answer.
    if (!type || type->asString() != "open")
        return;
    const auto* request = message.find("request");
    const auto* channel = message.find("channel");
    if (!request || !channel)
        throw JsonError("an open without its request or channel");
    std::optional<Stream> stream;
    {
        const std::lock_guard lock(streams_mutex_);
        if (const auto found = streams_.find(channel->asString()); found != streams_.end())
            stream = found->second;
    }
    if (!stream) {
        say(line_of({{"type", "refused"},
                     {"request", request->asUInt64()},
                     {"reason", "the source has no such channel"}}));
        return;
    }
    Json::Object headers;
    for (auto& [name, value] : stream->headers)
        headers.emplace(name, value);
    say(line_of({{"type", "stream"},
                 {"request", request->asUInt64()},
                 {"url", stream->url},
                 {"headers", std::move(headers)}}));
}

void LiveHttpSource::say(const std::string& line) {
    const std::lock_guard lock(say_mutex_);
    say_(line);
}

} // namespace macha
