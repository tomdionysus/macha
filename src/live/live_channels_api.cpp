// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_channels_api.hpp"

#include "api/paging.hpp"
#include "codec.hpp"
#include "json.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace macha {
namespace {

constexpr std::string_view channels_path = "/api/v1/live/channels";
constexpr std::string_view groups_path = "/api/v1/live/groups";
constexpr std::string_view guide_path = "/api/v1/live/guide";
constexpr std::string_view changes_path = "/api/v1/live/changes";
constexpr size_t ids_max = 100;
constexpr size_t changed_ids_max = 100;
constexpr std::chrono::milliseconds longest_wait{30000};
// Changes are gathered for this long, so that a source that never rests does
// not have its clients ask without rest.
constexpr std::chrono::milliseconds gather{1000};
constexpr size_t guide_page_default = 50;
constexpr size_t guide_page_max = 100;

HttpResponse bad(std::string_view code, std::string_view message) {
    return http_error(400, code, message, {}, {FailureScope::request, true, false});
}

HttpResponse no_channel() {
    return http_error(404, "live_channel_not_found", "this node does not list the channel", {},
                      {FailureScope::node, true, true});
}

// A parameter that is there and not empty.
std::optional<std::string> parameter(const HttpRequest& request, std::string_view name) {
    const auto found = request.query.find(name);
    if (found == request.query.end() || found->second.empty())
        return std::nullopt;
    return found->second;
}

template <class Number> bool read_number(std::string_view text, Number& into) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), into);
    return error == std::errc{} && end == text.data() + text.size();
}

std::optional<LiveChannelSort> sort_named(std::string_view name) {
    constexpr std::array<std::pair<std::string_view, LiveChannelSort>, live_channel_sort_count>
        names{{{"listed", LiveChannelSort::listed},
               {"-listed", LiveChannelSort::listed_descending},
               {"number", LiveChannelSort::number},
               {"-number", LiveChannelSort::number_descending},
               {"name", LiveChannelSort::name},
               {"-name", LiveChannelSort::name_descending}}};
    const auto* const found = std::ranges::find(names, name, &decltype(names)::value_type::first);
    return found == names.end() ? std::nullopt : std::optional(found->second);
}

// What is asked of the list and of the guide alike: the channels named, or
// those the filters keep. A response is what is wrong with it.
struct Asked {
    std::optional<std::vector<std::string>> ids;
    LiveChannelQuery query;
};

std::optional<HttpResponse> read_asked(const HttpRequest& request, std::string_view collation,
                                       std::initializer_list<std::string_view> beside_ids,
                                       size_t limit_default, size_t limit_max, Asked& asked) {
    PageQuery page;
    if (auto refused = read_page_query(request, page))
        return refused;
    if (page.limit.value_or(0) > limit_max)
        return bad("bad_limit", "limit is at most " + std::to_string(limit_max) + " here");

    if (const auto named = request.query_all.find("ids"); named != request.query_all.end()) {
        for (const auto& [name, _] : request.query_all)
            if (name != "ids" && std::ranges::find(beside_ids, name) == beside_ids.end())
                return bad("bad_query", "ids takes no filter, sort or page");
        if (named->second.size() > ids_max)
            return bad("bad_query", "at most 100 ids");
        // The channels named are one page, so none of them may be left out.
        if (page.limit && *page.limit < named->second.size())
            return bad("bad_limit", "limit is less than the number of ids");
        asked.ids = named->second;
        return std::nullopt;
    }

    auto& query = asked.query;
    query.limit = page.limit.value_or(limit_default);
    query.source = parameter(request, "source").value_or("");
    query.group = parameter(request, "group");
    query.name_prefix = parameter(request, "name_prefix").value_or("");
    if (query.name_prefix.size() > live_name_max_bytes)
        return bad("bad_query", "name_prefix is too long");
    if (const auto available = parameter(request, "available")) {
        if (*available != "true" && *available != "false")
            return bad("bad_query", "available is true or false");
        query.available = *available == "true";
    }
    const auto sort = parameter(request, "sort");
    if (sort) {
        const auto named = sort_named(*sort);
        if (!named)
            return bad("bad_sort", "unknown sort");
        query.sort = *named;
    }
    if (const auto number = parameter(request, "number")) {
        query.number = live_channel_number(*number);
        if (query.number.empty())
            return bad("bad_query", "number begins with a digit");
        if (sort && query.sort != LiveChannelSort::number)
            return bad("bad_sort", "channels with a number asked for are sorted by number");
        query.sort = LiveChannelSort::number;
    }

    const auto cursor = parameter(request, "cursor");
    const auto offset = parameter(request, "offset");
    query.around = parameter(request, "around").value_or("");
    if (int{cursor.has_value()} + int{offset.has_value()} + int{!query.around.empty()} > 1)
        return bad("bad_query", "a page starts at one of cursor, offset and around");
    if (offset && !read_number(*offset, query.offset))
        return bad("bad_offset", "offset must be a whole number");
    if (cursor) {
        try {
            query.after = decode_live_cursor(*cursor, query.sort, collation);
        } catch (const StaleLiveCursor& stale) {
            return bad("stale_cursor", stale.what());
        } catch (const DecodeError&) {
            return bad("bad_cursor", "cursor is not one this server issued for this sort");
        }
    }
    return std::nullopt;
}

