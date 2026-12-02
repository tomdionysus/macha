// SPDX-License-Identifier: GPL-3.0-or-later
#include "api/session_api.hpp"
#include "test_backend_support.hpp"

#include <algorithm>

using namespace macha;
using namespace std::chrono_literals;
using namespace macha::test_support;

namespace {

// Anonymous access is an ordinary account created at genesis; a bare node in
// a test must be given one before it can mint anonymous sessions.
UserRecord give_anonymous_account(BareNode& node) {
    auto created = node.users().create_without_password(
        anonymous_username, {std::string(role_media_viewer)}, node.node_id());
    REQUIRE(created.has_value());
    return *created;
}

HttpRequest session_request(std::string method, std::optional<SessionIdentity> identity = {}) {
    HttpRequest request;
    request.method = std::move(method);
    request.path = "/api/v1/session";
    request.session = std::move(identity);
    return request;
}

MACHA_FAST_TEST("session", test_session_create_and_validate) {
    TestCluster cluster;
    BareNode node(cluster.node_config("n1"), cluster.keys());
    const auto anonymous = give_anonymous_account(node);
    SessionApi api(node, node.accounts());

    auto created = api.handle(session_request("POST"));
    REQUIRE(created.status == 201);
    auto body = Json::parse(std::string(created.body.begin(), created.body.end()));
    REQUIRE(body.find("id") != nullptr);
    REQUIRE(body.find("token") != nullptr);
    CHECK(body.find("token_type")->asString() == "Bearer");
    CHECK(!body.find("id")->asString().empty());
    CHECK(!body.find("token")->asString().empty());
    REQUIRE(body.find("roles")->isArray());
    // Anonymous's capabilities are its account's roles: media_viewer as
    // granted, plus the view_status every capability implies.
    const auto& minted_roles = body.find("roles")->asArray();
    REQUIRE(minted_roles.size() == 2);
    const auto holds = [&](std::string_view role) {
        return std::any_of(minted_roles.begin(), minted_roles.end(),
                           [&](const Json& value) { return value.asString() == role; });
    };
    CHECK(holds("media_viewer"));
    CHECK(holds("view_status"));
    CHECK(body.find("user_id")->asString() == anonymous.id);
    CHECK(body.find("expires_unix_ms")->asUInt64() > body.find("created_unix_ms")->asUInt64());

    const auto token = body.find("token")->asString();
    const auto id = body.find("id")->asString();

    auto validated = node.sessions().validate(token);
    REQUIRE(validated.has_value());
    CHECK(validated->id == id);
    CHECK(session_has_role(*validated, role_media_viewer));
    CHECK(!session_has_role(*validated, role_manager));
    CHECK(!session_has_role(*validated, role_manage_users));
    CHECK(validated->user_id == anonymous.id);

    auto identity = session_identity(*validated);
    auto introspected = api.handle(session_request("GET", identity));
    REQUIRE(introspected.status == 200);
    auto introspected_body =
        Json::parse(std::string(introspected.body.begin(), introspected.body.end()));
    CHECK(introspected_body.find("id")->asString() == id);
    CHECK(introspected_body.find("token") == nullptr);
}

MACHA_FAST_TEST("session", test_session_rejects_non_anonymous_credentials) {
    TestCluster cluster;
    BareNode node(cluster.node_config("n1"), cluster.keys());
    SessionApi api(node, node.accounts());

    auto request = session_request("POST");
    Json::Object credentials{{"username", "someone"}};
    Json::Object root{{"credentials", Json(std::move(credentials))}};
    auto text = Json(std::move(root)).dump();
    request.body.assign(text.begin(), text.end());

    auto response = api.handle(request);
    REQUIRE(response.status == 400);
    const std::string body(response.body.begin(), response.body.end());
    CHECK(body.find("unsupported_credentials") != std::string::npos);
}

MACHA_FAST_TEST("session", test_session_revoke_invalidates_immediately) {
    TestCluster cluster;
    BareNode node(cluster.node_config("n1"), cluster.keys());
    const auto anonymous = give_anonymous_account(node);
    SessionApi api(node, node.accounts());

    auto created = api.handle(session_request("POST"));
    REQUIRE(created.status == 201);
    auto body = Json::parse(std::string(created.body.begin(), created.body.end()));
    const auto token = body.find("token")->asString();

    auto validated = node.sessions().validate(token);
    REQUIRE(validated.has_value());
    auto identity = session_identity(*validated);

    auto revoked = api.handle(session_request("DELETE", identity));
    REQUIRE(revoked.status == 204);

    CHECK(!node.sessions().validate(token).has_value());
    auto introspected = api.handle(session_request("GET", identity));
    CHECK(introspected.status == 401);
}

MACHA_FAST_TEST("session", test_session_renews_until_signed_out) {
    // PATCH renews the caller's own session with the same token; a signed-out
    // session stays out.
    TestCluster cluster;
    BareNode node(cluster.node_config("n1"), cluster.keys());
    give_anonymous_account(node);
    SessionApi api(node, node.accounts());

    auto created = api.handle(session_request("POST"));
    REQUIRE(created.status == 201);
    auto body = Json::parse(std::string(created.body.begin(), created.body.end()));
    const auto token = body.find("token")->asString();
    const auto first_expiry = body.find("expires_unix_ms")->asInt64();
    const auto renewable_until = body.find("renewable_until_unix_ms")->asInt64();
    CHECK(renewable_until >= first_expiry);

    auto validated = node.sessions().validate(token);
    REQUIRE(validated.has_value());
    const auto identity = session_identity(*validated);

    std::this_thread::sleep_for(5ms);
    auto renewed = api.handle(session_request("PATCH", identity));
    REQUIRE(renewed.status == 200);
    auto renewed_body = Json::parse(std::string(renewed.body.begin(), renewed.body.end()));
    CHECK(renewed_body.find("status")->asString() == "ok");
    CHECK(renewed_body.find("expires_unix_ms")->asInt64() > first_expiry);
    CHECK(renewed_body.find("renewable_until_unix_ms")->asInt64() == renewable_until);
    CHECK(renewed_body.find("token") == nullptr);
    CHECK(node.sessions().validate(token).has_value());

    REQUIRE(api.handle(session_request("DELETE", identity)).status == 204);
    CHECK(api.handle(session_request("PATCH", identity)).status == 401);
    CHECK(!node.sessions().validate(token).has_value());
}

MACHA_FAST_TEST("session", test_session_renewal_never_passes_the_lifetime_cap) {
    // The cap counts from the mint: renewing keeps the session to it, and once
    // there the session expires however often it was renewed.
    SessionManager manager(1min, 200ms, 16);
    auto minted = manager.create({"anonymous"});
    REQUIRE(minted.has_value());
    const auto cap = manager.renewable_until_unix_ms(minted->session);
    CHECK(cap == minted->session.created_unix_ms + 200);
    CHECK(minted->session.expires_unix_ms == cap);
    auto renewed = manager.renew(minted->session.token_hash);
    REQUIRE(renewed.has_value());
    CHECK(renewed->expires_unix_ms == cap);
    CHECK(renewed->version == minted->session.version + 1);
    std::this_thread::sleep_for(250ms);
    CHECK(!manager.renew(minted->session.token_hash).has_value());
    CHECK(!manager.validate(minted->bearer_token).has_value());
}

MACHA_FAST_TEST("session", test_session_expiry) {
    TempDir dir;
    SessionManager manager(50ms, 1h, 16, dir.path() / "sessions.bin");
    auto minted_opt = manager.create({"anonymous"});
    REQUIRE(minted_opt.has_value());
    auto& minted = *minted_opt;
    REQUIRE(manager.validate(minted.bearer_token).has_value());

    std::this_thread::sleep_for(80ms);
    CHECK(!manager.validate(minted.bearer_token).has_value());

    manager.prune_expired(unix_ms());
    CHECK(manager.recent(1min).empty());
}

MACHA_FAST_TEST("session", test_session_create_enforces_max_sessions) {
    // create() enforces max_sessions locally, not only apply() on the gossip path.
    SessionManager manager(1min, 1h, 2);
    REQUIRE(manager.create({"anonymous"}).has_value());
    REQUIRE(manager.create({"anonymous"}).has_value());
    CHECK(!manager.create({"anonymous"}).has_value());
    CHECK(manager.recent(1min).size() == 2);
}

std::optional<AuthSession> stored(const SessionManager& manager, const Hash256& token_hash) {
    // find()/validate() hide revoked records, so read the raw record via
    // recent(), which applies no liveness filter.
    for (auto& session : manager.recent(1min))
        if (session.token_hash == token_hash)
            return session;
    return std::nullopt;
}

MACHA_FAST_TEST("session", test_session_lww_tie_prefers_revoked) {
    AuthSession base;
    base.id = "s1";
    base.token_hash = sha256(Bytes{1, 2, 3});
    base.roles = {"anonymous"};
    base.created_unix_ms = unix_ms();
    base.expires_unix_ms = unix_ms() + 60000;
    base.version = 5;

    auto revoked = base;
    revoked.revoked = true;

    {
        SessionManager manager(1min, 1h, 16);
        CHECK(manager.apply(base));
        // Same version, revoked side must win regardless of which arrived first.
        CHECK(manager.apply(revoked));
        auto found = stored(manager, base.token_hash);
        REQUIRE(found.has_value());
        CHECK(found->revoked);
    }
    {
        SessionManager manager(1min, 1h, 16);
        CHECK(manager.apply(revoked));
        // A non-revoked record at the same version must not un-revoke it.
        CHECK(!manager.apply(base));
        auto found = stored(manager, base.token_hash);
        REQUIRE(found.has_value());
        CHECK(found->revoked);
    }
}

MACHA_FAST_TEST("session", test_session_survives_persist_reload) {
    TempDir dir;
    const auto path = dir.path() / "sessions.bin";
    std::string token;
    {
        SessionManager manager(1min, 1h, 16, path);
        auto minted_opt = manager.create({"anonymous"});
        REQUIRE(minted_opt.has_value());
        auto& minted = *minted_opt;
        token = minted.bearer_token;
        manager.persist();
    }
    {
        SessionManager reloaded(1min, 1h, 16, path);
        auto validated = reloaded.validate(token);
        REQUIRE(validated.has_value());
        CHECK(session_has_role(*validated, "anonymous"));
    }
    // An already-expired session must not be reloaded as live.
    {
        SessionManager manager(50ms, 1h, 16, path);
        auto minted_opt = manager.create({"anonymous"});
        REQUIRE(minted_opt.has_value());
        auto& minted = *minted_opt;
        std::this_thread::sleep_for(80ms);
        manager.persist();
        SessionManager reloaded(50ms, 1h, 16, path);
        CHECK(!reloaded.validate(minted.bearer_token).has_value());
    }
}

MACHA_TEST("session", test_session_cluster_propagation) {
    TestCluster cluster;
    const auto p1 = free_port();
    const auto p2 = free_port();
    auto c1 = cluster.node_config("n1", p1, {{"127.0.0.1", p2}});
    auto c2 = cluster.node_config("n2", p2, {{"127.0.0.1", p1}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c1.heartbeat = c2.heartbeat = 20ms;

    BareNode n1(c1, cluster.keys());
    BareNode n2(c2, cluster.keys());
    n1.start();
    n2.start();

    REQUIRE(wait_until([&] {
        return n1.membership().active().size() >= 2 && n2.membership().active().size() >= 2;
    }));

    auto minted_opt = n1.sessions().create({"anonymous"});
    REQUIRE(minted_opt.has_value());
    auto& minted = *minted_opt;
    n1.propagate_session(minted.session);

    REQUIRE(
        wait_until([&] { return n2.sessions().validate(minted.bearer_token).has_value(); }, 2s));

    n2.stop();
    n1.stop();
}

MACHA_TEST("session", test_a_node_joining_later_learns_every_session) {
    // The gossip carries only recent sessions, and few of them. A node that
    // joins after sessions were minted, or comes back after being away, is
    // sent every session the others hold, so a bearer token works on every
    // node whenever it was minted.
    TestCluster cluster;
    const auto p1 = free_port();
    const auto p2 = free_port();
    auto c1 = cluster.node_config("n1", p1, {{"127.0.0.1", p2}});
    auto c2 = cluster.node_config("n2", p2, {{"127.0.0.1", p1}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c1.heartbeat = c2.heartbeat = 20ms;

    BareNode n1(c1, cluster.keys());
    n1.start();
    // More than one gossip round carries, minted before the second node exists.
    std::vector<std::string> tokens;
    for (int i = 0; i < 300; ++i) {
        auto minted = n1.sessions().create({"anonymous"});
        REQUIRE(minted.has_value());
        tokens.push_back(minted->bearer_token);
    }

    BareNode n2(c2, cluster.keys());
    n2.start();
    REQUIRE(wait_until([&] {
        return n1.membership().active().size() >= 2 && n2.membership().active().size() >= 2;
    }));
    const auto learned = [&] {
        return std::all_of(tokens.begin(), tokens.end(), [&](const std::string& token) {
            return n2.sessions().validate(token).has_value();
        });
    };
    CHECK(wait_until(learned, 10s));

    n2.stop();
    n1.stop();
}

MACHA_TEST("session", test_session_revoke_propagates_cluster_wide) {
    TestCluster cluster;
    const auto p1 = free_port();
    const auto p2 = free_port();
    auto c1 = cluster.node_config("n1", p1, {{"127.0.0.1", p2}});
    auto c2 = cluster.node_config("n2", p2, {{"127.0.0.1", p1}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c1.heartbeat = c2.heartbeat = 20ms;

    BareNode n1(c1, cluster.keys());
    BareNode n2(c2, cluster.keys());
    n1.start();
    n2.start();

    REQUIRE(wait_until([&] {
        return n1.membership().active().size() >= 2 && n2.membership().active().size() >= 2;
    }));

    auto minted_opt = n1.sessions().create({"anonymous"});
    REQUIRE(minted_opt.has_value());
    auto& minted = *minted_opt;
    n1.propagate_session(minted.session);
    REQUIRE(
        wait_until([&] { return n2.sessions().validate(minted.bearer_token).has_value(); }, 2s));

    auto revoked = n1.sessions().revoke(minted.session.token_hash);
    REQUIRE(revoked.has_value());
    n1.propagate_session(*revoked);

    REQUIRE(
        wait_until([&] { return !n2.sessions().validate(minted.bearer_token).has_value(); }, 2s));

    n2.stop();
    n1.stop();
}

MACHA_TEST("session", test_http_server_gate_uses_session_authenticator) {
    CatalogueApiConfig config;
    config.enabled = true;
    config.listen = "127.0.0.1";
    config.port = free_port();
    config.workers = 1;

    std::optional<std::string> observed_session_id;
    HttpServer server(
        config,
        [&](const HttpRequest& request) {
            if (request.session)
                observed_session_id = request.session->id;
            return http_json(200, "{\"ok\":true}");
        },
        [](const HttpRequest& request) { return request.path == "/exempt"; },
        [](std::string_view token) -> std::optional<SessionIdentity> {
            if (token != "good-token")
                return std::nullopt;
            return SessionIdentity{"the-session-id", Hash256{}, {"anonymous"}, {}};
        });
    server.start();
    REQUIRE(wait_until([&] { return server.bound_port() == config.port; }, 2s));

    {
        const int fd = connect_idle(config.port);
        auto response = raw_http_exchange(fd, "GET /protected HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(response.status == 401);
        ::close(fd);
    }
    {
        const int fd = connect_idle(config.port);
        auto response = raw_http_exchange(
            fd,
            "GET /protected HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer wrong\r\n\r\n");
        CHECK(response.status == 401);
        ::close(fd);
    }
    {
        const int fd = connect_idle(config.port);
        auto response =
            raw_http_exchange(fd, "GET /protected HTTP/1.1\r\nHost: localhost\r\nAuthorization: "
                                  "Bearer good-token\r\n\r\n");
        CHECK(response.status == 200);
        ::close(fd);
    }
    REQUIRE(observed_session_id.has_value());
    CHECK(*observed_session_id == "the-session-id");
    {
        // bearer_exempt_ still bypasses entirely, with no Authorization header.
        const int fd = connect_idle(config.port);
        auto response = raw_http_exchange(fd, "GET /exempt HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(response.status == 200);
        ::close(fd);
    }

    server.stop();
}

} // namespace
