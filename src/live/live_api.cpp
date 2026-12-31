// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_api.hpp"

#include "api/paging.hpp"
#include "crypto.hpp"
#include "json.hpp"
#include "media/media_containers.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <span>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace macha {

using State = LiveSessionStatus::State;
using Why = LiveNotWatched::Why;

namespace {

constexpr std::string_view collection = "/api/v1/live/sessions";
constexpr std::string_view playlist_name = "live.m3u8";
constexpr size_t token_bytes = 24;

// What follows /api/v1/live/sessions/{id}/stream/.
struct StreamRoute {
    std::string_view id;
    std::string_view capability;
    std::string_view name;
};

std::optional<StreamRoute> stream_route(std::string_view path) {
    if (!path.starts_with(collection))
        return std::nullopt;
    path.remove_prefix(collection.size());
    if (!path.starts_with('/'))
        return std::nullopt;
    path.remove_prefix(1);
    constexpr std::string_view stream = "/stream/";
    const auto slash = path.find('/');
    if (slash == 0 || slash == std::string_view::npos || !path.substr(slash).starts_with(stream))
        return std::nullopt;
    const auto rest = path.substr(slash + stream.size());
    const auto end = rest.find('/');
    if (end == 0 || end == std::string_view::npos || end + 1 == rest.size())
        return std::nullopt;
    return StreamRoute{path.substr(0, slash), rest.substr(0, end), rest.substr(end + 1)};
}

bool same_capability(std::string_view expected, std::string_view given) {
    const auto bytes = [](std::string_view text) {
        return std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    };
    return constant_time_equal(bytes(expected), bytes(given));
}

const char* state_name(State state) {
    switch (state) {
    case State::connecting:
        return "connecting";
    case State::live:
        return "live";
    case State::ended:
        break;
    }
    return "ended";
}

Json track_json(const LiveTrack& track) {
    Json::Object out{{"type", track.video ? "video" : "audio"}, {"codec", track.codec}};
    if (track.video) {
        out["width"] = track.width;
        out["height"] = track.height;
        out["interlaced"] = track.interlaced;
    } else {
        out["channels"] = track.channels;
    }
    return Json(std::move(out));
}

HttpResponse no_content() {
    HttpResponse response;
    response.status = 204;
    return response;
}

HttpResponse no_session() {
    return http_error(404, "not_found", "live session not found", {},
                      {FailureScope::node, true, false});
}

HttpResponse bad_request(std::string_view message) {
    return http_error(400, "bad_live_request", message, {}, {FailureScope::request, true, false});
}

HttpResponse session_ended(const std::string& reason) {
    return http_error(410, "live_session_ended", "the live session has ended", reason,
                      {FailureScope::request, true, true});
}

// Unset when it is no number; 0 when it is not there.
std::optional<std::chrono::milliseconds> wait_asked(const HttpRequest& request,
                                                    std::chrono::milliseconds longest) {
    const auto found = request.query.find("wait_ms");
    if (found == request.query.end())
        return std::chrono::milliseconds{0};
    const auto& text = found->second;
    uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size())
        return std::nullopt;
    return std::min(std::chrono::milliseconds{value}, longest);
}

// Where the scope is the node, the alternative is another node.
HttpResponse not_watched(const LiveNotWatched& why) {
    switch (why.why) {
    case Why::unknown:
        return http_error(404, "live_channel_not_found", why.reason, {},
                          {FailureScope::node, true, true});
    case Why::refused:
        return http_error(422, "live_channel_refused", "the channel cannot be watched", why.reason,
                          {FailureScope::content, true, why.other_container});
    case Why::later:
        break;
    }
    auto response = http_error(503, "live_try_later", "the channel cannot be watched now",
                               why.reason, {FailureScope::node, true, true});
    response.headers["Retry-After"] = "5";
    return response;
}

} // namespace

LiveApi::LiveApi(LiveSessions* sessions, LiveApiLimits limits, Entropy entropy,
                 const TimeSource& time, LiveApiMoments moments)
    : sessions_(sessions), entropy_(std::move(entropy)), time_(time), moments_(std::move(moments)),
      limits_(limits) {}

bool LiveApi::capability_request(const HttpRequest& request) {
    return stream_route(request.path).has_value();
}

void LiveApi::reconfigure(LiveApiLimits limits) {
    Lock lock(mutex_);
    limits_ = limits;
}

HttpResponse LiveApi::handle(const HttpRequest& request) {
    const std::string_view path = request.path;
    if (!path.starts_with(collection))
        return http_error(404, "not_found", "endpoint not found");
    if (!sessions_)
        return http_error(503, "live_disabled", "live channels are disabled on this node", {},
                          {FailureScope::node, true, true});
    if (const auto route = stream_route(path)) {
        if (route->name == "close") {
            if (request.method != "POST")
                return http_error(405, "method", "POST required");
            return close(route->id, route->capability);
        }
        if (request.method != "GET" && request.method != "HEAD")
            return http_error(405, "method", "GET or HEAD required");
        return stream(request, route->id, route->capability, route->name);
    }
    if (!request.session)
        return http_error(401, "unauthorized", "a valid session bearer token is required");
    if (path == collection) {
        if (request.method == "POST")
            return create(request);
        if (request.method == "GET")
            return list(request);
        return http_error(405, "method", "GET or POST required");
    }
    const auto id = path.substr(collection.size() + 1);
    if (path[collection.size()] != '/' || id.empty())
        return http_error(404, "not_found", "endpoint not found");
    return one(request, id);
}