// The span of a guide: from now to the end of what is known, unless said.
struct Span {
    int64_t from{};
    int64_t until{std::numeric_limits<int64_t>::max()};
};

std::optional<HttpResponse> read_span(const HttpRequest& request, int64_t now, Span& span) {
    span.from = now;
    if (const auto from = parameter(request, "from_ms"); from && !read_number(*from, span.from))
        return bad("bad_query", "from_ms must be a time in milliseconds");
    if (const auto until = parameter(request, "until_ms");
        until && !read_number(*until, span.until))
        return bad("bad_query", "until_ms must be a time in milliseconds");
    if (span.until <= span.from)
        return bad("bad_query", "until_ms must be after from_ms");
    return std::nullopt;
}

Json text_json(const std::string& text) {
    return text.empty() ? Json(nullptr) : Json(text);
}

Json picture_json(const std::string& url) {
    return url.empty() ? Json(nullptr) : Json(Json::Object{{"source_url", url}});
}

Json flag_json(const std::optional<bool>& flag) {
    return flag ? Json(*flag) : Json(nullptr);
}

Json time_json(const std::optional<int64_t>& time) {
    return time ? Json(*time) : Json(nullptr);
}

Json programme_json(const std::string& channel, const LiveProgramme& programme) {
    return Json(Json::Object{
        {"programme_id", programme.id.empty()
                             ? channel + "@" + std::to_string(programme.start_unix_ms)
                             : channel + "/" + programme.id},
        {"start_ms", programme.start_unix_ms},
        {"end_ms", programme.end_unix_ms},
        {"title", programme.title},
        {"subtitle", text_json(programme.subtitle)},
        {"episode", text_json(programme.episode)},
        {"description", text_json(programme.description)},
        {"category", text_json(programme.category)},
        {"artwork", picture_json(programme.artwork_url)},
        {"live", flag_json(programme.live)},
        {"repeat", flag_json(programme.repeat)},
    });
}

// A request for changes, while it is held.
struct Held {
    Clock::time_point until; // when its wait is over
    uint64_t seen{};         // nothing it asks for has changed up to here
    bool gathering{};
    std::shared_ptr<const LiveChannels::Wake> waiting;
};

HttpResponse hold(Held held, std::shared_ptr<HttpWaker> waker, Clock::time_point deadline) {
    HttpResponse response;
    response.defer =
        HttpDeferral{std::move(waker), deadline, std::make_shared<Held>(std::move(held))};
    return response;
}

HttpResponse answer(Json::Object body) {
    auto response = http_json(200, Json(std::move(body)).dump());
    response.headers["Cache-Control"] = "no-store";
    return response;
}

} // namespace

