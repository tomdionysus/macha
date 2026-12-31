// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/xmltv_guide.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <libxml/parser.h>
#include <utility>

namespace macha {
namespace {

std::optional<int> number(std::string_view text, size_t at, size_t size) {
    int value = 0;
    const auto part = text.substr(at, size);
    const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), value);
    if (part.size() != size || error != std::errc{} || end != part.data() + part.size() ||
        value < 0)
        return std::nullopt;
    return value;
}

std::string_view view(const xmlChar* text) {
    return text ? std::string_view(reinterpret_cast<const char*>(text)) : std::string_view{};
}

// SAX1 gives names and values in turn, ended by a null.
std::string_view attribute(const xmlChar** attributes, std::string_view wanted) {
    for (; attributes && attributes[0]; attributes += 2)
        if (view(attributes[0]) == wanted)
            return view(attributes[1]);
    return {};
}

std::string trimmed(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

} // namespace

std::optional<int64_t> xmltv_time_unix_ms(std::string_view text) {
    using namespace std::chrono;
    const auto digits = std::min(text.find_first_not_of("0123456789"), text.size());
    if (digits < 8 || digits > 14 || digits % 2 != 0)
        return std::nullopt;
    const auto part = [&](size_t at) { return at < digits ? number(text, at, 2).value_or(0) : 0; };
    const year_month_day date{year{number(text, 0, 4).value_or(0)},
                              month{static_cast<unsigned>(part(4))},
                              day{static_cast<unsigned>(part(6))}};
    if (!date.ok() || part(8) > 23 || part(10) > 59 || part(12) > 60)
        return std::nullopt;
    auto time =
        sys_seconds{sys_days{date}} + hours{part(8)} + minutes{part(10)} + seconds{part(12)};
    const auto zone = trimmed(text.substr(digits));
    if (!zone.empty() && zone != "Z" && zone != "UTC" && zone != "GMT") {
        const auto hour = number(zone, 1, 2);
        const auto minute = number(zone, 3, 2);
        if (zone.size() != 5 || (zone[0] != '+' && zone[0] != '-') || !hour || !minute ||
            *hour > 14 || *minute > 59)
            return std::nullopt;
        const auto ahead = hours{*hour} + minutes{*minute};
        time += zone[0] == '+' ? -ahead : ahead;
    }
    const int64_t ms = milliseconds{time.time_since_epoch()}.count();
    return ms < 0 ? std::nullopt : std::optional(ms);
}

struct XmltvReader::Parse {
    std::set<std::string, std::less<>> channels;
    int64_t from;
    int64_t until;
    Guide guide;

    xmlParserCtxtPtr context{};
    size_t depth{};
    bool a_guide{};
    // The programme being read, when it is one to keep, and its text being read.
    std::string channel;
    std::optional<LiveProgramme> programme;
    std::string* field{};
    size_t field_max{};

    // Called by libxml2, which no exception may cross: running out of memory
    // ends the program.
    static void start(void* self, const xmlChar* name, const xmlChar** attributes) noexcept {
        static_cast<Parse*>(self)->started(view(name), attributes);
    }
    static void end(void* self, const xmlChar* /*name*/) noexcept {
        static_cast<Parse*>(self)->ended();
    }
    static void text(void* self, const xmlChar* bytes, int size) noexcept {
        auto& parse = *static_cast<Parse*>(self);
        if (parse.field && parse.field->size() < parse.field_max)
            parse.field->append(reinterpret_cast<const char*>(bytes),
                                std::min(static_cast<size_t>(size), parse.field_max));
    }
    static void quiet(void* /*self*/, const char* /*message*/, ...) noexcept {}