HttpResponse LiveApi::create(const HttpRequest& request) {
    std::string channel;
    auto container = MediaContainer::fmp4;
    try {
        const auto body =
            Json::parse({reinterpret_cast<const char*>(request.body.data()), request.body.size()});
        const auto* wanted = body.isObject() ? body.find("channel_id") : nullptr;
        if (!wanted || !wanted->isString() || wanted->asString().empty())
            return bad_request("channel_id is required");
        channel = wanted->asString();
        if (const auto* named = body.find("container")) {
            const auto name = named->isString() ? named->asString() : std::string();
            if (name == media_container_name(MediaContainer::mpegts))
                container = MediaContainer::mpegts;
            else if (name != media_container_name(MediaContainer::fmp4))
                return bad_request("container must be fmp4 or mpegts");
        }
    } catch (const JsonError& error) {
        return bad_request(error.what());
    }
    const auto account = session_account(*request.session);
    auto id = hex(entropy_(token_bytes));
    auto capability = hex(entropy_(token_bytes));

    // Held throughout, so that two requests cannot both take the last place.
    Lock lock(mutex_);
    sweep();
    if (watching(std::nullopt) >= limits_.sessions)
        return http_error(429, "resource_limit", "the node's live session limit is reached", {},
                          {FailureScope::node, true, true});
    const auto held = watching(account);
    if (limits_.sessions_per_account && held >= limits_.sessions_per_account) {
        Json::Object error{{"code", "account_session_limit"},
                           {"message", "the account's live session limit on this node is reached"},
                           {"kind", "live"},
                           {"scope", "node"},
                           {"node_healthy", true},
                           {"alternative_may_succeed", true},
                           {"sessions", static_cast<uint64_t>(held)},
                           {"max_sessions", static_cast<uint64_t>(limits_.sessions_per_account)}};
        return http_json(429, Json(Json::Object{{"error", Json(std::move(error))}}).dump());
    }
    auto watch = sessions_->watch(channel, container);
    if (const auto* why = std::get_if<LiveNotWatched>(&watch))
        return not_watched(*why);
    const auto made = viewers_.insert_or_assign(
        std::move(id), Viewer{account, std::move(channel), container, std::move(capability),
                              std::get<std::shared_ptr<LiveSession>>(std::move(watch)), time_.now(),
                              std::nullopt});
    return http_json(201, session_json(made.first->first, made.first->second).dump());
}

HttpResponse LiveApi::list(const HttpRequest& request) {
    PageQuery page;
    if (auto bad = read_page_query(request, page))
        return *bad;
    const auto account = session_account(*request.session);
    Json::Array items;
    Json::Object body;
    {
        Lock lock(mutex_);
        sweep();
        for (const auto& [id, viewer] : viewers_)
            if (viewer.account == account && !viewer.ended)
                items.push_back(session_json(id, viewer));
    }
    body["account"] =
        Json(Json::Object{{"sessions", static_cast<uint64_t>(items.size())},
                          {"max_sessions", static_cast<uint64_t>(limits_.sessions_per_account)}});
    page_json(items, "session_id", page, body);
    body["items"] = std::move(items);
    return http_json(200, Json(std::move(body)).dump());
}

HttpResponse LiveApi::one(const HttpRequest& request, std::string_view id) {
    if (request.method != "GET" && request.method != "DELETE")
        return http_error(405, "method", "GET or DELETE required");
    Lock lock(mutex_);
    sweep();
    moments_.after_sweep();
    // Another account's is not found rather than forbidden: that it exists is
    // not told either.
    const auto found = viewers_.find(id);
    if (found == viewers_.end() || found->second.account != session_account(*request.session))
        return no_session();
    if (request.method == "DELETE") {
        leave(found->second);
        viewers_.erase(found);
        return no_content();
    }
    const auto wait = wait_asked(request, limits_.longest_wait);
    if (!wait)
        return bad_request("wait_ms must be a whole number of milliseconds");
    auto& viewer = found->second;
    if (!viewer.ended) {
        const auto now = time_.now();
        viewer.asked = now;
        viewer.session->join(viewer.container);
        const auto deadline = request.resumed ? request.resume_deadline : now + *wait;
        if (now < deadline && !viewer.session->ready(viewer.container)) {
            auto waker = std::make_shared<HttpWaker>();
            const auto awaited =
                viewer.session->playlist(viewer.container, [waker] { waker->fire(); });
            if (!awaited.object && !awaited.ended) {
                HttpResponse held;
                held.defer = HttpDeferral{std::move(waker), deadline, nullptr};
                return held;
            }
        }
    }
    return http_json(200, session_json(found->first, viewer).dump());
}