LiveChannelsApi::LiveChannelsApi(const LiveChannels* channels, const TitleCollator& collator,
                                 UnixMs now, const TimeSource& time, std::string node_id,
                                 std::string epoch)
    : channels_(channels), collator_(collator), now_(std::move(now)), time_(time),
      node_id_(std::move(node_id)), epoch_(std::move(epoch)) {}

bool LiveChannelsApi::routes(std::string_view path) {
    return path == groups_path || path == guide_path || path == changes_path ||
           path == channels_path ||
           (path.starts_with(channels_path) && path[channels_path.size()] == '/');
}

HttpResponse LiveChannelsApi::handle(const HttpRequest& request) {
    const std::string_view path = request.path;
    if (!routes(path))
        return http_error(404, "not_found", "endpoint not found");
    if (!channels_)
        return http_error(503, "live_disabled", "live channels are disabled on this node", {},
                          {FailureScope::node, true, true});
    if (!request.session)
        return http_error(401, "unauthorized", "a valid session bearer token is required");
    if (request.method != "GET")
        return http_error(405, "method", "GET required");
    if (path == channels_path)
        return list(request);
    if (path == groups_path)
        return groups(request);
    if (path == guide_path)
        return guides(request);
    if (path == changes_path)
        return changes(request);
    return one(request, path.substr(channels_path.size() + 1));
}

std::shared_ptr<const LiveChannelOrder> LiveChannelsApi::order() {
    // Held while it is built, so that requests together build it once.
    const Lock lock(mutex_);
    if (!order_ || order_->listing().changed != channels_->listing_changed())
        order_ = std::make_shared<const LiveChannelOrder>(channels_->listing(), collator_);
    return order_;
}

std::string LiveChannelsApi::revision_text(uint64_t revision) const {
    return epoch_ + "." + std::to_string(revision);
}

std::optional<uint64_t> LiveChannelsApi::own_revision(std::string_view text) const {
    uint64_t revision = 0;
    if (!text.starts_with(epoch_ + ".") || !read_number(text.substr(epoch_.size() + 1), revision) ||
        revision > channels_->revision())
        return std::nullopt;
    return revision;
}

HttpResponse LiveChannelsApi::list(const HttpRequest& request) {
    Asked asked;
    if (auto refused = read_asked(request, collator_.version(), {"limit"},
                                  std::numeric_limits<size_t>::max(), page_limit_max, asked))
        return *refused;
    // Taken first: what changes from here on is told again, and never missed.
    const auto revision = channels_->revision();
    const auto now = now_();
    const auto order = this->order();

    LiveChannelPage page;
    std::vector<LiveChannelEntry> named;
    if (asked.ids) {
        for (const auto& id : *asked.ids)
            if (auto entry = channels_->find(id))
                named.push_back(std::move(*entry));
        for (const auto& entry : named)
            page.channels.push_back(&entry);
        page.total = named.size();
    } else {
        auto found = order->page(asked.query);
        if (!found)
            return no_channel();
        page = std::move(*found);
    }

    Json::Array items;
    for (const auto* entry : page.channels) {
        auto item = channel_json(*entry, now);
        if (!asked.query.number.empty())
            item["exact"] = live_channel_number(entry->channel.number) == asked.query.number;
        items.push_back(std::move(item));
    }
    Json::Array sources;
    for (const auto& source : order->listing().sources)
        sources.push_back(
            Json(Json::Object{{"source", source.name}, {"available", source.available}}));
    return answer({{"node_id", node_id_},
                   {"revision", revision_text(revision)},
                   {"time_ms", now},
                   {"sources", std::move(sources)},
                   {"total", static_cast<uint64_t>(page.total)},
                   {"offset", static_cast<uint64_t>(page.offset)},
                   {"items", std::move(items)},
                   {"next_cursor", page.next ? Json(encode_live_cursor(*page.next, asked.query.sort,
                                                                       collator_.version()))
                                             : Json(nullptr)}});
}