    void started(std::string_view name, const xmlChar** attributes) {
        ++depth;
        if (depth == 1)
            a_guide = name == "tv";
        else if (depth == 2 && a_guide && name == "programme")
            start_programme(attributes);
        else if (depth == 3 && programme)
            start_field(name, attributes);
    }
    void start_programme(const xmlChar** attributes) {
        const auto wanted = channels.find(attribute(attributes, "channel"));
        const auto begin = xmltv_time_unix_ms(attribute(attributes, "start"));
        const auto stop = xmltv_time_unix_ms(attribute(attributes, "stop"));
        if (wanted == channels.end() || !begin || !stop || *stop <= *begin || *stop <= from ||
            *begin >= until)
            return;
        channel = *wanted;
        programme.emplace();
        programme->start_unix_ms = *begin;
        programme->end_unix_ms = *stop;
    }
    // The first of each is taken: the others are its translations.
    void start_field(std::string_view name, const xmlChar** attributes) {
        const auto take = [&](std::string& into, size_t max) {
            if (into.empty()) {
                field = &into;
                field_max = max * 2; // with room for the blanks around it
            }
        };
        if (name == "title")
            take(programme->title, live_name_max_bytes);
        else if (name == "desc")
            take(programme->description, live_text_max_bytes);
        else if (name == "category")
            take(programme->category, live_name_max_bytes);
        else if (name == "sub-title")
            take(programme->subtitle, live_name_max_bytes);
        else if (name == "episode-num")
            start_episode(attribute(attributes, "system"));
        else if (name == "live")
            programme->live = true;
        else if (name == "previously-shown")
            programme->repeat = true;
        else if (name == "new" || name == "premiere")
            programme->repeat = false;
        else if (const auto url = attribute(attributes, "src");
                 name == "icon" && programme->artwork_url.empty() && live_image_url(url))
            programme->artwork_url = url;
    }
    // Only the number written to be shown: the others are for programs to read.
    void start_episode(std::string_view system) {
        if (programme->episode.empty() && (system.empty() || system == "onscreen")) {
            field = &programme->episode;
            field_max = live_id_max_bytes * 2;
        }
    }
    void ended() {
        if (depth == 3)
            field = nullptr;
        if (depth == 2 && programme) {
            programme->title = live_fitting_text(trimmed(programme->title), live_name_max_bytes);
            programme->description =
                live_fitting_text(trimmed(programme->description), live_text_max_bytes);
            programme->category =
                live_fitting_text(trimmed(programme->category), live_name_max_bytes);
            programme->subtitle =
                live_fitting_text(trimmed(programme->subtitle), live_name_max_bytes);
            programme->episode = live_fitting_text(trimmed(programme->episode), live_id_max_bytes);
            if (auto& kept = guide[channel];
                !programme->title.empty() && kept.size() < live_programmes_max)
                kept.push_back(std::move(*programme));
            programme.reset();
        }
        --depth;
    }

    void take(std::string_view bytes, bool last) {
        // In pieces an int can count.
        do {
            const auto piece = bytes.substr(0, size_t{1} << 20);
            bytes.remove_prefix(piece.size());
            if (xmlParseChunk(context, piece.data(), static_cast<int>(piece.size()),
                              last && bytes.empty() ? 1 : 0) != XML_ERR_OK) {
                const auto* error = xmlCtxtGetLastError(context);
                throw XmltvError("it is not well-formed XML" +
                                 (error ? ", at line " + std::to_string(error->line) : ""));
            }
        } while (!bytes.empty());
    }
};

XmltvReader::XmltvReader(std::set<std::string, std::less<>> channels, int64_t from_unix_ms,
                         int64_t until_unix_ms)
    : parse_(std::make_unique<Parse>()) {
    parse_->channels = std::move(channels);
    parse_->from = from_unix_ms;
    parse_->until = until_unix_ms;
    // No handler of entities or of an outside document: none is ever fetched.
    xmlSAXHandler handler{};
    handler.startElement = &Parse::start;
    handler.endElement = &Parse::end;
    handler.characters = &Parse::text;
    handler.cdataBlock = &Parse::text;
    handler.warning = &Parse::quiet;
    handler.error = &Parse::quiet;
    handler.fatalError = &Parse::quiet;
    parse_->context = xmlCreatePushParserCtxt(&handler, parse_.get(), nullptr, 0, nullptr);
    if (!parse_->context)
        throw XmltvError("there is no memory to read it");
    xmlCtxtUseOptions(parse_->context, XML_PARSE_NONET);
}

XmltvReader::~XmltvReader() {
    xmlFreeParserCtxt(parse_->context);
}

void XmltvReader::feed(std::string_view bytes) {
    if (!bytes.empty())
        parse_->take(bytes, false);
}

XmltvReader::Guide XmltvReader::finish() {
    parse_->take({}, true);
    if (!parse_->a_guide)
        throw XmltvError("it is not an XMLTV guide");
    for (auto& [channel, programmes] : parse_->guide)
        std::ranges::stable_sort(programmes, {}, &LiveProgramme::start_unix_ms);
    return std::move(parse_->guide);
}

} // namespace macha