// For a page that is going away, which cannot send a DELETE. A session that has
// gone already is success.
HttpResponse LiveApi::close(std::string_view id, std::string_view capability) {
    Lock lock(mutex_);
    const auto found = viewers_.find(id);
    if (found == viewers_.end())
        return no_content();
    if (!same_capability(found->second.capability, capability))
        return no_session();
    leave(found->second);
    viewers_.erase(found);
    return no_content();
}

HttpResponse LiveApi::stream(const HttpRequest& request, std::string_view id,
                             std::string_view capability, std::string_view name) {
    std::shared_ptr<LiveSession> session;
    MediaContainer container{};
    std::chrono::milliseconds hold{};
    const auto now = time_.now();
    {
        Lock lock(mutex_);
        sweep();
        const auto found = viewers_.find(id);
        if (found == viewers_.end() || !same_capability(found->second.capability, capability))
            return no_session();
        auto& viewer = found->second;
        if (viewer.ended)
            return session_ended(viewer.ended->reason);
        viewer.asked = now;
        session = viewer.session;
        container = viewer.container;
        hold = limits_.hold;
    }
    auto waker = std::make_shared<HttpWaker>();
    const auto wake = [waker] { waker->fire(); };
    auto awaited = name == playlist_name ? session->playlist(container, wake)
                                         : session->object(container, name, wake);
    if (awaited.object)
        return serve(request, std::move(awaited.object), name);
    if (awaited.ended) {
        if (const auto status = session->status(container); status.state == State::ended)
            return session_ended(status.reason);
        return http_error(404, "not_found", "the segment has left the window", {},
                          {FailureScope::request, true, false});
    }
    const auto deadline = request.resumed    ? request.resume_deadline
                          : hold.count() > 0 ? now + hold
                                             : Clock::time_point::max();
    if (now < deadline) {
        HttpResponse held;
        held.defer = HttpDeferral{std::move(waker), deadline, nullptr};
        return held;
    }
    // Not 503, which players take for the node's end.
    auto response = http_error(500, "segment_not_ready", "media is not ready yet, retry shortly",
                               "hold_timed_out", {FailureScope::node, true, false});
    response.headers["Retry-After"] = "1";
    return response;
}

HttpResponse LiveApi::serve(const HttpRequest& request, std::shared_ptr<const Bytes> bytes,
                            std::string_view name) const {
    const auto size = bytes->size();
    auto response = ranged_response(
        request, size, segment_mime(name),
        [&bytes](uint64_t offset, uint64_t length) {
            return std::make_shared<MemoryBody>(bytes, offset, length);
        },
        entropy_);
    if (name == playlist_name)
        response.headers["Cache-Control"] = "no-store";
    return response;
}

void LiveApi::sweep() {
    const auto now = time_.now();
    std::erase_if(viewers_, [&](auto& item) {
        auto& viewer = item.second;
        if (!viewer.ended) {
            if (const auto status = viewer.session->status(viewer.container);
                status.state == State::ended)
                viewer.ended = Ended{now, status.reason};
            else if (now - viewer.asked >= limits_.idle)
                viewer.ended = Ended{viewer.asked + limits_.idle, "nothing was asked for"};
            if (viewer.ended)
                leave(viewer);
        }
        return viewer.ended && now - viewer.ended->at >= limits_.remembered;
    });
}

void LiveApi::leave(Viewer& viewer) {
    if (const auto session = std::exchange(viewer.session, nullptr))
        sessions_->left(viewer.channel, session);
}

size_t LiveApi::watching(std::optional<std::string_view> account) const {
    return static_cast<size_t>(std::ranges::count_if(viewers_, [&](const auto& item) {
        return !item.second.ended && (!account || item.second.account == *account);
    }));
}

Json LiveApi::session_json(const std::string& id, const Viewer& viewer) const {
    const auto status = viewer.ended ? LiveSessionStatus{State::ended, false, viewer.ended->reason}
                                     : viewer.session->status(viewer.container);
    Json::Array tracks;
    if (viewer.session)
        for (const auto& track : viewer.session->tracks())
            tracks.push_back(track_json(track));
    const auto base = std::string(collection) + "/" + id + "/stream/" + viewer.capability + "/";
    Json::Object stream{{"url", base + std::string(playlist_name)},
                        {"close_url", base + "close"},
                        {"ready", viewer.session && viewer.session->ready(viewer.container)},
                        {"hold_ms", static_cast<uint64_t>(limits_.hold.count())}};
    Json::Object out{{"session_id", id},
                     {"channel_id", viewer.channel},
                     {"container", std::string(media_container_name(viewer.container))},
                     {"state", state_name(status.state)},
                     {"tracks", std::move(tracks)},
                     {"stream", Json(std::move(stream))}};
    if (!status.reason.empty())
        out["reason"] = status.reason;
    return Json(std::move(out));
}

} // namespace macha