HttpResponse LiveChannelsApi::groups(const HttpRequest& request) {
    const auto revision = channels_->revision();
    Json::Array items;
    for (const auto& group : order()->groups(parameter(request, "source").value_or("")))
        items.push_back(Json(Json::Object{{"group", group.name},
                                          {"channels", static_cast<uint64_t>(group.channels)}}));
    return answer({{"node_id", node_id_},
                   {"revision", revision_text(revision)},
                   {"items", std::move(items)}});
}

HttpResponse LiveChannelsApi::guides(const HttpRequest& request) {
    Asked asked;
    if (auto refused = read_asked(request, collator_.version(), {"limit", "from_ms", "until_ms"},
                                  guide_page_default, guide_page_max, asked))
        return *refused;
    const auto now = now_();
    Span span;
    if (auto refused = read_span(request, now, span))
        return *refused;
    const auto revision = channels_->revision();

    Json::Array items;
    size_t total = 0;
    size_t offset = 0;
    Json next(nullptr);
    if (asked.ids) {
        for (const auto& id : *asked.ids)
            if (channels_->find(id))
                items.push_back(guide_json(id, span.from, span.until));
        total = items.size();
    } else {
        const auto order = this->order();
        const auto page = order->page(asked.query);
        if (!page)
            return no_channel();
        for (const auto* entry : page->channels)
            items.push_back(guide_json(entry->id, span.from, span.until));
        total = page->total;
        offset = page->offset;
        if (page->next)
            next = encode_live_cursor(*page->next, asked.query.sort, collator_.version());
    }
    return answer({{"node_id", node_id_},
                   {"revision", revision_text(revision)},
                   {"time_ms", now},
                   {"total", static_cast<uint64_t>(total)},
                   {"offset", static_cast<uint64_t>(offset)},
                   {"items", std::move(items)},
                   {"next_cursor", std::move(next)}});
}

// `rest` is {id}, {id}/guide or {id}/graphics. An id's own slashes come encoded.
HttpResponse LiveChannelsApi::one(const HttpRequest& request, std::string_view rest) {
    const auto slash = rest.find('/');
    const auto what = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash);
    const auto id = http_url_decode(rest.substr(0, slash));
    if (id.empty() || (!what.empty() && what != "/guide" && what != "/graphics"))
        return http_error(404, "not_found", "endpoint not found");
    const auto revision = channels_->revision();
    const auto now = now_();
    const auto entry = channels_->find(id);
    if (!entry)
        return no_channel();

    if (what == "/guide") {
        Span span;
        if (auto refused = read_span(request, now, span))
            return *refused;
        return answer(std::move(guide_json(id, span.from, span.until).asObject()));
    }
    if (what == "/graphics") {
        Json::Array graphics;
        if (const auto shown = channels_->graphics(id))
            for (const auto& graphic : *shown)
                graphics.push_back(Json(Json::Object{{"id", graphic.id},
                                                     {"kind", text_json(graphic.kind)},
                                                     {"text", text_json(graphic.text)},
                                                     {"image", picture_json(graphic.image_url)},
                                                     {"start_ms", time_json(graphic.start_unix_ms)},
                                                     {"end_ms", time_json(graphic.end_unix_ms)}}));
        return answer({{"channel_id", id},
                       {"revision", revision_text(revision)},
                       {"time_ms", now},
                       {"graphics", std::move(graphics)}});
    }
    auto item = channel_json(*entry, now);
    item["node_id"] = node_id_;
    item["revision"] = revision_text(revision);
    item["time_ms"] = now;
    return answer(std::move(item.asObject()));
}

HttpResponse LiveChannelsApi::changes(const HttpRequest& request) {
    std::optional<std::span<const std::string>> ids;
    if (const auto named = request.query_all.find("ids"); named != request.query_all.end()) {
        if (named->second.size() > ids_max)
            return bad("bad_query", "at most 100 ids");
        ids = named->second;
    }
    uint32_t wait_ms = 0;
    if (const auto asked = parameter(request, "wait_ms"); asked && !read_number(*asked, wait_ms))
        return bad("bad_query", "wait_ms must be a whole number of milliseconds");

    const auto since = own_revision(parameter(request, "since").value_or(""));
    if (!since)
        return answer({{"node_id", node_id_},
                       {"revision", revision_text(channels_->revision())},
                       {"reset", true},
                       {"channels", true},
                       {"guides", Json::Array{}},
                       {"guides_all", true},
                       {"graphics", Json::Array{}},
                       {"graphics_all", true}});

    const auto now = time_.now();
    const auto before = std::static_pointer_cast<const Held>(request.resumed_state);
    const auto until =
        before ? before->until : now + std::min(std::chrono::milliseconds{wait_ms}, longest_wait);
    const bool gathered = before && before->gathering;
    LiveChanges changes;
    if (gathered || now >= until)
        changes = channels_->changes_since(*since, ids);
    if (now < until && !changes.channels && changes.guides.empty() && changes.graphics.empty()) {
        // What was gathered is of no channel asked about: wait for what is next.
        const auto seen = gathered ? changes.revision : before ? before->seen : *since;
        auto waker = std::make_shared<HttpWaker>();
        if (auto waiting = channels_->wake_after(seen, [waker] { waker->fire(); }))
            return hold({until, seen, false, std::move(waiting)}, std::move(waker), until);
        return hold({until, seen, true, nullptr}, nullptr,
                    std::min<Clock::time_point>(now + gather, until));
    }

    const auto told = [](const std::vector<std::string>& changed) {
        Json::Array out;
        if (changed.size() <= changed_ids_max)
            for (const auto& id : changed)
                out.push_back(Json(id));
        return out;
    };
    return answer({{"node_id", node_id_},
                   {"revision", revision_text(changes.revision)},
                   {"reset", false},
                   {"channels", changes.channels},
                   {"guides", told(changes.guides)},
                   {"guides_all", changes.guides.size() > changed_ids_max},
                   {"graphics", told(changes.graphics)},
                   {"graphics_all", changes.graphics.size() > changed_ids_max}});
}

Json LiveChannelsApi::channel_json(const LiveChannelEntry& entry, int64_t now) const {
    // The one on now that began last, and the first to begin after now.
    const LiveProgramme* on = nullptr;
    const LiveProgramme* next = nullptr;
    const auto guide = channels_->guide(entry.id);
    if (guide)
        for (const auto& programme : *guide) {
            if (programme.start_unix_ms > now) {
                if (!next || programme.start_unix_ms < next->start_unix_ms)
                    next = &programme;
            } else if (programme.end_unix_ms > now &&
                       (!on || programme.start_unix_ms > on->start_unix_ms)) {
                on = &programme;
            }
        }
    return Json(Json::Object{{"channel_id", entry.id},
                             {"source", entry.source},
                             {"name", entry.channel.name},
                             {"number", text_json(entry.channel.number)},
                             {"group", text_json(entry.channel.group)},
                             {"logo", picture_json(entry.channel.logo_url)},
                             {"available", entry.available},
                             {"now", on ? programme_json(entry.id, *on) : Json(nullptr)},
                             {"next", next ? programme_json(entry.id, *next) : Json(nullptr)}});
}

Json LiveChannelsApi::guide_json(const std::string& id, int64_t from, int64_t until) const {
    const auto revision = channels_->guide_changed(id);
    std::vector<const LiveProgramme*> touching;
    std::optional<int64_t> known_until;
    const auto guide = channels_->guide(id);
    if (guide)
        for (const auto& programme : *guide) {
            known_until =
                std::max(known_until.value_or(programme.end_unix_ms), programme.end_unix_ms);
            if (programme.end_unix_ms > from && programme.start_unix_ms < until)
                touching.push_back(&programme);
        }
    std::ranges::stable_sort(touching, {},
                             [](const LiveProgramme* one) { return one->start_unix_ms; });
    Json::Array programmes;
    for (const auto* programme : touching)
        programmes.push_back(programme_json(id, *programme));
    return Json(Json::Object{{"channel_id", id},
                             {"revision", revision_text(revision)},
                             {"known_until_ms", time_json(known_until)},
                             {"programmes", std::move(programmes)}});
}

} // namespace macha
