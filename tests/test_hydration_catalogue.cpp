// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/skip_segments.hpp"
#include "contract/stopping.hpp"
#include "stand_in_peer.hpp"
#include "stepped_time.hpp"
#include "torrent/torrent_extent_journal.hpp"
#if MACHA_HAVE_BOOKS
#include "catalogue/book_conversion.hpp"
#endif
#include "api/acquisition_api.hpp"
#include "api/paging.hpp"
#include "catalogue/catalogue_order.hpp"
#include "catalogue/media_information.hpp"
#include "subsystem/subsystem_abi.hpp"
#include "subsystem/subsystem_registry.hpp"
#include "supervised.hpp"
#include "test_backend_support.hpp"
#include "torrent/torrent_coordinator.hpp"

#ifdef MACHA_TEST_TORRENT_PLUGIN
#include <dlfcn.h>
#endif

#include <poll.h>
#include <thread>

using namespace macha;
using namespace std::chrono_literals;
using namespace macha::test_support;

namespace {

#ifdef MACHA_TEST_TORRENT_PLUGIN
// Loads the real libmacha-torrent module the way SubsystemSupervisor does --
// dlopen, entry symbol, build-identity check -- and owns both the handle and
// the Subsystem so they are torn down in the right order (the instance must
// be gone before the library is unmapped).
class LoadedTorrentPlugin {
    void* handle_{};
    std::unique_ptr<Subsystem> subsystem_;

  public:
    explicit LoadedTorrentPlugin(const SubsystemContext& context) {
        handle_ = ::dlopen(MACHA_TEST_TORRENT_PLUGIN, RTLD_NOW | RTLD_LOCAL);
        REQUIRE(handle_ != nullptr);
        auto* symbol = ::dlsym(handle_, kSubsystemEntrySymbol);
        REQUIRE(symbol != nullptr);
        const auto* entry = reinterpret_cast<SubsystemEntryFunction>(symbol)();
        REQUIRE(entry != nullptr);
        REQUIRE(entry->build_identity == kBuildIdentity);
        subsystem_ = entry->create(context);
        REQUIRE(subsystem_ != nullptr);
    }

    ~LoadedTorrentPlugin() {
        subsystem_.reset();
        if (handle_)
            ::dlclose(handle_);
    }

    LoadedTorrentPlugin(const LoadedTorrentPlugin&) = delete;
    LoadedTorrentPlugin& operator=(const LoadedTorrentPlugin&) = delete;

    Subsystem& subsystem() {
        return *subsystem_;
    }
};
#endif

// The real query parser lives inside http.cpp's anonymous namespace; this is
// a small test-local equivalent for splitting a signed artwork URL's query
// string. Values here are always hex digits or decimal numbers, so no
// percent-decoding is needed.
std::map<std::string, std::string, std::less<>> parse_test_query(std::string_view query) {
    std::map<std::string, std::string, std::less<>> out;
    size_t pos = 0;
    while (pos <= query.size()) {
        auto amp = query.find('&', pos);
        auto part =
            query.substr(pos, amp == std::string_view::npos ? query.size() - pos : amp - pos);
        auto eq = part.find('=');
        out[std::string(part.substr(0, eq))] =
            eq == std::string_view::npos ? "" : std::string(part.substr(eq + 1));
        if (amp == std::string_view::npos)
            break;
        pos = amp + 1;
    }
    return out;
}

// One node's filesystem, catalogue and catalogue hint queue, built as Service
// builds them: what CatalogueScanner, CatalogueApi, IngestManager and the
// catalogue predictors take. `guard` runs before each of the node's metadata
// commits is published, on the committing thread.
class CatalogueNode {
    TestNode node_;
    std::unique_ptr<CatalogueManager> catalogue_;
    std::unique_ptr<CatalogueHintQueue> hints_;
    TitleCollator collator_;
    CatalogueOrders orders_{collator_};

  public:
    explicit CatalogueNode(std::string_view name,
                           const std::function<void(Config&)>& configure = {},
                           std::function<void(const MetadataPublicationContext&)> guard = {})
        : node_(name) {
        if (configure)
            configure(node_.config());
        if (guard)
            node_.set_publication_guard(std::move(guard));
        node_.start();
        auto& bare = node_.node();
        catalogue_ = std::make_unique<CatalogueManager>(bare, bare.metadata_server(),
                                                        bare.store_context(), node_.metadata());
        hints_ = std::make_unique<CatalogueHintQueue>(node_.config().state_path);
    }

    BareNode& node() {
        return node_.node();
    }
    const Config& config() const {
        return node_.config();
    }
    const std::filesystem::path& path() const {
        return node_.path();
    }
    FileSystem& filesystem() {
        return node_.filesystem();
    }
    MetadataManager& metadata() {
        return node_.metadata();
    }
    CatalogueManager& catalogue() {
        return *catalogue_;
    }
    CatalogueHintQueue& hints() {
        return *hints_;
    }
    CatalogueOrders& orders() {
        return orders_;
    }

    void mkdir(const std::string& path) {
        filesystem().mkdir(path, 0755, getuid(), getgid());
    }

    // Writes `bytes` at `path`, replacing what is there, and returns its media id.
    std::string write(const std::string& path, const Bytes& bytes) {
        try {
            (void)filesystem().getattr(path);
        } catch (const FsError&) {
            filesystem().create_file(path, 0644, getuid(), getgid());
        }
        auto writer = filesystem().open_write(path, true);
        REQUIRE(writer->write(0, bytes) == bytes.size());
        writer->commit();
        return file_media_id(filesystem().getattr(path));
    }

    CatalogueItem upsert(std::string id, CatalogueKind kind, std::string title,
                         std::optional<std::string> parent = {}) {
        CatalogueItem item;
        item.id = std::move(id);
        item.kind = kind;
        item.title = std::move(title);
        item.parent_id = std::move(parent);
        return catalogue().upsert(item);
    }
};

std::filesystem::path write_token(const std::filesystem::path& path, std::string_view token) {
    std::ofstream out(path);
    out << token << '\n';
    return path;
}

Json api_body(const HttpResponse& response) {
    return Json::parse(std::string(response.body.begin(), response.body.end()));
}

HttpRequest api_request(std::string method, std::string path, Bytes body = {},
                        std::map<std::string, std::string, std::less<>> headers = {}) {
    return {.method = std::move(method),
            .path = std::move(path),
            .query = {},
            .headers = std::move(headers),
            .body = std::move(body),
            .session = {}};
}

std::filesystem::path write_host_file(const std::filesystem::path& path, const Bytes& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return path;
}

MACHA_FAST_TEST("hydration_catalogue", test_hydration_scheduler_orders_runs_and_follows_playback) {
    auto make_id = [](uint8_t value) {
        Bytes bytes(32, value);
        return object_id(bytes);
    };

    // Read-ahead and current-file hints reinforce the same ordered run, but
    // weighted virtual time must still service a lower-priority next-file run.
    auto a = make_id(1), b = make_id(2), c = make_id(3), d = make_id(4), e = make_id(5),
         f = make_id(6), n0 = make_id(7), n1 = make_id(8), n2 = make_id(9);
    std::vector<HydrationHint> hints{
        {"current", {a, b}, 1000, "read_ahead"},
        {"current", {a, b, c, d, e, f}, 700, "current_file"},
        {"next", {n0, n1, n2}, 300, "next_episode"},
    };
    HydrationScheduler scheduler;
    std::set<ObjectId> present;
    std::vector<HydrationRequest> requests;
    for (size_t i = 0; i < 7; ++i) {
        auto request =
            scheduler.next(hints, [&](const ObjectId& id) { return present.contains(id); });
        REQUIRE(request.has_value());
        requests.push_back(*request);
        present.insert(request->object);
    }
    CHECK(requests[0].object == a);
    CHECK(requests[0].priority == 1700);
    CHECK(requests[1].object == b);
    CHECK(requests[2].object == c);
    CHECK(requests[3].object == n0); // interleaved before the current file completes.
    auto n0_at = std::find_if(requests.begin(), requests.end(),
                              [&](const auto& r) { return r.object == n0; });
    auto n1_at = std::find_if(requests.begin(), requests.end(),
                              [&](const auto& r) { return r.object == n1; });
    REQUIRE(n0_at != requests.end());
    REQUIRE(n1_at != requests.end());
    CHECK(n0_at < n1_at); // an ordered speculative run can never start in its middle.

    // A blocked prefix blocks the rest of that run rather than skipping ahead.
    scheduler.reset();
    present.clear();
    auto blocked = [&](const ObjectId& id) { return id == n0; };
    auto blocked_request = scheduler.next(
        {{"next", {n0, n1, n2}, 300, "next_episode"}},
        [&](const ObjectId& id) { return present.contains(id); }, blocked);
    CHECK(!blocked_request.has_value());

    PlaybackTracker tracker;
    FsEntry synthetic;
    synthetic.type = EntryType::file;
    synthetic.size = 6;
    for (size_t i = 0; i < 6; ++i)
        synthetic.extents.push_back({i, 1, make_id(static_cast<uint8_t>(20 + i)), false});
    auto session = tracker.open("/synthetic.mkv", synthetic);
    tracker.progress(session, 1);
    HydrationConfig hc;
    ReadAheadHintProvider ahead(tracker, hc, 2);
    CurrentFileHintProvider tail(tracker, hc);
    auto ahead_hints = ahead.hints();
    auto tail_hints = tail.hints();
    REQUIRE(ahead_hints.size() == 1);
    REQUIRE(tail_hints.size() == 1);
    CHECK(ahead_hints[0].objects.size() == 2);
    CHECK(ahead_hints[0].objects[0] == synthetic.extents[2].id);
    CHECK(ahead_hints[0].objects[1] == synthetic.extents[3].id);
    CHECK(tail_hints[0].objects.size() == 4);
    CHECK(tail_hints[0].objects.front() == synthetic.extents[2].id);
    CHECK(tail_hints[0].objects.back() == synthetic.extents[5].id);
    tracker.close(session);

    std::atomic_uint playback_changes{};
    tracker.set_change_callback([&] { ++playback_changes; });
    auto notified_session = tracker.open("/notified.mkv", synthetic);
    tracker.progress(notified_session, 2);
    tracker.close(notified_session);
    CHECK(playback_changes.load() == 3);
    tracker.set_change_callback({});

    auto renamed = synthetic;
    renamed.mode = 0600;
    renamed.uid = 1234;
    renamed.gid = 5678;
    renamed.mtime_ns = 999;
    CHECK(file_media_id(synthetic) == file_media_id(renamed));
}

MACHA_FAST_TEST("hydration_catalogue", test_catalogue_three_way_merge) {
    CatalogueSnapshot base;
    CatalogueItem a;
    a.id = "movie:a";
    a.kind = CatalogueKind::movie;
    a.title = "A";
    base.items.emplace(a.id, a);

    auto left = base;
    CatalogueItem b;
    b.id = "movie:b";
    b.kind = CatalogueKind::movie;
    b.title = "B";
    left.items.emplace(b.id, b);

    auto right = base;
    CatalogueItem c;
    c.id = "movie:c";
    c.kind = CatalogueKind::movie;
    c.title = "C";
    right.items.emplace(c.id, c);

    auto merged = merge_catalogue_snapshots(base, left, right);
    REQUIRE(merged.has_value());
    CHECK(merged->items.size() == 3);
    CHECK(merged->items.contains("movie:b"));
    CHECK(merged->items.contains("movie:c"));

    auto conflicting_left = base;
    auto conflicting_right = base;
    conflicting_left.items.at("movie:a").title = "Left";
    conflicting_right.items.at("movie:a").title = "Right";
    CHECK(!merge_catalogue_snapshots(base, conflicting_left, conflicting_right).has_value());

    // An edit read back from an older shard may carry a later time added.
    auto dated_base = base;
    dated_base.items.at("movie:a").added_ns = 100;
    auto edited = dated_base;
    edited.items.at("movie:a").title = "Edited";
    edited.items.at("movie:a").added_ns = 200;
    const auto dated = merge_catalogue_snapshots(dated_base, edited, dated_base);
    REQUIRE(dated.has_value());
    CHECK(dated->items.at("movie:a").title == "Edited");
    CHECK(dated->items.at("movie:a").added_ns == 100);

    // Articles changed on one side are kept; changed on both, the later are,
    // whichever side holds them, and the items still merge.
    auto early = left;
    early.articles = CatalogueArticles{100, {"le", "la"}};
    auto late = right;
    late.articles = CatalogueArticles{200, {"der"}};
    const auto one_side = merge_catalogue_snapshots(base, early, right);
    REQUIRE(one_side.has_value());
    CHECK(one_side->articles == early.articles);
    const auto other_side = merge_catalogue_snapshots(base, left, late);
    REQUIRE(other_side.has_value());
    CHECK(other_side->articles == late.articles);
    for (const auto& both : {merge_catalogue_snapshots(base, early, late),
                             merge_catalogue_snapshots(base, late, early)}) {
        REQUIRE(both.has_value());
        CHECK(both->articles == late.articles);
        CHECK(both->items.size() == 3);
    }
    // Set at the same moment, both nodes still choose the same list.
    early.articles->set_ns = 200;
    const auto one_way = merge_catalogue_snapshots(base, early, late);
    const auto other_way = merge_catalogue_snapshots(base, late, early);
    REQUIRE(one_way.has_value());
    REQUIRE(other_way.has_value());
    CHECK(one_way->articles.has_value());
    CHECK(one_way->articles == other_way->articles);

    CatalogueSnapshot structural_base;
    CatalogueItem parent;
    parent.id = "show:p";
    parent.kind = CatalogueKind::show;
    parent.title = "Parent";
    structural_base.items.emplace(parent.id, parent);
    auto delete_parent = structural_base;
    delete_parent.items.erase(parent.id);
    auto add_child = structural_base;
    CatalogueItem child;
    child.id = "episode:p:1";
    child.kind = CatalogueKind::episode;
    child.title = "Child";
    child.parent_id = parent.id;
    add_child.items.emplace(child.id, child);
    CHECK(!merge_catalogue_snapshots(structural_base, delete_parent, add_child).has_value());
}

MACHA_TEST("hydration_catalogue", test_cache_hydrator_fetches_to_persistent_cache) {
    TempDir temp;
    auto keyfile = temp.path() / "key";
    write_key(keyfile);
    auto keys = load_cluster_keys(keyfile);
    const auto p1 = free_port();
    const auto p2 = free_port();
    auto c1 = config_for(temp.path() / "n1", keyfile, p1);
    auto c2 = config_for(temp.path() / "n2", keyfile, p2, {{"127.0.0.1", p1}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c2.cache.path = temp.path() / "cache2";
    c2.cache.max_blocks = 32;

    BareNode n1(c1, keys);
    BareNode n2(c2, keys);
    n1.start();
    n2.start();
    REQUIRE(wait_until([&] {
        return n1.membership().active().size() >= 2 && n2.membership().active().size() >= 2;
    }));
    // Membership reachability is intentionally orthogonal to local backend
    // readiness. This test exercises cache hydration, not early lifecycle, so
    // wait for the DATA/cache planes before publishing test objects.
    REQUIRE(n1.wait_local_state_ready(10s));
    REQUIRE(n2.wait_local_state_ready(10s));

    auto& target = n2.store_context();
    // Held by n1's pool alone: placed there directly, so no copy is owed.
    auto make_remote = [&](uint8_t value) {
        Bytes data(128 * 1024, value);
        auto id = object_id(data);
        REQUIRE(n1.store_node().data().put(id, data));
        (void)n2.store_node().data().remove(id);
        (void)n2.store_node().cache().remove(id);
        REQUIRE(!target.objects().locally_available(id));
        return id;
    };

    const auto a = make_remote(61);
    const auto b = make_remote(62);
    const auto c = make_remote(63);
    const auto n0 = make_remote(64);
    const auto nnext = make_remote(65);

    class StaticHints final : public HydrationHintProvider {
        std::vector<HydrationHint> hints_;

      public:
        explicit StaticHints(std::vector<HydrationHint> hints) : hints_(std::move(hints)) {}
        std::string_view name() const override {
            return "test";
        }
        std::vector<HydrationHint> hints() override {
            return hints_;
        }
    };
    auto provider = std::make_shared<StaticHints>(
        std::vector<HydrationHint>{{"current", {a, b}, 1000, "read_ahead"},
                                   {"current", {a, b, c}, 700, "current_file"},
                                   {"next", {n0, nnext}, 300, "next_episode"}});

    HydrationConfig config;
    CacheHydrator hydrator(target, config);
    hydrator.add_provider(provider);
    REQUIRE(hydrator.run_once());
    CHECK(hydrator.status().last_object == a);
    CHECK(n2.store_node().cache().has(a));
    CHECK(!n2.store_node().data().has(a));
    REQUIRE(hydrator.run_once());
    CHECK(hydrator.status().last_object == b);
    REQUIRE(hydrator.run_once());
    CHECK(hydrator.status().last_object == c);
    REQUIRE(hydrator.run_once());
    CHECK(hydrator.status().last_object == n0);
    CHECK(n2.store_node().cache().has(n0));
    CHECK(!n2.store_node().data().has(n0));
    CHECK(!n2.store_node().cache().has(nnext));

    // The production worker keeps a bounded speculative window in flight so
    // several replicas can contribute bandwidth. Dispatch is still ordered and
    // the configured limit is never exceeded.
    const auto parallel0 = make_remote(66);
    const auto parallel1 = make_remote(67);
    const auto parallel2 = make_remote(68);
    auto concurrent_provider = std::make_shared<StaticHints>(std::vector<HydrationHint>{
        {"parallel", {parallel0, parallel1, parallel2}, 500, "current_file"}});
    HydrationConfig concurrent_config;
    concurrent_config.interval = 10ms;
    concurrent_config.max_inflight = 2;
    CacheHydrator concurrent(target, concurrent_config);
    concurrent.add_provider(concurrent_provider);
    concurrent.start();
    REQUIRE(wait_until([&] { return concurrent.status().fetched >= 3; }, 5s));
    REQUIRE(wait_until([&] { return concurrent.status().executor_completed >= 3; }, 1s));
    const auto live_executor = concurrent.status();
    CHECK(live_executor.executor_workers == concurrent_config.max_inflight);
    CHECK(live_executor.executor_submitted == 3);
    CHECK(live_executor.executor_completed == 3);
    CHECK(live_executor.executor_queued == 0);
    CHECK(live_executor.executor_peak_queued <= concurrent_config.max_inflight);
    concurrent.stop();
    auto concurrent_status = concurrent.status();
    CHECK(concurrent_status.peak_in_flight == 2);
    CHECK(concurrent_status.in_flight == 0);
    CHECK(concurrent_status.executor_workers == 0);
    CHECK(concurrent_status.executor_queued == 0);
    CHECK(n2.store_node().cache().has(parallel0));
    CHECK(n2.store_node().cache().has(parallel1));
    CHECK(n2.store_node().cache().has(parallel2));

    // With no work the production hydrator must block, not sample providers at
    // hydration.interval. A producer notification wakes it immediately when a
    // new hint becomes available.
    const auto event_object = make_remote(69);
    class NotifyingHints final : public HydrationHintProvider {
        mutable std::mutex mutex_;
        std::vector<HydrationHint> hints_;
        std::function<void()> wake_;

      public:
        std::atomic_uint calls{};
        std::string_view name() const override {
            return "notifying-test";
        }
        std::vector<HydrationHint> hints() override {
            ++calls;
            std::lock_guard lock(mutex_);
            return hints_;
        }
        void set_wake_callback(std::function<void()> callback) override {
            std::lock_guard lock(mutex_);
            wake_ = std::move(callback);
        }
        void publish(std::vector<HydrationHint> hints) {
            std::function<void()> wake;
            {
                std::lock_guard lock(mutex_);
                hints_ = std::move(hints);
                wake = wake_;
            }
            if (wake)
                wake();
        }
    };
    auto notifying_provider = std::make_shared<NotifyingHints>();
    HydrationConfig event_config;
    event_config.interval = 5ms;
    event_config.max_inflight = 1;
    CacheHydrator event_hydrator(target, event_config);
    event_hydrator.add_provider(notifying_provider);
    event_hydrator.start();
    std::this_thread::sleep_for(25ms);
    CHECK(notifying_provider->calls.load() <= 2);
    notifying_provider->publish({{"event", {event_object}, 1000, "event-test"}});
    REQUIRE(wait_until([&] { return n2.store_node().cache().has(event_object); }, 3s));
    event_hydrator.stop();

    // A service stop can race a provider which is already inside hints(). The
    // scheduler must treat the resulting late executor submission as ordinary
    // cancellation: it must not throw out of the jthread entry point, abort the
    // process, or leave a promise owned by a stopped fetch queue.
    const auto shutdown_object = make_remote(70);
    class BlockingHints final : public HydrationHintProvider {
        std::mutex mutex_;
        std::condition_variable cv_;
        bool entered_{};
        bool released_{};
        ObjectId object_;

      public:
        explicit BlockingHints(ObjectId object) : object_(object) {}
        std::string_view name() const override {
            return "blocking-stop-test";
        }
        std::vector<HydrationHint> hints() override {
            std::unique_lock lock(mutex_);
            entered_ = true;
            cv_.notify_all();
            cv_.wait(lock, [&] { return released_; });
            return {{"shutdown", {object_}, 1000, "shutdown-race"}};
        }
        bool wait_until_entered() {
            std::unique_lock lock(mutex_);
            return cv_.wait_for(lock, 2s, [&] { return entered_; });
        }
        void release() {
            std::lock_guard lock(mutex_);
            released_ = true;
            cv_.notify_all();
        }
    };
    auto blocking_provider = std::make_shared<BlockingHints>(shutdown_object);
    HydrationConfig shutdown_config;
    shutdown_config.max_inflight = 1;
    CacheHydrator shutdown_hydrator(target, shutdown_config);
    shutdown_hydrator.add_provider(blocking_provider);
    shutdown_hydrator.start();
    REQUIRE(blocking_provider->wait_until_entered());
    shutdown_hydrator.request_stop();
    blocking_provider->release();
    shutdown_hydrator.stop();
    const auto shutdown_status = shutdown_hydrator.status();
    CHECK(shutdown_status.in_flight == 0);
    CHECK(shutdown_status.executor_workers == 0);
    CHECK(shutdown_status.executor_queued == 0);
    CHECK(shutdown_status.executor_submitted == 0);
    CHECK(shutdown_status.executor_rejected == 1);
    CHECK(!n2.store_node().cache().has(shutdown_object));

    n2.stop();
    n1.stop();
}

MACHA_FAST_TEST("hydration_catalogue", test_media_probe_and_metadata_providers) {
    CHECK(catalogue_media_profile_frame_type() == FrameType::speculative);
    // External IDs are part of the durable catalogue format. Read fields in
    // deterministic order: function-argument evaluation order must not be
    // allowed to swap provider/id pairs during decoding.
    CatalogueSnapshot codec_snapshot;
    CatalogueItem codec_item;
    codec_item.id = "codec:test";
    codec_item.kind = CatalogueKind::movie;
    codec_item.title = "Codec Test";
    codec_item.external_ids["tmdb"] = "42";
    codec_item.external_ids["macha_scanner"] = "1";
    codec_snapshot.items.emplace(codec_item.id, codec_item);
    auto codec_roundtrip = decode_catalogue(encode_catalogue(codec_snapshot));
    REQUIRE(codec_roundtrip.items.contains(codec_item.id));
    CHECK(codec_roundtrip.items.at(codec_item.id).external_ids == codec_item.external_ids);

    CatalogueSnapshot::MediaProfile detailed_profile;
    detailed_profile.probe.format = "mov,mp4,m4a,3gp,3g2,mj2";
    detailed_profile.probe.duration_seconds = 7265.125;
    detailed_profile.probe.bitrate = 5'123'456;
    detailed_profile.probe.streams.push_back(MediaStreamInfo{0, MediaStreamType::video, "hevc",
                                                             "Main 10", "und", 3840, 2160, 0, 0, 10,
                                                             true, false, 4'700'000, false});
    detailed_profile.probe.streams.push_back(MediaStreamInfo{2, MediaStreamType::audio, "eac3", "",
                                                             "eng", 0, 0, 6, 48000, 24, true, false,
                                                             384'000, false});
    detailed_profile.probe.streams.push_back(MediaStreamInfo{7, MediaStreamType::subtitle,
                                                             "hdmv_pgs_subtitle", "", "fra", 0, 0,
                                                             0, 0, 0, false, true, 0, false});
    const std::string detailed_media_id = "macha:" + std::string(64, 'a');
    codec_snapshot.media_profiles.emplace(detailed_media_id, detailed_profile);
    codec_roundtrip = decode_catalogue(encode_catalogue(codec_snapshot));
    REQUIRE(codec_roundtrip.media_profiles.contains(detailed_media_id));
    CHECK(codec_roundtrip.media_profiles.at(detailed_media_id) == detailed_profile);
    CHECK(valid_catalogue_media_profile(detailed_media_id,
                                        codec_roundtrip.media_profiles.at(detailed_media_id)));

    // Unknown/incomplete semantic data remains decodable so one bad cached
    // profile cannot poison the complete catalogue snapshot. Consumers treat
    // it as a miss and use their bounded probe path.
    auto incomplete = detailed_profile;
    incomplete.complete = false;
    incomplete.probe.format.clear();
    codec_snapshot.media_profiles[detailed_media_id] = incomplete;
    codec_roundtrip = decode_catalogue(encode_catalogue(codec_snapshot));
    REQUIRE(codec_roundtrip.media_profiles.contains(detailed_media_id));
    CHECK(!valid_catalogue_media_profile(detailed_media_id,
                                         codec_roundtrip.media_profiles.at(detailed_media_id)));

    FsEntry fake;
    fake.type = EntryType::file;
    fake.size = 123456;

    auto episode =
        probe_media_path("/TV/The Widening/Season 02/The.Widening.S02E05.Home.mkv", fake);
    REQUIRE(episode.has_value());
    CHECK(episode->kind == MediaProbeKind::episode);
    CHECK(episode->series == "The Widening");
    CHECK(episode->season == 2);
    CHECK(episode->episode == 5);
    CHECK(episode->title == "Home");

    auto movie = probe_media_path("/Movies/Glass.Harbour.2049.2017.1080p.BluRay.mkv", fake);
    REQUIRE(movie.has_value());
    CHECK(movie->kind == MediaProbeKind::movie);
    CHECK(movie->title == "Glass Harbour 2049");
    CHECK(movie->year == 2017);

    struct MovieRegression {
        const char* path;
        const char* title;
        int year;
        const char* edition{};
    };
    for (const auto& regression : std::array{
             MovieRegression{"/Movies/01 Men In Grey 1 - Wes Smart 1997 Eng Ita Multi-Subs 1080p "
                             "[H264-mp4].mp4",
                             "Men In Grey 1", 1997},
             MovieRegression{"/Movies/02 Men In Grey 2 - Wes Smart 2002 Eng Ita Multi-Subs 1080p "
                             "[H264-mp4].mp4",
                             "Men In Grey 2", 2002},
             MovieRegression{"/Movies/03 Men In Grey 3 - Wes Smart 2012 Eng Ita Multi-Subs 1080p "
                             "[H264-mp4].mp4",
                             "Men In Grey 3", 2012},
             MovieRegression{"/Movies/12.Pebbles.1995.1080p.BluRay.x264.AAC5.1.mp4", "12 Pebbles",
                             1995},
             MovieRegression{"/Movies/1994.Pale.Fiction.1920x816.BDRip.x264.DTS-HD.MA.mkv",
                             "Pale Fiction", 1994},
             MovieRegression{
                 "/Movies/Orbiter.13.1995.Remastered.1080p.BluRay.DDP.5.1.H.265-EDGE2020.mkv",
                 "Orbiter 13", 1995, "Remastered"},
             MovieRegression{
                 "/Movies/Bo.Barnett.Inside.2021.1080p.NF.WEBRip.DDP.5.1.H.265-EDGE2020.mkv",
                 "Bo Barnett Inside", 2021},
             MovieRegression{"/Movies/Paper.Bride.2005.1080p.BluRay.DDP.5.1.H.265-EDGE2020.mkv",
                             "Paper Bride", 2005},
             MovieRegression{"/Movies/Lorne.the.Specialist.Extended.1994.BrRip.x264.YIFY.mp4",
                             "Lorne the Specialist", 1994, "Extended"},
             MovieRegression{
                 "/Movies/Anthem.For.A.Wish.DIRECTORS.CUT.2000.1080p.BrRip.x264.YIFY.mp4",
                 "Anthem For A Wish", 2000, "DIRECTORS CUT"},
             MovieRegression{
                 "/Movies/"
                 "Rogue.Comet.Part.One.Directors.Cut.1080p.NF.WEBRip.AAC5.1.10bits.x265-Rapta.mkv",
                 "Rogue Comet Part One", 0, "Directors Cut"},
             MovieRegression{"/Movies/2003.Cold.Mill-.Volume.1.1920x802.BDRip.x264.DTS-HD.MA.mkv",
                             "Cold Mill Volume 1", 2003},
             MovieRegression{
                 "/Movies/Sentry - Sci-fi 1998 Eng Rus Comm Multi Subs 720p [H264-mp4].mp4",
                 "Sentry", 1998},
             // A number the calendar has not reached is title text, not a
             // release year.
             MovieRegression{"/Movies/Glass Harbour 2049.HDRip.XviD.AC3-EVO.avi",
                             "Glass Harbour 2049", 0},
             MovieRegression{"/Movies/Dust Race 2050 1080p BluRay x265.mkv", "Dust Race 2050", 0},
         }) {
        auto parsed = probe_media_path(regression.path, fake);
        REQUIRE(parsed.has_value());
        CHECK(parsed->kind == MediaProbeKind::movie);
        CHECK(parsed->title == regression.title);
        if (regression.year)
            CHECK(parsed->year == regression.year);
        else
            CHECK(!parsed->year.has_value());
        if (regression.edition)
            CHECK(parsed->edition == std::optional<std::string>{regression.edition});
        else
            CHECK(!parsed->edition.has_value());
    }

    auto apollo_candidates = probe_media_candidates(
        "/Movies/Orbiter.13.1995.Remastered.1080p.BluRay.DDP.5.1.H.265-EDGE2020.mkv", fake);
    REQUIRE(apollo_candidates.size() >= 2);
    CHECK(apollo_candidates.front().generator == "movie-semantic");
    CHECK(apollo_candidates.front().score > apollo_candidates.back().score);
    CHECK(!apollo_candidates.front().evidence.empty());

    auto compact_candidates = probe_media_candidates("/Movies/japhson-romeoandjuliet.mkv", fake);
    auto compact = std::find_if(
        compact_candidates.begin(), compact_candidates.end(),
        [](const auto& candidate) { return candidate.generator == "movie-compact-title"; });
    REQUIRE(compact != compact_candidates.end());
    CHECK(compact->probe.title == "romeo and juliet");

    struct EpisodeRegression {
        const char* path;
        const char* series;
        int year;
        int season;
        int episode;
        const char* title;
    };
    for (const auto& regression : std::array{
             EpisodeRegression{"/TV/Big.Blunders.S01E08.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Big Blunders", 0, 1, 8, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E01.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 1, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E03.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 3, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E04.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 4, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E05.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 5, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E06.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 6, ""},
             EpisodeRegression{"/TV/Odder.Matters.S05E08.1080p.HEVC.x265-MeGusta[EZTVx.to].mkv",
                               "Odder Matters", 0, 5, 8, ""},
             EpisodeRegression{"/TV/Starhold Meridian (2003) Season 1-4 S01-S04 (1080p BluRay "
                               "x265 HEVC 10bit AAC 5.1 RZeroX)/Season 2/Starhold Meridian "
                               "(2003) - S02E01 - Dispersed (1080p BluRay x265 RZeroX).mkv",
                               "Starhold Meridian", 2003, 2, 1, "Dispersed"},
             EpisodeRegression{"/TV/Ballyfernagh (1996)/Season 2/Ballyfernagh - S02E09 - As "
                               "Happy as a Goose on Boxing Day.mkv",
                               "Ballyfernagh", 1996, 2, 9, "As Happy as a Goose on Boxing Day"},
             EpisodeRegression{
                 "/TV/Cafe Cafe 1984 Season 1 to 3 Complete DVDRip x264 [i_c]/Cafe Cafe 1984 "
                 "Season 1/01 - Cafe Cafe S1e00 - The Visitors Are Coming [Pilot].mkv",
                 "Cafe Cafe", 0, 1, 0, "The Visitors Are Coming [Pilot]"},
             EpisodeRegression{"/TV/Test Show S01E01 - Ordinary Episode [rartv].mkv", "Test Show",
                               0, 1, 1, "Ordinary Episode"},
             EpisodeRegression{
                 "/TV/Cafe Cafe 1984 Season 1 to 3 Complete DVDRip x264 [i_c]/Cafe Cafe 1984 "
                 "Season 2/10 - Cafe Cafe S2e02 - The Courting Of Widow Marchand.mkv",
                 "Cafe Cafe", 0, 2, 2, "The Courting Of Widow Marchand"},
             EpisodeRegression{"/TV/The Altos - The Complete Series (Season 1, 2, 3, 4, 5 & 6) + "
                               "Extras/Season 1/The Altos Season 1 Episode 01 - Pilot.avi",
                               "The Altos", 0, 1, 1, "Pilot"},
             EpisodeRegression{"/TV/Portal Expanse/Portal Expanse Season 2 Episode 20 - "
                               "Crucible.avi",
                               "Portal Expanse", 0, 2, 20, "Crucible"},
             EpisodeRegression{
                 "/TV/Mr. Plum - The Complete Collection (1990-2007)/S01 - E01 - Mr. Plum.mkv",
                 "Mr Plum", 1990, 1, 1, "Mr Plum"},
             EpisodeRegression{"/TV/24/24 - S01E01 - Midnight.mkv", "24", 0, 1, 1, "Midnight"},
             EpisodeRegression{"/TV/Brown Books (2000)/Brown Books (2000) - S01E01 - Cooking the "
                               "Ledgers (576p DVD x265 Ghost).mkv",
                               "Brown Books", 2000, 1, 1, "Cooking the Ledgers"},
             EpisodeRegression{"/TV/Brown Books (2000)/S01E02.mkv", "Brown Books", 2000, 1, 2, ""},
             EpisodeRegression{
                 "/TV/Greyfeather.1982.S01-S04.1080p.BluRay.EAC3.2.0.x265-iVy/S01E01.mkv",
                 "Greyfeather", 1982, 1, 1, ""},
             EpisodeRegression{
                 "/TV/Grey.Prophet.S01.1080p.AMZN.WEBRip.DDP5.1.x264-Cinefeel[rartv]/S01E01.mkv",
                 "Grey Prophet", 0, 1, 1, ""},
             EpisodeRegression{
                 "/TV/Grey.Prophet.S02.1080p.WEB-DL.DD5.1.H.264-BTN[rartv]/S02E01.mkv",
                 "Grey Prophet", 0, 2, 1, ""},
             EpisodeRegression{"/TV/Grey.Prophet.S02.1080p.WEB-DL.DD5.1.H.264-BTN[rartv]/"
                               "Grey.Prophet.S02E05.Rusty.Rudi.s.1080p.WEB-DL.DD5.1.H.264-BTN.mkv",
                               "Grey Prophet", 0, 2, 5, "Rusty Rudi's"},
             EpisodeRegression{
                 "/TV/Grey.Prophet.S02.1080p.WEB-DL.DD5.1.H.264-BTN[rartv]/"
                 "Grey.Prophet.S02E07.Thy.Brother.s.Strife.1080p.WEB-DL.DD5.1.H.264-BTN.mkv",
                 "Grey Prophet", 0, 2, 7, "Thy Brother's Strife"},
             // A bare year after the series dates it and leaves its name.
             EpisodeRegression{"/TV/Aftermath 2024 S02E01.mkv", "Aftermath", 2024, 2, 1, ""},
             EpisodeRegression{"/TV/Aftermath 2024/Season 2/Aftermath 2024 S02E03 Signal.mkv",
                               "Aftermath", 2024, 2, 3, "Signal"},
         }) {
        auto parsed = probe_media_path(regression.path, fake);
        REQUIRE(parsed.has_value());
        CHECK(parsed->kind == MediaProbeKind::episode);
        CHECK(parsed->series == regression.series);
        CHECK(parsed->season == regression.season);
        CHECK(parsed->episode == regression.episode);
        CHECK(parsed->title == regression.title);
        if (regression.year)
            CHECK(parsed->year == regression.year);
        else
            CHECK(!parsed->year.has_value());
    }

    // The bracket a film's year opened goes with the year.
    const auto bracketed = probe_media_path("/Downloads/Harbour Lights (2010).mkv", fake);
    REQUIRE(bracketed.has_value());
    CHECK(bracketed->kind == MediaProbeKind::movie);
    CHECK(bracketed->title == "Harbour Lights");
    CHECK(bracketed->year == 2010);
    const auto ripped = probe_media_path("/Downloads/Harbour Lights (2015 360p re-rip).mp4", fake);
    REQUIRE(ripped.has_value());
    CHECK(ripped->title == "Harbour Lights");
    CHECK(ripped->year == 2015);

    // One file, two episodes.
    const auto double_episode =
        probe_media_path("/TV/Some Show/Season 00/Some Show S00E04-E05.mkv", fake);
    REQUIRE(double_episode.has_value());
    CHECK(double_episode->kind == MediaProbeKind::episode);
    CHECK(double_episode->series == "Some Show");
    CHECK(double_episode->season == 0);
    CHECK(double_episode->episode == 4);
    CHECK(double_episode->episode_end == 5);

    // A featurette with no series in its name is not an episode of its folder;
    // one that names its series is.
    for (const auto& candidate : probe_media_candidates(
             "/TV/Dunmore Paranormal (2018)/Featurettes/Season 2 - Episode 1 Breakdown.mkv", fake))
        CHECK(candidate.probe.kind != MediaProbeKind::episode);
    auto bundled = probe_media_path("/TV/Other Show (2020) + Extras/Other Show S01E01.mkv", fake);
    REQUIRE(bundled.has_value());
    CHECK(bundled->kind == MediaProbeKind::episode);
    CHECK(bundled->series == "Other Show");
    CHECK(media_extras_folder("Featurettes"));
    CHECK(media_extras_folder("Behind the Scenes"));
    CHECK(!media_extras_folder("Season 1"));
    CHECK(!media_extras_folder("Extraordinary Barrister Wren"));

    auto multi_episode =
        probe_media_path("/TV/Starhold Meridian (2003)/Season 4/Starhold Meridian (2003) - "
                         "S04E19-E20 - Firstlight (1080p BluRay x265 RZeroX).mkv",
                         fake);
    REQUIRE(multi_episode.has_value());
    CHECK(multi_episode->kind == MediaProbeKind::episode);
    CHECK(multi_episode->series == "Starhold Meridian");
    CHECK(multi_episode->year == 2003);
    CHECK(multi_episode->season == 4);
    CHECK(multi_episode->episode == 19);
    CHECK(multi_episode->episode_end == 20);
    CHECK(multi_episode->title == "Firstlight");

    auto special_directory =
        probe_media_path("/TV/Starhold Meridian (2003)/Specials/Starhold Meridian (2003) - "
                         "S00E23 - The Holdouts (1) (480p BluRay x265 RZeroX).mkv",
                         fake);
    REQUIRE(special_directory.has_value());
    CHECK(special_directory->series == "Starhold Meridian");
    CHECK(special_directory->year == 2003);
    CHECK(special_directory->season == 0);
    CHECK(special_directory->episode == 23);
    CHECK(special_directory->title == "The Holdouts (1)");

    const auto battlestar_path = "/TV/Starhold Meridian (2003) Season 1-4 S01-S04 (1080p BluRay "
                                 "x265 HEVC 10bit AAC 5.1 RZeroX)/Season 2/Starhold Meridian "
                                 "(2003) - S02E01 - Dispersed (1080p BluRay x265 RZeroX).mkv";
    auto battlestar_candidates = probe_media_candidates(battlestar_path, fake, "/TV");
    auto battlestar_yearless = std::find_if(
        battlestar_candidates.begin(), battlestar_candidates.end(),
        [](const auto& candidate) { return candidate.generator == "episode-filename-yearless"; });
    REQUIRE(battlestar_yearless != battlestar_candidates.end());
    CHECK(battlestar_yearless->probe.series == "Starhold Meridian");
    CHECK(!battlestar_yearless->probe.year.has_value());
    CHECK(battlestar_yearless->probe.season == 2);
    CHECK(battlestar_yearless->probe.episode == 1);

    auto track =
        probe_media_path("/Music/Amber Fold/The Far Side of the Sun/01 - Speak to Us.flac", fake);
    REQUIRE(track.has_value());
    CHECK(track->kind == MediaProbeKind::track);
    CHECK(track->artist == "Amber Fold");
    CHECK(track->album == "The Far Side of the Sun");
    CHECK(track->track == 1);
    CHECK(track->title == "Speak to Us");

    auto disc_track =
        probe_media_path("/Music/Amber Fold/The Fence/CD 2/03 - Hey There.flac", fake);
    REQUIRE(disc_track.has_value());
    CHECK(disc_track->artist == "Amber Fold");
    CHECK(disc_track->album == "The Fence");
    CHECK(disc_track->disc == 2);
    CHECK(disc_track->track == 3);
    CHECK(disc_track->title == "Hey There");

    auto discography_track =
        probe_media_path("/Music/A Band Called Venture Discography @ 320 (8 Albums)(RAP)(by "
                         "dragan09)/1990 - Peoples "
                         "Intuitive Journeys And The Road/16 Can I Toss It_ (Extended Bollerho.mp3",
                         fake);
    REQUIRE(discography_track.has_value());
    CHECK(discography_track->artist == "A Band Called Venture");
    CHECK(discography_track->album == "Peoples Intuitive Journeys And The Road");
    CHECK(discography_track->year == 1990);
    CHECK(discography_track->track == 16);

    MediaProbe tagged_music;
    tagged_music.kind = MediaProbeKind::track;
    tagged_music.path = "/Music/Various Artists/Collected/04 - Raindrop.flac";
    tagged_music.media_id = "macha:test-tagged-track";
    tagged_music.title = "Raindrop";
    tagged_music.album = "Collected";
    tagged_music.album_artist = "Various Artists";
    tagged_music.track_artist = "Heavy Assault";
    tagged_music.artist = tagged_music.album_artist;
    auto tagged_candidates =
        probe_media_candidates(MediaProbeContext{"/Music", tagged_music.path, fake, &tagged_music});
    auto embedded_candidate =
        std::find_if(tagged_candidates.begin(), tagged_candidates.end(), [](const auto& candidate) {
            return candidate.generator == "music-embedded-tags";
        });
    auto recording_candidate =
        std::find_if(tagged_candidates.begin(), tagged_candidates.end(), [](const auto& candidate) {
            return candidate.generator == "music-recording-tags";
        });
    auto merged_candidate =
        std::find_if(tagged_candidates.begin(), tagged_candidates.end(), [](const auto& candidate) {
            return candidate.generator == "music-tags-plus-path";
        });
    REQUIRE(embedded_candidate != tagged_candidates.end());
    REQUIRE(recording_candidate != tagged_candidates.end());
    REQUIRE(merged_candidate != tagged_candidates.end());
    CHECK(embedded_candidate->probe.artist == "Various Artists");
    CHECK(embedded_candidate->probe.lookup_strategy ==
          MediaProbeLookupStrategy::music_release_first);
    CHECK(recording_candidate->probe.artist == "Heavy Assault");
    CHECK(recording_candidate->probe.album == "Collected");
    CHECK(recording_candidate->probe.lookup_strategy ==
          MediaProbeLookupStrategy::music_recording_first);
    CHECK(merged_candidate->probe.track == 4);

    auto untagged_music_candidates = probe_media_candidates(
        "/Music/Amber Fold/The Far Side of the Sun/01 - Speak to Us.flac", fake, "/Music");
    auto structured_recording = std::find_if(
        untagged_music_candidates.begin(), untagged_music_candidates.end(),
        [](const auto& candidate) { return candidate.generator == "music-structured-recording"; });
    REQUIRE(structured_recording != untagged_music_candidates.end());
    CHECK(structured_recording->probe.lookup_strategy ==
          MediaProbeLookupStrategy::music_recording_first);

    // Provider unit: one season lookup yields the show/season/episode hierarchy
    // and all useful visual roles without requiring separate image metadata calls.
    TempDir provider_temp;
    auto token = provider_temp.path() / "tmdb.token";
    {
        std::ofstream out(token);
        out << "test-token\n";
    }
    FakeHttpClient tmdb_http;
    tmdb_http.add(
        "/search/tv", 200, "application/json",
        R"({"results":[{"id":1402,"name":"The Roaming Dead","overview":"Show overview","first_air_date":"2010-10-31","poster_path":"/show.jpg","backdrop_path":"/show-bg.jpg"}]})");
    tmdb_http.add(
        "/tv/1402/season/1", 200, "application/json",
        R"({"id":3643,"name":"Season 1","overview":"Season overview","poster_path":"/season.jpg","episodes":[{"id":63056,"episode_number":1,"name":"Days Gone Past","overview":"Episode overview","still_path":"/episode.jpg"}]})");
    CatalogueTmdbConfig tmdb_config;
    tmdb_config.token_file = token;
    TmdbProvider tmdb(tmdb_http, tmdb_config);
    MediaProbe tv_probe;
    tv_probe.kind = MediaProbeKind::episode;
    tv_probe.series = "The Roaming Dead";
    tv_probe.season = 1;
    tv_probe.episode = 1;
    tv_probe.media_id = "macha:test-episode";
    auto tv_match = tmdb.lookup(tv_probe);
    REQUIRE(tv_match.has_value());
    CHECK(tv_match->items.size() == 3);
    CHECK(tv_match->items[0].kind == CatalogueKind::show);
    CHECK(tv_match->items[1].kind == CatalogueKind::season);
    CHECK(tv_match->items[2].kind == CatalogueKind::episode);
    CHECK(tv_match->items[2].media_ids == std::vector<std::string>{"macha:test-episode"});
    CHECK(tv_match->artwork.size() == 4);

    // A one-year TV premiere difference is evidence, not a hard rejection.
    // Release folders frequently use a pilot/miniseries/production year.
    FakeHttpClient adjacent_year_http;
    adjacent_year_http.add(
        "query=Adjacent%20Year%20Show&language=en-GB", 200, "application/json",
        R"({"results":[{"id":1500,"name":"Adjacent Year Show","first_air_date":"2004-01-01"}]})");
    adjacent_year_http.add(
        "/tv/1500/season/1", 200, "application/json",
        R"({"id":1501,"name":"Season 1","episodes":[{"id":1502,"episode_number":1,"name":"Pilot"}]})");
    TmdbProvider adjacent_year_tmdb(adjacent_year_http, tmdb_config);
    MediaProbe adjacent_year_probe;
    adjacent_year_probe.kind = MediaProbeKind::episode;
    adjacent_year_probe.series = "Adjacent Year Show";
    adjacent_year_probe.year = 2003;
    adjacent_year_probe.season = 1;
    adjacent_year_probe.episode = 1;
    adjacent_year_probe.title = "Pilot";
    adjacent_year_probe.media_id = "macha:adjacent-year";
    CHECK(adjacent_year_tmdb.lookup(adjacent_year_probe).has_value());

    // Positive show/season results are cached as the actual JSON objects, not
    // merely as truthy values. A second episode lookup must therefore remain
    // usable without issuing another provider request.
    const auto tv_requests = tmdb_http.requests();
    auto tv_cached = tmdb.lookup(tv_probe);
    REQUIRE(tv_cached.has_value());
    CHECK(tv_cached->items.size() == 3);
    CHECK(tmdb_http.requests() == tv_requests);

    // A year in a release name can identify a miniseries or special rather than
    // TMDB's canonical ongoing series. A missing season is a semantic mismatch:
    // cache that negative season result and let the scanner try the yearless
    // episode candidate without repeatedly spending one request per episode.
    FakeHttpClient battlestar_http;
    battlestar_http.add(
        "query=Starhold%20Meridian&language=en-GB", 200, "application/json",
        R"({"results":[{"id":1972,"name":"Starhold Meridian","first_air_date":"2004-10-18"},{"id":101,"name":"Starhold Meridian","first_air_date":"2003-12-08"}]})");
    battlestar_http.add("/tv/101/season/2", 404, "application/json", R"({})");
    battlestar_http.add(
        "/tv/1972/season/2", 200, "application/json",
        R"({"id":202,"name":"Season 2","episodes":[{"id":203,"episode_number":1,"name":"Dispersed"},{"id":204,"episode_number":2,"name":"Valley of Shadows"}]})");
    TmdbProvider battlestar_tmdb(battlestar_http, tmdb_config);
    MediaProbe battlestar_probe;
    battlestar_probe.kind = MediaProbeKind::episode;
    battlestar_probe.series = "Starhold Meridian";
    battlestar_probe.year = 2003;
    battlestar_probe.season = 2;
    battlestar_probe.episode = 1;
    battlestar_probe.title = "Dispersed";
    battlestar_probe.media_id = "macha:test-bsg";
    CHECK(!battlestar_tmdb.lookup(battlestar_probe).has_value());
    CHECK(battlestar_http.requests() == 2);
    battlestar_probe.episode = 2;
    battlestar_probe.title = "Valley of Shadows";
    CHECK(!battlestar_tmdb.lookup(battlestar_probe).has_value());
    CHECK(battlestar_http.requests() == 2);
    battlestar_probe.year.reset();
    battlestar_probe.episode = 1;
    battlestar_probe.title = "Dispersed";
    auto battlestar_match = battlestar_tmdb.lookup(battlestar_probe);
    REQUIRE(battlestar_match.has_value());
    CHECK(battlestar_match->items.back().title == "Dispersed");
    CHECK(battlestar_http.requests() == 4);

    battlestar_probe.title = "Definitely Not Dispersed";
    CHECK(!battlestar_tmdb.lookup(battlestar_probe).has_value());
    CHECK(battlestar_http.requests() == 4);

    // Strong series/year/season/episode identity must not be vetoed by small
    // filename-title differences. TMDB's title is canonical; release titles are
    // secondary evidence once the numbered identity is strong.
    FakeHttpClient title_variation_http;
    title_variation_http.add(
        "query=Blue%20Beacons&language=en-GB", 200, "application/json",
        R"({"results":[{"id":2000,"name":"Blue Beacons","first_air_date":"2023-03-27"}]})");
    title_variation_http.add(
        "/tv/2000/season/1", 200, "application/json",
        R"({"id":2001,"name":"Season 1","episodes":[{"id":2006,"episode_number":6,"name":"Keep the One You're With"}]})");
    TmdbProvider title_variation_tmdb(title_variation_http, tmdb_config);
    MediaProbe title_variation_probe;
    title_variation_probe.kind = MediaProbeKind::episode;
    title_variation_probe.series = "Blue Beacons";
    title_variation_probe.year = 2023;
    title_variation_probe.season = 1;
    title_variation_probe.episode = 6;
    title_variation_probe.title = "Keep the One You Are With";
    title_variation_probe.media_id = "macha:blue-beacons-s01e06";
    auto title_variation_match = title_variation_tmdb.lookup(title_variation_probe);
    REQUIRE(title_variation_match.has_value());
    CHECK(title_variation_match->items.back().title == "Keep the One You're With");

    // Dots replacing apostrophes in release names are a punctuation artefact,
    // not evidence that an otherwise matching episode is different.
    FakeHttpClient possessive_http;
    possessive_http.add(
        "query=Grey%20Prophet&language=en-GB", 200, "application/json",
        R"({"results":[{"id":2100,"name":"Grey Prophet","first_air_date":"2014-08-07"}]})");
    possessive_http.add(
        "/tv/2100/season/2", 200, "application/json",
        R"({"id":2101,"name":"Season 2","episodes":[{"id":2105,"episode_number":5,"name":"Rusty Rudi's"}]})");
    TmdbProvider possessive_tmdb(possessive_http, tmdb_config);
    MediaProbe possessive_probe;
    possessive_probe.kind = MediaProbeKind::episode;
    possessive_probe.series = "Grey Prophet";
    possessive_probe.season = 2;
    possessive_probe.episode = 5;
    possessive_probe.title = "Rusty Rudi's";
    possessive_probe.media_id = "macha:grey-prophet-s02e05";
    auto possessive_match = possessive_tmdb.lookup(possessive_probe);
    REQUIRE(possessive_match.has_value());
    CHECK(possessive_match->items.back().title == "Rusty Rudi's");

    // Specials are especially prone to numbering differences between metadata
    // ordering schemes. Keep the already-resolved show/season, but allow a very
    // strong title to remap the local special number to TMDB's canonical one.
    FakeHttpClient special_remap_http;
    special_remap_http.add(
        "query=Starhold%20Meridian&language=en-GB", 200, "application/json",
        R"({"results":[{"id":1972,"name":"Starhold Meridian","first_air_date":"2004-10-18"}]})");
    special_remap_http.add(
        "/tv/1972/season/0", 200, "application/json",
        R"json({"id":2200,"name":"Specials","episodes":[{"id":2202,"episode_number":2,"name":"The Holdouts (1)"},{"id":2223,"episode_number":23,"name":"Unrelated Special"}]})json");
    TmdbProvider special_remap_tmdb(special_remap_http, tmdb_config);
    MediaProbe special_remap_probe;
    special_remap_probe.kind = MediaProbeKind::episode;
    special_remap_probe.series = "Starhold Meridian";
    special_remap_probe.season = 0;
    special_remap_probe.episode = 23;
    special_remap_probe.title = "The Holdouts (1)";
    special_remap_probe.media_id = "macha:bsg-resistance-1";
    auto special_remap_match = special_remap_tmdb.lookup(special_remap_probe);
    REQUIRE(special_remap_match.has_value());
    CHECK(special_remap_match->items.back().episode_number == 2);
    CHECK(special_remap_match->items.back().title == "The Holdouts (1)");

    // Some legacy Specials layouts contain a programme that TMDB models as a
    // separate one-season TV entity. Exact-year identity plus missing season 0
    // is enough to try the corresponding season-1 episode.
    FakeHttpClient miniseries_http;
    miniseries_http.add(
        "query=Starhold%20Meridian&language=en-GB", 200, "application/json",
        R"({"results":[{"id":101,"name":"Starhold Meridian","first_air_date":"2003-12-08"}]})");
    miniseries_http.add("/tv/101/season/0", 404, "application/json", R"({})");
    miniseries_http.add(
        "/tv/101/season/1", 200, "application/json",
        R"({"id":2300,"name":"Miniseries","episodes":[{"id":2301,"episode_number":1,"name":"Part 1"},{"id":2302,"episode_number":2,"name":"Part 2"}]})");
    TmdbProvider miniseries_tmdb(miniseries_http, tmdb_config);
    MediaProbe miniseries_probe;
    miniseries_probe.kind = MediaProbeKind::episode;
    miniseries_probe.series = "Starhold Meridian";
    miniseries_probe.year = 2003;
    miniseries_probe.season = 0;
    miniseries_probe.episode = 1;
    miniseries_probe.title = "Starhold Meridian The Miniseries (1)";
    miniseries_probe.media_id = "macha:bsg-miniseries-1";
    auto miniseries_match = miniseries_tmdb.lookup(miniseries_probe);
    REQUIRE(miniseries_match.has_value());
    CHECK(miniseries_match->items[1].season_number == 1);
    CHECK(miniseries_match->items.back().episode_number == 1);

    // If a legacy special is a standalone TMDB movie rather than an episode,
    // recover it through the movie catalogue path instead of dropping it.
    FakeHttpClient standalone_special_http;
    standalone_special_http.add(
        "query=Starhold%20Meridian&language=en-GB", 200, "application/json",
        R"({"results":[{"id":101,"name":"Starhold Meridian","first_air_date":"2003-12-08"}]})");
    standalone_special_http.add("/tv/101/season/0", 404, "application/json", R"({})");
    standalone_special_http.add(
        "/tv/101/season/1", 200, "application/json",
        R"({"id":2400,"name":"Miniseries","episodes":[{"id":2401,"episode_number":1,"name":"Part 1"},{"id":2402,"episode_number":2,"name":"Part 2"}]})");
    standalone_special_http.add(
        "query=Starhold%20Meridian%20The%20Plan&language=en-GB", 200, "application/json",
        R"({"results":[{"id":2403,"title":"Starhold Meridian: The Plan","release_date":"2009-10-27"}]})");
    standalone_special_http.add(
        "/movie/2403", 200, "application/json",
        R"({"id":2403,"title":"Starhold Meridian: The Plan","release_date":"2009-10-27"})");
    TmdbProvider standalone_special_tmdb(standalone_special_http, tmdb_config);
    MediaProbe standalone_special_probe;
    standalone_special_probe.kind = MediaProbeKind::episode;
    standalone_special_probe.series = "Starhold Meridian";
    standalone_special_probe.year = 2003;
    standalone_special_probe.season = 0;
    standalone_special_probe.episode = 22;
    standalone_special_probe.title = "The Plan";
    standalone_special_probe.media_id = "macha:bsg-the-plan";
    auto standalone_special_match = standalone_special_tmdb.lookup(standalone_special_probe);
    REQUIRE(standalone_special_match.has_value());
    REQUIRE(standalone_special_match->items.size() == 1);
    CHECK(standalone_special_match->items.front().kind == CatalogueKind::movie);
    CHECK(standalone_special_match->items.front().title == "Starhold Meridian: The Plan");
    CHECK(standalone_special_match->items.front().media_ids ==
          std::vector<std::string>{"macha:bsg-the-plan"});

    // Multi-episode files retain one media object while emitting every TMDB
    // episode identity covered by the filename range.
    FakeHttpClient range_http;
    range_http.add(
        "query=Range%20Show&language=en-GB", 200, "application/json",
        R"({"results":[{"id":2500,"name":"Range Show","first_air_date":"2020-01-01"}]})");
    range_http.add(
        "/tv/2500/season/4", 200, "application/json",
        R"({"id":2501,"name":"Season 4","episodes":[{"id":2519,"episode_number":19,"name":"Part One"},{"id":2520,"episode_number":20,"name":"Part Two"}]})");
    TmdbProvider range_tmdb(range_http, tmdb_config);
    MediaProbe range_probe;
    range_probe.kind = MediaProbeKind::episode;
    range_probe.series = "Range Show";
    range_probe.year = 2020;
    range_probe.season = 4;
    range_probe.episode = 19;
    range_probe.episode_end = 20;
    range_probe.title = "Combined Finale";
    range_probe.media_id = "macha:range-show-finale";
    auto range_match = range_tmdb.lookup(range_probe);
    REQUIRE(range_match.has_value());
    REQUIRE(range_match->items.size() == 4);
    CHECK(range_match->items[2].episode_number == 19);
    CHECK(range_match->items[3].episode_number == 20);
    CHECK(range_match->items[2].media_ids == std::vector<std::string>{"macha:range-show-finale"});
    CHECK(range_match->items[3].media_ids == std::vector<std::string>{"macha:range-show-finale"});

    // Provider title scoring must tolerate common number spelling differences
    // between release filenames and canonical provider titles. The year remains
    // part of the score, so this does not turn matching into a first-result win.
    FakeHttpClient movie_http;
    movie_http.add(
        "query=Men%20In%20Grey%202&language=en-GB&primary_release_year=2002", 200,
        "application/json",
        R"({"results":[{"id":1001,"title":"Men in Grey II","release_date":"2002-07-03"}]})");
    movie_http.add("/movie/1001", 200, "application/json",
                   R"({"id":1001,"title":"Men in Grey II","release_date":"2002-07-03"})");
    movie_http.add(
        "query=12%20Pebbles&language=en-GB&primary_release_year=1995", 200, "application/json",
        R"({"results":[{"id":1002,"title":"Twelve Pebbles","release_date":"1995-12-29"}]})");
    movie_http.add("/movie/1002", 200, "application/json",
                   R"({"id":1002,"title":"Twelve Pebbles","release_date":"1995-12-29"})");
    movie_http.add(
        "query=A%20Squires%20Tale&language=en-GB&primary_release_year=2001", 200,
        "application/json",
        R"({"results":[{"id":1003,"title":"A Squire's Tale","release_date":"2001-05-11"}]})");
    movie_http.add("/movie/1003", 200, "application/json",
                   R"({"id":1003,"title":"A Squire's Tale","release_date":"2001-05-11"})");
    movie_http.add(
        "query=Cold%20Mill%20Volume%201&language=en-GB&primary_release_year=2003", 200,
        "application/json",
        R"({"results":[{"id":1004,"title":"Cold Mill: Vol. 1","release_date":"2003-10-10"}]})");
    movie_http.add("/movie/1004", 200, "application/json",
                   R"({"id":1004,"title":"Cold Mill: Vol. 1","release_date":"2003-10-10"})");
    movie_http.add(
        "query=Grunk%204&language=en-GB&primary_release_year=2010", 200, "application/json",
        R"({"results":[{"id":1005,"title":"Grunk Forever After","release_date":"2010-05-16"}]})");
    movie_http.add("/movie/1005", 200, "application/json",
                   R"({"id":1005,"title":"Grunk Forever After","release_date":"2010-05-16"})");
    movie_http.add(
        "query=Shichinin%20no%20funanori&language=en-GB&primary_release_year=1954", 200,
        "application/json",
        R"({"results":[{"id":1006,"title":"Seven Sailors","release_date":"1954-04-26"}]})");
    movie_http.add("/movie/1006", 200, "application/json",
                   R"({"id":1006,"title":"Seven Sailors","release_date":"1954-04-26"})");
    movie_http.add(
        "query=Rogue%20Comet%20Part%20One&language=en-GB", 200, "application/json",
        R"({"results":[{"id":1007,"title":"Rogue Comet - Part One: A Child of Ash","release_date":"2023-12-15"}]})");
    movie_http.add(
        "/movie/1007", 200, "application/json",
        R"({"id":1007,"title":"Rogue Comet - Part One: A Child of Ash","release_date":"2023-12-15"})");
    // Dated by its premiere, a year before TMDB's primary release date: found
    // a year off, not taken from a remake decades away.
    movie_http.add("query=Night%20Ferry&language=en-GB&primary_release_year=2014", 200,
                   "application/json", R"({"results":[]})");
    movie_http.add(
        "query=Night%20Ferry&language=en-GB", 200, "application/json",
        R"({"results":[{"id":1009,"title":"Night Ferry","release_date":"1987-03-02"},{"id":1008,"title":"Night Ferry","release_date":"2015-01-21"}]})");
    movie_http.add("/movie/1008", 200, "application/json",
                   R"({"id":1008,"title":"Night Ferry","release_date":"2015-01-21"})");
    movie_http.add("query=Far%20Tide&language=en-GB&primary_release_year=2014", 200,
                   "application/json", R"({"results":[]})");
    movie_http.add("query=Far%20Tide&language=en-GB", 200, "application/json",
                   R"({"results":[{"id":1010,"title":"Far Tide","release_date":"2009-06-01"}]})");
    TmdbProvider movie_tmdb(movie_http, tmdb_config);

    MediaProbe mib_probe;
    mib_probe.kind = MediaProbeKind::movie;
    mib_probe.title = "Men In Grey 2";
    mib_probe.year = 2002;
    mib_probe.media_id = "macha:test-mib2";
    auto mib_match = movie_tmdb.lookup(mib_probe);
    REQUIRE(mib_match.has_value());
    REQUIRE(mib_match->items.size() == 1);
    CHECK(mib_match->items.front().title == "Men in Grey II");
    CHECK(mib_match->items.front().media_ids == std::vector<std::string>{"macha:test-mib2"});

    MediaProbe monkeys_probe;
    monkeys_probe.kind = MediaProbeKind::movie;
    monkeys_probe.title = "12 Pebbles";
    monkeys_probe.year = 1995;
    monkeys_probe.media_id = "macha:test-12-pebbles";
    auto monkeys_match = movie_tmdb.lookup(monkeys_probe);
    REQUIRE(monkeys_match.has_value());
    REQUIRE(monkeys_match->items.size() == 1);
    CHECK(monkeys_match->items.front().title == "Twelve Pebbles");
    CHECK(monkeys_match->items.front().media_ids ==
          std::vector<std::string>{"macha:test-12-pebbles"});

    auto punctuation_probe = mib_probe;
    punctuation_probe.title = "A Squires Tale";
    punctuation_probe.year = 2001;
    punctuation_probe.media_id = "macha:test-knights";
    auto punctuation_match = movie_tmdb.lookup(punctuation_probe);
    REQUIRE(punctuation_match.has_value());
    CHECK(punctuation_match->items.front().title == "A Squire's Tale");

    auto volume_probe = mib_probe;
    volume_probe.title = "Cold Mill Volume 1";
    volume_probe.year = 2003;
    volume_probe.media_id = "macha:test-cold-mill";
    auto volume_match = movie_tmdb.lookup(volume_probe);
    REQUIRE(volume_match.has_value());
    CHECK(volume_match->items.front().title == "Cold Mill: Vol. 1");

    auto franchise_probe = mib_probe;
    franchise_probe.title = "Grunk 4";
    franchise_probe.year = 2010;
    franchise_probe.media_id = "macha:test-shrek4";
    auto franchise_match = movie_tmdb.lookup(franchise_probe);
    REQUIRE(franchise_match.has_value());
    CHECK(franchise_match->items.front().title == "Grunk Forever After");

    auto alias_probe = mib_probe;
    alias_probe.title = "Shichinin no funanori";
    alias_probe.year = 1954;
    alias_probe.media_id = "macha:test-seven-sailors";
    auto alias_match = movie_tmdb.lookup(alias_probe);
    REQUIRE(alias_match.has_value());
    CHECK(alias_match->items.front().title == "Seven Sailors");

    auto premiere_probe = mib_probe;
    premiere_probe.title = "Night Ferry";
    premiere_probe.year = 2014;
    premiere_probe.media_id = "macha:test-night-ferry";
    auto premiere_match = movie_tmdb.lookup(premiere_probe);
    REQUIRE(premiere_match.has_value());
    REQUIRE(premiere_match->items.size() == 1);
    CHECK(premiere_match->items.front().external_ids.at("tmdb") == "1008");
    auto far_probe = premiere_probe;
    far_probe.title = "Far Tide";
    far_probe.media_id = "macha:test-far-tide";
    CHECK(!movie_tmdb.lookup(far_probe).has_value());

    auto expanded_title_probe = mib_probe;
    expanded_title_probe.title = "Rogue Comet Part One";
    expanded_title_probe.year.reset();
    expanded_title_probe.media_id = "macha:test-rogue-comet";
    auto expanded_title_match = movie_tmdb.lookup(expanded_title_probe);
    REQUIRE(expanded_title_match.has_value());
    CHECK(expanded_title_match->items.front().title == "Rogue Comet - Part One: A Child of Ash");

    // MusicBrainz resolves one release, then maps the local track onto its
    // recording; Cover Art Archive provides the front cover URL.
    FakeHttpClient mb_http;
    mb_http.add(
        "/ws/2/release?", 200, "application/json",
        R"({"releases":[{"id":"rel-1","title":"The Far Side of the Sun","score":100,"artist-credit":[{"name":"Amber Fold","artist":{"id":"artist-1","name":"Amber Fold"}}]}]})");
    mb_http.add(
        "/ws/2/release/rel-1", 200, "application/json",
        R"({"id":"rel-1","title":"The Far Side of the Sun","date":"1973-03-01","artist-credit":[{"name":"Amber Fold","artist":{"id":"artist-1","name":"Amber Fold"}}],"release-group":{"id":"rg-1"},"media":[{"position":1,"tracks":[{"position":1,"title":"Speak to Us","recording":{"id":"rec-1","title":"Speak to Us"}}]}]})");
    mb_http.add(
        "coverartarchive.org/release/rel-1", 200, "application/json",
        R"({"images":[{"front":true,"image":"https://images.example/original.jpg","thumbnails":{"500":"https://images.example/500.jpg"}}]})");
    CatalogueMusicBrainzConfig mb_config;
    mb_config.contact = "https://example.test/macha";
    // Requests to MusicBrainz are spaced by their gate's interval, a second
    // unless the gate is built with another. Each provider here has its own
    // gate, as the gate also carries the circuit.
    const auto unpaced = [] { return std::make_shared<ProviderGate>(0ms); };
    MusicBrainzProvider mb(mb_http, mb_config, std::make_shared<ProviderGate>(25ms));
    MediaProbe music_probe;
    music_probe.kind = MediaProbeKind::track;
    music_probe.artist = "Amber Fold";
    music_probe.album = "The Far Side of the Sun";
    music_probe.title = "Speak to Us";
    music_probe.track = 1;
    music_probe.media_id = "macha:test-track";
    const auto mb_started = Clock::now();
    auto mb_match = mb.lookup(music_probe);
    CHECK(Clock::now() - mb_started >= 25ms);
    REQUIRE(mb_match.has_value());
    CHECK(mb_match->items.size() == 3);
    CHECK(mb_match->items[0].kind == CatalogueKind::artist);
    CHECK(mb_match->items[1].kind == CatalogueKind::album);
    CHECK(mb_match->items[2].kind == CatalogueKind::track);
    CHECK(mb_match->items[2].external_ids.at("musicbrainz") == "rec-1");
    REQUIRE(!mb_match->artwork.empty());
    CHECK(mb_match->artwork.front().role == "cover");
    CHECK(mb_match->artwork.front().url == "https://images.example/500.jpg");

    // If tags/filename give artist+title but no trustworthy album, use a
    // recording search rather than inventing a release from directory names.
    FakeHttpClient mb_recording_http;
    mb_recording_http.add(
        "/ws/2/recording?", 200, "application/json",
        R"JSON({"recordings":[{"id":"rec-2","title":"The Last Time (Crows Remix)","score":100,"artist-credit":[{"name":"Scutter","artist":{"id":"artist-2","name":"Scutter"}}]}]})JSON");
    mb_recording_http.add(
        "/ws/2/recording/rec-2", 200, "application/json",
        R"JSON({"id":"rec-2","title":"The Last Time (Crows Remix)","artist-credit":[{"name":"Scutter","artist":{"id":"artist-2","name":"Scutter"}}],"releases":[{"id":"rel-2","title":"The Last Time"}]})JSON");
    mb_recording_http.add(
        "/ws/2/release/rel-2", 200, "application/json",
        R"JSON({"id":"rel-2","title":"The Last Time","date":"1995-05-01","artist-credit":[{"name":"Scutter","artist":{"id":"artist-2","name":"Scutter"}}],"release-group":{"id":"rg-2"},"media":[{"position":1,"tracks":[{"position":1,"title":"The Last Time (Crows Remix)","recording":{"id":"rec-2","title":"The Last Time (Crows Remix)"}}]}]})JSON");
    MusicBrainzProvider mb_recording(mb_recording_http, mb_config, unpaced());
    MediaProbe recording_probe;
    recording_probe.kind = MediaProbeKind::track;
    recording_probe.artist = "Scutter";
    recording_probe.title = "The Last Time (Crows Remix)";
    recording_probe.media_id = "macha:test-recording-fallback";
    auto recording_match = mb_recording.lookup(recording_probe);
    REQUIRE(recording_match.has_value());
    CHECK(recording_match->items.size() == 3);
    CHECK(recording_match->items[1].title == "The Last Time");
    CHECK(recording_match->items[2].external_ids.at("musicbrainz") == "rec-2");

    FakeHttpClient mb_compilation_http;
    mb_compilation_http.add(
        "/ws/2/recording?", 200, "application/json",
        R"JSON({"recordings":[{"id":"rec-3","title":"Raindrop","score":100,"artist-credit":[{"name":"Heavy Assault","artist":{"id":"artist-3","name":"Heavy Assault"}}]}]})JSON");
    mb_compilation_http.add(
        "/ws/2/recording/rec-3", 200, "application/json",
        R"JSON({"id":"rec-3","title":"Raindrop","artist-credit":[{"name":"Heavy Assault","artist":{"id":"artist-3","name":"Heavy Assault"}}],"releases":[{"id":"rel-other","title":"Balcony"},{"id":"rel-collected","title":"Collected"}]})JSON");
    mb_compilation_http.add(
        "/ws/2/release/rel-collected", 200, "application/json",
        R"JSON({"id":"rel-collected","title":"Collected","date":"2006-03-27","artist-credit":[{"name":"Various Artists","artist":{"id":"artist-va","name":"Various Artists"}}],"release-group":{"id":"rg-collected"},"media":[{"position":1,"tracks":[{"position":4,"title":"Raindrop","recording":{"id":"rec-3","title":"Raindrop"}}]}]})JSON");
    MusicBrainzProvider mb_compilation(mb_compilation_http, mb_config, unpaced());
    MediaProbe compilation_probe;
    compilation_probe.kind = MediaProbeKind::track;
    compilation_probe.artist = "Heavy Assault";
    compilation_probe.album = "Collected";
    compilation_probe.title = "Raindrop";
    compilation_probe.track = 4;
    compilation_probe.lookup_strategy = MediaProbeLookupStrategy::music_recording_first;
    compilation_probe.media_id = "macha:test-compilation";
    auto compilation_match = mb_compilation.lookup(compilation_probe);
    REQUIRE(compilation_match.has_value());
    CHECK(compilation_match->items[0].title == "Various Artists");
    CHECK(compilation_match->items[1].title == "Collected");
    CHECK(compilation_match->items[2].title == "Raindrop");

    // Semantic provider misses are process-lifetime negative cache entries.
    // Only a successful provider response saying "no match" is suppressed on
    // later tracks/scans; transient failures use the provider circuit instead.
    FakeHttpClient mb_miss_http;
    mb_miss_http.add("/ws/2/release?", 200, "application/json", R"({"releases":[]})");
    MusicBrainzProvider mb_miss(mb_miss_http, mb_config, unpaced());
    MediaProbe missing_track = music_probe;
    missing_track.album = "Definitely Missing Album";
    missing_track.title = "Track One";
    CHECK(!mb_miss.lookup(missing_track).has_value());
    CHECK(mb_miss_http.requests() == 1);
    for (int track_number = 2; track_number <= 128; ++track_number) {
        missing_track.title = "Track " + std::to_string(track_number);
        missing_track.track = track_number;
        CHECK(!mb_miss.lookup(missing_track).has_value());
    }
    CHECK(mb_miss_http.requests() == 1);

    FakeHttpClient mb_error_http;
    mb_error_http.add("/ws/2/release?", 503, "application/json", R"({})");
    MusicBrainzProvider mb_error(mb_error_http, mb_config, unpaced());
    for (int attempt = 0; attempt < 2; ++attempt) {
        bool threw = false;
        try {
            (void)mb_error.lookup(music_probe);
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
    }
    CHECK(mb_error_http.requests() == 1);

    // A transient MusicBrainz outage must not burn every music hypothesis.
    // MusicBrainz backs off after one 503 and Discogs receives the same candidate.
    TempDir discogs_temp;
    auto discogs_token = discogs_temp.path() / "discogs.token";
    {
        std::ofstream out(discogs_token);
        out << "discogs-test-token\n";
    }
    FakeHttpClient fallback_music_http;
    fallback_music_http.add("musicbrainz.org/ws/2", 503, "application/json", R"({})");
    fallback_music_http.add(
        "api.discogs.com/database/search", 200, "application/json",
        R"({"results":[{"id":500,"type":"release","title":"Clanmor - Crann Ubh","year":1980}]})");
    fallback_music_http.add(
        "api.discogs.com/releases/500", 200, "application/json",
        R"({"id":500,"title":"Crann Ubh","year":1980,"master_id":600,"artists":[{"id":700,"name":"Clanmor"}],"tracklist":[{"position":"7","type_":"track","title":"Gathering Acorns"}],"images":[{"type":"primary","uri":"https://img.discogs.example/500.jpg"}]})");
    CatalogueMusicProviderConfig fallback_music_config;
    fallback_music_config.roots = {"/Music"};
    fallback_music_config.musicbrainz.enabled = true;
    fallback_music_config.discogs.enabled = true;
    fallback_music_config.discogs.token_file = discogs_token;
    MusicScanProvider fallback_music(fallback_music_http, fallback_music_config);
    MediaProbe discogs_probe;
    discogs_probe.kind = MediaProbeKind::track;
    discogs_probe.path = "/Music/Clanmor/1980 - Crann Ubh/07.Clanmor - Gathering Acorns.mp3";
    discogs_probe.media_id = "macha:discogs-fallback";
    discogs_probe.artist = "Clanmor";
    discogs_probe.album = "Crann Ubh";
    discogs_probe.title = "Gathering Acorns";
    discogs_probe.year = 1980;
    discogs_probe.track = 7;
    discogs_probe.lookup_strategy = MediaProbeLookupStrategy::music_recording_first;
    auto discogs_match = fallback_music.lookup(discogs_probe);
    REQUIRE(discogs_match.has_value());
    CHECK(discogs_match->items.size() == 3);
    CHECK(discogs_match->items[0].id == "discogs:artist:700");
    CHECK(discogs_match->items[1].id == "discogs:album:master:600");
    CHECK(discogs_match->items[2].id == "discogs:track:500:7");
    CHECK(discogs_match->items[2].title == "Gathering Acorns");
    CHECK(fallback_music_http.requests_containing("musicbrainz.org/ws/2") == 1);
    CHECK(fallback_music_http.requests_containing("api.discogs.com/database/search") == 1);
    CHECK(fallback_music_http.requests_containing("api.discogs.com/releases/500") == 1);

    // The MusicBrainz circuit is still open, while Discogs' successful search
    // and release detail are cached.
    auto discogs_cached = fallback_music.lookup(discogs_probe);
    REQUIRE(discogs_cached.has_value());
    CHECK(fallback_music_http.requests_containing("musicbrainz.org/ws/2") == 1);
    CHECK(fallback_music_http.requests_containing("api.discogs.com/database/search") == 1);
    CHECK(fallback_music_http.requests_containing("api.discogs.com/releases/500") == 1);

    FakeHttpClient tmdb_miss_http;
    tmdb_miss_http.add("/search/movie", 200, "application/json", R"({"results":[]})");
    TmdbProvider tmdb_miss(tmdb_miss_http, tmdb_config);
    MediaProbe missing_movie;
    missing_movie.kind = MediaProbeKind::movie;
    missing_movie.title = "Definitely Missing Movie";
    missing_movie.year = 2026;
    // A first miss searches with the year and then without it; a repeat asks nothing.
    CHECK(!tmdb_miss.lookup(missing_movie).has_value());
    CHECK(tmdb_miss_http.requests() == 2);
    CHECK(!tmdb_miss.lookup(missing_movie).has_value());
    CHECK(tmdb_miss_http.requests() == 2);

    // Provider validity caches are optional acceleration, not process-lifetime
    // ownership of every title ever inspected.
    for (size_t i = 0; i < 300; ++i) {
        auto distinct = missing_movie;
        distinct.title = "Missing cache ownership " + std::to_string(i);
        CHECK(!tmdb_miss.lookup(distinct).has_value());
    }
    CHECK(tmdb_miss.cache_entries() <= 256);
    CHECK(tmdb_miss.cache_bytes() <= 8ULL * 1024 * 1024);

    // Transport/provider failures are deliberately not negative-cached: the
    // next scan gets another chance after a transient outage.
    FakeHttpClient tmdb_error_http;
    tmdb_error_http.add("/search/movie", 503, "application/json", R"({})");
    TmdbProvider tmdb_error(tmdb_error_http, tmdb_config);
    for (int attempt = 0; attempt < 2; ++attempt) {
        bool threw = false;
        try {
            (void)tmdb_error.lookup(missing_movie);
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
    }
    CHECK(tmdb_error_http.requests() == 2);
}

// A MusicBrainz release's tracks: every medium's tracks in the release's own
// order, under the track's title rather than the recording's, fetched through
// the gate the node's MusicBrainz providers share.
MACHA_FAST_TEST("hydration_catalogue", test_musicbrainz_release_tracks) {
    FakeHttpClient http;
    http.add("/ws/2/release/rel-2cd", 200, "application/json",
             R"JSON({"id":"rel-2cd","title":"Two Discs","media":[
                 {"position":1,"tracks":[
                     {"position":1,"number":"A1","title":"Opening","length":215000,
                      "recording":{"id":"rec-a","title":"Opening (album version)","length":216000}},
                     {"position":2,"title":"Untimed","length":null,
                      "recording":{"id":"rec-b","title":"Untimed","length":null}}]},
                 {"position":2,"tracks":[
                     {"position":1,"title":"Second Disc","length":null,
                      "recording":{"id":"rec-c","title":"Second Disc","length":90500}}]}]})JSON");
    http.add("/ws/2/release/rel-empty", 200, "application/json", R"({"id":"rel-empty"})");
    CatalogueMusicBrainzConfig config;
    config.contact = "https://example.test/macha";
    auto gate = std::make_shared<ProviderGate>(0ms);
    MusicBrainzProvider mb(http, config, gate);
    {
        Lock lock(gate->mutex);
        CHECK(gate->last_request == std::chrono::steady_clock::time_point{});
    }

    const auto tracks = mb.release_tracks("rel-2cd");
    REQUIRE(tracks.size() == 3);
    struct Expected {
        int32_t disc;
        int32_t track;
        const char* title;
        std::optional<int64_t> length_ms;
        const char* recording_id;
    };
    const std::vector<Expected> expected{
        {1, 1, "Opening", 215000, "rec-a"},
        {1, 2, "Untimed", std::nullopt, "rec-b"},
        // A track without a length of its own has its recording's.
        {2, 1, "Second Disc", 90500, "rec-c"},
    };
    for (size_t i = 0; i < expected.size(); ++i) {
        std::cerr << "row: " << expected[i].title << "\n";
        CHECK(tracks[i].disc_number == expected[i].disc);
        CHECK(tracks[i].track_number == expected[i].track);
        CHECK(tracks[i].title == expected[i].title);
        CHECK(tracks[i].length_ms == expected[i].length_ms);
        CHECK(tracks[i].recording_id == expected[i].recording_id);
    }
    CHECK(http.requests_containing("/ws/2/release/rel-2cd?inc=recordings") == 1);
    {
        Lock lock(gate->mutex);
        CHECK(gate->last_request != std::chrono::steady_clock::time_point{});
    }
    // The release is cached, and a release without media has no tracks.
    CHECK(mb.release_tracks("rel-2cd").size() == 3);
    CHECK(mb.release_tracks("rel-empty").empty());
    CHECK(http.requests() == 2);

    // The gate's circuit, opened by another provider's failure, refuses this
    // provider's next request before it reaches MusicBrainz.
    FakeHttpClient down;
    down.add("/ws/2/release/", 503, "application/json", "{}");
    MusicBrainzProvider failing(down, config, gate);
    const auto throws = [](MusicBrainzProvider& provider, std::string_view id) {
        try {
            (void)provider.release_tracks(id);
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    CHECK(throws(failing, "rel-down"));
    CHECK(down.requests() == 1);
    CHECK(throws(mb, "rel-unfetched"));
    CHECK(http.requests() == 2);
}

MACHA_TEST("hydration_catalogue", test_catalogue_scanner_matches_binds_and_reconciles_a_library) {
    // CatalogueScanner end to end over one node's namespace and catalogue,
    // with providers answered by a fake HTTP client: match and bind, stay
    // idempotent, respect manual edits, rematch after Clear Metadata, reconcile
    // deletions, stop mid-request, and budget provider requests fairly.
    CatalogueNode node("catalogue-scanner-library");

    // Music scanning is tag-first and provider-root scoped. Deliberately put a
    // tagged MP3 under misleading collection/grouping directories: embedded
    // metadata must win, while untagged filename fallback must not manufacture
    // an artist/album from those same directories.
    node.filesystem().mkdir("/Music", 0755, getuid(), getgid());
    const std::string collection = "/Music/Scutter Full Discography (Albums & Singles 1994-2011)";
    node.filesystem().mkdir(collection, 0755, getuid(), getgid());
    const std::string singles = collection + "/Singles";
    node.filesystem().mkdir(singles, 0755, getuid(), getgid());
    auto fixture_bytes = [](const char* name) {
        auto path = std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" / name;
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input.good());
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        return Bytes(bytes.begin(), bytes.end());
    };
    auto write_fixture = [&](const std::string& path, const Bytes& bytes) {
        node.filesystem().create_file(path, 0644, getuid(), getgid());
        auto writer = node.filesystem().open_write(path, true);
        REQUIRE(writer->write(0, bytes) == bytes.size());
        writer->commit();
    };

    const auto untagged_bytes = fixture_bytes("untagged.mp3");

    FakeHttpClient music_probe_http;
    CatalogueMusicProviderConfig music_source_config;
    music_source_config.roots = {"/Music"};
    music_source_config.musicbrainz.enabled = false;
    MusicScanProvider music_source(music_probe_http, music_source_config);

    const std::string loose_path = singles + "/Scutter - The Last Time (Crows Remix).mp3";
    write_fixture(loose_path, untagged_bytes);
    auto loose_entry = node.filesystem().getattr(loose_path);
    auto loose_probe = music_source.probe(node.filesystem(), "/Music", loose_path, loose_entry);
    REQUIRE(loose_probe.has_value());
    CHECK(loose_probe->artist == "Scutter");
    CHECK(loose_probe->album.empty());
    CHECK(loose_probe->title == "The Last Time (Crows Remix)");

    const std::string nested_album = singles + "/13 - [1996] I'm Roving CDM";
    node.filesystem().mkdir(nested_album, 0755, getuid(), getgid());
    const std::string nested_path = nested_album + "/01 - I'm Roving.mp3";
    write_fixture(nested_path, untagged_bytes);
    auto nested_entry = node.filesystem().getattr(nested_path);
    auto nested_probe = music_source.probe(node.filesystem(), "/Music", nested_path, nested_entry);
    REQUIRE(nested_probe.has_value());
    CHECK(nested_probe->artist.empty());
    CHECK(nested_probe->album.empty());
    CHECK(nested_probe->track == 1);
    CHECK(nested_probe->title == "I'm Roving");

    node.filesystem().mkdir("/Movies", 0755, getuid(), getgid());
    node.filesystem().create_file("/Movies/Glass.Harbour.2049.2017.1080p.mkv", 0644, getuid(),
                                  getgid());
    auto bytes = pattern(32768);
    auto writer = node.filesystem().open_write("/Movies/Glass.Harbour.2049.2017.1080p.mkv", true);
    REQUIRE(writer->write(0, bytes) == bytes.size());
    writer->commit();
    auto entry = node.filesystem().getattr("/Movies/Glass.Harbour.2049.2017.1080p.mkv");
    auto media_id = file_media_id(entry);

    auto scanner_token = node.path() / "scanner-tmdb.token";
    {
        std::ofstream out(scanner_token);
        out << "scanner-token\n";
    }
    auto fake_http = std::make_unique<FakeHttpClient>();
    fake_http->add(
        "/search/movie", 200, "application/json",
        R"({"results":[{"id":335984,"title":"Glass Harbour 2049","release_date":"2017-10-04"}]})");
    fake_http->add(
        "/movie/335984", 200, "application/json",
        R"({"id":335984,"title":"Glass Harbour 2049","overview":"A harbour pilot uncovers a long-buried secret.","release_date":"2017-10-04","poster_path":"/poster.jpg","backdrop_path":"/backdrop.jpg","belongs_to_collection":{"id":422837,"name":"Glass Harbour Collection"}})");
    fake_http->add_bytes("/t/p/w500/poster.jpg", 200, "image/jpeg", Bytes{1, 2, 3, 4, 5});
    fake_http->add_bytes("/t/p/w500/backdrop.jpg", 200, "image/jpeg", Bytes{6, 7, 8, 9});

    CatalogueScannerConfig scanner_config;
    scanner_config.enabled = true;
    // A missing configured root makes the pass partial: discoveries from
    // available roots are still ingested, but absence cannot prune existing
    // scanner-owned bindings until every root is traversable.
    scanner_config.movies.roots = {"/Movies", "/Missing"};
    scanner_config.movies.tmdb.token_file = scanner_token;
    scanner_config.tv.enabled = false;
    scanner_config.music.enabled = false;
    auto profile_engine = std::make_shared<FakeMediaEngine>();
    CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                             node.catalogue(), node.hints(), scanner_config, std::move(fake_http),
                             5s, profile_engine);
    const auto namespace_before_scan = node.filesystem().namespace_signature();
    CHECK(scanner.scan_once() == 1);
    CHECK(node.filesystem().namespace_signature() == namespace_before_scan);
    auto catalogued = node.catalogue().get("tmdb:movie:335984");
    REQUIRE(catalogued.has_value());
    CHECK(catalogued->title == "Glass Harbour 2049");
    CHECK(catalogued->external_ids.at("tmdb_collection") == "422837");
    CHECK(catalogued->external_ids.at("macha_scanner") == "1");
    CHECK(catalogued->media_ids == std::vector<std::string>{media_id});
    REQUIRE(node.catalogue().media_profile(media_id).has_value());
    CHECK(profile_engine->probes() == 1);
    CHECK(catalogued->artwork.size() == 2);
    for (const auto& art : catalogued->artwork)
        CHECK(node.node().local_store().has(art.id));
    auto revision = catalogued->revision;
    CHECK(scanner.scan_once() == 0);
    REQUIRE(node.catalogue().get("tmdb:movie:335984").has_value());
    CHECK(node.catalogue().get("tmdb:movie:335984")->revision == revision);

    // Manual metadata editing is authoritative. A later scanner discovery for
    // another local copy may add media bindings, but must not silently overwrite
    // the user's descriptive changes.
    auto manual = *node.catalogue().get("tmdb:movie:335984");
    manual.title = "Glass Harbour Custom";
    manual.sort_title = manual.title;
    manual.synopsis = "A manually edited synopsis.";
    manual.external_ids["macha_metadata_locked"] = "1";
    auto manually_saved = node.catalogue().upsert(std::move(manual), revision);
    revision = manually_saved.revision;

    // A second file resolving to the same title adds another binding without
    // losing the already-bound media identity.
    const std::string alternate = "/Movies/Glass.Harbour.2049.2017.Remux.mkv";
    node.filesystem().create_file(alternate, 0644, getuid(), getgid());
    auto alternate_bytes = pattern(32769);
    auto alternate_writer = node.filesystem().open_write(alternate, true);
    REQUIRE(alternate_writer->write(0, alternate_bytes) == alternate_bytes.size());
    alternate_writer->commit();
    CHECK(node.filesystem().namespace_signature() != namespace_before_scan);
    auto alternate_id = file_media_id(node.filesystem().getattr(alternate));
    CHECK(alternate_id != media_id);
    CHECK(scanner.scan_once() == 1);
    auto twice = node.catalogue().get("tmdb:movie:335984");
    REQUIRE(twice.has_value());
    CHECK(twice->title == "Glass Harbour Custom");
    CHECK(twice->synopsis == "A manually edited synopsis.");
    CHECK(twice->year == std::optional<int32_t>{2017});
    CHECK(twice->artwork.size() == 2);
    CHECK(twice->external_ids.at("tmdb") == "335984");
    CHECK(twice->external_ids.at("macha_metadata_locked") == "1");
    CHECK(std::find(twice->media_ids.begin(), twice->media_ids.end(), media_id) !=
          twice->media_ids.end());
    CHECK(std::find(twice->media_ids.begin(), twice->media_ids.end(), alternate_id) !=
          twice->media_ids.end());

    // Clear Metadata removes the catalogue entity rather than saving an empty
    // matched item, and returns the exact media identities that became
    // unbound, so only those files go to the unmatched list.
    auto cleared = node.catalogue().clear_metadata_with_media("tmdb:movie:335984", twice->revision);
    CHECK(cleared.removed_items == 1);
    CHECK(cleared.media_ids.size() == 2);
    CHECK(std::find(cleared.media_ids.begin(), cleared.media_ids.end(), media_id) !=
          cleared.media_ids.end());
    CHECK(std::find(cleared.media_ids.begin(), cleared.media_ids.end(), alternate_id) !=
          cleared.media_ids.end());
    CHECK(!node.catalogue().get("tmdb:movie:335984").has_value());

    // The scanner's match again, holding both files, for what follows.
    auto restored = *twice;
    restored.external_ids.erase("macha_metadata_locked");
    restored.external_ids["macha_scanner"] = "1";
    (void)node.catalogue().upsert(restored);

    // Deletion reconciles duplicate bindings one at a time and removes the
    // scanner-owned item only after the final copy goes.
    node.filesystem().unlink("/Movies/Glass.Harbour.2049.2017.1080p.mkv");
    CHECK(scanner.scan_once() == 0);
    auto partial = node.catalogue().get("tmdb:movie:335984");
    REQUIRE(partial.has_value());
    CHECK(std::find(partial->media_ids.begin(), partial->media_ids.end(), media_id) !=
          partial->media_ids.end());
    CHECK(std::find(partial->media_ids.begin(), partial->media_ids.end(), alternate_id) !=
          partial->media_ids.end());

    // Once the previously unavailable root exists, the scan is complete and
    // destructive reconciliation may safely remove the vanished first binding.
    node.filesystem().mkdir("/Missing", 0755, getuid(), getgid());
    CHECK(scanner.scan_once() == 0);
    auto remaining = node.catalogue().get("tmdb:movie:335984");
    REQUIRE(remaining.has_value());
    CHECK(remaining->media_ids == std::vector<std::string>{alternate_id});

    node.filesystem().unlink(alternate);
    CHECK(node.filesystem().readdir("/Movies").empty());
    CHECK(scanner.scan_once() == 0);
    CHECK(!node.catalogue().get("tmdb:movie:335984").has_value());

    // Shutdown must not wait for a complete catalogue scan. request_stop()
    // propagates into the HTTP client so an in-flight provider request is
    // interrupted, and scan_once(stop) abandons the partial pass without a
    // reconciliation commit.
    const std::string shutdown_path = "/Movies/Shutdown.Test.2020.mkv";
    node.filesystem().create_file(shutdown_path, 0644, getuid(), getgid());
    auto shutdown_writer = node.filesystem().open_write(shutdown_path, true);
    auto shutdown_bytes = pattern(32769);
    REQUIRE(shutdown_writer->write(0, shutdown_bytes) == shutdown_bytes.size());
    shutdown_writer->commit();

    auto blocking_http = std::make_unique<BlockingHttpClient>();
    auto* blocking_http_ptr = blocking_http.get();
    auto cancel_config = scanner_config;
    cancel_config.movies.roots = {"/Movies"};
    CatalogueScanner cancel_scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                    node.catalogue(), node.hints(), cancel_config,
                                    std::move(blocking_http));
    // Scanner startup is idle on an already-operated library, so request the
    // pass whose in-flight provider request this test exercises.
    cancel_scanner.request_rescan();
    cancel_scanner.start();
    REQUIRE(wait_until([&] { return blocking_http_ptr->entered(); }, 1s));
    const auto stop_started = Clock::now();
    cancel_scanner.stop();
    CHECK(blocking_http_ptr->stopped());
    CHECK(Clock::now() - stop_started < 1s);

    // Online metadata enrichment is bounded by actual provider HTTP requests,
    // not by the number of files. Completed discoveries commit normally and a
    // later pass resumes with already-bound media skipped.
    node.filesystem().mkdir("/Budget", 0755, getuid(), getgid());
    const std::array<std::pair<const char*, uint8_t>, 3> budget_files{{
        {"/Budget/Budget.One.2020.mkv", 1},
        {"/Budget/Budget.Two.2021.mkv", 2},
        {"/Budget/Budget.Three.2022.mkv", 3},
    }};
    std::set<std::string> budget_media_ids;
    for (const auto& [path, marker] : budget_files) {
        node.filesystem().create_file(path, 0644, getuid(), getgid());
        auto w = node.filesystem().open_write(path, true);
        REQUIRE(w->write(0, Bytes{marker, 2, 3, 4}) == 4);
        w->commit();
        budget_media_ids.insert(file_media_id(node.filesystem().getattr(path)));
    }
    REQUIRE(budget_media_ids.size() == budget_files.size());
    auto budget_http = std::make_unique<FakeHttpClient>();
    auto* budget_http_ptr = budget_http.get();
    budget_http->add(
        "query=Budget%20One", 200, "application/json",
        R"({"results":[{"id":2001,"title":"Budget One","release_date":"2020-01-01"}]})");
    budget_http->add("/movie/2001", 200, "application/json",
                     R"({"id":2001,"title":"Budget One","release_date":"2020-01-01"})");
    budget_http->add(
        "query=Budget%20Two", 200, "application/json",
        R"({"results":[{"id":2002,"title":"Budget Two","release_date":"2021-01-01"}]})");
    budget_http->add("/movie/2002", 200, "application/json",
                     R"({"id":2002,"title":"Budget Two","release_date":"2021-01-01"})");
    budget_http->add(
        "query=Budget%20Three", 200, "application/json",
        R"({"results":[{"id":2003,"title":"Budget Three","release_date":"2022-01-01"}]})");
    budget_http->add("/movie/2003", 200, "application/json",
                     R"({"id":2003,"title":"Budget Three","release_date":"2022-01-01"})");

    auto budget_config = scanner_config;
    budget_config.movies.roots = {"/Budget"};
    budget_config.max_provider_requests_per_scan = 4;
    budget_config.provider_batch_delay = 1000ms;
    CatalogueScanner budget_scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                    node.catalogue(), node.hints(), budget_config,
                                    std::move(budget_http));
    CHECK(budget_scanner.scan_once() == 2);
    CHECK(budget_http_ptr->requests() == 4);
    size_t first_batch_items = 0;
    for (const auto* id : {"tmdb:movie:2001", "tmdb:movie:2002", "tmdb:movie:2003"})
        if (node.catalogue().get(id).has_value())
            ++first_batch_items;
    CHECK(first_batch_items == 2);
    CHECK(budget_scanner.scan_once() == 1);
    CHECK(budget_http_ptr->requests() == 6);
    CHECK(node.catalogue().get("tmdb:movie:2001").has_value());
    CHECK(node.catalogue().get("tmdb:movie:2002").has_value());
    CHECK(node.catalogue().get("tmdb:movie:2003").has_value());

    // Provider request budgeting is fair across media domains. A long run of
    // movie misses must not consume the whole batch before TV and Music get a
    // lookup opportunity.
    node.filesystem().mkdir("/FairMovies", 0755, getuid(), getgid());
    for (int i = 1; i <= 4; ++i) {
        const auto path = "/FairMovies/Fair.Movie." + std::to_string(i) + ".mkv";
        node.filesystem().create_file(path, 0644, getuid(), getgid());
        auto w = node.filesystem().open_write(path, true);
        REQUIRE(w->write(0, Bytes{static_cast<uint8_t>(i), 2, 3, 4}) == 4);
        w->commit();
    }
    node.filesystem().mkdir("/FairTV", 0755, getuid(), getgid());
    const std::string fair_tv = "/FairTV/Fair.Show.S01E01.mkv";
    node.filesystem().create_file(fair_tv, 0644, getuid(), getgid());
    auto fair_tv_writer = node.filesystem().open_write(fair_tv, true);
    REQUIRE(fair_tv_writer->write(0, Bytes{9, 8, 7, 6}) == 4);
    fair_tv_writer->commit();
    node.filesystem().mkdir("/FairMusic", 0755, getuid(), getgid());
    node.filesystem().mkdir("/FairMusic/Fair Artist", 0755, getuid(), getgid());
    node.filesystem().mkdir("/FairMusic/Fair Artist/Fair Album", 0755, getuid(), getgid());
    const std::string fair_music = "/FairMusic/Fair Artist/Fair Album/01 - Fair Track.mp3";
    write_fixture(fair_music, untagged_bytes);

    auto fair_http = std::make_unique<FakeHttpClient>();
    auto* fair_http_ptr = fair_http.get();
    fair_http->add("/search/movie", 200, "application/json", R"({"results":[]})");
    fair_http->add("/search/tv", 200, "application/json", R"({"results":[]})");
    fair_http->add("/ws/2/release?", 200, "application/json", R"({"releases":[]})");
    auto fair_config = scanner_config;
    fair_config.movies.roots = {"/FairMovies"};
    fair_config.tv.enabled = true;
    fair_config.tv.roots = {"/FairTV"};
    fair_config.tv.tmdb.token_file = scanner_token;
    fair_config.music.enabled = true;
    fair_config.music.roots = {"/FairMusic"};
    fair_config.music.musicbrainz.enabled = true;
    fair_config.max_provider_requests_per_scan = 3;
    CatalogueScanner fair_scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                  node.catalogue(), node.hints(), fair_config,
                                  std::move(fair_http));
    CHECK(fair_scanner.scan_once() == 0);
    CHECK(fair_http_ptr->requests() == 3);
    CHECK(fair_http_ptr->requests_containing("/search/movie") == 1);
    CHECK(fair_http_ptr->requests_containing("/search/tv") == 1);
    CHECK(fair_http_ptr->requests_containing("/ws/2/release?") == 1);
}

MACHA_TEST("hydration_catalogue", test_catalogue_scanner_admits_only_what_is_ready_to_catalogue) {
    // CatalogueScanner over one node's namespace, each behaviour under its own
    // root: a restart does not rescan an unchanged namespace; zero-length files
    // wait for committed content; a terminal profile job is not requeued; paths
    // carrying an ignore term are skipped; and a hint newer than its batch's
    // snapshot is deferred, not failed.
    CatalogueNode node("catalogue-scanner");
    const auto token = write_token(node.path() / "tmdb.token", "test-token");
    const auto scanner_for = [&](const std::string& root) {
        CatalogueScannerConfig config;
        config.enabled = true;
        config.movies.roots = {root};
        config.movies.tmdb.token_file = token;
        config.tv.enabled = false;
        config.music.enabled = false;
        return config;
    };

    // Hint state on disk and no scanner.state: the elected coordinator seeds
    // scanner.state from the current namespace and waits for its interval,
    // rather than walking the root at process start.
    {
        node.mkdir("/Restart");
        (void)node.write("/Restart/Unbound.2026.mkv", pattern(4096));
        std::filesystem::create_directories(node.config().state_path / "catalogue");
        {
            std::ofstream out(node.config().state_path / "catalogue" / "hints.json");
            out << R"({"version":2,"hints":[]})";
        }
        auto config = scanner_for("/Restart");
        config.interval = 1h;
        config.rescan_debounce = 50ms;
        config.rescan_max_delay = 1s;
        auto http = std::make_unique<FakeHttpClient>();
        auto* requests = http.get();
        CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                 node.catalogue(), node.hints(), config, std::move(http));
        scanner.start();
        REQUIRE(wait_until(
            [&] {
                return std::filesystem::exists(node.config().state_path / "catalogue" /
                                               "scanner.state");
            },
            2s));
        // Past the rescan debounce: a walk would have happened by now.
        std::this_thread::sleep_for(80ms);
        scanner.stop();
        CHECK(node.hints().summary().total == 0);
        CHECK(requests->requests() == 0);
    }

    // Discovery must not manufacture one shared identity for every zero-length
    // shell, queue provider work, or contact TMDB; a hint racing publication
    // stays deferred; committed content reopens the path and matches at once.
    {
        node.mkdir("/Transient");
        const std::string path = "/Transient/Transient.Movie.2026.mkv";
        node.filesystem().create_file(path, 0644, getuid(), getgid());
        const auto empty_entry = node.filesystem().getattr(path);
        REQUIRE(empty_entry.size == 0);
        const auto empty_media_id = file_media_id(empty_entry);
        auto http = std::make_unique<FakeHttpClient>();
        auto* requests = http.get();
        http->add(
            "/search/movie", 200, "application/json",
            R"({"results":[{"id":4242,"title":"Transient Movie","release_date":"2026-01-01"}]})");
        http->add("/movie/4242", 200, "application/json",
                  R"({"id":4242,"title":"Transient Movie","release_date":"2026-01-01"})");
        CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                 node.catalogue(), node.hints(), scanner_for("/Transient"),
                                 std::move(http));
        CHECK(scanner.scan_once() == 0);
        CHECK(node.hints().summary().total == 0);
        CHECK(requests->requests() == 0);

        const auto hint_id = node.hints().submit(path, "namespace", empty_media_id,
                                                 CatalogueHintPriority::namespace_mutation);
        CHECK(scanner.scan_once() == 0);
        auto waiting = node.hints().get(hint_id);
        REQUIRE(waiting.has_value());
        CHECK(waiting->state == CatalogueHintState::deferred);
        CHECK(waiting->result.empty());
        CHECK(waiting->error == "namespace media file has no committed content yet");
        CHECK(requests->requests() == 0);

        const auto committed_media_id = node.write(path, pattern(32768));
        CHECK(committed_media_id != empty_media_id);
        CHECK(scanner.scan_once() == 1);
        auto item = node.catalogue().get("tmdb:movie:4242");
        REQUIRE(item.has_value());
        CHECK(item->media_ids == std::vector<std::string>{committed_media_id});
        CHECK(requests->requests() == 2);
    }

    // A retry of a failed profile job observes the terminal result instead of
    // reopening it; playback reads zero as leave to use its bounded fallback.
    {
        node.mkdir("/Profiles");
        const auto media_id = node.write("/Profiles/Profile.Failure.2026.mp4", pattern(32771));
        CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                 node.catalogue(), node.hints(), scanner_for("/Profiles"),
                                 std::make_unique<FakeHttpClient>(), 5s,
                                 std::make_shared<FakeMediaEngine>());
        CHECK(scanner.request_media_profiles({media_id}) == 1);
        std::string queued_id;
        for (const auto& hint : node.hints().list())
            if (hint.state == CatalogueHintState::queued)
                queued_id = hint.id;
        REQUIRE(!queued_id.empty());
        node.hints().fail(queued_id, "synthetic_failure", "synthetic profile failure");
        CHECK(scanner.request_media_profiles({media_id}) == 0);
        auto terminal = node.hints().get(queued_id);
        REQUIRE(terminal.has_value());
        CHECK(terminal->state == CatalogueHintState::failed);
        CHECK(!node.catalogue().media_profile(media_id).has_value());
    }

    // Release samples sit beside the film they sample and name the same title.
    // The default ignore_terms keeps them out; with no terms all three bind.
    {
        node.mkdir("/Samples");
        node.mkdir("/Samples/Sample");
        const auto film =
            node.write("/Samples/Glass.Harbour.2049.2017.1080p.mkv", pattern(32768, 1));
        (void)node.write("/Samples/Sample/Glass.Harbour.2049.2017.1080p.mkv", pattern(32768, 2));
        (void)node.write("/Samples/Glass.Harbour.2049.2017.1080p-sample.mkv", pattern(32768, 3));
        const auto glass_harbour = [] {
            auto http = std::make_unique<FakeHttpClient>();
            http->add(
                "/search/movie", 200, "application/json",
                R"({"results":[{"id":335984,"title":"Glass Harbour 2049","release_date":"2017-10-04"}]})");
            http->add("/movie/335984", 200, "application/json",
                      R"({"id":335984,"title":"Glass Harbour 2049","release_date":"2017-10-04"})");
            return http;
        };
        const auto config = scanner_for("/Samples");
        CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                 node.catalogue(), node.hints(), config, glass_harbour(), 5s,
                                 std::make_shared<FakeMediaEngine>());
        CHECK(scanner.scan_once() == 1);
        const auto item = node.catalogue().get("tmdb:movie:335984");
        REQUIRE(item.has_value());
        CHECK(item->media_ids == std::vector<std::string>{film});

        auto everything_config = config;
        everything_config.ignore_terms.clear();
        CatalogueScanner everything(node.node(), node.node().metadata_server(), node.filesystem(),
                                    node.catalogue(), node.hints(), everything_config,
                                    glass_harbour(), 5s, std::make_shared<FakeMediaEngine>());
        (void)everything.scan_once();
        const auto all = node.catalogue().get("tmdb:movie:335984");
        REQUIRE(all.has_value());
        CHECK(all->media_ids.size() == 3);
    }

    // A hint created after its batch's namespace snapshot is deferred to the
    // next batch; absent from a snapshot taken after the hint, it is gone.
    {
        node.mkdir("/Late");
        CatalogueScanner scanner(node.node(), node.node().metadata_server(), node.filesystem(),
                                 node.catalogue(), node.hints(), scanner_for("/Late"),
                                 std::make_unique<FakeHttpClient>());
        const auto claim = [&](const std::string& id) {
            // Earlier blocks left settled hints; claim until this one comes up.
            for (auto claimed = node.hints().claim_next(); claimed;
                 claimed = node.hints().claim_next())
                if (claimed->id == id)
                    return *claimed;
            throw std::runtime_error("hint was never claimable: " + id);
        };
        const auto snapshot = node.metadata().snapshot(); // no such file in it
        const auto taken = unix_ms();
        ArtworkTickets batch;
        const auto late_id = node.hints().submit("/Late/Late (2026)/Late.mkv", "ingest", "job",
                                                 CatalogueHintPriority::ingest);
        const auto late = claim(late_id);
        REQUIRE(late.created_unix_ms >= taken);
        CHECK(!scanner.prepare_hint(late, {}, snapshot, taken, batch).has_value());
        CHECK(node.hints().get(late_id)->state == CatalogueHintState::deferred);
        CHECK(node.hints().get(late_id)->error_code == "path_not_yet_visible");

        const auto gone_id = node.hints().submit("/Late/Gone (2026)/Gone.mkv", "ingest", "job",
                                                 CatalogueHintPriority::ingest);
        const auto gone = claim(gone_id);
        const auto later = node.metadata().snapshot();
        CHECK(!scanner.prepare_hint(gone, {}, later, unix_ms() + 1, batch).has_value());
        CHECK(node.hints().get(gone_id)->state == CatalogueHintState::failed);
        CHECK(node.hints().get(gone_id)->error_code == "path_missing");
    }
}

MACHA_TEST("hydration_catalogue", test_catalogue_non_coordinator_idle_does_not_spin) {
    TempDir temp;
    auto keyfile = temp.path() / "cluster.key";
    write_key(keyfile);
    auto keys = load_cluster_keys(keyfile);

    auto c1 = config_for(temp.path() / "catalogue-idle-1", keyfile, free_port());
    auto c2 = config_for(temp.path() / "catalogue-idle-2", keyfile, free_port(),
                         {{"127.0.0.1", c1.port}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c1.catalogue.scanner.enabled = c2.catalogue.scanner.enabled = false;
    c1.catalogue.api.enabled = c2.catalogue.api.enabled = false;

    Service s1(c1, keys, test_durability_window);
    Service s2(c2, keys, test_durability_window);
    s1.start();
    s2.start();
    REQUIRE(wait_until(
        [&] {
            return s1.node().membership().active().size() >= 2 &&
                   s2.node().membership().active().size() >= 2;
        },
        5s));

    Service* non_coordinator = s1.node().node_id() > s2.node().node_id() ? &s1 : &s2;
    CatalogueScannerConfig scanner_config;
    scanner_config.enabled = true;
    scanner_config.interval = 1h;
    scanner_config.movies.enabled = false;
    scanner_config.tv.enabled = false;
    scanner_config.music.enabled = false;

    auto capture = std::make_shared<ConcurrentCapturingLogger>(LogLevel::all);
    Log::set_logger(capture);
    CatalogueScanner scanner(non_coordinator->node(), non_coordinator->metadata_server(),
                             non_coordinator->filesystem(), non_coordinator->catalogue(),
                             non_coordinator->catalogue_hints(), scanner_config,
                             std::make_unique<FakeHttpClient>(), 1s);
    scanner.start();
    std::this_thread::sleep_for(1200ms);
    scanner.stop();
    const auto records = capture->records();
    Log::set_logger(std::make_shared<ConsoleLogger>(LogLevel::info));

    uint64_t max_iterations = 0;
    bool saw_report = false;
    for (const auto& [level, message] : records) {
        if (level != LogLevel::all ||
            message.find("DIAG thread name=macha-catalogue") == std::string::npos)
            continue;
        const auto marker = message.find(" iterations=");
        REQUIRE(marker != std::string::npos);
        max_iterations = std::max(max_iterations,
                                  static_cast<uint64_t>(std::stoull(message.substr(marker + 12))));
        saw_report = true;
    }
    CHECK(saw_report);
    // The idle non-coordinator has only the one-second membership/coordinator
    // observation cadence. A stale coordinator-only deadline must never turn
    // this into a zero-timeout polling loop.
    CHECK(max_iterations <= 20);

    s2.stop();
    s1.stop();
}

MACHA_FAST_TEST("hydration_catalogue",
                test_catalogue_hint_queue_follows_machadfs_rename_and_delete) {
    TempDir temp;
    const auto state = temp.path() / "manage-hints";

    CatalogueHintQueue hints(state);
    const auto original_id = hints.submit("/Movies/A/unknown.mkv", "scanner", "macha:stable",
                                          CatalogueHintPriority::periodic_scan);
    REQUIRE(hints.claim_next().has_value());
    hints.mark_no_match(original_id, "movies", "macha:stable", "no provider match");

    CHECK(hints.rename_prefix("/Movies/A", "/Movies/B") == 1);
    auto moved = hints.list();
    REQUIRE(moved.size() == 1);
    CHECK(moved.front().path == "/Movies/B/unknown.mkv");
    CHECK(moved.front().media_id == "macha:stable");
    CHECK(moved.front().state == CatalogueHintState::no_match);
    CHECK(moved.front().id != original_id);

    const auto processing_id = hints.submit("/Movies/B/in-flight.mkv", "scanner", "macha:flight",
                                            CatalogueHintPriority::periodic_scan);
    auto claimed = hints.claim_next();
    REQUIRE(claimed.has_value());
    CHECK(claimed->id == processing_id);
    CHECK(hints.rename_prefix("/Movies/B/in-flight.mkv", "/Movies/C/in-flight.mkv") == 1);
    CHECK(!hints.get(processing_id).has_value());
    auto after_processing_move = hints.list();
    auto requeued =
        std::find_if(after_processing_move.begin(), after_processing_move.end(),
                     [](const auto& hint) { return hint.path == "/Movies/C/in-flight.mkv"; });
    REQUIRE(requeued != after_processing_move.end());
    CHECK(requeued->state == CatalogueHintState::queued);

    CHECK(hints.erase_prefix("/Movies/B") == 1);
    auto after_erase = hints.list();
    CHECK(std::none_of(after_erase.begin(), after_erase.end(),
                       [](const auto& hint) { return hint.path == "/Movies/B/unknown.mkv"; }));
}

MACHA_FAST_TEST("hydration_catalogue",
                test_catalogue_hint_queue_persistence_coalescing_and_priority) {
    TempDir temp;
    const auto state = temp.path() / "hint-state";

    std::string no_match_id;
    {
        CatalogueHintQueue hints(state);
        no_match_id = hints.submit("/Movies/Unknown.mkv", "scanner", "macha:rev-a",
                                   CatalogueHintPriority::periodic_scan);
        CHECK(hints.submit("//Movies//Unknown.mkv", "scanner", "macha:rev-a",
                           CatalogueHintPriority::periodic_scan) == no_match_id);
        REQUIRE(hints.list().size() == 1);
        auto claimed = hints.claim_next();
        REQUIRE(claimed.has_value());
        CHECK(claimed->id == no_match_id);
        auto processing_summary = hints.summary();
        CHECK(processing_summary.total == 1);
        CHECK(processing_summary.pending == 1);
        CHECK(processing_summary.queued == 0);
        CHECK(processing_summary.processing == 1);
        CHECK(processing_summary.deferred == 0);
        hints.mark_no_match(no_match_id, "movies", "macha:rev-a", "no provider match");
        auto terminal_summary = hints.summary();
        CHECK(terminal_summary.pending == 0);
        CHECK(terminal_summary.no_match == 1);

        // An unchanged namespace observation must reuse the terminal negative
        // result rather than reopening provider work merely because its source
        // or scan pass is different.
        CHECK(hints.submit("/Movies/Unknown.mkv", "namespace", "macha:rev-a",
                           CatalogueHintPriority::namespace_mutation) == no_match_id);
        auto unchanged = hints.get(no_match_id);
        REQUIRE(unchanged.has_value());
        CHECK(unchanged->state == CatalogueHintState::no_match);

        // Replacing bytes at the same path changes the stable media id and
        // therefore reopens the coalesced work item at the stronger priority.
        hints.submit("/Movies/Unknown.mkv", "namespace", "macha:rev-b",
                     CatalogueHintPriority::namespace_mutation);
        auto changed = hints.get(no_match_id);
        REQUIRE(changed.has_value());
        CHECK(changed->state == CatalogueHintState::queued);
        CHECK(changed->priority == CatalogueHintPriority::namespace_mutation);
        auto replacement = hints.claim_next();
        REQUIRE(replacement.has_value());
        hints.mark_no_match(replacement->id, "movies", "macha:rev-b", "still unmatched");

        // Manual work always reopens terminal state; an ingest occurrence then
        // raises the same canonical-path item to the highest current priority.
        hints.submit("/Movies/Unknown.mkv", "manual", "manual:1",
                     CatalogueHintPriority::manual_rescan);
        hints.submit("/Movies/Unknown.mkv", "ingest", "job-1", CatalogueHintPriority::ingest);
        auto coalesced = hints.get(no_match_id);
        REQUIRE(coalesced.has_value());
        CHECK(coalesced->state == CatalogueHintState::queued);
        CHECK(coalesced->priority == CatalogueHintPriority::ingest);
        CHECK(hints.summary("ingest", "job-1").pending == 1);
        CHECK(hints.erase_origin("ingest", "job-1") == 1);
        auto lowered = hints.get(no_match_id);
        REQUIRE(lowered.has_value());
        CHECK(lowered->priority == CatalogueHintPriority::manual_rescan);
        hints.submit("/Movies/Unknown.mkv", "ingest", "job-1", CatalogueHintPriority::ingest);
        auto in_flight = hints.claim_next();
        REQUIRE(in_flight.has_value());
        CHECK(in_flight->id == no_match_id);
    }

    // Claim ownership is deliberately not persisted: if the daemon exits while
    // a hint is in flight, the durable queued/deferred state provides at-least-once
    // replay without a full hints.json rewrite merely to record `processing`.
    {
        CatalogueHintQueue hints(state);
        auto recovered = hints.get(no_match_id);
        REQUIRE(recovered.has_value());
        CHECK(recovered->state == CatalogueHintState::queued);
    }

    // Terminal worker progress is intentionally coalesced rather than forcing a
    // complete hints.json rewrite per item. Destruction is a durability boundary:
    // the final dirty terminal state must still survive a clean shutdown.
    const auto terminal_state = temp.path() / "terminal-state";
    std::string terminal_id;
    {
        CatalogueHintQueue terminal_queue(terminal_state);
        terminal_id = terminal_queue.submit("/Movies/Terminal.mkv", "scanner", "macha:terminal",
                                            CatalogueHintPriority::periodic_scan);
        REQUIRE(terminal_queue.claim_next().has_value());
        terminal_queue.mark_no_match(terminal_id, "movies", "macha:terminal", "no match");
        CHECK(terminal_queue.summary().pending == 0);
    }
    {
        CatalogueHintQueue terminal_queue(terminal_state);
        auto recovered = terminal_queue.get(terminal_id);
        REQUIRE(recovered.has_value());
        CHECK(recovered->state == CatalogueHintState::no_match);
    }

    // Candidate fallback progress is queue state, not provider-process state.
    // Persist it so a restart cannot repeatedly retry the first hypothesis and
    // defeat fair scheduling.
    const auto cursor_state = temp.path() / "cursor-state";
    std::string cursor_id;
    {
        CatalogueHintQueue cursor(cursor_state);
        cursor_id = cursor.submit("/Music/Artist/Album/01 - Track.mp3", "scanner", "macha:cursor",
                                  CatalogueHintPriority::periodic_scan);
        auto claimed = cursor.claim_next();
        REQUIRE(claimed.has_value());
        cursor.advance_candidate(cursor_id, 2);
        auto advanced = cursor.get(cursor_id);
        REQUIRE(advanced.has_value());
        CHECK(advanced->candidate_cursor == 2);
    }
    {
        CatalogueHintQueue cursor(cursor_state);
        auto recovered = cursor.get(cursor_id);
        REQUIRE(recovered.has_value());
        CHECK(recovered->state == CatalogueHintState::queued);
        CHECK(recovered->candidate_cursor == 2);
    }

    // Repeated per-item failures become a persisted terminal dead letter rather
    // than remaining runnable forever. The failure counter is distinct from
    // scheduling attempts and survives restart for API/operator inspection.
    const auto failure_state = temp.path() / "failure-state";
    std::string failure_id;
    {
        CatalogueHintQueue failure_queue(failure_state);
        failure_id = failure_queue.submit("/Movies/Broken.mkv", "scanner", "macha:broken",
                                          CatalogueHintPriority::periodic_scan);
        REQUIRE(failure_queue.claim_next().has_value());
        CHECK(
            !failure_queue.record_failure(failure_id, "synthetic_failure", "first failure", 0, 2));
        auto once = failure_queue.get(failure_id);
        REQUIRE(once.has_value());
        CHECK(once->state == CatalogueHintState::deferred);
        CHECK(once->failures == 1);
        REQUIRE(failure_queue.claim_next().has_value());
        CHECK(
            failure_queue.record_failure(failure_id, "synthetic_failure", "second failure", 0, 2));
        auto dead = failure_queue.get(failure_id);
        REQUIRE(dead.has_value());
        CHECK(dead->state == CatalogueHintState::failed);
        CHECK(dead->failures == 2);
        CHECK(dead->error == "second failure");
        CHECK(!failure_queue.claim_next().has_value());
    }
    {
        CatalogueHintQueue failure_queue(failure_state);
        auto dead = failure_queue.get(failure_id);
        REQUIRE(dead.has_value());
        CHECK(dead->state == CatalogueHintState::failed);
        CHECK(dead->failures == 2);
        CHECK(!failure_queue.claim_next().has_value());
    }

    // Infrastructure unavailability is scheduling state, not evidence that the
    // media/provider match is bad. Deferring work must therefore preserve the
    // semantic failure count exactly, even when the hint already has one real
    // failure recorded.
    const auto infrastructure_state = temp.path() / "infrastructure-state";
    {
        CatalogueHintQueue queue(infrastructure_state);
        const auto id = queue.submit("/Movies/Retry.mkv", "scanner", "macha:retry",
                                     CatalogueHintPriority::periodic_scan);
        REQUIRE(queue.claim_next().has_value());
        CHECK(!queue.record_failure(id, "provider_error", "provider parse failure", 0, 5));
        auto failed_once = queue.get(id);
        REQUIRE(failed_once.has_value());
        CHECK(failed_once->failures == 1);
        REQUIRE(queue.claim_next().has_value());
        queue.defer(id, "catalogue_unavailable", "metadata durability temporarily unavailable",
                    unix_ms() + 1000);
        auto deferred = queue.get(id);
        REQUIRE(deferred.has_value());
        CHECK(deferred->state == CatalogueHintState::deferred);
        CHECK(deferred->failures == 1);
        CHECK(deferred->error == "metadata durability temporarily unavailable");
        // The code is primary, and it survives a restart of the queue.
        CHECK(deferred->error_code == "catalogue_unavailable");
        CHECK(failed_once->error_code == "provider_error");
    }

    // Equal-priority work is fair across top-level catalogue roots rather than
    // allowing a large Movies backlog to starve TV or Music indefinitely.
    const auto fairness_state = temp.path() / "fairness-state";
    CatalogueHintQueue fair(fairness_state);
    fair.submit("/Movies/A.mkv", "scanner", "macha:a", 10);
    fair.submit("/Movies/B.mkv", "scanner", "macha:b", 10);
    fair.submit("/TV/Show/S01E01.mkv", "scanner", "macha:c", 10);
    auto first = fair.claim_next();
    auto second = fair.claim_next();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->path.starts_with("/Movies/"));
    CHECK(second->path.starts_with("/TV/"));

    // An idle consumer blocks on the queue revision instead of polling the
    // complete persisted hint map. A new submission wakes it immediately.
    const auto wake_state = temp.path() / "wake-state";
    CatalogueHintQueue wake(wake_state);
    const auto revision = wake.revision();
    CHECK(!wake.wait_for_change({}, revision, 5ms));
    std::jthread producer([&] {
        std::this_thread::sleep_for(20ms);
        wake.submit("/Movies/Wake.mkv", "ingest", "wake-job", CatalogueHintPriority::ingest);
    });
    CHECK(wake.wait_for_change({}, revision, 500ms));
    auto ready_delay = wake.next_ready_delay();
    REQUIRE(ready_delay.has_value());
    CHECK(*ready_delay == 0ms);
}

MACHA_FAST_TEST("hydration_catalogue", test_an_ingest_and_its_torrent_read_one_catalogue_state) {
    // The torrent mirrors its ingest's state and counts; both answer the same
    // catalogue.state, including where the two rules used to disagree.
    struct Case {
        IngestJobState ingest;
        TorrentJobState torrent;
        size_t total, pending, no_match;
        std::string_view expected;
    };
    const Case cases[] = {
        {IngestJobState::importing, TorrentJobState::importing, 0, 0, 0, "waiting"},
        {IngestJobState::cataloguing, TorrentJobState::cataloguing, 1, 0, 0, "processing"},
        {IngestJobState::cataloguing, TorrentJobState::cataloguing, 1, 1, 0, "processing"},
        {IngestJobState::completed, TorrentJobState::completed, 0, 0, 0, "completed"},
        {IngestJobState::completed, TorrentJobState::completed, 2, 0, 1, "completed_with_issues"},
        {IngestJobState::completed, TorrentJobState::completed, 2, 0, 0, "completed"},
    };
    for (const auto& c : cases) {
        IngestJob ingest;
        ingest.id = "i";
        ingest.state = c.ingest;
        ingest.catalogue_total = c.total;
        ingest.catalogue_pending = c.pending;
        ingest.catalogue_no_match = c.no_match;
        TorrentJob torrent;
        torrent.id = "t";
        torrent.state = c.torrent;
        torrent.catalogue_total = c.total;
        torrent.catalogue_pending = c.pending;
        torrent.catalogue_no_match = c.no_match;
        CHECK(ingest_job_json(ingest, false).find("catalogue")->find("state")->asString() ==
              c.expected);
        CHECK(torrent_job_api_json(torrent).find("catalogue")->find("state")->asString() ==
              c.expected);
    }
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torrent_jobs_publication_travels_the_wire_and_reaches_the_api) {
    // A downloaded torrent waits while its extents are published into the
    // store; the job says how far that has got, and why it is waiting.
    TorrentJob job;
    job.id = "t1";
    job.state = TorrentJobState::downloaded;
    job.bytes_total = 2'607'096'508;
    job.bytes_completed = job.bytes_total;
    job.publication = TorrentJob::Publication{246, 624, 1'031'798'784, 2'607'096'508, 4200};
    job.waiting_reason = "extent_publication";
    job.swarm = TorrentJob::Swarm{12, std::nullopt, 0.75};
    const auto wire = parse_torrent_job_wire(torrent_job_wire_json(job));
    REQUIRE(wire.publication.has_value());
    CHECK(wire.publication->published_extents == 246);
    CHECK(wire.publication->extents == 624);
    CHECK(wire.publication->published_bytes == 1'031'798'784);
    CHECK(wire.publication->bytes == 2'607'096'508);
    CHECK(wire.publication->progress_age_ms == 4200);
    CHECK(wire.waiting_reason == "extent_publication");
    const auto api = torrent_job_api_json(wire);
    CHECK(api.find("publication")->find("published_extents")->asUInt64() == 246);
    CHECK(api.find("waiting_reason")->asString() == "extent_publication");
    // The swarm, with what no tracker reported left null.
    CHECK(api.find("swarm")->find("seeds")->asUInt64() == 12);
    CHECK(api.find("swarm")->find("peers")->isNull());
    CHECK(api.find("swarm")->find("availability")->asNumber() == 0.75);
    // Never persisted: a restart reports it afresh from the backend.
    const auto stored = parse_torrent_job(torrent_job_json(job));
    CHECK(!stored.publication.has_value());
    CHECK(stored.waiting_reason.empty());
    CHECK(!stored.swarm.has_value());
    // None reported: null, never zero.
    TorrentJob quiet;
    quiet.id = "t2";
    const auto none = torrent_job_api_json(parse_torrent_job_wire(torrent_job_wire_json(quiet)));
    CHECK(none.find("publication")->isNull());
    CHECK(none.find("waiting_reason")->isNull());
    CHECK(none.find("swarm")->isNull());
}

namespace {

// The TorrentService a coordinator drives, as a table of jobs: adopt, pause,
// resume, cancel and clear move a job's state as the plugin's manager does,
// with no engine behind them.
class TableTorrentService final : public TorrentService {
    mutable std::mutex mutex_;
    std::map<std::string, TorrentJob, std::less<>> jobs_;

    bool set_state(std::string_view id, TorrentJobState state) {
        std::lock_guard lock(mutex_);
        const auto found = jobs_.find(id);
        if (found == jobs_.end())
            return false;
        found->second.state = state;
        return true;
    }

  public:
    void put(TorrentJob job) {
        std::lock_guard lock(mutex_);
        jobs_[job.id] = std::move(job);
    }

    bool enabled() const noexcept override {
        return true;
    }
    void reconfigure(TorrentConfig) override {}
    std::string add(std::string) override {
        throw std::runtime_error("adds go through the coordinator");
    }
    std::string add_search_result(std::string) override {
        throw std::runtime_error("adds go through the coordinator");
    }
    std::vector<TorrentJob> jobs() const override {
        std::lock_guard lock(mutex_);
        std::vector<TorrentJob> out;
        for (const auto& [_, job] : jobs_)
            out.push_back(job);
        return out;
    }
    std::optional<TorrentJob> job(std::string_view id) const override {
        std::lock_guard lock(mutex_);
        const auto found = jobs_.find(id);
        return found == jobs_.end() ? std::nullopt : std::optional<TorrentJob>{found->second};
    }
    bool pause(std::string_view id) override {
        return set_state(id, TorrentJobState::paused);
    }
    bool resume(std::string_view id) override {
        return set_state(id, TorrentJobState::downloading);
    }
    bool retry(std::string_view) override {
        return false;
    }
    bool cancel(std::string_view id) override {
        return set_state(id, TorrentJobState::cancelled);
    }
    // The answer the last clear carried.
    std::optional<ClearSource> last_clear_source;
    bool clear(std::string_view id, ClearSource source) override {
        std::lock_guard lock(mutex_);
        last_clear_source = source;
        const auto found = jobs_.find(id);
        if (found == jobs_.end())
            return false;
        jobs_.erase(found);
        return true;
    }
    Placement place(std::string_view, bool) override {
        return {};
    }
    Offer offer() const override {
        return {true, {}, 8, 0};
    }
    Resolved resolve(std::string_view uri, bool) override {
        return {std::string(uri), magnet_info_hash(uri), magnet_display_name(uri)};
    }
    std::string adopt(std::string_view id, std::string_view magnet, bool held) override {
        TorrentJob job;
        job.id = std::string(id);
        job.source_uri = std::string(magnet);
        job.info_hash = magnet_info_hash(magnet);
        job.name = magnet_display_name(magnet);
        job.state = held ? TorrentJobState::paused : TorrentJobState::downloading;
        std::lock_guard lock(mutex_);
        jobs_.try_emplace(job.id, std::move(job));
        return std::string(id);
    }
};

} // namespace

MACHA_TEST("hydration_catalogue",
           test_torrent_requests_belong_to_the_cluster_and_are_driven_by_their_owner) {
    // TorrentCoordinator and the acquisition API on one node. With nothing
    // providing torrents the node answers from the cluster view and takes adds
    // that wait for a capable node. With a torrent service published it claims
    // requests, drives the job from the operator's intent, removes a completed
    // one after its delay, takes over a lapsed claim, and lets a superseded one go.
    TestNode fixture("torrent-coordinator");
    fixture.prepare();
    fixture.start();
    const auto self = fixture.node().node_id();

    CatalogueHintQueue hints(fixture.config().state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    TorrentConfig torrent_config;
    torrent_config.enabled = true; // configured on, but nothing provides it yet.
    TorrentSearchManager search(torrent_config);
    SubsystemRegistry registry;
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   fixture.config().state_path);
    AcquisitionApi acquisition(ingest, registry, search, cluster_jobs, coordinator);
    const auto call = [&](std::string method, std::string path, std::string body = {}) {
        HttpRequest request;
        request.method = std::move(method);
        request.path = std::move(path);
        request.body = Bytes(body.begin(), body.end());
        return acquisition.handle(request);
    };

    // No plugin: honest answers rather than assuming the engine is there.
    {
        const auto status = call("GET", "/api/v1/torrents/status");
        REQUIRE(status.status == 200);
        CHECK(api_body(status).find("build_available")->asBool() == false);
        CHECK(api_body(status).find("enabled")->asBool() == false);
        const auto listed = call("GET", "/api/v1/torrents/jobs");
        REQUIRE(listed.status == 200);
        CHECK(api_body(listed).find("jobs")->asArray().empty());
        CHECK(api_body(listed).find("refresh_interval_ms")->asUInt64() == 5000);
        CHECK(api_body(listed).find("sources")->asArray().empty()); // no torrents here, no peers
        const auto nodes = call("GET", "/api/v1/torrents/nodes");
        REQUIRE(nodes.status == 200);
        CHECK(api_body(nodes).find("nodes")->asArray().empty()); // not torrent-capable
        CHECK(api_body(nodes).find("default_remove_after_ms")->isNull());

        // Torrents belong to the cluster: a node that cannot run one still
        // takes the add, and it waits for a node that can.
        const auto added = call(
            "POST", "/api/v1/torrents/jobs",
            R"({"magnet":"magnet:?xt=urn:btih:1234567890123456789012345678901234567890&dn=Waiting"})");
        REQUIRE(added.status == 202);
        const auto body = api_body(added);
        CHECK(body.find("node_id")->isNull());
        CHECK(body.find("info_hash")->asString() == "1234567890123456789012345678901234567890");
        const auto& job = *body.find("job");
        CHECK(job.find("phase")->asString() == "awaiting_node");
        CHECK(job.find("state")->asString() == "awaiting_node");
        CHECK(job.find("name")->asString() == "Waiting");
        CHECK(job.find("node_id")->isNull());
        CHECK(job.find("desired_blocked_reason")->asString() == "no_capable_node");
        CHECK(job.find("bytes_total")->isNull()); // no live view of an unclaimed job
        const auto id = body.find("id")->asString();

        // One request holds a torrent: a second add is refused naming it.
        const auto again =
            call("POST", "/api/v1/torrents/jobs",
                 R"({"magnet":"magnet:?xt=urn:btih:1234567890123456789012345678901234567890"})");
        CHECK(again.status == 409);
        const auto refusal = api_body(again);
        CHECK(refusal.find("status")->asString() == "torrent_already_added");
        CHECK(refusal.find("error")->find("code")->asString() == "torrent_already_added");
        CHECK(!refusal.find("error")->find("message")->asString().empty());
        CHECK(refusal.find("id")->asString() == id);
        CHECK(refusal.find("node_id")->isNull());

        CHECK(api_body(call("GET", "/api/v1/torrents/jobs")).find("jobs")->asArray().size() == 1);
        const auto paused = call("POST", "/api/v1/torrents/jobs/" + id + "/pause");
        CHECK(paused.status == 202);
        CHECK(api_body(paused).find("desired")->asString() == "paused");
        const auto patched =
            call("PATCH", "/api/v1/torrents/jobs/" + id, R"({"remove_after_ms":3600000})");
        CHECK(patched.status == 200);
        CHECK(api_body(patched).find("remove_after_ms")->asUInt64() == 3600000);
        CHECK(call("PATCH", "/api/v1/torrents/jobs/" + id, R"({"remove_after_ms":86400001})")
                  .status == 400);
        CHECK(call("POST", "/api/v1/torrents/jobs/" + id + "/clear").status == 202);
        CHECK(api_body(call("GET", "/api/v1/torrents/jobs")).find("jobs")->asArray().empty());

        // Added already paused, in the same write: no pause to race.
        const auto held = call(
            "POST", "/api/v1/torrents/jobs",
            R"({"magnet":"magnet:?xt=urn:btih:abcdefabcdefabcdefabcdefabcdefabcdefabcd&dn=Held","paused":true})");
        REQUIRE(held.status == 202);
        CHECK(api_body(held).find("job")->find("desired")->asString() == "paused");
        const auto held_id = api_body(held).find("id")->asString();
        const auto resumed = call("POST", "/api/v1/torrents/jobs/" + held_id + "/resume");
        CHECK(resumed.status == 202);
        CHECK(api_body(resumed).find("desired")->asString() == "active");
        CHECK(
            call(
                "POST", "/api/v1/torrents/jobs",
                R"({"magnet":"magnet:?xt=urn:btih:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","paused":"yes"})")
                .status == 400);
        CHECK(call("POST", "/api/v1/torrents/jobs/" + held_id + "/clear").status == 202);

        // A pin to a node that cannot run torrents is refused.
        const auto pinned = call(
            "POST", "/api/v1/torrents/jobs",
            R"({"magnet":"magnet:?xt=urn:btih:2234567890123456789012345678901234567890","node_id":")" +
                to_string(self) + R"("})");
        CHECK(pinned.status == 409);
        CHECK(api_body(pinned).find("error")->find("reason")->asString() ==
              "node_not_torrent_capable");
        CHECK(call("GET", "/api/v1/torrents/jobs/whatever").status == 404);
        CHECK(call("POST", "/api/v1/torrents/jobs/whatever/pause").status == 404);
        const auto ingests = call("GET", "/api/v1/ingest/jobs");
        REQUIRE(ingests.status == 200);
        const auto sources = api_body(ingests).find("sources")->asArray();
        REQUIRE(sources.size() == 1);
        CHECK(sources.front().find("local")->asBool());
        CHECK(sources.front().find("reachable")->asBool());
        // Search is core's own Torznab client, so it stays available.
        CHECK(call("GET", "/api/v1/torrents/search").status == 400); // missing q, not 503.
    }

    // A torrent service is published: this node is now the one capable node.
    auto torrents = std::make_shared<TableTorrentService>();
    registry.publish_torrent(torrents);

    // An add is a request in metadata; the capable node claims it, runs it
    // under the request's id, applies the operator's intent to it, and lets it
    // go when it is cleared.
    {
        const auto added =
            coordinator.add("magnet:?xt=urn:btih:8888888888888888888888888888888888888888&dn=Owned",
                            false, std::nullopt, std::nullopt);
        REQUIRE(added.status == 202);
        const auto id = added.request->id;
        CHECK(added.request->phase == TorrentPhase::awaiting_node);
        CHECK(!added.request->remove_after_ms); // the cluster default is off

        coordinator.pass_now();
        auto r = coordinator.request(id);
        REQUIRE(r.has_value());
        REQUIRE(r->claim.has_value());
        CHECK(r->claim->node_id == self);
        CHECK(r->claim->epoch == 1);
        CHECK(r->phase == TorrentPhase::downloading);
        REQUIRE(torrents->job(id).has_value()); // run under the request's id

        CHECK(coordinator.act(id, "pause").status == 202);
        coordinator.pass_now();
        CHECK(torrents->job(id)->state == TorrentJobState::paused);
        CHECK(coordinator.desired_applied(*coordinator.request(id), torrents->job(id)));
        CHECK(coordinator.act(id, "resume").status == 202);
        coordinator.pass_now();
        CHECK(torrents->job(id)->state != TorrentJobState::paused);

        CHECK(coordinator.act(id, "clear").status == 409); // still running
        CHECK(coordinator.act(id, "cancel").status == 202);
        coordinator.pass_now(); // stops it locally
        coordinator.pass_now(); // and records it
        CHECK(coordinator.request(id)->phase == TorrentPhase::cancelled);
        CHECK(coordinator.act(id, "clear").status == 202);
        coordinator.pass_now();
        CHECK(!coordinator.request(id).has_value());
        CHECK(!torrents->job(id).has_value());
    }

    // A local job no request holds becomes a request this node has claimed.
    // Removal after completion is off unless asked; with a delay of 0 the
    // owner removes the job and the request at its next pass.
    {
        TorrentJob done;
        done.id = "done-job";
        done.name = "Finished";
        done.info_hash = std::string(40, '9');
        done.source_uri = "magnet:?xt=urn:btih:" + done.info_hash;
        done.state = TorrentJobState::completed;
        done.created_unix_ms = 1;
        done.updated_unix_ms = 2;
        torrents->put(done);
        coordinator.pass_now();
        auto r = coordinator.request("done-job");
        REQUIRE(r.has_value());
        CHECK(r->phase == TorrentPhase::completed);
        CHECK(r->claim->node_id == self);
        coordinator.pass_now();
        CHECK(coordinator.request("done-job").has_value()); // no delay set: kept
        REQUIRE(coordinator.patch("done-job", std::optional<uint64_t>{0}, std::nullopt).status ==
                200);
        coordinator.pass_now();
        CHECK(!coordinator.request("done-job").has_value());
        CHECK(!torrents->job("done-job").has_value());
    }

    // A claim holds while its node is a member; past the lease another node
    // takes it at the next epoch. A node that finds its own claim superseded
    // stops and deletes its copy.
    {
        TorrentCoordinator impatient(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                     fixture.config().state_path, std::chrono::milliseconds(0));
        const auto gone = random_node_id(); // never a member
        TorrentRequest lapsed;
        lapsed.id = std::string(32, 'e');
        lapsed.info_hash = std::string(40, 'a');
        lapsed.source = "magnet:?xt=urn:btih:" + lapsed.info_hash;
        lapsed.created_unix_ms = 1;
        lapsed.claim = TorrentClaim{gone, 1, 1};
        lapsed.phase = TorrentPhase::downloading;
        lapsed.phase_epoch = 1;
        fixture.metadata().mutate_delta([&](MetadataSnapshot& snapshot, MetadataDelta& delta) {
            snapshot.torrent_requests[lapsed.id] = lapsed;
            delta.upsert_torrent_requests[lapsed.id] = lapsed;
        });

        // The default lease is ten minutes: an absent owner keeps its claim.
        coordinator.pass_now();
        coordinator.pass_now();
        CHECK(coordinator.request(lapsed.id)->claim->node_id == gone);
        CHECK(!torrents->job(lapsed.id).has_value());

        impatient.pass_now(); // notes the owner absent
        impatient.pass_now(); // lease (0 ms) elapsed: taken over
        auto r = impatient.request(lapsed.id);
        REQUIRE(r.has_value());
        CHECK(r->claim->node_id == self);
        CHECK(r->claim->epoch == 2);
        CHECK(r->phase_epoch == 2);
        REQUIRE(torrents->job(lapsed.id).has_value());

        // A pin holds while the node it names is known, and no longer once
        // that node is forgotten: then any node may take the request.
        StandInPeer known_peer(fixture.path(), fixture.keyfile(), "known-peer",
                               {.bootstrap = {{"127.0.0.1", fixture.config().port}}});
        known_peer.start();
        REQUIRE(wait_until([&] { return active_on(fixture.node(), known_peer.id()); }, 15s));
        const auto pinned_to = [&](char tag, const NodeId& node) {
            TorrentRequest pinned;
            pinned.id = std::string(32, tag);
            pinned.info_hash = std::string(40, tag);
            pinned.source = "magnet:?xt=urn:btih:" + pinned.info_hash;
            pinned.created_unix_ms = 2;
            pinned.phase = TorrentPhase::awaiting_node;
            pinned.pinned_node_id = node;
            fixture.metadata().mutate_delta([&](MetadataSnapshot& snapshot, MetadataDelta& delta) {
                snapshot.torrent_requests[pinned.id] = pinned;
                delta.upsert_torrent_requests[pinned.id] = pinned;
            });
            return pinned.id;
        };
        const auto held = pinned_to('b', known_peer.id());
        const auto freed = pinned_to('c', gone);
        impatient.pass_now();
        impatient.pass_now();
        CHECK(!impatient.request(held)->claim.has_value());
        REQUIRE(impatient.request(freed)->claim.has_value());
        CHECK(impatient.request(freed)->claim->node_id == self);

        // Another node's newer claim wins; this node lets its copy go.
        auto superseding = *r;
        superseding.claim = TorrentClaim{gone, 3, unix_ms()};
        superseding.phase_epoch = 3;
        superseding.progress_unix_ms = unix_ms() + 1;
        fixture.metadata().mutate_delta([&](MetadataSnapshot& snapshot, MetadataDelta& delta) {
            snapshot.torrent_requests[lapsed.id] = superseding;
            delta.upsert_torrent_requests[lapsed.id] = superseding;
        });
        coordinator.pass_now(); // no takeover, only the let-go
        CHECK(!torrents->job(lapsed.id).has_value());
        CHECK(coordinator.request(lapsed.id)->claim->node_id == gone);
    }
    registry.withdraw_torrent(torrents.get());
}

namespace {

// Defined with the torrent plugin's fixtures below.
void write_jobs_file(const std::filesystem::path& path, uint64_t version, Json::Array jobs);

// An owned import recorded as completed, its payload in staging. With
// `failed`, its second file failed to import.
Json::Object recorded_owned_import(const std::filesystem::path& staging, const std::string& id,
                                   bool failed) {
    const auto payload = staging / "torrents" / id;
    (void)write_host_file(payload / "Lantern Field 2019.mkv", pattern(4096, 3));
    (void)write_host_file(payload / "Quiet Harbour 2020.mkv", pattern(4096, 4));
    const auto file = [&](const std::string& name, bool completed, const std::string& code) {
        Json::Object out;
        out["source_path"] = (payload / name).string();
        out["destination_path"] = "/Movies/" + name;
        out["temporary_path"] = std::string();
        out["size"] = static_cast<uint64_t>(4096);
        out["copied"] = static_cast<uint64_t>(completed ? 4096 : 0);
        out["completed"] = completed;
        out["skipped"] = false;
        out["catalogue_candidate"] = true;
        if (!code.empty()) {
            out["error_code"] = code;
            out["error"] = "a file is already at the destination";
        }
        return Json(std::move(out));
    };
    Json::Object job;
    job["id"] = id;
    job["source_type"] = "torrent";
    job["source_ref"] = id;
    job["display_name"] = id;
    job["source_path"] = payload.string();
    job["source_owned"] = true;
    job["delete_source_on_clear"] = true;
    job["state"] = "completed";
    job["bytes_total"] = static_cast<uint64_t>(2 * 4096);
    job["bytes_completed"] = static_cast<uint64_t>(failed ? 4096 : 2 * 4096);
    job["files_total"] = static_cast<uint64_t>(2);
    job["files_completed"] = static_cast<uint64_t>(failed ? 1 : 2);
    job["files_failed"] = static_cast<uint64_t>(failed ? 1 : 0);
    job["created_unix_ms"] = static_cast<uint64_t>(1);
    job["updated_unix_ms"] = static_cast<uint64_t>(2);
    job["files"] =
        Json::Array{file("Lantern Field 2019.mkv", true, ""),
                    file("Quiet Harbour 2020.mkv", !failed, failed ? "destination_conflict" : "")};
    return job;
}

} // namespace

MACHA_TEST("hydration_catalogue", test_a_clear_asks_before_an_owned_source_goes_with_failed_files) {
    // Clearing an import whose owned source it would delete, with files that
    // never arrived, is refused naming them; the request then says keep or
    // delete. A torrent clear asks the same of its import and carries the
    // answer in its request to the node that owns it.
    TestNode fixture("clear-failed-files");
    fixture.prepare();
    const auto state_path = fixture.config().state_path;
    const auto staging = fixture.path() / "staging";
    {
        Json::Array ingests;
        for (const auto* id : {"kept", "deleted", "wire", "linked"})
            ingests.emplace_back(recorded_owned_import(staging, id, true));
        ingests.emplace_back(recorded_owned_import(staging, "clean", false));
        write_jobs_file(state_path / "ingest" / "jobs.json", 2, std::move(ingests));
    }
    fixture.start();
    const auto self = fixture.node().node_id();

    CatalogueHintQueue hints(state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = staging;
    ingest_config.delete_owned_source_on_clear = true;
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    TorrentConfig torrent_config;
    torrent_config.enabled = true;
    TorrentSearchManager search(torrent_config);
    SubsystemRegistry registry;
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   state_path);
    AcquisitionApi acquisition(ingest, registry, search, cluster_jobs, coordinator);
    const auto call = [&](std::string path, std::string body = {}) {
        HttpRequest request;
        request.method = "POST";
        request.path = std::move(path);
        request.body = Bytes(body.begin(), body.end());
        return acquisition.handle(request);
    };
    const auto payload = [&](const std::string& id) { return staging / "torrents" / id; };

    // As configured, the source would go with a file that never arrived.
    const auto refused = call("/api/v1/ingest/jobs/kept/clear");
    CHECK(refused.status == 409);
    const auto body = api_body(refused);
    CHECK(body.find("status")->asString() == "failed_files_present");
    CHECK(body.find("error")->find("code")->asString() == "failed_files_present");
    CHECK(!body.find("error")->find("message")->asString().empty());
    const auto& failed = body.find("failed_files")->asArray();
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].find("index")->asUInt64() == 1);
    CHECK(failed[0].find("error_code")->asString() == "destination_conflict");
    CHECK(failed[0].find("source_path")->asString().ends_with("Quiet Harbour 2020.mkv"));
    CHECK(!failed[0].find("error")->asString().empty());
    CHECK(ingest.job("kept").has_value());
    CHECK(std::filesystem::exists(payload("kept")));
    CHECK(call("/api/v1/ingest/jobs/kept/clear", R"({"source":"later"})").status == 400);
    CHECK(call("/api/v1/ingest/jobs/kept/clear", R"({"source":true})").status == 400);
    CHECK(call("/api/v1/ingest/jobs/missing/clear", R"({"source":"keep"})").status == 404);

    // Keep: the job goes and the source stays. Delete: both go.
    CHECK(call("/api/v1/ingest/jobs/kept/clear", R"({"source":"keep"})").status == 200);
    CHECK(!ingest.job("kept").has_value());
    CHECK(std::filesystem::exists(payload("kept")));
    CHECK(call("/api/v1/ingest/jobs/deleted/clear", R"({"source":"delete"})").status == 200);
    CHECK(!ingest.job("deleted").has_value());
    CHECK(!std::filesystem::exists(payload("deleted")));
    // Nothing failed: as configured, with no question.
    CHECK(call("/api/v1/ingest/jobs/clean/clear").status == 200);
    CHECK(!std::filesystem::exists(payload("clean")));

    // The cluster RPC carries the answer and the refusal.
    const auto rpc = [&](std::string request) {
        const auto reply = ingest.handle_job_action(
            std::span(reinterpret_cast<const uint8_t*>(request.data()), request.size()));
        return Json::parse(std::string(reply.begin(), reply.end()));
    };
    const auto asked = rpc(R"({"job_id":"wire","action":"clear"})");
    CHECK(!asked.find("changed")->asBool());
    const auto wired = parse_ingest_failed_files(*asked.find("failed_files"));
    REQUIRE(wired.size() == 1);
    CHECK(wired[0].index == 1);
    CHECK(wired[0].error_code == "destination_conflict");
    CHECK(parse_ingest_failed_files(Json(nullptr)).empty());
    CHECK(rpc(R"({"job_id":"wire","action":"clear","source":"keep"})").find("changed")->asBool());
    CHECK(std::filesystem::exists(payload("wire")));

    // A torrent's clear asks of its import before recording the clear.
    auto torrents = std::make_shared<TableTorrentService>();
    registry.publish_torrent(torrents);
    TorrentRequest linked;
    linked.id = std::string(32, 'd');
    linked.info_hash = std::string(40, 'd');
    linked.source = "magnet:?xt=urn:btih:" + linked.info_hash;
    linked.created_unix_ms = 1;
    linked.claim = TorrentClaim{self, 1, 1};
    linked.phase = TorrentPhase::completed;
    linked.phase_epoch = 1;
    linked.ingest_job_id = "linked";
    fixture.metadata().mutate_delta([&](MetadataSnapshot& snapshot, MetadataDelta& delta) {
        snapshot.torrent_requests[linked.id] = linked;
        delta.upsert_torrent_requests[linked.id] = linked;
    });
    TorrentJob job;
    job.id = linked.id;
    job.info_hash = linked.info_hash;
    job.source_uri = linked.source;
    job.state = TorrentJobState::completed;
    job.ingest_job_id = "linked";
    torrents->put(job);
    const auto torrent_clear = "/api/v1/torrents/jobs/" + linked.id + "/clear";
    const auto torrent_refused = call(torrent_clear);
    CHECK(torrent_refused.status == 409);
    CHECK(api_body(torrent_refused).find("failed_files")->asArray().size() == 1);
    CHECK(coordinator.request(linked.id).has_value());
    CHECK(call(torrent_clear, R"({"source":"maybe"})").status == 400);
    CHECK(call(torrent_clear, R"({"source":"keep"})").status == 202);
    CHECK(!coordinator.request(linked.id).has_value());
    coordinator.pass_now(); // the owner applies the clear with its answer
    CHECK(torrents->last_clear_source == ClearSource::keep);
    CHECK(!torrents->job(linked.id).has_value());
    registry.withdraw_torrent(torrents.get());
}

namespace {

// A node's metadata as it stands while the cluster's cannot be written: reads
// are the node's own, status says unwritable, and a commit is refused.
class UnwritableMetadata final : public MetadataView {
    MetadataView& inner_;

  public:
    explicit UnwritableMetadata(MetadataView& inner) : inner_(inner) {}

    std::optional<MetadataSnapshotView> current() const override {
        return inner_.current();
    }
    MetadataSnapshotView local() override {
        return inner_.local();
    }
    MetadataSnapshotView converged() override {
        return inner_.converged();
    }
    MetadataSnapshotView converged(const WorkContext& work) override {
        return inner_.converged(work);
    }
    uint64_t current_generation() const noexcept override {
        return inner_.current_generation();
    }
    uint64_t current_namespace_revision() const noexcept override {
        return inner_.current_namespace_revision();
    }
    MetadataRecord record() override {
        return inner_.record();
    }
    Page<std::pair<std::string, FsEntry>, std::string>
    entries(const MetadataSnapshotView& view, Cursor<std::string> from, Budget& budget) override {
        return inner_.entries(view, std::move(from), budget);
    }
    std::optional<MetadataSnapshotView> release_head() const override {
        return inner_.release_head();
    }
    MetadataClusterStatus status() const noexcept override {
        auto out = inner_.status();
        out.observed_unix_ms = std::max<uint64_t>(out.observed_unix_ms, 1);
        out.availability = MetadataAvailability::read_only;
        out.write_available = false;
        return out;
    }
    MetadataRecord mutate_delta(const std::function<void(MetadataSnapshot&, MetadataDelta&)>&,
                                size_t = 8, std::optional<MetadataMutationIdentity> = {}) override {
        throw std::runtime_error("cluster metadata is not writable");
    }
    bool resolve_conflict(const std::string&, std::string_view) override {
        throw std::runtime_error("cluster metadata is not writable");
    }
    uint64_t conflicts_superseded() const noexcept override {
        return inner_.conflicts_superseded();
    }
    uint64_t conflicts_resolved() const noexcept override {
        return inner_.conflicts_resolved();
    }
    MetadataMutationTiming mutation_timing() const noexcept override {
        return inner_.mutation_timing();
    }
    MetadataHeadStanding head_standing() const noexcept override {
        return inner_.head_standing();
    }
    std::optional<std::optional<ObjectId>>
    common_ancestor_catalogue_root(const Hash256& left, const Hash256& right) const override {
        return inner_.common_ancestor_catalogue_root(left, right);
    }
};

// A torrent_intent message's payload.
Bytes intent_payload(const std::string& id, std::string_view desired, uint64_t changed_unix_ms) {
    Json::Object body;
    body["job_id"] = id;
    body["desired"] = std::string(desired);
    body["changed_unix_ms"] = changed_unix_ms;
    const auto text = Json(std::move(body)).dump();
    return Bytes(text.begin(), text.end());
}

Json reply_json(const Bytes& reply) {
    return Json::parse(std::string(reply.begin(), reply.end()));
}

// The coordinator's intent journal, or none when it was never written.
std::optional<Json> read_intent_journal(const std::filesystem::path& state_path) {
    std::ifstream in(state_path / "torrent" / "intents.json", std::ios::binary);
    if (!in)
        return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return Json::parse(text.str());
}

// A request this cluster's metadata records as downloading on `owner`.
TorrentRequest claimed_request(char tag, const NodeId& owner) {
    TorrentRequest request;
    request.id = std::string(32, tag);
    request.info_hash = std::string(40, tag);
    request.source = "magnet:?xt=urn:btih:" + request.info_hash;
    request.created_unix_ms = 1;
    request.desired_changed_unix_ms = 1;
    request.claim = TorrentClaim{owner, 1, 1};
    request.phase = TorrentPhase::downloading;
    request.phase_epoch = 1;
    request.progress_unix_ms = 1;
    return request;
}

void record_request(MetadataView& metadata, const TorrentRequest& request) {
    metadata.mutate_delta([&](MetadataSnapshot& snapshot, MetadataDelta& delta) {
        snapshot.torrent_requests[request.id] = request;
        delta.upsert_torrent_requests[request.id] = request;
    });
}

} // namespace

MACHA_TEST("hydration_catalogue",
           test_an_owner_applies_an_intent_while_metadata_is_unwritable_and_journals_it) {
    // While metadata cannot be written, an action on a job this node owns is
    // applied to the local job at once and journalled, and the node's own
    // passes keep to the journal over the older metadata. An older intent
    // changes neither the journal nor the job, though an older cancel still
    // wins. One that names no job here, or that cannot be read, is refused
    // and journals nothing. After a restart the journal is read back, and the
    // first pass with metadata writable publishes it, keeps the job as it
    // asked, and empties the journal.
    TestNode fixture("torrent-intent-owner");
    fixture.prepare();
    fixture.start();
    const auto self = fixture.node().node_id();
    const auto state_path = fixture.config().state_path;

    CatalogueHintQueue hints(state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    SubsystemRegistry registry;
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    auto torrents = std::make_shared<TableTorrentService>();
    registry.publish_torrent(torrents);

    const auto owned = claimed_request('d', self);
    const auto& id = owned.id;
    record_request(fixture.metadata(), owned);
    (void)torrents->adopt(id, owned.source, false);
    REQUIRE(torrents->job(id)->state == TorrentJobState::downloading);

    uint64_t paused_at = 0;
    {
        UnwritableMetadata unwritable(fixture.metadata());
        TorrentCoordinator stranded(fixture.node(), unwritable, registry, cluster_jobs, state_path);

        // Applied here at once, shown as asked, journalled; metadata is untouched.
        const auto paused = stranded.act(id, "pause");
        REQUIRE(paused.status == 202);
        REQUIRE(paused.request.has_value());
        CHECK(paused.request->desired == TorrentDesired::paused);
        paused_at = paused.request->desired_changed_unix_ms;
        CHECK(paused_at > owned.desired_changed_unix_ms);
        CHECK(torrents->job(id)->state == TorrentJobState::paused);
        CHECK(stranded.request(id)->desired == TorrentDesired::active);
        {
            const auto journal = read_intent_journal(state_path);
            REQUIRE(journal.has_value());
            const auto* entry = journal->find(id);
            REQUIRE(entry != nullptr);
            CHECK(entry->find("desired")->asString() == "paused");
            CHECK(entry->find("changed_unix_ms")->asUInt64() == paused_at);
        }

        // The node's own pass follows the journal, not the older metadata.
        stranded.pass_now();
        CHECK(torrents->job(id)->state == TorrentJobState::paused);

        // An intent older than the journalled one changes neither.
        {
            const auto payload = intent_payload(id, "active", paused_at - 1);
            CHECK(reply_json(stranded.handle_intent(payload)).find("applied")->asBool());
        }
        CHECK(torrents->job(id)->state == TorrentJobState::paused);
        CHECK(read_intent_journal(state_path)->find(id)->find("desired")->asString() == "paused");
        stranded.pass_now();
        CHECK(torrents->job(id)->state == TorrentJobState::paused);

        // Refused: no such job here, a desired state that is not one, a
        // payload missing its time, and one that is not JSON.
        const auto before = read_intent_journal(state_path)->dump();
        const auto bytes_of = [](std::string_view text) { return Bytes(text.begin(), text.end()); };
        for (const auto& payload :
             {intent_payload("no-such-job", "paused", paused_at + 1),
              intent_payload(id, "stopped", paused_at + 1),
              bytes_of(R"({"job_id":")" + id + R"(","desired":"paused"})"), bytes_of("not json")}) {
            const auto reply = reply_json(stranded.handle_intent(payload));
            CHECK(!reply.find("applied")->asBool());
        }
        CHECK(read_intent_journal(state_path)->dump() == before);
        CHECK(torrents->job(id)->state == TorrentJobState::paused);
    }

    // Restarted with metadata writable: the journal is read back and published.
    TorrentCoordinator restarted(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                 state_path);
    REQUIRE(restarted.request(id)->desired == TorrentDesired::active);
    restarted.pass_now();
    {
        const auto published = restarted.request(id);
        REQUIRE(published.has_value());
        CHECK(published->desired == TorrentDesired::paused);
        CHECK(published->desired_changed_unix_ms == paused_at);
        CHECK(published->desired_changed_by == self);
    }
    CHECK(read_intent_journal(state_path)->asObject().empty());
    // The publishing pass keeps the job as the intent asked.
    CHECK(torrents->job(id)->state == TorrentJobState::paused);
    restarted.pass_now();
    CHECK(torrents->job(id)->state == TorrentJobState::paused);

    // A cancel older than the journalled pause still replaces it: cancel is
    // final. Published, the request ends cancelled.
    {
        const auto newer = unix_ms() + 60'000;
        const auto pause = intent_payload(id, "paused", newer);
        REQUIRE(reply_json(restarted.handle_intent(pause)).find("applied")->asBool());
        const auto cancel = intent_payload(id, "cancelled", 2);
        REQUIRE(reply_json(restarted.handle_intent(cancel)).find("applied")->asBool());
    }
    CHECK(torrents->job(id)->state == TorrentJobState::cancelled);
    {
        const auto journal = read_intent_journal(state_path);
        REQUIRE(journal.has_value());
        CHECK(journal->find(id)->find("desired")->asString() == "cancelled");
        CHECK(journal->find(id)->find("changed_unix_ms")->asUInt64() == 2);
    }
    restarted.pass_now();
    {
        const auto cancelled = restarted.request(id);
        REQUIRE(cancelled.has_value());
        CHECK(cancelled->desired == TorrentDesired::cancelled);
        CHECK(cancelled->phase == TorrentPhase::cancelled);
    }
    CHECK(read_intent_journal(state_path)->asObject().empty());
    registry.withdraw_torrent(torrents.get());
}

MACHA_TEST("hydration_catalogue",
           test_an_intent_for_another_nodes_job_goes_to_its_owner_and_a_peer_resolves_a_torrent) {
    // While metadata cannot be written, an action on a job another node owns
    // is sent to that owner as a torrent_intent and answered as the owner
    // took it; this node journals nothing. An owner that refuses, or that is
    // not a member, is unreachable; an unclaimed job has no one to apply it.
    // A search result's .torrent, with no torrent service here, is resolved by
    // a torrent-capable peer, and the add records what the peer read; the
    // peer's error is the refusal's message when it cannot.
    TestNode fixture("torrent-intent-remote");
    fixture.prepare();
    fixture.start();
    const auto state_path = fixture.config().state_path;

    CatalogueHintQueue hints(state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    SubsystemRegistry registry; // no torrent service on this node
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);

    const std::string resolved_hash(40, '7');
    std::mutex peer_mutex;
    std::vector<Json> intents_seen;
    std::vector<Json> actions_seen;
    bool apply_intents = true;
    bool resolve_torrents = true;
    StandInPeer owner(fixture.path(), fixture.keyfile(), "torrent-owner",
                      {.bootstrap = {{"127.0.0.1", fixture.config().port}}});
    const auto json_message = [](MessageType type, Json body) {
        const auto text = body.dump();
        return RpcMessage{type, Bytes(text.begin(), text.end())};
    };
    owner.routes.bind(
        MessageType::get_torrent_jobs, [&](const NodeInfo&, FrameType, const RpcMessage&) {
            Json::Object node;
            node["accepting"] = true;
            Json::Object body;
            body["jobs"] = Json::Array{};
            body["node"] = std::move(node);
            return json_message(MessageType::torrent_jobs_reply, Json(std::move(body)));
        });
    owner.routes.bind(
        MessageType::torrent_intent, [&](const NodeInfo&, FrameType, const RpcMessage& request) {
            std::lock_guard lock(peer_mutex);
            intents_seen.push_back(reply_json(request.payload));
            Json::Object body;
            body["applied"] = apply_intents;
            return json_message(MessageType::torrent_intent_reply, Json(std::move(body)));
        });
    const auto resolve_answer = [&] {
        Json::Object body;
        body["resolved"] = resolve_torrents;
        if (resolve_torrents) {
            body["magnet"] = "magnet:?xt=urn:btih:" + resolved_hash + "&dn=Resolved";
            body["name"] = std::string("Resolved Film");
        } else {
            body["error"] = std::string("the indexer refused the download");
        }
        return Json(std::move(body));
    };
    owner.routes.bind(MessageType::torrent_job_action, [&](const NodeInfo&, FrameType,
                                                           const RpcMessage& request) {
        std::lock_guard lock(peer_mutex);
        actions_seen.push_back(reply_json(request.payload));
        return json_message(MessageType::torrent_job_action_reply, resolve_answer());
    });
    owner.start();
    REQUIRE(wait_until([&] { return active_on(fixture.node(), owner.id()); }, 15s));
    const auto intents_count = [&] {
        std::lock_guard lock(peer_mutex);
        return intents_seen.size();
    };

    // The owner's intent travels to it.
    {
        UnwritableMetadata unwritable(fixture.metadata());
        TorrentCoordinator coordinator(fixture.node(), unwritable, registry, cluster_jobs,
                                       state_path);
        const auto remote = claimed_request('a', owner.id());
        const auto gone = claimed_request('b', random_node_id()); // never a member
        auto unclaimed = claimed_request('c', owner.id());
        unclaimed.claim.reset();
        unclaimed.phase = TorrentPhase::awaiting_node;
        unclaimed.phase_epoch = 0;
        record_request(fixture.metadata(), remote);
        record_request(fixture.metadata(), gone);
        record_request(fixture.metadata(), unclaimed);

        const auto paused = coordinator.act(remote.id, "pause");
        REQUIRE(paused.status == 202);
        REQUIRE(paused.request.has_value());
        CHECK(paused.request->desired == TorrentDesired::paused);
        {
            std::lock_guard lock(peer_mutex);
            REQUIRE(intents_seen.size() == 1);
            const auto& sent = intents_seen.front();
            CHECK(sent.find("job_id")->asString() == remote.id);
            CHECK(sent.find("desired")->asString() == "paused");
            CHECK(sent.find("changed_unix_ms")->asUInt64() ==
                  paused.request->desired_changed_unix_ms);
        }
        CHECK(coordinator.request(remote.id)->desired == TorrentDesired::active);
        CHECK(!read_intent_journal(state_path).has_value());

        // The owner does not take it.
        {
            std::lock_guard lock(peer_mutex);
            apply_intents = false;
        }
        const auto refused = coordinator.act(remote.id, "cancel");
        CHECK(refused.status == 503);
        CHECK(refused.code == "node_unreachable");
        CHECK(intents_count() == 2);

        // An owner that is not a member is not called.
        const auto absent = coordinator.act(gone.id, "pause");
        CHECK(absent.status == 503);
        CHECK(absent.code == "node_unreachable");
        CHECK(intents_count() == 2);

        // Nobody holds an unclaimed job, so nothing can apply the action.
        const auto nobody = coordinator.act(unclaimed.id, "cancel");
        CHECK(nobody.status == 503);
        CHECK(nobody.code == "metadata_unavailable");
        CHECK(intents_count() == 2);
        CHECK(!read_intent_journal(state_path).has_value());
    }

    // A search result's .torrent is resolved by the capable peer.
    cluster_jobs.refresh_now();
    {
        const auto nodes = cluster_jobs.torrent_nodes();
        REQUIRE(nodes.size() == 1);
        CHECK(nodes.front().node_id == owner.id());
        CHECK(nodes.front().reachable);
        CHECK(!nodes.front().local);
    }
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   state_path);
    const std::string torrent_url = "https://indexer.example.net/download/7.torrent";
    {
        const auto added = coordinator.add(torrent_url, true, std::nullopt, std::nullopt);
        REQUIRE(added.status == 202);
        REQUIRE(added.request.has_value());
        CHECK(added.request->info_hash == resolved_hash);
        CHECK(added.request->name == "Resolved Film");
        CHECK(added.request->source.starts_with("magnet:?xt=urn"));
        CHECK(coordinator.request(added.request->id).has_value());
        std::lock_guard lock(peer_mutex);
        REQUIRE(actions_seen.size() == 1);
        const auto& asked = actions_seen.front();
        CHECK(asked.find("action")->asString() == "resolve");
        CHECK(asked.find("uri")->asString() == torrent_url);
        CHECK(asked.find("search_result")->asBool());
    }
    {
        std::lock_guard lock(peer_mutex);
        resolve_torrents = false;
    }
    {
        const auto refused = coordinator.add("https://indexer.example.net/download/8.torrent", true,
                                             std::nullopt, std::nullopt);
        CHECK(refused.status == 409);
        CHECK(refused.code == "placement_failed");
        CHECK(refused.reason == "add_failed");
        CHECK(refused.message == "the indexer refused the download");
        CHECK(coordinator.requests().size() == 4); // the three above and the resolved add
    }
}

// Only meaningful in a build that produced the plugin: without libtorrent
// there is no download engine to load, and the capability is absent by
// design rather than differently compiled.
#ifdef MACHA_TEST_TORRENT_PLUGIN
MACHA_FAST_TEST("hydration_catalogue", test_a_torrent_job_is_saved_only_when_its_record_changes) {
    // The manager's tick compares each job before and after: nothing changed
    // is no write; moving transfer counters alone are saved on an interval;
    // anything else in the persisted record is saved at once.
    TorrentJob job;
    job.id = "job";
    job.name = "Film";
    job.state = TorrentJobState::downloading;
    job.bytes_total = 1000;
    job.bytes_completed = 100;
    job.updated_unix_ms = 1;

    auto same = job;
    same.updated_unix_ms = 2;  // the timestamp is not the record
    same.download_rate = 5000; // nor are the live counters
    same.peers = 12;
    same.eta_seconds = 60;
    CHECK(torrent_job_change(job, same) == TorrentJobChange::none);

    auto progressed = job;
    progressed.bytes_completed = 200;
    CHECK(torrent_job_change(job, progressed) == TorrentJobChange::progress);
    auto uploaded = job;
    uploaded.uploaded_total = 10;
    CHECK(torrent_job_change(job, uploaded) == TorrentJobChange::progress);

    auto state = progressed;
    state.state = TorrentJobState::downloaded;
    CHECK(torrent_job_change(job, state) == TorrentJobChange::record);
    auto failed = job;
    failed.error_code = "torrent_error";
    CHECK(torrent_job_change(job, failed) == TorrentJobChange::record);
    auto catalogued = job;
    catalogued.catalogue_catalogued = 1;
    CHECK(torrent_job_change(job, catalogued) == TorrentJobChange::record);
}

namespace {
uint64_t torrent_thread_faults() {
    for (const auto& status : supervised_thread_statuses())
        if (status.name == "torrent")
            return status.faults;
    return 0;
}

size_t torrent_thread_running() {
    for (const auto& status : supervised_thread_statuses())
        if (status.name == "torrent")
            return status.running;
    return 0;
}

Json::Object recorded_torrent(const std::filesystem::path& staging, const std::string& id,
                              const std::string& hash, const std::string& state,
                              uint64_t created = 1) {
    const auto payload = staging / "torrents" / id;
    std::filesystem::create_directories(payload);
    Json::Object job;
    job["id"] = id;
    job["name"] = id;
    job["source_uri"] = "magnet:?xt=urn:btih:" + hash;
    job["info_hash"] = hash;
    job["save_path"] = payload.string();
    job["state"] = state;
    job["created_unix_ms"] = created;
    job["updated_unix_ms"] = created + 1;
    job["error"] = "";
    return job;
}

// A failed torrent job with the failed ingest it handed its payload to.
void record_failed_import(Json::Array& torrents, Json::Array& ingests,
                          const std::filesystem::path& staging, const std::string& torrent_id,
                          const std::string& ingest_id, const std::string& hash) {
    auto torrent = recorded_torrent(staging, torrent_id, hash, "failed");
    torrent["bytes_total"] = static_cast<uint64_t>(1234);
    torrent["bytes_completed"] = static_cast<uint64_t>(1234);
    torrent["ingest_job_id"] = ingest_id;
    torrent["error"] = "ingest failed: metadata quorum unavailable";
    torrents.emplace_back(std::move(torrent));

    Json::Object ingest;
    ingest["id"] = ingest_id;
    ingest["source_type"] = "torrent";
    ingest["source_ref"] = torrent_id;
    ingest["display_name"] = torrent_id;
    ingest["source_path"] = (staging / "torrents" / torrent_id).string();
    ingest["source_owned"] = true;
    ingest["delete_source_on_clear"] = true;
    ingest["state"] = "failed";
    ingest["bytes_total"] = static_cast<uint64_t>(1234);
    ingest["bytes_completed"] = static_cast<uint64_t>(1234);
    ingest["files_total"] = static_cast<uint64_t>(1);
    ingest["files_completed"] = static_cast<uint64_t>(1);
    ingest["created_unix_ms"] = static_cast<uint64_t>(1);
    ingest["updated_unix_ms"] = static_cast<uint64_t>(2);
    ingest["error"] = "metadata quorum unavailable";
    ingest["files"] = Json::Array{};
    ingests.emplace_back(std::move(ingest));
}

void write_jobs_file(const std::filesystem::path& path, uint64_t version, Json::Array jobs) {
    std::filesystem::create_directories(path.parent_path());
    Json::Object root;
    root["version"] = version;
    root["jobs"] = std::move(jobs);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.good());
    out << Json(std::move(root)).dump();
    REQUIRE(out.good());
}
} // namespace

// Integrated: the real libmacha-torrent module, loaded as SubsystemSupervisor
// loads it, restoring jobs.json into a libtorrent session.
MACHA_TEST("hydration_catalogue",
           test_the_torrent_plugin_restores_its_jobs_and_runs_them_through_the_engine) {
    const std::string duplicated(40, '5');
    TestNode fixture("torrent-plugin");
    fixture.prepare();
    const auto state_path = fixture.config().state_path;
    const auto staging_path = fixture.path() / "staging";
    {
        Json::Array torrents;
        Json::Array ingests;
        // Saved without an info_hash: backfilled from its magnet on load.
        auto done =
            recorded_torrent(staging_path, "torrent-done", std::string(40, '3'), "completed");
        done.erase("info_hash");
        torrents.emplace_back(std::move(done));
        record_failed_import(torrents, ingests, staging_path, "torrent-retry", "ingest-retry",
                             std::string(40, '1'));
        record_failed_import(torrents, ingests, staging_path, "torrent-follow", "ingest-follow",
                             std::string(40, 'f'));
        torrents.emplace_back(
            recorded_torrent(staging_path, "torrent-pause", std::string(40, '2'), "queued"));
        // Two jobs recorded for one torrent, the later one listed first.
        torrents.emplace_back(
            recorded_torrent(staging_path, "dup-second", duplicated, "queued", 20));
        torrents.emplace_back(
            recorded_torrent(staging_path, "dup-first", duplicated, "queued", 10));
        write_jobs_file(state_path / "torrent" / "jobs.json", 1, std::move(torrents));
        write_jobs_file(state_path / "ingest" / "jobs.json", 2, std::move(ingests));
    }
    fixture.start();
    const auto self = fixture.node().node_id();

    CatalogueHintQueue hints(state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = staging_path;
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    TorrentConfig torrent_config;
    torrent_config.enabled = true;
    torrent_config.dht = false;
    torrent_config.pex = false;
    torrent_config.lsd = false;
    // The Subsystem is driven directly, not through a SubsystemSupervisor,
    // which would start the polling worker at once: the first steps act on
    // state restored from jobs.json before it runs.
    Config plugin_config = fixture.node().config();
    plugin_config.torrent = torrent_config;
    plugin_config.state_path = state_path;
    SubsystemRegistry registry;
    SubsystemContext context;
    context.config = &plugin_config;
    context.node = &fixture.node();
    context.retained_memory = &fixture.node().resources.memory;
    context.routes = &fixture.node().routes;
    context.local_state = &fixture.node().local_state();
    context.ingest = &ingest;
    context.registry = &registry;
    // The manager's periodic passes run on stepped time.
    SteppedTime time;
    context.time = &time;
    LoadedTorrentPlugin plugin(context);
    struct StopPlugin {
        LoadedTorrentPlugin& plugin;
        ~StopPlugin() {
            plugin.subsystem().stop();
        }
    } stop_plugin{plugin};
    const auto torrents_owner = registry.torrent();
    REQUIRE(torrents_owner);
    auto& torrents = *torrents_owner;
    TorrentSearchManager search(torrent_config);
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   state_path);
    AcquisitionApi acquisition(ingest, registry, search, cluster_jobs, coordinator);
    const auto post = [&](const std::string& path) {
        HttpRequest request;
        request.method = "POST";
        request.path = path;
        return acquisition.handle(request);
    };

    REQUIRE(torrents.job("torrent-done").has_value());
    CHECK(torrents.job("torrent-done")->info_hash == std::string(40, '3'));
    REQUIRE(ingest.job("ingest-retry").has_value());
    CHECK(ingest.job("ingest-retry")->state == IngestJobState::failed);

    // An explicit pause is the operator's intent, recorded before the worker runs.
    REQUIRE(torrents.pause("torrent-pause"));
    CHECK(torrents.job("torrent-pause")->state == TorrentJobState::paused);

    // The restored jobs become cluster requests this node has already
    // claimed, on the coordinator's first pass. Retrying the failed one
    // through the API requeues its ingest and the torrent mirrors it.
    coordinator.pass_now();
    REQUIRE(coordinator.request("torrent-retry").has_value());
    CHECK(coordinator.request("torrent-retry")->phase == TorrentPhase::failed);
    CHECK(coordinator.request("torrent-retry")->claim->node_id == self);
    const auto retried = post("/api/v1/torrents/jobs/torrent-retry/retry");
    REQUIRE(retried.status == 202);
    CHECK(api_body(retried).find("state")->asString() == "importing");
    CHECK(!torrents.retry("torrent-retry"));
    const auto retried_ingest = ingest.job("ingest-retry");
    const auto retried_torrent = torrents.job("torrent-retry");
    REQUIRE(retried_ingest.has_value());
    REQUIRE(retried_torrent.has_value());
    CHECK(retried_ingest->state == IngestJobState::queued);
    CHECK(retried_ingest->error.empty());
    CHECK(retried_torrent->state == TorrentJobState::importing);
    CHECK(retried_torrent->error.empty());
    REQUIRE(retried_torrent->ingest_job_id.has_value());
    CHECK(*retried_torrent->ingest_job_id == "ingest-retry");

    const auto faults_before = torrent_thread_faults();
    plugin.subsystem().start();

    // Two jobs recorded for one torrent restore as one: the later fails with
    // duplicate_torrent and holds nothing.
    const auto second = torrents.job("dup-second");
    REQUIRE(second.has_value());
    CHECK(second->state == TorrentJobState::failed);
    CHECK(second->error_code == "duplicate_torrent");
    CHECK(second->error.find("dup-first") != std::string::npos);
    REQUIRE(torrents.job("dup-first").has_value());
    CHECK(torrents.job("dup-first")->state != TorrentJobState::failed);

    // A request claimed here runs in the engine under the request's id and
    // follows the operator's intent.
    {
        const auto added =
            coordinator.add("magnet:?xt=urn:btih:8888888888888888888888888888888888888888&dn=Owned",
                            false, std::nullopt, std::nullopt);
        REQUIRE(added.status == 202);
        const auto id = added.request->id;
        coordinator.pass_now();
        REQUIRE(torrents.job(id).has_value());
        CHECK(coordinator.request(id)->phase == TorrentPhase::downloading);
        CHECK(coordinator.act(id, "pause").status == 202);
        coordinator.pass_now();
        CHECK(torrents.job(id)->state == TorrentJobState::paused);
        CHECK(coordinator.desired_applied(*coordinator.request(id), torrents.job(id)));
        CHECK(coordinator.act(id, "resume").status == 202);
        coordinator.pass_now();
        CHECK(torrents.job(id)->state != TorrentJobState::paused);
        CHECK(coordinator.act(id, "cancel").status == 202);
        coordinator.pass_now();
        coordinator.pass_now();
        CHECK(coordinator.request(id)->phase == TorrentPhase::cancelled);
        CHECK(coordinator.act(id, "clear").status == 202);
        coordinator.pass_now();
        CHECK(!torrents.job(id).has_value());
    }

    // A search result may be a provider's .torrent URL; a plain placement
    // requires a magnet.
    const std::string url = "https://127.0.0.1:1/result.torrent";
    const auto as_magnet = torrents.place(url, false);
    CHECK(!as_magnet.placed);
    CHECK(as_magnet.error.find("requires a magnet") != std::string::npos);
    const auto as_result = torrents.place(url, true);
    CHECK(!as_result.placed);
    CHECK(as_result.error.find("requires a magnet") == std::string::npos);

    // libtorrent keys a torrent by its info hash, so one job holds it: a second
    // add is refused with the holder's id, whatever the holder's state, until
    // it is cleared and nothing of it is left in the session.
    {
        const std::string magnet =
            "magnet:?xt=urn:btih:4444444444444444444444444444444444444444&dn=Twice";
        const auto first = torrents.place(magnet, false);
        REQUIRE(first.placed);
        const auto again = torrents.place(magnet, false);
        CHECK(!again.placed);
        CHECK(again.reason == "torrent_already_added");
        CHECK(again.job_id == first.job_id);
        CHECK(again.node_id == self);
        size_t holding = 0;
        for (const auto& job : torrents.jobs())
            if (job.info_hash == "4444444444444444444444444444444444444444")
                ++holding;
        CHECK(holding == 1);
        REQUIRE(torrents.cancel(first.job_id));
        CHECK(torrents.place(magnet, false).reason == "torrent_already_added");
        REQUIRE(torrents.clear(first.job_id, ClearSource::as_configured));
        const auto replaced = torrents.place(magnet, false);
        CHECK(replaced.placed);
        CHECK(replaced.job_id != first.job_id);
    }

    // Cancelling the job that holds the duplicated torrent must not fault the
    // worker's next held-pieces pass, ten seconds on: step past it and let two
    // more worker iterations begin, so one whole pass has run since the cancel.
    REQUIRE(torrents.cancel("dup-first"));
    const auto reads = time.reads();
    time.advance(11s);
    REQUIRE(wait_until([&] { return time.reads() >= reads + 4; }, 10s));
    CHECK(torrent_thread_faults() == faults_before);
    for (const auto& job : torrents.jobs())
        CHECK(job.error_code != "torrent_fault");
    // The worker is still inside its loop, and a new job is still taken.
    CHECK(torrent_thread_running() == 1);
    const auto fresh = torrents.place(
        "magnet:?xt=urn:btih:6666666666666666666666666666666666666666&dn=After", false);
    REQUIRE(fresh.placed);
    CHECK(torrents.job(fresh.job_id).has_value());
    // The worker has sampled the restored handles by now: the explicit pause
    // stays authoritative whatever libtorrent reports, and a failed torrent
    // whose ingest failed too is not brought back by itself.
    CHECK(torrents.job("torrent-pause")->state == TorrentJobState::paused);
    CHECK(torrents.job("torrent-follow")->state == TorrentJobState::failed);

    // Resumed through the ingest's own route, the ingest is queued (its workers
    // are not running here) and the torrent follows it back, failure cleared.
    REQUIRE(post("/api/v1/ingest/jobs/ingest-follow/resume").status == 200);
    REQUIRE(wait_until(
        [&] { return torrents.job("torrent-follow")->state == TorrentJobState::importing; }, 5s));
    CHECK(torrents.job("torrent-follow")->error.empty());
    CHECK(torrents.job("torrent-follow")->error_code.empty());
}
#endif // MACHA_TEST_TORRENT_PLUGIN

namespace {

// Builds `count` single-file import roots under `base` and returns them; file
// `i` is "Concurrent Movie <i> 2024.mkv".
std::vector<std::filesystem::path> make_import_roots(const std::filesystem::path& base,
                                                     size_t count, size_t file_bytes) {
    std::vector<std::filesystem::path> roots;
    for (size_t i = 0; i < count; ++i) {
        auto root = base / ("concurrent-import-" + std::to_string(i));
        (void)write_host_file(root / ("Concurrent Movie " + std::to_string(i) + " 2024.mkv"),
                              pattern(file_bytes));
        roots.push_back(root);
    }
    return roots;
}

// True once every listed job has copied all of its planned files. Deliberately
// checks copy progress rather than the terminal state, so the assertion does
// not depend on how the catalogue is configured for the fixture.
bool all_imports_copied(const IngestManager& ingest, const std::vector<std::string>& ids) {
    for (const auto& id : ids) {
        auto job = ingest.job(id);
        if (!job || job->files_total == 0 || job->files_completed != job->files_total)
            return false;
    }
    return true;
}

// A source root holding one file whose bytes are `bytes`, and an extent
// journal beside it recording the extents a torrent's disk backend would
// have published. When `store_them` is false the journal names objects that
// were never stored.
struct PublishedSource {
    std::filesystem::path root;
    std::string name;
    std::vector<ObjectId> ids;
};

PublishedSource make_published_source(const std::filesystem::path& root, uint64_t extent_size,
                                      FileSystem& fs, const Bytes& bytes, bool store_them) {
    PublishedSource out;
    out.root = root;
    out.name = "Published Movie 2024.mkv";
    (void)write_host_file(out.root / out.name, bytes);
    TorrentExtentJournal journal(out.root);
    for (uint64_t offset = 0; offset < bytes.size(); offset += extent_size) {
        const auto length = std::min<uint64_t>(extent_size, bytes.size() - offset);
        const std::span<const uint8_t> slice(bytes.data() + offset, static_cast<size_t>(length));
        ObjectId id;
        if (store_them) {
            id = object_id(slice);
            dagda::store::WriteOptions options;
            options.ack_level = dagda::store::Durability::persisted;
            REQUIRE(fs.context().objects().write(id, slice, options).holders() > 0);
        } else {
            // A different object of the same length, never stored.
            Bytes other(slice.begin(), slice.end());
            other[0] ^= 0xff;
            id = object_id(other);
        }
        journal.append(out.name, bytes.size(), {offset, length, id});
        out.ids.push_back(id);
    }
    return out;
}

Bytes read_whole(FileSystem& fs, const std::string& path, uint64_t size) {
    Bytes out(static_cast<size_t>(size));
    auto reader = fs.open_read(path);
    size_t done = 0;
    while (done < out.size()) {
        const auto got =
            reader->read(done, std::span<uint8_t>(out.data() + done, out.size() - done));
        if (!got)
            break;
        done += got;
    }
    out.resize(done);
    return out;
}

bool absent(FileSystem& fs, const std::string& path) {
    try {
        (void)fs.getattr(path);
        return false;
    } catch (const FsError& error) {
        return error.code() == ENOENT;
    }
}

// Holds chosen metadata commits before they are published, on the committing
// thread: a commit naming a path that contains a held name blocks until
// release_all(), after `skip` earlier such commits have passed. With it a test
// stops an ingest worker at a known point in a copy.
class CommitGate {
    struct Hold {
        std::string name;
        size_t skip{};
        // Only a path ending in the name: a file's final name, not its partial.
        bool ending{};
    };
    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<Hold> holds_;
    size_t held_{};
    bool fail_{};

  public:
    // The next held commit fails once released.
    void fail_on_release() {
        std::lock_guard lock(mutex_);
        fail_ = true;
    }

    void hold(std::string name, size_t skip = 0) {
        std::lock_guard lock(mutex_);
        holds_.push_back({std::move(name), skip});
    }

    void hold_ending(std::string name) {
        std::lock_guard lock(mutex_);
        holds_.push_back({std::move(name), 0, true});
    }

    void release_all() {
        std::lock_guard lock(mutex_);
        holds_.clear();
        cv_.notify_all();
    }

    size_t held() {
        std::lock_guard lock(mutex_);
        return held_;
    }

    void operator()(const MetadataPublicationContext& context) {
        if (!context.delta)
            return;
        std::vector<std::string_view> paths;
        for (const auto& [path, _] : context.delta->upsert_entries)
            paths.push_back(path);
        for (const auto& [path, _] : context.delta->append_entries)
            paths.push_back(path);
        std::unique_lock lock(mutex_);
        bool block = false;
        for (auto& hold : holds_) {
            const bool named = std::any_of(paths.begin(), paths.end(), [&](std::string_view path) {
                return hold.ending ? path.ends_with(hold.name)
                                   : path.find(hold.name) != std::string_view::npos;
            });
            if (!named)
                continue;
            if (hold.skip)
                --hold.skip;
            else
                block = true;
        }
        if (!block)
            return;
        ++held_;
        cv_.wait(lock, [&] { return holds_.empty(); });
        --held_;
        if (std::exchange(fail_, false))
            throw std::runtime_error("injected commit failure");
    }
};

} // namespace

MACHA_TEST("hydration_catalogue", test_ingest_plans_destinations_and_imports_files) {
    // IngestManager against one node's filesystem and hint queue: catalogue
    // feedback completes a job and clearing it removes only what was imported;
    // two same-named files of one job get distinct destinations; a torrent's
    // published extents are committed without copying, exactly as journalled;
    // destinations fold case onto existing folders.
    CatalogueNode node("ingest");
    auto& fs = node.filesystem();
    node.mkdir("/Movies");
    node.mkdir("/Movies/The Lunarian (2015)");
    fs.create_file("/Movies/The Lunarian (2015)/The.Lunarian.2015.EXTENDED.1080p.mkv", 0644,
                   getuid(), getgid());

    const auto external = node.path() / "external-import";
    const auto media = write_host_file(external / "Queue Test Movie 2024.mkv", pattern(512 * 1024));
    const auto unrelated = external / "do-not-delete.txt";
    {
        std::ofstream out(unrelated);
        out << "external source material not selected for ingest\n";
    }
    const auto rome = node.path() / "rome";
    const auto first_menu = pattern(64 * 1024 + 11, 3);
    const auto second_menu = pattern(96 * 1024 + 7, 4);
    (void)write_host_file(rome / "Season 1/Extras" / "Menu Art.mkv", first_menu);
    (void)write_host_file(rome / "Season 2/Extras" / "Menu Art.mkv", second_menu);
    const auto published_bytes = pattern(2 * node.config().extent_size + 1000, 5);
    const auto published = make_published_source(
        node.path() / "published-import", node.config().extent_size, fs, published_bytes, true);
    const auto martian = node.path() / "martian";
    (void)write_host_file(martian / "the.lunarian.2015.extended.720p.bluray.x264-nezu.mkv",
                          pattern(64 * 1024 + 5, 5));
    (void)write_host_file(martian / "the.lunarian.2015.extended.1080p.mkv",
                          pattern(64 * 1024 + 6, 6));

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {external, rome, published.root, martian};
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    config.delete_external_source_on_clear = true;
    IngestManager ingest(node.node(), fs, node.hints(), config);
    ingest.start();

    // Copied, the job waits on the catalogue; the hint's outcome completes it.
    {
        const auto revision = node.hints().revision();
        const auto id = ingest.submit_path(external);
        REQUIRE(wait_until(
            [&] {
                auto job = ingest.job(id);
                return job && job->state == IngestJobState::cataloguing;
            },
            10s));
        // Each file's hint is submitted once, as it lands; the job's end submits none again.
        CHECK(node.hints().revision() == revision + 1);
        const auto summary = node.hints().summary("ingest", id);
        REQUIRE(summary.total == 1);
        REQUIRE(summary.pending == 1);
        auto hint = node.hints().claim_next();
        REQUIRE(hint.has_value());
        CHECK(hint->origins.size() == 1);
        node.hints().mark_catalogued(hint->id, "movies", "macha:test-ingest-media",
                                     {"test:movie:queue"}, "synthetic match");
        REQUIRE(wait_until(
            [&] {
                auto job = ingest.job(id);
                return job && job->state == IngestJobState::completed;
            },
            5s));
        const auto completed = ingest.job(id);
        REQUIRE(completed.has_value());
        CHECK(completed->catalogue_total == 1);
        CHECK(completed->catalogue_pending == 0);
        CHECK(completed->catalogue_catalogued == 1);
        CHECK(completed->catalogue_no_match == 0);
        CHECK(completed->catalogue_failed == 0);

        // Clearing deletes the imported source file and nothing beside it.
        REQUIRE(ingest.clear(id));
        CHECK(!ingest.job(id).has_value());
        CHECK(!std::filesystem::exists(media));
        CHECK(std::filesystem::exists(unrelated));
        CHECK(std::filesystem::exists(external));
        CHECK(node.hints().summary("ingest", id).total == 0);
    }

    const auto rome_id = ingest.submit_path(rome);
    const auto published_id = ingest.submit_path(published.root);
    const auto martian_id = ingest.submit_path(martian);
    REQUIRE(wait_until(
        [&] { return all_imports_copied(ingest, {rome_id, published_id, martian_id}); }, 60s));

    {
        // Two same-named files, neither yet in the filesystem.
        const auto job = ingest.job(rome_id);
        REQUIRE(job.has_value());
        REQUIRE(job->files.size() == 2);
        CHECK(job->files[0].destination_path != job->files[1].destination_path);
        for (const auto& file : job->files) {
            const auto& bytes = file.size == first_menu.size() ? first_menu : second_menu;
            CHECK(read_whole(fs, file.destination_path, bytes.size()) == bytes);
        }
    }
    {
        // The committed manifest is exactly the journal's; the journal itself
        // is not media and is not imported.
        const auto job = ingest.job(published_id);
        REQUIRE(job.has_value());
        REQUIRE(job->files.size() == 1);
        const auto destination = job->files.front().destination_path;
        const auto entry = fs.getattr(destination);
        CHECK(entry.size == published_bytes.size());
        REQUIRE(entry.extents.size() == published.ids.size());
        for (size_t i = 0; i < published.ids.size(); ++i)
            CHECK(entry.extents[i].id == published.ids[i]);
        CHECK(read_whole(fs, destination, published_bytes.size()) == published_bytes);
    }
    {
        // An existing folder is reused as spelt, and a file whose name differs
        // from one already there only by case is a collision.
        const auto job = ingest.job(martian_id);
        REQUIRE(job.has_value());
        REQUIRE(job->files.size() == 2);
        for (const auto& file : job->files) {
            CHECK(file.destination_path.starts_with("/Movies/The Lunarian (2015)/"));
            if (file.source_path.ends_with("1080p.mkv"))
                CHECK(file.destination_path !=
                      "/Movies/The Lunarian (2015)/the.lunarian.2015.extended.1080p.mkv");
        }
        size_t martian_folders = 0;
        for (const auto& [name, entry] : fs.readdir("/Movies"))
            if (entry.type == EntryType::directory && name.find("unarian") != std::string::npos)
                ++martian_folders;
        CHECK(martian_folders == 1);
    }
    ingest.stop();
}

MACHA_TEST("hydration_catalogue", test_a_pause_or_cancel_accepted_during_the_final_rename_stands) {
    // The worker is past its last control check, inside the commit that
    // renames its finished copy into place, when the job is paused or
    // cancelled: the answer given must hold once the worker comes out.
    for (const bool cancel : {true, false}) {
        CommitGate gate;
        CatalogueNode node(cancel ? "ingest-late-cancel" : "ingest-late-pause", {},
                           [&](const MetadataPublicationContext& context) { gate(context); });
        const auto roots = make_import_roots(node.path(), 1, 256 * 1024);
        gate.hold_ending("Concurrent Movie 0 2024.mkv");

        IngestConfig config;
        config.enabled = true;
        config.staging_path = node.path() / "staging";
        config.source_roots = roots;
        config.max_concurrent_jobs = 1;
        IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
        struct ReleaseGate {
            CommitGate& gate;
            ~ReleaseGate() {
                gate.release_all();
            }
        } release_gate{gate};
        const auto id = ingest.submit_path(roots.front());
        ingest.start();
        REQUIRE(wait_until([&] { return gate.held() == 1; }, 30s));
        REQUIRE(ingest.job(id)->state == IngestJobState::importing);

        REQUIRE(cancel ? ingest.cancel(id) : ingest.pause(id));
        const auto asked = cancel ? IngestJobState::cancelled : IngestJobState::paused;
        CHECK(ingest.job(id)->state == asked);
        gate.release_all();
        REQUIRE(wait_until([&] { return ingest.active_jobs() == 0; }, 30s));

        const auto job = ingest.job(id);
        REQUIRE(job.has_value());
        CHECK(job->state == asked);
        // The copy that finished is on record under that state.
        CHECK(job->files_completed == 1);
        if (!cancel) {
            REQUIRE(ingest.resume(id));
            REQUIRE(wait_until(
                [&] {
                    const auto resumed = ingest.job(id);
                    return resumed && (resumed->state == IngestJobState::cataloguing ||
                                       resumed->state == IngestJobState::completed);
                },
                30s));
        }
    }
}

MACHA_TEST("hydration_catalogue", test_a_pause_or_cancel_accepted_while_the_worker_fails_stands) {
    // The job is paused or cancelled while its worker is inside a commit
    // that then fails: the answer given holds over the failure.
    for (const bool cancel : {true, false}) {
        CommitGate gate;
        CatalogueNode node(cancel ? "ingest-failing-cancel" : "ingest-failing-pause", {},
                           [&](const MetadataPublicationContext& context) { gate(context); });
        const auto roots = make_import_roots(node.path(), 1, 256 * 1024);
        gate.hold_ending("Concurrent Movie 0 2024.mkv");

        IngestConfig config;
        config.enabled = true;
        config.staging_path = node.path() / "staging";
        config.source_roots = roots;
        config.max_concurrent_jobs = 1;
        IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
        struct ReleaseGate {
            CommitGate& gate;
            ~ReleaseGate() {
                gate.release_all();
            }
        } release_gate{gate};
        const auto id = ingest.submit_path(roots.front());
        ingest.start();
        REQUIRE(wait_until([&] { return gate.held() == 1; }, 30s));

        REQUIRE(cancel ? ingest.cancel(id) : ingest.pause(id));
        const auto asked = cancel ? IngestJobState::cancelled : IngestJobState::paused;
        gate.fail_on_release();
        gate.release_all();
        REQUIRE(wait_until([&] { return ingest.active_jobs() == 0; }, 30s));

        const auto job = ingest.job(id);
        REQUIRE(job.has_value());
        CHECK(job->state == asked);
        CHECK(job->error.empty());
        if (!cancel) {
            REQUIRE(ingest.resume(id));
            REQUIRE(wait_until(
                [&] {
                    const auto resumed = ingest.job(id);
                    return resumed && (resumed->state == IngestJobState::cataloguing ||
                                       resumed->state == IngestJobState::completed);
                },
                30s));
        }
        ingest.stop();
    }
}

MACHA_TEST("hydration_catalogue", test_ingest_files_are_paused_resumed_and_cancelled_one_by_one) {
    // One job of three files, its worker held inside the first copy: that
    // file is paused and another cancelled. The job copies the third, then
    // waits on the paused file alone; resuming that file finishes the job, and
    // the cancelled file is never imported and leaves the job's totals.
    CommitGate gate;
    CatalogueNode node("ingest-files", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    constexpr size_t file_bytes = 1024 * 1024;
    const auto root = node.path() / "three-files";
    const std::vector<std::string> names{"Alpha Movie 2024.mkv", "Beta Movie 2024.mkv",
                                         "Gamma Movie 2024.mkv"};
    for (const auto& name : names) {
        (void)write_host_file(root / name, pattern(file_bytes));
        gate.hold(name, 1);
    }
    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {root};
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    const auto id = ingest.submit_path(root);
    ingest.start();

    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job && job->state == IngestJobState::importing && !job->current_file.empty() &&
                   gate.held() > 0;
        },
        30s));
    const auto planned = *ingest.job(id);
    REQUIRE(planned.files.size() == 3);
    size_t held = 0;
    while (planned.files[held].source_path != planned.current_file)
        ++held;
    const size_t cancelled = (held + 1) % 3;
    const size_t other = (held + 2) % 3;

    CHECK(ingest.file_action(id, held, "pause_file").changed);
    CHECK(ingest.file_action(id, cancelled, "cancel_file").changed);
    // Each says so at once, and the cancelled file leaves the totals.
    {
        const auto job = *ingest.job(id);
        CHECK(ingest_file_state_name(job, held) == "paused");
        CHECK(ingest_file_state_name(job, cancelled) == "cancelled");
        CHECK(job.files_total == 2);
        CHECK(job.bytes_total == 2 * file_bytes);
    }
    // Nothing to do twice, and no such file.
    CHECK(!ingest.file_action(id, held, "pause_file").changed);
    CHECK(!ingest.file_action(id, 7, "pause_file").exists);

    gate.release_all();
    // The other file is copied; then only the paused one is left.
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job && job->state == IngestJobState::paused && job->files[other].completed;
        },
        60s));
    {
        const auto job = *ingest.job(id);
        CHECK(job.held_by_files);
        CHECK(!job.files[held].completed);
        CHECK(job.files_completed == 1);
        CHECK(ingest_file_state_name(job, other) == "completed");
    }
    CHECK(!ingest.file_action(id, other, "cancel_file").changed);

    // Resuming the file resumes the job, which finishes with two files.
    REQUIRE(ingest.file_action(id, held, "resume_file").changed);
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {id}); }, 60s));
    const auto done = *ingest.job(id);
    CHECK(done.files_completed == 2);
    CHECK(done.files_total == 2);
    CHECK(read_whole(node.filesystem(), done.files[held].destination_path, file_bytes) ==
          pattern(file_bytes));
    CHECK(!done.files[cancelled].completed);
    CHECK(absent(node.filesystem(), done.files[cancelled].destination_path));
    CHECK(absent(node.filesystem(), done.files[cancelled].temporary_path));
    ingest.stop();
}

MACHA_TEST("hydration_catalogue",
           test_the_file_routes_of_an_ingest_job_answer_each_action_and_each_refusal) {
    // A paused job of three files (one copied, one to copy, one failed) is
    // restored from its state file with no worker running, so nothing moves
    // under the routes. Each file action answers 200 with the job; an action
    // the file's state does not allow is 409 invalid_state; a file or job
    // that is not there is 404 not_found, and so is an index or action that
    // is not one.
    TestNode fixture("ingest-file-routes");
    fixture.prepare();
    const auto state_path = fixture.config().state_path;
    const std::string id = "ingest-file-routes";
    {
        const auto file = [](const std::string& name, bool completed,
                             const std::string& error_code = {}) {
            Json::Object out;
            out["source_path"] = "/import/" + name;
            out["destination_path"] = "/Movies/" + name;
            out["temporary_path"] = std::string();
            out["size"] = static_cast<uint64_t>(4096);
            out["copied"] = static_cast<uint64_t>(completed ? 4096 : 0);
            out["completed"] = completed;
            out["skipped"] = false;
            out["catalogue_candidate"] = true;
            if (!error_code.empty()) {
                out["error_code"] = error_code;
                out["error"] = "the source changed while it was copied";
            }
            return Json(std::move(out));
        };
        Json::Object job;
        job["id"] = id;
        job["source_type"] = "filesystem";
        job["display_name"] = "Three Files";
        job["source_path"] = "/import";
        job["state"] = "paused";
        job["bytes_total"] = static_cast<uint64_t>(3 * 4096);
        job["bytes_completed"] = static_cast<uint64_t>(4096);
        job["files_total"] = static_cast<uint64_t>(3);
        job["files_completed"] = static_cast<uint64_t>(1);
        job["files_failed"] = static_cast<uint64_t>(1);
        job["created_unix_ms"] = static_cast<uint64_t>(1);
        job["updated_unix_ms"] = static_cast<uint64_t>(2);
        job["files"] =
            Json::Array{file("Copied Movie 2001.mkv", true), file("Waiting Movie 2002.mkv", false),
                        file("Failed Movie 2003.mkv", false, "source_changed")};
        Json::Object root;
        root["version"] = static_cast<uint64_t>(2);
        root["jobs"] = Json::Array{Json(std::move(job))};
        std::filesystem::create_directories(state_path / "ingest");
        std::ofstream out(state_path / "ingest" / "jobs.json", std::ios::binary | std::ios::trunc);
        out << Json(std::move(root)).dump();
        REQUIRE(out.good());
    }
    fixture.start();
    const auto self = to_string(fixture.node().node_id());

    CatalogueHintQueue hints(state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    REQUIRE(ingest.job(id).has_value());
    TorrentConfig torrent_config;
    TorrentSearchManager search(torrent_config);
    SubsystemRegistry registry;
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   state_path);
    AcquisitionApi acquisition(ingest, registry, search, cluster_jobs, coordinator);
    const auto post = [&](const std::string& rest) {
        HttpRequest request;
        request.method = "POST";
        request.path = "/api/v1/ingest/jobs/" + rest;
        return acquisition.handle(request);
    };
    const auto code_of = [](const HttpResponse& response) {
        const auto body = api_body(response);
        CHECK(body.find("status")->asString() == body.find("error")->find("code")->asString());
        CHECK(!body.find("error")->find("message")->asString().empty());
        return body.find("error")->find("code")->asString();
    };
    // A file's state as the job's own route shows it.
    const auto file_state = [&](size_t index) {
        HttpRequest request;
        request.method = "GET";
        request.path = "/api/v1/ingest/jobs/" + id;
        const auto detail = acquisition.handle(request);
        REQUIRE(detail.status == 200);
        return api_body(detail).find("files")->asArray().at(index).find("state")->asString();
    };
    const auto job_route = [&](const std::string& tail) { return id + "/files/" + tail; };

    // Paused: the answer is the job as it now stands, without its files, and
    // named by the node that owns it.
    {
        const auto paused = post(job_route("1/pause"));
        REQUIRE(paused.status == 200);
        const auto body = api_body(paused);
        CHECK(body.find("id")->asString() == id);
        CHECK(body.find("node_id")->asString() == self);
        CHECK(body.find("state")->asString() == "paused");
        CHECK(body.find("files") == nullptr);
        CHECK(file_state(1) == "paused");
    }
    // A second pause, and a resume of a file that is not paused, change nothing.
    {
        const auto again = post(job_route("1/pause"));
        CHECK(again.status == 409);
        CHECK(code_of(again) == "invalid_state");
    }
    REQUIRE(post(job_route("1/resume")).status == 200);
    CHECK(file_state(1) == "queued");
    {
        const auto again = post(job_route("1/resume"));
        CHECK(again.status == 409);
        CHECK(code_of(again) == "invalid_state");
    }

    // A copied file takes no action.
    for (const auto* action : {"pause", "resume", "cancel"}) {
        const auto refused = post(job_route(std::string("0/") + action));
        CHECK(refused.status == 409);
        CHECK(code_of(refused) == "invalid_state");
    }
    CHECK(file_state(0) == "completed");

    // A failed file stays failed: pause and resume are refused, cancel leaves
    // it out.
    for (const auto* action : {"pause", "resume"}) {
        const auto refused = post(job_route(std::string("2/") + action));
        CHECK(refused.status == 409);
        CHECK(code_of(refused) == "invalid_state");
    }
    CHECK(file_state(2) == "failed");
    REQUIRE(post(job_route("2/cancel")).status == 200);
    CHECK(file_state(2) == "cancelled");

    // Cancelled once; a second cancel is refused.
    REQUIRE(post(job_route("1/cancel")).status == 200);
    CHECK(file_state(1) == "cancelled");
    {
        const auto again = post(job_route("1/cancel"));
        CHECK(again.status == 409);
        CHECK(code_of(again) == "invalid_state");
    }

    // No file at the index, and no such job.
    {
        const auto missing_file = post(job_route("3/pause"));
        CHECK(missing_file.status == 404);
        CHECK(code_of(missing_file) == "not_found");
        const auto missing_job = post("no-such-job/files/0/pause");
        CHECK(missing_job.status == 404);
        CHECK(code_of(missing_job) == "not_found");
    }

    // An index that is not a number, an action that is not one of the three,
    // or a route with a part missing or added: not found, and nothing changed.
    const auto before = *ingest.job(id);
    for (const auto* tail : {"0/stop", "0/clear", "x/pause", "-1/pause", "/pause", "1", "1/",
                             "1/pause/now", "99999999999999999999999/pause"}) {
        const auto refused = post(job_route(tail));
        CHECK(refused.status == 404);
        CHECK(code_of(refused) == "not_found");
    }
    const auto after = *ingest.job(id);
    CHECK(after.updated_unix_ms == before.updated_unix_ms);
    for (size_t index = 0; index < after.files.size(); ++index)
        CHECK(after.files[index].control == before.files[index].control);
}

MACHA_TEST("hydration_catalogue",
           test_a_cataloguing_job_whose_hints_were_lost_submits_them_again_in_one_write) {
    // Two jobs are restored in the cataloguing state. One has no hint left in
    // the queue: its copied catalogue candidates with a destination are
    // submitted again in one queue write, and media information is asked for
    // each; a sidecar, a failed file and a file with no destination are left
    // out. The second's hint is still queued, so it submits nothing. A third,
    // with nothing to catalogue, submits nothing and completes. Later polls
    // submit nothing more, and the first two wait on the catalogue.
    CatalogueNode node("ingest-lost-hints");
    const auto state_path = node.config().state_path;
    const std::string lost = "ingest-hints-lost";
    const std::string waiting = "ingest-hints-waiting";
    const std::string nothing = "ingest-hints-none";
    const std::string first = "/Movies/First Movie (2001).mkv";
    const std::string sidecar = "/Movies/First Movie (2001).en.srt";
    const std::string second = "/Movies/Second Movie (2002).mkv";
    const std::string failed = "/Movies/Failed Movie (2003).mkv";
    const std::string queued = "/Movies/Queued Movie (2004).mkv";
    // The first two jobs' destinations are in the namespace, so a media
    // request for any of them would be queued.
    node.mkdir("/Movies");
    const std::array destinations{first, sidecar, second, failed, queued};
    for (size_t index = 0; index < destinations.size(); ++index)
        (void)node.write(destinations[index],
                         pattern(4096 + index, static_cast<uint8_t>(index + 1)));
    {
        const auto file = [](const std::string& destination, bool completed, bool candidate,
                             const std::string& error_code = {}) {
            Json::Object out;
            out["source_path"] = "/import" + (destination.empty() ? "/Unplaced.mkv" : destination);
            out["destination_path"] = destination;
            out["size"] = static_cast<uint64_t>(4096);
            out["copied"] = static_cast<uint64_t>(completed ? 4096 : 0);
            out["completed"] = completed;
            out["skipped"] = false;
            out["catalogue_candidate"] = candidate;
            if (!error_code.empty()) {
                out["error_code"] = error_code;
                out["error"] = "the source changed while it was copied";
            }
            return Json(std::move(out));
        };
        const auto job = [](const std::string& id, Json::Array files, uint64_t completed,
                            uint64_t failures) {
            Json::Object out;
            out["id"] = id;
            out["source_type"] = "filesystem";
            out["display_name"] = id;
            out["source_path"] = "/import";
            out["state"] = "cataloguing";
            out["files_total"] = static_cast<uint64_t>(files.size());
            out["files_completed"] = completed;
            out["files_failed"] = failures;
            out["created_unix_ms"] = static_cast<uint64_t>(1);
            out["updated_unix_ms"] = static_cast<uint64_t>(2);
            out["files"] = std::move(files);
            return Json(std::move(out));
        };
        Json::Object root;
        root["version"] = static_cast<uint64_t>(2);
        root["jobs"] = Json::Array{
            job(lost,
                Json::Array{file(first, true, true), file(sidecar, true, false),
                            file(second, true, true), file(failed, false, true, "source_changed"),
                            file({}, true, true)},
                4, 1),
            job(waiting, Json::Array{file(queued, true, true)}, 1, 0),
            job(nothing, Json::Array{file("/Movies/Notes.txt", true, false)}, 1, 0)};
        std::filesystem::create_directories(state_path / "ingest");
        std::ofstream out(state_path / "ingest" / "jobs.json", std::ios::binary | std::ios::trunc);
        out << Json(std::move(root)).dump();
        REQUIRE(out.good());
    }
    (void)node.hints().submit(queued, "ingest", waiting, CatalogueHintPriority::ingest);
    const auto revision = node.hints().revision();

    // No engine and never started: requests only queue, which is what is read.
    MediaInformationService media(node.filesystem(), node.catalogue(), nullptr, state_path);
    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config, &media);
    REQUIRE(ingest.job(lost)->state == IngestJobState::cataloguing);
    REQUIRE(ingest.job(waiting)->state == IngestJobState::cataloguing);
    REQUIRE(ingest.job(nothing)->state == IngestJobState::cataloguing);
    CHECK(node.hints().revision() == revision); // restoring the state submits nothing
    ingest.start();

    // Each job records its catalogue counts once its hints are back.
    REQUIRE(wait_until(
        [&] {
            const auto a = ingest.job(lost);
            const auto b = ingest.job(waiting);
            const auto c = ingest.job(nothing);
            return a && a->catalogue_total == 2 && b && b->catalogue_total == 1 && c &&
                   c->state == IngestJobState::completed;
        },
        10s));
    CHECK(node.hints().revision() == revision + 1);
    CHECK(node.hints().summary("ingest", nothing).total == 0);
    const auto paths_of = [](const std::vector<CatalogueHint>& hints) {
        std::set<std::string> out;
        for (const auto& hint : hints)
            out.insert(hint.path);
        return out;
    };
    const std::set<std::string> resubmitted{first, second};
    {
        const auto summary = node.hints().summary("ingest", lost);
        CHECK(summary.total == 2);
        CHECK(summary.pending == 2);
        CHECK(paths_of(summary.hints) == resubmitted);
        const auto still = node.hints().summary("ingest", waiting);
        CHECK(still.total == 1);
        CHECK(paths_of(still.hints) == std::set<std::string>{queued});
        CHECK(paths_of(media.hints().list()) == resubmitted);
    }

    // Three more polls of the catalogue loop (every 500 ms while a job waits):
    // nothing is submitted again, and the first two still wait on the catalogue.
    std::this_thread::sleep_for(1500ms);
    CHECK(node.hints().revision() == revision + 1);
    CHECK(paths_of(media.hints().list()) == resubmitted);
    for (const auto& id : {lost, waiting}) {
        const auto job = ingest.job(id);
        REQUIRE(job.has_value());
        CHECK(job->state == IngestJobState::cataloguing);
        CHECK(job->catalogue_pending == job->catalogue_total);
    }
    ingest.stop();
}

// The partial a job would write for a destination.
std::string partial_of(const std::string& destination, const std::string& id) {
    return destination + ".macha-ingest-" + id.substr(0, 12) + ".part";
}

MACHA_TEST("hydration_catalogue",
           test_an_error_of_one_file_fails_that_file_and_the_job_carries_on) {
    // Five files, the job paused inside the first real copy. Four meet an
    // error that is theirs alone, each fails with its code, and the fifth is
    // imported: the job completes with a count of what failed, the same after
    // a restart and on the wire.
    CommitGate gate;
    CatalogueNode node("ingest-file-failures", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    auto& fs = node.filesystem();
    constexpr size_t file_bytes = 1024 * 1024;
    const auto root = node.path() / "five-files";
    const std::vector<std::string> names{"Alpha Movie 2024.mkv", "Beta Movie 2024.mkv",
                                         "Gamma Movie 2024.mkv", "Delta Movie 2024.mkv",
                                         "Epsilon Movie 2024.mkv"};
    uint8_t seed = 10;
    for (const auto& name : names)
        (void)write_host_file(root / name, pattern(file_bytes, seed++));
    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {root};
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    auto ingest = std::make_unique<IngestManager>(node.node(), fs, node.hints(), config);
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    const auto id = ingest->submit_path(root);

    // A directory where Delta's partial goes, before the plan is made.
    node.mkdir("/Movies");
    const std::string delta_folder = "/Movies/Delta Movie (2024)";
    node.mkdir(delta_folder);
    node.mkdir(partial_of(delta_folder + "/Delta Movie 2024.mkv", id));

    gate.hold(".macha-ingest-", 1);
    ingest->start();
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest->job(id);
            return job && job->state == IngestJobState::importing && !job->current_file.empty() &&
                   gate.held() > 0;
        },
        30s));
    const auto planned = *ingest->job(id);
    REQUIRE(planned.files.size() == 5);
    std::map<std::string, size_t> role;
    std::vector<size_t> others;
    for (size_t i = 0; i < 5; ++i) {
        const auto& file = planned.files[i];
        if (file.source_path == planned.current_file)
            role["renamed_over"] = i;
        else if (file.source_path.ends_with("Delta Movie 2024.mkv"))
            role["partial"] = i;
        else
            others.push_back(i);
    }
    REQUIRE(role.size() == 2);
    REQUIRE(others.size() == 3);
    role["conflict"] = others[0];
    role["parent"] = others[1];
    role["imported"] = others[2];
    // Paused, with no commit held, so this test can commit.
    REQUIRE(ingest->pause(id));
    gate.release_all();
    REQUIRE(wait_until([&] { return ingest->active_jobs() == 0; }, 30s));
    const auto& policy = node.config().filesystem;
    const auto create = [&](const std::string& path) {
        fs.create_file(path, 0644, policy.root_uid, policy.root_gid);
    };
    const auto dirname = [](const std::string& path) {
        return std::filesystem::path(path).parent_path().string();
    };
    // The destination appears while the copy runs, and before one starts.
    create(planned.files[role["renamed_over"]].destination_path);
    node.mkdir(dirname(planned.files[role["conflict"]].destination_path));
    create(planned.files[role["conflict"]].destination_path);
    // A file where a folder of the destination goes.
    create(dirname(planned.files[role["parent"]].destination_path));
    REQUIRE(ingest->resume(id));

    REQUIRE(wait_until(
        [&] {
            const auto job = ingest->job(id);
            return job && (job->state == IngestJobState::cataloguing ||
                           job->state == IngestJobState::completed ||
                           job->state == IngestJobState::failed);
        },
        60s));
    const auto check = [&](const IngestJob& job) {
        CHECK(job.state != IngestJobState::failed);
        CHECK(job.error_code.empty());
        CHECK(job.files_completed == 1);
        CHECK(job.files_failed == 4);
        CHECK(job.files_total == 1);
        CHECK(job.bytes_total == file_bytes);
        CHECK(job.bytes_completed == file_bytes);
        CHECK(ingest_file_state_name(job, role["imported"]) == "completed");
        const std::map<std::string, std::string> codes{
            {"renamed_over", "destination_conflict"},
            {"conflict", "destination_conflict"},
            {"parent", "destination_parent_not_directory"},
            {"partial", "partial_not_file"}};
        for (const auto& [name, code] : codes) {
            const auto& file = job.files[role[name]];
            CHECK(ingest_file_state_name(job, role[name]) == "failed");
            CHECK(file.error_code == code);
            CHECK(!file.error.empty());
            CHECK(!file.completed);
        }
    };
    const auto done = *ingest->job(id);
    check(done);
    CHECK(read_whole(fs, done.files[role["imported"]].destination_path, file_bytes).size() ==
          file_bytes);
    CHECK(absent(fs, done.files[role["renamed_over"]].temporary_path));
    // What was already there is untouched, and each source stays.
    CHECK(fs.getattr(done.files[role["renamed_over"]].destination_path).size == 0);
    CHECK(fs.getattr(done.files[role["conflict"]].destination_path).size == 0);
    for (const auto& name : names)
        CHECK(std::filesystem::exists(root / name));

    // On the wire, and in what the API sends.
    check(parse_ingest_job_wire(ingest_job_wire_json(done)));
    const auto api = ingest_job_json(done, true);
    CHECK(api.find("files_failed")->asUInt64() == 4);
    const auto& items = api.find("files")->asArray();
    CHECK(items[role["conflict"]].find("state")->asString() == "failed");
    CHECK(items[role["conflict"]].find("error_code")->asString() == "destination_conflict");
    CHECK(!items[role["conflict"]].find("error")->asString().empty());
    CHECK(items[role["imported"]].find("error_code")->isNull());

    // Across a restart.
    ingest->stop();
    ingest.reset();
    IngestManager restarted(node.node(), fs, node.hints(), config);
    restarted.start();
    check(*restarted.job(id));
    restarted.stop();
}

MACHA_TEST("hydration_catalogue",
           test_a_failed_file_refuses_pause_and_resume_and_can_be_cancelled) {
    // The other file held by a file pause, so the job waits with the failure
    // on record and is not yet finished.
    CommitGate gate;
    CatalogueNode node("ingest-failed-file-actions", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    auto& fs = node.filesystem();
    constexpr size_t file_bytes = 1024 * 1024;
    const auto root = node.path() / "two-files";
    (void)write_host_file(root / "Alpha Movie 2024.mkv", pattern(file_bytes, 20));
    (void)write_host_file(root / "Beta Movie 2024.mkv", pattern(file_bytes, 21));
    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {root};
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    IngestManager ingest(node.node(), fs, node.hints(), config);
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    const auto id = ingest.submit_path(root);
    // A file where Beta's folder goes.
    node.mkdir("/Movies");
    const auto& policy = node.config().filesystem;
    fs.create_file("/Movies/Beta Movie (2024)", 0644, policy.root_uid, policy.root_gid);
    gate.hold(".macha-ingest-", 1);
    ingest.start();
    REQUIRE(wait_until([&] { return gate.held() > 0; }, 30s));
    const auto planned = *ingest.job(id);
    REQUIRE(planned.files.size() == 2);
    const size_t alpha = planned.files[0].source_path.ends_with("Alpha Movie 2024.mkv") ? 0 : 1;
    const size_t beta = 1 - alpha;
    REQUIRE(ingest.file_action(id, alpha, "pause_file").changed);
    gate.release_all();
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job && (job->state == IngestJobState::failed ||
                           (job->state == IngestJobState::paused && job->held_by_files));
        },
        60s));
    {
        const auto job = *ingest.job(id);
        CHECK(job.state == IngestJobState::paused);
        CHECK(ingest_file_state_name(job, beta) == "failed");
        CHECK(job.files_failed == 1);
    }
    CHECK(ingest.file_action(id, beta, "resume_file").exists);
    CHECK(!ingest.file_action(id, beta, "resume_file").changed);
    CHECK(!ingest.file_action(id, beta, "pause_file").changed);
    CHECK(ingest.file_action(id, beta, "cancel_file").changed);
    {
        const auto job = *ingest.job(id);
        CHECK(ingest_file_state_name(job, beta) == "cancelled");
        CHECK(job.files_failed == 0);
    }
    REQUIRE(ingest.file_action(id, alpha, "resume_file").changed);
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {id}); }, 60s));
    CHECK(ingest.job(id)->files_completed == 1);
    ingest.stop();
}

MACHA_TEST("hydration_catalogue", test_a_files_actions_work_on_a_failed_job) {
    // A job failed by a commit that failed: it can be restarted, so what it
    // will run can be changed first.
    CommitGate gate;
    CatalogueNode node("ingest-failed-job-actions", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    constexpr size_t file_bytes = 1024 * 1024;
    const auto root = node.path() / "two-files";
    (void)write_host_file(root / "Alpha Movie 2024.mkv", pattern(file_bytes, 30));
    (void)write_host_file(root / "Beta Movie 2024.mkv", pattern(file_bytes, 31));
    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {root};
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    gate.hold(".macha-ingest-", 1);
    const auto id = ingest.submit_path(root);
    ingest.start();
    REQUIRE(wait_until([&] { return gate.held() > 0; }, 30s));
    const auto planned = *ingest.job(id);
    size_t worked = 0;
    while (planned.files[worked].source_path != planned.current_file)
        ++worked;
    const size_t other = 1 - worked;
    gate.fail_on_release();
    gate.release_all();
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job && job->state == IngestJobState::failed;
        },
        30s));

    CHECK(ingest.file_action(id, other, "pause_file").changed);
    CHECK(ingest.file_action(id, other, "resume_file").changed);
    CHECK(ingest.file_action(id, other, "cancel_file").changed);
    {
        const auto job = *ingest.job(id);
        CHECK(job.state == IngestJobState::failed);
        CHECK(ingest_file_state_name(job, other) == "cancelled");
        CHECK(job.files_total == 1);
    }
    REQUIRE(ingest.resume(id));
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {id}); }, 60s));
    const auto done = *ingest.job(id);
    CHECK(done.files_completed == 1);
    CHECK(done.files[worked].completed);
    CHECK(!done.files[other].completed);
    CHECK(absent(node.filesystem(), done.files[other].destination_path));
    ingest.stop();
}

MACHA_TEST("hydration_catalogue", test_ingest_files_a_series_extras_under_the_series) {
    // A file in an extras folder goes under its title, keeping its folders
    // below the title, and is never sent to the catalogue as a film of its own:
    // under the series whose episodes came with it; else under the film of the
    // same import in the folder above it; else under a show the library already
    // has by that folder's name; else under that name read as a film.
    CatalogueNode node("ingest-extras", [](Config& config) {
        config.catalogue.scanner.tv.enabled = true;
        config.catalogue.scanner.tv.roots = {"/TV"};
    });
    node.mkdir("/Movies");
    node.mkdir("/TV");
    const auto library = node.path() / "tv-library";
    const auto write = [&](const std::filesystem::path& relative, uint8_t seed) {
        (void)write_host_file(library / relative, pattern(4096, seed));
    };
    write("The Show (2019)/Season 1/The Show S01E01.mkv", 1);
    write("The Show (2019)/Featurettes/Deleted Scenes.mkv", 2);
    write("The Show (2019)/Featurettes/Season 2/Inside/Clip 1.mkv", 3);
    write("The Show (2019)/Season 1/Extras/Clip 1.mkv", 4);
    write("Other Show (2020) + Extras/Other Show S01E01.mkv", 5);
    write("Other Show (2020) + Extras/Bonus Disc/Deleted Scenes.mkv", 6);
    write("A Film (2015)/A Film (2015).mkv", 7);
    write("A Film (2015)/Featurettes/Making Of The Film.mkv", 8);
    write("Unmatched Set/Disc 1 Extras/Gideon Commercial.mkv", 9);

    const auto single = node.path() / "Solo Show";
    (void)write_host_file(single / "Solo Show S01E01.mkv", pattern(4096, 10));
    (void)write_host_file(single / "Extras/Making Of Solo.mkv", pattern(4096, 11));

    // Extras alone, of shows the library already has: one import of the show's
    // folder, one of its Extras folder itself.
    node.mkdir("/TV/Kept Show");
    node.mkdir("/TV/Rooted Show");
    const auto kept = node.path() / "Kept Show (2018)";
    (void)write_host_file(kept / "Extras/Interview.mkv", pattern(4096, 12));
    const auto rooted = node.path() / "Rooted Show" / "Extras";
    (void)write_host_file(rooted / "Commentary.mkv", pattern(4096, 13));

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {library, single, kept, rooted};
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    ingest.start();
    const auto ids = std::vector{ingest.submit_path(library), ingest.submit_path(single),
                                 ingest.submit_path(kept), ingest.submit_path(rooted)};
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, ids); }, 60s));

    std::vector<IngestFileProgress> files;
    for (const auto& id : ids) {
        const auto job = ingest.job(id);
        files.insert(files.end(), job->files.begin(), job->files.end());
    }
    const auto file_at = [&](std::string_view source) {
        const auto found =
            std::find_if(files.begin(), files.end(), [&](const IngestFileProgress& file) {
                return file.source_path.ends_with(source);
            });
        REQUIRE(found != files.end());
        return *found;
    };
    const auto series_of = [&](std::string_view episode) {
        const std::filesystem::path destination(file_at(episode).destination_path);
        CHECK(destination.string().starts_with("/TV/"));
        return destination.parent_path().parent_path().string();
    };
    const auto show = series_of("The Show (2019)/Season 1/The Show S01E01.mkv");
    CHECK(file_at("The Show (2019)/Featurettes/Deleted Scenes.mkv").destination_path ==
          show + "/Featurettes/Deleted Scenes.mkv");
    CHECK(file_at("The Show (2019)/Featurettes/Season 2/Inside/Clip 1.mkv").destination_path ==
          show + "/Featurettes/Season 2/Inside/Clip 1.mkv");
    CHECK(file_at("The Show (2019)/Season 1/Extras/Clip 1.mkv").destination_path ==
          show + "/Season 1/Extras/Clip 1.mkv");
    CHECK(!file_at("The Show (2019)/Featurettes/Deleted Scenes.mkv").catalogue_candidate);
    CHECK(file_at("The Show (2019)/Season 1/The Show S01E01.mkv").catalogue_candidate);

    const auto other_show = series_of("Other Show (2020) + Extras/Other Show S01E01.mkv");
    CHECK(file_at("Other Show (2020) + Extras/Bonus Disc/Deleted Scenes.mkv").destination_path ==
          other_show + "/Bonus Disc/Deleted Scenes.mkv");

    const auto solo = series_of("Solo Show/Solo Show S01E01.mkv");
    CHECK(file_at("Solo Show/Extras/Making Of Solo.mkv").destination_path ==
          solo + "/Extras/Making Of Solo.mkv");

    // A film's extras go under the film's own folder.
    const auto film =
        std::filesystem::path(file_at("A Film (2015)/A Film (2015).mkv").destination_path)
            .parent_path()
            .string();
    CHECK(film.starts_with("/Movies/"));
    CHECK(file_at("A Film (2015)/Featurettes/Making Of The Film.mkv").destination_path ==
          film + "/Featurettes/Making Of The Film.mkv");
    CHECK(!file_at("A Film (2015)/Featurettes/Making Of The Film.mkv").catalogue_candidate);
    CHECK(file_at("A Film (2015)/A Film (2015).mkv").catalogue_candidate);

    // A title neither a show nor a film of the import: its name, as a film.
    CHECK(file_at("Unmatched Set/Disc 1 Extras/Gideon Commercial.mkv").destination_path ==
          "/Movies/Unmatched Set/Disc 1 Extras/Gideon Commercial.mkv");
    CHECK(!file_at("Unmatched Set/Disc 1 Extras/Gideon Commercial.mkv").catalogue_candidate);

    // Shows the library has, with no episodes in the import.
    CHECK(file_at("Kept Show (2018)/Extras/Interview.mkv").destination_path ==
          "/TV/Kept Show/Extras/Interview.mkv");
    CHECK(!file_at("Kept Show (2018)/Extras/Interview.mkv").catalogue_candidate);
    CHECK(file_at("Rooted Show/Extras/Commentary.mkv").destination_path ==
          "/TV/Rooted Show/Extras/Commentary.mkv");
    ingest.stop();
}

MACHA_FAST_TEST("hydration_catalogue", test_music_release_names_lose_their_decorations) {
    // What tags and folders add to a release's title.
    for (const auto& [tagged, release] : std::vector<std::pair<std::string, std::string>>{
             {"Night Harbour CDM", "Night Harbour"},
             {"Night Harbour Vinyl", "Night Harbour"},
             {"Low Tide WEB", "Low Tide"},
             {"Hold Fast 2004 CDM", "Hold Fast 2004"},
             {"Radio Sessions [Disc 1] [Live]", "Radio Sessions"},
             {"The Complete Wireless Series (Disc 2)", "The Complete Wireless Series"},
             {"Selections - Export (ABCD-123) CD1", "Selections - Export (ABCD-123)"},
             {"Northlight III [non-remastered]", "Northlight III"},
             {"Long Road Home (The Collectors Edition)", "Long Road Home"},
             {"Terms of Release (Some Label Entertainment, 6 12345 67890 1)", "Terms of Release"},
             {"Lantern Light The Night E.P.", "Lantern Light The Night"},
             // Left alone: nothing to remove, or nothing would be left.
             {"Fermata", "Fermata"},
             {"The Fence", "The Fence"},
             {"EP", "EP"},
             {"Disc 1", "Disc 1"},
         })
        CHECK(music_album_without_decorations(tagged) == release);

    CHECK(primary_artist_credit("Artist A;Artist B") == "Artist A");
    CHECK(primary_artist_credit("Northlight featuring Ada Vale") == "Northlight");
    CHECK(primary_artist_credit("Northlight feat. Ada Vale") == "Northlight");
    CHECK(primary_artist_credit("Northlight vs. Ada Vale") == "Northlight");
    CHECK(primary_artist_credit("Northlight") == "Northlight");
}

MACHA_TEST("hydration_catalogue", test_musicbrainz_finds_a_release_its_tags_decorate) {
    // The tags carry a release format and a guest credit that MusicBrainz's
    // title and artist lack.
    FakeHttpClient http;
    http.add(
        "/ws/2/release?", 200, "application/json",
        R"json({"releases":[{"id":"rel-nh","title":"Night Harbour","score":100,"artist-credit":[{"name":"Northlight feat. Ada Vale","artist":{"id":"artist-n","name":"Northlight"}}]}]})json");
    http.add(
        "/ws/2/release/rel-nh", 200, "application/json",
        R"json({"id":"rel-nh","title":"Night Harbour","date":"2003-01-01","artist-credit":[{"name":"Northlight feat. Ada Vale","artist":{"id":"artist-n","name":"Northlight"}}],"release-group":{"id":"rg-nh"},"media":[{"position":1,"tracks":[{"position":2,"title":"Night Harbour (Northlight mix)","recording":{"id":"rec-2","title":"Night Harbour (Northlight mix)"}}]}]})json");
    http.add("coverartarchive.org", 404, "application/json", R"({})");
    CatalogueMusicBrainzConfig config;
    config.contact = "https://example.test/macha";
    MusicBrainzProvider provider(http, config, std::make_shared<ProviderGate>(0ms));
    MediaProbe probe;
    probe.kind = MediaProbeKind::track;
    probe.artist = "Northlight featuring Ada Vale";
    probe.album = "Night Harbour CDM";
    probe.title = "Night Harbour (Northlight Mix)";
    probe.track = 2;
    probe.media_id = "macha:test-nh";
    const auto match = provider.lookup(probe);
    REQUIRE(match.has_value());
    REQUIRE(match->items.size() == 3);
    CHECK(match->items[1].title == "Night Harbour");
    CHECK(http.requests_containing("CDM") == 0);
    CHECK(http.requests_containing("featuring") == 0);
}

MACHA_FAST_TEST("hydration_catalogue", test_an_imports_unknown_album_folder_names_no_album) {
    // An import files a track whose tags name no album (or artist) under its own
    // placeholder folders; read back, those name nothing, so the track is looked
    // up by its recording rather than a release called "Unknown Album".
    FsEntry entry;
    entry.size = 4096;
    const auto candidates =
        probe_media_candidates("/Music/Northlight/Unknown Album/03 Low Tide.mp3", entry, "/Music");
    REQUIRE(!candidates.empty());
    const auto& track = candidates.front().probe;
    CHECK(track.kind == MediaProbeKind::track);
    CHECK(track.artist == "Northlight");
    CHECK(track.album.empty());
    CHECK(track.title == "Low Tide");
    const auto anonymous = probe_media_candidates(
        "/Music/Unknown Artist/Unknown Album/03 Low Tide.mp3", entry, "/Music");
    REQUIRE(!anonymous.empty());
    CHECK(anonymous.front().probe.artist.empty());
    CHECK(anonymous.front().probe.album.empty());
}

MACHA_TEST("hydration_catalogue", test_a_stop_ends_the_inventory_walk) {
    // The first build walks the namespace; a later one follows the tree. Each
    // ends when its pause throws, leaving the counts as they stood, and the
    // next build finishes.
    CatalogueNode node("inventory-stop");
    auto& fs = node.filesystem();
    node.mkdir("/Walked");
    const auto stops = [&] {
        try {
            (void)fs.maintenance_objects_cached([] { throw MaintenanceStopping{}; });
        } catch (const MaintenanceStopping&) {
            return true;
        }
        return false;
    };
    CHECK(stops());
    const auto walked = fs.maintenance_objects_cached();
    CHECK(walked->entries >= 1);
    node.mkdir("/Followed");
    CHECK(stops());
    const auto followed = fs.maintenance_objects_cached();
    CHECK(followed->entries == walked->entries + 1);
}

MACHA_TEST("hydration_catalogue", test_ingest_job_control_acts_on_workers_held_mid_copy) {
    // Six jobs, three workers, every copy held at its first checkpoint commit:
    // exactly the bound is claimed; pause, cancel and clear then act on jobs a
    // worker holds; and once released the paused job stays paused without
    // stalling the rest, the cancelled job's partial goes, the cleared job
    // never comes back, and resume completes the paused copy.
    CommitGate gate;
    CatalogueNode node("ingest-control", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    constexpr size_t job_count = 6;
    constexpr size_t bound = 3;
    constexpr size_t file_bytes = 1024 * 1024;
    const auto roots = make_import_roots(node.path(), job_count, file_bytes);
    // The first commit naming a file creates its partial; the second is its
    // first checkpoint, with three more to come.
    for (size_t i = 0; i < job_count; ++i)
        gate.hold("Concurrent Movie " + std::to_string(i) + " 2024.mkv", 1);

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = roots;
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 256 * 1024;
    config.max_concurrent_jobs = bound;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    // Declared after the manager: a failed REQUIRE releases the held workers
    // before the manager joins them.
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    // Submitted before start(), so every worker wakes to claimable work.
    std::vector<std::string> ids;
    for (const auto& root : roots)
        ids.push_back(ingest.submit_path(root));
    CHECK(ingest.active_jobs() == 0);
    ingest.start();

    const auto importing = [&] {
        std::vector<IngestJob> out;
        for (const auto& id : ids)
            if (auto job = ingest.job(id); job && job->state == IngestJobState::importing)
                out.push_back(*job);
        return out;
    };
    REQUIRE(wait_until([&] { return importing().size() >= bound && gate.held() > 0; }, 30s));
    CHECK(importing().size() == bound);
    // The bound is the contract: never more claimed at once than configured.
    CHECK(ingest.active_jobs() == bound);
    CHECK(ingest.peak_active_jobs() == bound);
    const auto claimed = importing();
    const auto& paused = claimed[0];
    const auto& cancelled = claimed[1];
    const auto& cleared = claimed[2];
    std::vector<std::string> untouched;
    for (const auto& id : ids)
        if (id != paused.id && id != cancelled.id && id != cleared.id)
            untouched.push_back(id);
    REQUIRE(untouched.size() == job_count - bound);
    for (const auto& id : untouched)
        CHECK(ingest.job(id)->state == IngestJobState::queued);

    // Each takes effect in the job's record at once, with its worker still inside the copy.
    REQUIRE(ingest.pause(paused.id));
    REQUIRE(ingest.cancel(cancelled.id));
    REQUIRE(ingest.cancel(cleared.id));
    REQUIRE(ingest.clear(cleared.id));
    CHECK(ingest.job(paused.id)->state == IngestJobState::paused);
    CHECK(ingest.job(cancelled.id)->state == IngestJobState::cancelled);
    CHECK(!ingest.job(cleared.id).has_value());

    gate.release_all();
    // The workers let go at their next control check and take the queued jobs.
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, untouched); }, 60s));
    REQUIRE(wait_until([&] { return ingest.active_jobs() == 0; }, 10s));
    CHECK(ingest.peak_active_jobs() == bound);

    // No worker picked the paused job back up.
    const auto held = ingest.job(paused.id);
    REQUIRE(held.has_value());
    CHECK(held->state == IngestJobState::paused);
    CHECK(held->files_completed == 0);
    // A cancel stands, and its worker removed the partial.
    CHECK(ingest.job(cancelled.id)->state == IngestJobState::cancelled);
    CHECK(absent(node.filesystem(), cancelled.files.front().temporary_path));
    // A cleared job is never re-inserted by the worker that held it, which
    // does the cleanup clear() owed.
    CHECK(!ingest.job(cleared.id).has_value());
    CHECK(ingest.jobs().size() == job_count - 1);
    CHECK(absent(node.filesystem(), cleared.files.front().temporary_path));

    // Resume queues the paused job again and it completes its copy.
    REQUIRE(ingest.resume(paused.id));
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {paused.id}); }, 60s));
    CHECK(read_whole(node.filesystem(), ingest.job(paused.id)->files.front().destination_path,
                     file_bytes) == pattern(file_bytes));
    // clear() is the API's delete: terminal jobs go, and stay gone.
    REQUIRE(ingest.clear(cancelled.id));
    CHECK(!ingest.job(cancelled.id).has_value());

    ingest.stop();
    CHECK(ingest.active_jobs() == 0);
    CHECK(!ingest.job(cleared.id).has_value());
}

// A reconciliation merge can roll a partial back to an earlier state of its
// own writes. The copy's next commit then has a stale basis: it
// re-bases on the partial as it is and continues, and the file arrives whole.
MACHA_TEST("hydration_catalogue", test_ingest_rebases_when_its_partial_is_rolled_back) {
    CommitGate gate;
    CatalogueNode node("ingest-rebase", {},
                       [&](const MetadataPublicationContext& context) { gate(context); });
    constexpr size_t file_bytes = 1024 * 1024;
    constexpr size_t checkpoint = 256 * 1024;
    const auto roots = make_import_roots(node.path(), 1, file_bytes);
    // The partial's creation, then its first checkpoint; held at the second.
    gate.hold("Concurrent Movie 0 2024.mkv", 2);

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = roots;
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = checkpoint;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    struct ReleaseGate {
        CommitGate& gate;
        ~ReleaseGate() {
            gate.release_all();
        }
    } release_gate{gate};
    const auto id = ingest.submit_path(roots.front());
    ingest.start();
    REQUIRE(wait_until([&] { return gate.held() > 0; }, 30s));
    const auto partial = ingest.job(id)->files.front().temporary_path;

    // Back to an earlier state of its own writes (empty, as at its creation)
    // while the second checkpoint is held, as the merge did: the entry
    // changes under the open handle, not through it.
    bool rolled_back = false;
    std::thread rollback([&] {
        auto& fs = node.filesystem();
        for (int attempt = 0; attempt < 20 && !rolled_back; ++attempt) {
            try {
                fs.commit_file(partial, fs.getattr(partial), 0, {}, nullptr);
                rolled_back = true;
            } catch (const FsStaleBasis&) {
                // The held checkpoint landed first: read it and roll back again.
            }
        }
    });
    gate.release_all();
    rollback.join();
    REQUIRE(rolled_back);

    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job &&
                   (job->state == IngestJobState::failed || all_imports_copied(ingest, {id}));
        },
        60s));
    const auto job = ingest.job(id);
    CHECK(job->state != IngestJobState::failed);
    CHECK(job->error.empty());
    REQUIRE(all_imports_copied(ingest, {id}));
    CHECK(read_whole(node.filesystem(), job->files.front().destination_path, file_bytes) ==
          pattern(file_bytes));
    ingest.stop();
}

// A disk that cannot take the import's bytes (offline, stalled or full) is a
// condition that passes: the job blocks as storage_unavailable rather than
// failing, keeps its place, and completes once the disk is back.
MACHA_TEST("hydration_catalogue", test_ingest_blocks_while_storage_is_unavailable) {
    CatalogueNode node("ingest-storage");
    constexpr size_t file_bytes = 512 * 1024;
    const auto roots = make_import_roots(node.path(), 1, file_bytes);
    auto& data = node.node().store_node().data();
    const auto backend = node.config().storage_backends.front().path;
    auto away = backend;
    away += ".away";
    struct PutBack {
        std::filesystem::path away;
        std::filesystem::path backend;
        ~PutBack() {
            std::error_code ec;
            if (std::filesystem::exists(away, ec))
                std::filesystem::rename(away, backend, ec);
        }
    } put_back{away, backend};
    std::filesystem::rename(backend, away);
    REQUIRE(wait_until([&] { return data.online_backends() == 0; }, 5s));

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = roots;
    config.copy_chunk_bytes = 64 * 1024;
    config.checkpoint_bytes = 128 * 1024;
    config.blocked_retry = 200ms;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    const auto id = ingest.submit_path(roots.front());
    ingest.start();
    const auto settled = [&] {
        const auto job = ingest.job(id);
        return job &&
               (job->state == IngestJobState::blocked || job->state == IngestJobState::failed);
    };
    REQUIRE(wait_until(settled, 30s));
    {
        const auto job = ingest.job(id);
        CHECK(job->state == IngestJobState::blocked);
        CHECK(job->error_code == "storage_unavailable");
    }

    std::filesystem::rename(away, backend);
    REQUIRE(wait_until([&] { return data.online_backends() == 1; }, 5s));
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job &&
                   (job->state == IngestJobState::failed || all_imports_copied(ingest, {id}));
        },
        60s));
    const auto job = ingest.job(id);
    CHECK(job->state != IngestJobState::failed);
    REQUIRE(all_imports_copied(ingest, {id}));
    CHECK(read_whole(node.filesystem(), job->files.front().destination_path, file_bytes) ==
          pattern(file_bytes));
    ingest.stop();
}

// Integrated: the refusal is Service's claims barrier on the metadata commit,
// and the ingest's fallback answers it.
MACHA_TEST("hydration_catalogue", test_ingest_copies_when_published_extents_are_missing) {
    // The journal is a claim, not proof. A manifest naming objects the store
    // does not hold must never be committed: the ingest falls back to copying,
    // and the file holds the real bytes.
    TestService fixture("node");
    auto& config = fixture.config();
    config.replication = 1;
    config.metadata_write_copies = 1;
    config.catalogue.scanner.enabled = false;
    config.ingest.enabled = false;
    auto& service = fixture.start();

    const auto bytes = pattern(2 * fixture.config().extent_size + 1000);
    const auto source =
        make_published_source(fixture.path() / "unpublished-import", fixture.config().extent_size,
                              service.filesystem(), bytes, false);
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    ingest_config.source_roots = {source.root};
    IngestManager ingest(service.node(), service.filesystem(), service.catalogue_hints(),
                         ingest_config);
    const auto id = ingest.submit_path(source.root);
    ingest.start();
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {id}); }, 60s));

    const auto job = ingest.job(id);
    REQUIRE(job.has_value());
    const auto destination = job->files.front().destination_path;
    const auto entry = service.filesystem().getattr(destination);
    CHECK(entry.size == bytes.size());
    for (const auto& extent : entry.extents)
        for (const auto& bogus : source.ids)
            CHECK(extent.id != bogus);
    CHECK(read_whole(service.filesystem(), destination, bytes.size()) == bytes);
    ingest.stop();
}

MACHA_TEST("hydration_catalogue", test_catalogue_warm_read_defers_remote_refresh) {
    TestCluster cluster;
    const auto& keys = cluster.keys();
    auto c1 = config_for(cluster.path() / "catalogue-live-1", cluster.keyfile(), free_port());
    auto c2 = config_for(cluster.path() / "catalogue-live-2", cluster.keyfile(), free_port(),
                         {{"127.0.0.1", c1.port}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    c1.metadata_cache = c2.metadata_cache = 30ms;

    BareNode n1(c1, keys);
    BareNode n2(c2, keys);

    // Form the initial namespace on the bootstrap-less founder before starting
    // the joiner. A configured joiner is intentionally forbidden from inventing
    // genesis while its bootstrap peer has not yet entered active membership.
    n1.start();
    REQUIRE(n1.wait_local_state_ready(10s));
    MetadataManager metadata1(n1, n1.local_state(), n1.metadata_server(), n1.store_context());
    CatalogueManager catalogue1(n1, n1.metadata_server(), n1.store_context(), metadata1);

    CatalogueItem first;
    first.id = "test:movie:remote-first";
    first.kind = CatalogueKind::movie;
    first.title = "Remote First";
    first = catalogue1.upsert(first);

    n2.start();
    REQUIRE(n2.wait_local_state_ready(10s));
    MetadataManager metadata2(n2, n2.local_state(), n2.metadata_server(), n2.store_context());
    CatalogueManager catalogue2(n2, n2.metadata_server(), n2.store_context(), metadata2);

    // Cold-load node two from node one's committed catalogue. There is no Service
    // here, so no catalogue maintenance thread can refresh it behind the test.
    REQUIRE(wait_until(
        [&] {
            try {
                auto item = catalogue2.get(first.id);
                return item && item->title == first.title;
            } catch (...) {
                return false;
            }
        },
        5s));
    const auto before = catalogue2.status();
    REQUIRE(before.ready);

    CatalogueItem second;
    second.id = "test:movie:remote-second";
    second.kind = CatalogueKind::movie;
    second.title = "Remote Second";
    second = catalogue1.upsert(second);
    const auto writer_status = catalogue1.status();

    // Membership/metadata propagation tells node two that a newer generation
    // exists. The catalogue itself is deliberately still the old cached root.
    REQUIRE(wait_until(
        [&] { return n2.known_metadata_generation() >= writer_status.metadata_generation; }, 5s));
    const auto stale = catalogue2.status();
    CHECK(stale.metadata_generation == before.metadata_generation);
    CHECK(stale.known_metadata_generation >= writer_status.metadata_generation);
    CHECK(stale.known_metadata_generation > stale.metadata_generation);

    // A remote generation notice must not turn ordinary kernel metadata traffic
    // into quorum reads. FUSE may adopt a newer snapshot only after some control-
    // plane owner has already decoded it locally. Repeated getattr therefore
    // leaves MetadataManager's available generation unchanged.
    FileSystem fs2(n2.config(), n2.node_id(), n2.membership(), n2.local_state(),
                   n2.metadata_server(), n2.store_context(), n2.store_node().references(),
                   metadata2, n2.resources.memory);
    FuseConfig fuse_config;
    fuse_config.commit_workers = 1;
    auto frontend = make_fuse_frontend(fs2, n2.resources.memory, fuse_config);
    const auto available_before_fuse = metadata2.available_snapshot_view();
    REQUIRE(available_before_fuse.has_value());
    const auto namespace_revision_before = metadata2.available_namespace_revision();
    for (int i = 0; i < 64; ++i)
        CHECK(frontend->getattr("/").type == EntryType::directory);
    const auto available_after_fuse = metadata2.available_snapshot_view();
    REQUIRE(available_after_fuse.has_value());
    CHECK(available_after_fuse->generation == available_before_fuse->generation);

    // Warm reads must remain memory-only even when a newer generation is known.
    // The serving API may briefly return the previous coherent snapshot while the
    // installer follows the head; a read never installs.
    const auto installs_before = catalogue2.installs();
    auto still_cached = catalogue2.get(first.id);
    REQUIRE(still_cached.has_value());
    CHECK(still_cached->title == first.title);
    CHECK(!catalogue2.get(second.id).has_value());
    const auto after_read = catalogue2.status();
    CHECK(after_read.metadata_generation == stale.metadata_generation);
    CHECK(after_read.known_metadata_generation >= writer_status.metadata_generation);
    CHECK(catalogue2.installs() == installs_before);

    // Simulate the Service control-plane pass. It must converge the immutable root
    // and atomically publish the replacement snapshot for subsequent API reads.
    metadata2.repair_once();
    catalogue2.repair_once();
    auto refreshed = catalogue2.get(second.id);
    REQUIRE(refreshed.has_value());
    CHECK(refreshed->title == second.title);
    const auto after = catalogue2.status();
    CHECK(after.metadata_generation >= writer_status.metadata_generation);
    CHECK(after.metadata_generation == after.known_metadata_generation);
    // One root change, one install.
    CHECK(catalogue2.installs() == installs_before + 1);
    CHECK(frontend->getattr("/").type == EntryType::directory);
    auto available_after_repair = metadata2.available_snapshot_view();
    REQUIRE(available_after_repair.has_value());
    CHECK(available_after_repair->generation >= writer_status.metadata_generation);
    // This metadata change only moved the catalogue root, so it must not force
    // FUSE to rebuild its namespace graph.
    CHECK(metadata2.available_namespace_revision() == namespace_revision_before);
    frontend->stop();

    CatalogueHintQueue catalogue2_hints(cluster.path() / "catalogue2-hints");
    TitleCollator collator2;
    CatalogueOrders orders2(collator2);
    CatalogueApi api(catalogue2, catalogue2_hints, orders2, counting_entropy());
    auto status_response = api.handle({.method = "GET",
                                       .path = "/api/v1/catalogue/status",
                                       .query = {},
                                       .headers = {},
                                       .body = {},
                                       .session = {}});
    REQUIRE(status_response.status == 200);
    auto status_json =
        Json::parse(std::string(status_response.body.begin(), status_response.body.end()));
    REQUIRE(status_json.find("metadata_generation") != nullptr);
    REQUIRE(status_json.find("known_metadata_generation") != nullptr);
    CHECK(status_json.find("metadata_generation")->asInt64() ==
          status_json.find("known_metadata_generation")->asInt64());

    n2.stop();
    n1.stop();
}

MACHA_TEST("hydration_catalogue", test_metadata_decoded_cache_ttl_recovers_missed_notice) {
    TestCluster cluster;
    const auto& keys = cluster.keys();
    auto c1 = config_for(cluster.path() / "metadata-ttl-1", cluster.keyfile(), free_port());
    auto c2 = config_for(cluster.path() / "metadata-ttl-2", cluster.keyfile(), free_port(),
                         {{"127.0.0.1", c1.port}});
    c1.replication = c2.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = 1;
    // Keep ordinary heartbeat propagation outside this test window. We install a
    // valid newer committed metadata head directly to simulate a generation notice
    // that was missed by node two; TTL validation must still discover it from replicas.
    c1.heartbeat = c2.heartbeat = 5s;
    c1.dead_after = c2.dead_after = 20s;

    BareNode n1(c1, keys);
    BareNode n2(c2, keys);

    // Establish genesis on the founder first. The joiner may legitimately reject
    // metadata reads with "waiting for bootstrap peer" during the brief interval
    // between start() and membership convergence, so retry its initial read rather
    // than turning that expected bootstrap state into an unhandled test failure.
    n1.start();
    REQUIRE(n1.wait_local_state_ready(10s));
    MetadataManager metadata1(n1, n1.local_state(), n1.metadata_server(), n1.store_context());
    const auto initial1 = metadata1.snapshot_view();
    n2.start();
    REQUIRE(n2.wait_local_state_ready(10s));
    // Node two's decoded cache lives by a clock the test steps.
    SteppedTime time;
    MetadataManager metadata2(n2, n2.local_state(), n2.metadata_server(), n2.store_context(), {},
                              time);

    std::optional<MetadataSnapshotView> initial2;
    REQUIRE(wait_until(
        [&] {
            try {
                auto view = metadata2.snapshot_view();
                if (view.generation != initial1.generation)
                    return false;
                initial2 = std::move(view);
                return true;
            } catch (const std::exception&) {
                return false;
            }
        },
        5s));
    REQUIRE(initial2.has_value());

    auto base = n1.metadata_replica().current();
    // The same tree under the next generation: what changed does not matter here.
    const auto same = decode_snapshot(base.payload);
    REQUIRE(same.namespace_root.has_value());

    MetadataRecord next;
    next.generation = base.generation + 1;
    next.previous = base.hash;
    next.payload = encode_snapshot_v14(same);
    next.hash = metadata_hash(next.generation, next.previous, next.payload);
    REQUIRE(n1.metadata_replica().store_commit(next));
    REQUIRE(n1.metadata_replica().accept_commit({next.generation, next.hash, 1, {n1.node_id()}}));

    // With no generation notice, the decoded view is legitimately reused until
    // the configured metadata TTL expires.
    CHECK(n2.known_metadata_generation() < next.generation);
    CHECK(metadata2.snapshot_view().generation == initial2->generation);
    time.advance(c2.metadata_cache - 1ms);
    CHECK(metadata2.snapshot_view().generation == initial2->generation);
    time.advance(1ms);
    REQUIRE(n2.known_metadata_generation() < next.generation);

    // Expiry must force a real metadata read, discover the newer committed head
    // and replace the decoded snapshot, even with no generation notice.
    auto refreshed = metadata2.snapshot_view();
    CHECK(refreshed.generation == next.generation);
    CHECK(n2.known_metadata_generation() >= next.generation);

    n2.stop();
    n1.stop();
}

MACHA_FAST_TEST("hydration_catalogue", test_catalogue_effective_music_artwork_resolution) {
    auto art = [](std::string_view seed) {
        return CatalogueArtwork{"cover", object_id(Bytes(seed.begin(), seed.end())), "image/jpeg"};
    };

    const auto old_art = art("old");
    const auto newest_a_art = art("newest-a");
    const auto newest_b_art = art("newest-b");
    const auto unknown_art = art("unknown");
    const auto track_art = art("track");
    const auto compilation_art = art("compilation");
    const auto explicit_artist_art = art("artist");

    CatalogueSnapshot snapshot;

    CatalogueItem artist;
    artist.id = "artist:test";
    artist.kind = CatalogueKind::artist;
    artist.title = "Test Artist";
    snapshot.items.emplace(artist.id, artist);

    CatalogueItem various;
    various.id = "artist:various";
    various.kind = CatalogueKind::artist;
    various.title = "Various Artists";
    snapshot.items.emplace(various.id, various);

    CatalogueItem old_album;
    old_album.id = "album:old";
    old_album.kind = CatalogueKind::album;
    old_album.title = "Old";
    old_album.parent_id = artist.id;
    old_album.year = 2020;
    old_album.artwork = {old_art};
    snapshot.items.emplace(old_album.id, old_album);

    CatalogueItem newest_b;
    newest_b.id = "album:2024-b";
    newest_b.kind = CatalogueKind::album;
    newest_b.title = "Newest B";
    newest_b.parent_id = artist.id;
    newest_b.year = 2024;
    newest_b.artwork = {newest_b_art};
    snapshot.items.emplace(newest_b.id, newest_b);

    CatalogueItem newest_a;
    newest_a.id = "album:2024-a";
    newest_a.kind = CatalogueKind::album;
    newest_a.title = "Newest A";
    newest_a.parent_id = artist.id;
    newest_a.year = 2024;
    newest_a.artwork = {newest_a_art};
    snapshot.items.emplace(newest_a.id, newest_a);

    CatalogueItem newer_bare;
    newer_bare.id = "album:2025-bare";
    newer_bare.kind = CatalogueKind::album;
    newer_bare.title = "Newer But Bare";
    newer_bare.parent_id = artist.id;
    newer_bare.year = 2025;
    snapshot.items.emplace(newer_bare.id, newer_bare);

    CatalogueItem unknown_album;
    unknown_album.id = "album:000-unknown";
    unknown_album.kind = CatalogueKind::album;
    unknown_album.title = "Unknown Date";
    unknown_album.parent_id = artist.id;
    unknown_album.artwork = {unknown_art};
    snapshot.items.emplace(unknown_album.id, unknown_album);

    CatalogueItem track;
    track.id = "track:old:1";
    track.kind = CatalogueKind::track;
    track.title = "Inherited Track";
    track.parent_id = old_album.id;
    snapshot.items.emplace(track.id, track);

    CatalogueItem explicit_track = track;
    explicit_track.id = "track:old:2";
    explicit_track.title = "Explicit Track";
    explicit_track.artwork = {track_art};
    snapshot.items.emplace(explicit_track.id, explicit_track);

    CatalogueItem bare_track = track;
    bare_track.id = "track:bare:1";
    bare_track.title = "Bare Track";
    bare_track.parent_id = newer_bare.id;
    snapshot.items.emplace(bare_track.id, bare_track);

    CatalogueItem compilation;
    compilation.id = "album:compilation";
    compilation.kind = CatalogueKind::album;
    compilation.title = "Compilation";
    compilation.parent_id = various.id;
    compilation.year = 2026;
    compilation.artwork = {compilation_art};
    snapshot.items.emplace(compilation.id, compilation);
    const auto view = CatalogueView::of(snapshot);

    CHECK(effective_catalogue_artwork(view, artist) == std::vector<CatalogueArtwork>{newest_a_art});
    CHECK(effective_catalogue_artwork(view, track) == std::vector<CatalogueArtwork>{old_art});
    CHECK(effective_catalogue_artwork(view, explicit_track) ==
          std::vector<CatalogueArtwork>{track_art});
    CHECK(effective_catalogue_artwork(view, bare_track).empty());
    CHECK(effective_catalogue_artwork(view, newer_bare).empty());

    CatalogueItem explicit_artist = artist;
    explicit_artist.artwork = {explicit_artist_art};
    CHECK(effective_catalogue_artwork(view, explicit_artist) ==
          std::vector<CatalogueArtwork>{explicit_artist_art});

    // Compilation artwork does not leak across track-artist relationships: only
    // albums whose release/album artist is this direct catalogue parent qualify.
    CHECK(effective_catalogue_artwork(view, artist) !=
          std::vector<CatalogueArtwork>{compilation_art});
    CHECK(artist.artwork.empty());
    CHECK(track.artwork.empty());
}

MACHA_FAST_TEST("hydration_catalogue", test_media_indexes_round_trip_and_older_shards_still_read) {
    CatalogueSnapshot snapshot;
    CatalogueItem item;
    item.id = "codec:index";
    item.kind = CatalogueKind::movie;
    item.title = "Index";
    item.revision = 1;
    item.updated_ns = 2000;
    item.added_ns = 1000;
    snapshot.items.emplace(item.id, item);
    const std::string media_id = "macha:" + std::string(64, 'b');
    const ObjectId index = object_id(Bytes{1, 2, 3});
    snapshot.media_indexes.emplace(media_id, index);
    const auto roundtrip = decode_catalogue(encode_catalogue(snapshot));
    REQUIRE(roundtrip.media_indexes.contains(media_id));
    CHECK(roundtrip.media_indexes.at(media_id) == index);
    CHECK(roundtrip.items.at(item.id) == item);

    // Shards written before media indexes (MCAT0021), before a book's fields
    // (MCAT0022) and before the time added (MCAT0023) are data already on disk and must still read.
    // Their item layout is written here as it was.
    const auto older_item = [&](Writer& w) {
        w.string(item.id);
        w.u8(static_cast<uint8_t>(item.kind));
        w.string(item.title);
        w.string(item.sort_title);
        w.string(item.synopsis);
        w.u8(0); // no parent
        for (int i = 0; i < 5; ++i)
            w.u8(0); // year, season, episode, disc, track absent
        w.u32(0);    // aliases
        w.u32(0);    // external ids
        w.u32(0);    // media ids
        w.u32(0);    // artwork
        w.u64(item.revision);
        w.i64(item.updated_ns);
    };
    {
        Writer w;
        w.raw(std::array<uint8_t, 8>{'M', 'C', 'A', 'T', '0', '0', '2', '1'});
        w.u32(1);
        older_item(w);
        w.u32(0); // profiles; no index section
        const auto read_back = decode_catalogue(w.take());
        CHECK(read_back.items.contains(item.id));
        CHECK(read_back.media_indexes.empty());
    }
    {
        Writer w;
        w.raw(std::array<uint8_t, 8>{'M', 'C', 'A', 'T', '0', '0', '2', '2'});
        w.u32(1);
        older_item(w);
        w.u32(0); // profiles
        w.u32(1); // one index
        w.string(media_id);
        w.fixed(index.bytes);
        const auto read_back = decode_catalogue(w.take());
        REQUIRE(read_back.items.contains(item.id));
        CHECK(read_back.items.at(item.id).author_ids.empty());
        CHECK(read_back.items.at(item.id).series.empty());
        CHECK(read_back.media_indexes.at(media_id) == index);
    }
    {
        Writer w;
        w.raw(std::array<uint8_t, 8>{'M', 'C', 'A', 'T', '0', '0', '2', '3'});
        w.u32(1);
        older_item(w);
        w.u32(0); // authors
        w.u32(0); // series
        for (int i = 0; i < 3; ++i)
            w.u8(0); // language, publisher, date absent
        w.u32(0);    // profiles
        w.u32(0);    // indexes
        const auto read_back = decode_catalogue(w.take());
        REQUIRE(read_back.items.contains(item.id));
        CHECK(read_back.items.at(item.id).added_ns == item.updated_ns);
    }
}

MACHA_TEST("hydration_catalogue",
           test_catalogue_on_one_node_predicts_caches_and_protects_its_control_objects) {
    // CatalogueManager, MachaDFS and the catalogue predictor on one node:
    // prediction resolves against real file manifests; the media-id index and
    // the decoded catalogue survive unrelated namespace and metadata churn;
    // macOS NFC callbacks find NFD-persisted names; a cold load needs no local
    // artwork; CONTROL GC spares a future root's staging; and a catalogue whose
    // CONTROL manifest vanished fails repair closed while serving its snapshot.
    CatalogueNode node("catalogue-node");

    // Prediction advances within a season, crosses into the next season, and
    // advances a movie collection; every predicted run begins at extent zero.
    {
        node.mkdir("/TV");
        node.mkdir("/Movies");
        const auto make_file = [&](const std::string& path, uint8_t value) {
            (void)node.write(path, Bytes(2 * 1024 * 1024 + 12345, value));
            auto entry = node.filesystem().getattr(path);
            REQUIRE(entry.extents.size() >= 3);
            return entry;
        };
        const auto ep1_file = make_file("/TV/s01e01.mkv", 31);
        const auto ep2_file = make_file("/TV/s01e02.mkv", 32);
        const auto ep3_file = make_file("/TV/s02e01.mkv", 33);
        const auto movie1_file = make_file("/Movies/one.mkv", 41);
        const auto movie2_file = make_file("/Movies/two.mkv", 42);

        const auto show = node.upsert("show:test", CatalogueKind::show, "Test Show");
        const auto add = [&](CatalogueItem item) { return node.catalogue().upsert(item); };
        CatalogueItem season1;
        season1.id = "season:test:1";
        season1.kind = CatalogueKind::season;
        season1.title = "Season 1";
        season1.parent_id = show.id;
        season1.season_number = 1;
        season1 = add(season1);
        auto season2 = season1;
        season2.id = "season:test:2";
        season2.title = "Season 2";
        season2.season_number = 2;
        season2 = add(season2);
        const auto episode = [&](std::string id, std::string title, const CatalogueItem& season,
                                 int number, const FsEntry& file) {
            CatalogueItem item;
            item.id = std::move(id);
            item.kind = CatalogueKind::episode;
            item.title = std::move(title);
            item.parent_id = season.id;
            item.season_number = season.season_number;
            item.episode_number = number;
            item.media_ids = {file_media_id(file)};
            return add(item);
        };
        (void)episode("episode:test:1:1", "One", season1, 1, ep1_file);
        (void)episode("episode:test:1:2", "Two", season1, 2, ep2_file);
        (void)episode("episode:test:2:1", "Three", season2, 1, ep3_file);
        // Movies bind by plain and by prefixed path as well as by media id.
        CatalogueItem movie1;
        movie1.id = "movie:test:1";
        movie1.kind = CatalogueKind::movie;
        movie1.title = "First Film";
        movie1.year = 2001;
        movie1.external_ids["collection"] = "test-films";
        movie1.media_ids = {"/Movies/one.mkv"};
        (void)add(movie1);
        auto movie2 = movie1;
        movie2.id = "movie:test:2";
        movie2.title = "Second Film";
        movie2.year = 2003;
        movie2.media_ids = {"path:/Movies/two.mkv"};
        (void)add(movie2);

        HydrationConfig prediction_config;
        prediction_config.catalogue_lookahead = 1;
        PlaybackTracker tracker;
        CatalogueSequenceHintProvider predictor(tracker, node.filesystem(), node.catalogue(),
                                                prediction_config);
        const auto check_prediction = [&](const std::string& path, const FsEntry& current,
                                          const FsEntry& expected, const char* reason) {
            auto active = tracker.open(path, current);
            tracker.progress(active, 0);
            auto predicted = predictor.hints();
            REQUIRE(predicted.size() == 1);
            CHECK(predicted[0].reason == reason);
            REQUIRE(!predicted[0].objects.empty());
            CHECK(predicted[0].objects.front() == expected.extents.front().id);
            CHECK(predicted[0].objects.size() == expected.extents.size());
            tracker.close(active);
        };
        check_prediction("/TV/s01e01.mkv", ep1_file, ep2_file, "next_episode");
        check_prediction("/TV/s01e02.mkv", ep2_file, ep3_file, "next_episode");
        check_prediction("/Movies/one.mkv", movie1_file, movie2_file, "next_movie");
    }

    // An already resolved, content-addressed media id survives unrelated
    // namespace churn; a new id is a miss that rebuilds, after which both resolve.
    {
        node.mkdir("/media");
        const auto a_id = node.write("/media/a.mkv", pattern(32 * 1024 + 17));
        auto first = node.filesystem().find_media(a_id);
        REQUIRE(first.has_value());
        CHECK(first->first == "/media/a.mkv");
        node.mkdir("/noise");
        auto cached = node.filesystem().find_media(a_id);
        REQUIRE(cached.has_value());
        CHECK(cached->first == "/media/a.mkv");
        CHECK(file_media_id(cached->second) == a_id);
        const auto b_id = node.write("/media/b.mkv", pattern(48 * 1024 + 29));
        CHECK(b_id != a_id);
        auto second = node.filesystem().find_media(b_id);
        REQUIRE(second.has_value());
        CHECK(second->first == "/media/b.mkv");
        REQUIRE(node.filesystem().find_media(a_id).has_value());

        // The index follows renames and removals, and content held at two
        // paths still resolves while either remains.
        node.filesystem().rename("/media/b.mkv", "/media/b-renamed.mkv");
        auto renamed = node.filesystem().find_media(b_id);
        REQUIRE(renamed.has_value());
        CHECK(renamed->first == "/media/b-renamed.mkv");
        const auto twin_id = node.write("/media/a-copy.mkv", pattern(32 * 1024 + 17));
        CHECK(twin_id == a_id);
        REQUIRE(node.filesystem().find_media(a_id).has_value());
        node.filesystem().unlink("/media/a.mkv");
        auto survivor = node.filesystem().find_media(a_id);
        REQUIRE(survivor.has_value());
        CHECK(survivor->first == "/media/a-copy.mkv");
        node.filesystem().unlink("/media/a-copy.mkv");
        CHECK(!node.filesystem().find_media(a_id).has_value());
        CHECK(node.filesystem().find_media(b_id).has_value());
    }

#if defined(__APPLE__)
    // The runtime alias index resolves NFC callbacks to the exact persisted NFD
    // spelling instead of rewriting the metadata representation, and a new NFC
    // leaf under an NFD parent keeps the stored parent spelling.
    {
        node.mkdir("/Music");
        const std::string nfd_dir = "/Music/Cafe\xcc\x81 del Sol";
        const std::string nfd_file = nfd_dir + "/01.Clanmor - Na Buachailli\xcc\x81 lainn.mp3";
        const std::string nfc_dir = "/Music/Caf\xc3\xa9 del Sol";
        const std::string nfc_file = nfc_dir + "/01.Clanmor - Na Seachaill\xc3\xad lainn.mp3";
        node.metadata().mutate_delta([&](MetadataSnapshot&, MetadataDelta& delta) {
            FsEntry dir;
            dir.type = EntryType::directory;
            dir.mode = 0755;
            dir.uid = getuid();
            dir.gid = getgid();
            dir.ctime_ns = dir.mtime_ns = wall_time_ns();
            delta.upsert_entries[nfd_dir] = dir;
            FsEntry file;
            file.type = EntryType::file;
            file.mode = 0644;
            file.uid = getuid();
            file.gid = getgid();
            file.ctime_ns = file.mtime_ns = wall_time_ns();
            delta.upsert_entries[nfd_file] = file;
        });
        CHECK(node.filesystem().getattr(nfc_dir).type == EntryType::directory);
        CHECK(node.filesystem().getattr(nfc_file).type == EntryType::file);
        auto listed = node.filesystem().readdir(nfc_dir);
        REQUIRE(listed.size() == 1);
        CHECK(listed.front().first == "01.Clanmor - Na Buachailli\xcc\x81 lainn.mp3");
        const std::string new_nfc = nfc_dir + "/Macha Caf\xc3\xa9 Test.mp3";
        node.filesystem().create_file(new_nfc, 0644, getuid(), getgid());
        // Stored under the directory's name as it is, not a normalised one.
        const auto nodes = node.filesystem().namespace_nodes();
        CHECK(namespace_entry(node.metadata().snapshot(), &nodes,
                              nfd_dir + "/Macha Caf\xc3\xa9 Test.mp3")
                  .has_value());
        CHECK(node.filesystem().getattr(new_nfc).type == EntryType::file);
    }
#endif

    // A cold load from the sharded CONTROL representation is ready without the
    // referenced artwork DATA held locally.
    {
        auto item = node.upsert("test:movie:artwork-missing", CatalogueKind::movie,
                                "Catalogue Still Loads");
        const auto artwork = node.catalogue().put_artwork(
            item.id, "poster", "image/jpeg", Bytes{0x01, 0x02, 0x03, 0x04}, item.revision);
        REQUIRE(node.node().store_node().data().remove(artwork.id));
        REQUIRE(!node.node().store_node().data().has(artwork.id));
        CatalogueManager reloaded(node.node(), node.node().metadata_server(),
                                  node.node().store_context(), node.metadata());
        reloaded.repair_once();
        const auto status = reloaded.status();
        CHECK(status.ready);
        CHECK(status.artwork_objects == 1);
        CHECK(status.local_artwork_objects == 0);
        auto loaded = reloaded.get(item.id);
        REQUIRE(loaded.has_value());
        CHECK(loaded->title == item.title);
    }

    // CONTROL publication is data-before-metadata: the catalogue's CONTROL
    // epoch moves when a new root is installed, and a removal judged in an
    // earlier epoch does not run. The sweep that reads the epoch is the
    // store's (Dagda's LedgerCollector.AControlObjectStagedInTheCurrentEpochIsKept
    // and .AControlRemovalNeverRacesANewEpoch).
    {
        REQUIRE(wait_until([&] {
            try {
                node.catalogue().repair_once();
                return node.catalogue().status().ready;
            } catch (...) {
                return false;
            }
        }));
        const auto before = node.catalogue().control_epoch();
        REQUIRE(before.has_value());
        bool ran = false;
        CHECK(node.catalogue().within_control_epoch(before->sequence, [&] { ran = true; }));
        CHECK(ran);
        (void)node.upsert("movie:control-publication-fence", CatalogueKind::movie,
                          "Control Publication Fence");
        const auto after = node.catalogue().control_epoch();
        REQUIRE(after.has_value());
        CHECK(after->sequence > before->sequence);
        ran = false;
        CHECK(!node.catalogue().within_control_epoch(before->sequence, [&] { ran = true; }));
        CHECK(!ran);
    }

    // A warm immutable catalogue stays usable when ordinary metadata moves on
    // without changing catalogue_root, even with its CONTROL manifest gone:
    // definitely_absent answers from the decoded view, and repair fails closed.
    {
        auto committed = node.upsert("test:movie:1", CatalogueKind::movie, "Cached Movie");
        CHECK(committed.title == "Cached Movie");
        const auto status = node.catalogue().status();
        REQUIRE(status.root.has_value());
        REQUIRE(node.node().store_node().control().remove(*status.root));
        auto root = node.filesystem().getattr("/");
        ++root.version;
        ++root.mtime_ns;
        node.metadata().mutate_delta(
            [&](MetadataSnapshot&, MetadataDelta& delta) { delta.upsert_entries["/"] = root; });
        auto cached = node.catalogue().get("test:movie:1");
        REQUIRE(cached.has_value());
        CHECK(cached->title == "Cached Movie");
        CHECK(node.catalogue().definitely_absent("test:movie:missing"));
        bool repair_failed = false;
        try {
            node.catalogue().repair_once();
        } catch (const CatalogueUnavailable&) {
            repair_failed = true;
        }
        CHECK(repair_failed);
        auto after_repair = node.catalogue().get("test:movie:1");
        REQUIRE(after_repair.has_value());
        CHECK(after_repair->title == "Cached Movie");
    }
}

// A catalogue write encodes only the shards it touches, and the catalogue it
// leaves is the one a reader loading the root from scratch finds: every item
// in its own shard, none left behind in a shard it moved out of or was
// removed from.
MACHA_TEST("hydration_catalogue",
           test_a_catalogue_write_touches_its_own_shards_and_leaves_a_whole_catalogue) {
    CatalogueNode node("catalogue-shards");
    auto& catalogue = node.catalogue();
    const auto item_of = [](int n, const std::string& title) {
        CatalogueItem item;
        item.id = "movie:shard:" + std::to_string(n);
        item.kind = CatalogueKind::movie;
        item.title = title;
        return item;
    };
    const auto agrees = [&] {
        CatalogueManager from_root(node.node(), node.node().metadata_server(),
                                   node.node().store_context(), node.metadata());
        from_root.repair_once();
        const auto loaded = from_root.snapshot();
        const auto held = catalogue.snapshot();
        CHECK(loaded.items == held.items);
        CHECK(loaded.media_profiles == held.media_profiles);
        CHECK(loaded.media_indexes == held.media_indexes);
        return loaded.items == held.items;
    };

    std::vector<CatalogueItem> many;
    for (int i = 0; i < 300; ++i)
        many.push_back(item_of(i, "Title " + std::to_string(i)));
    (void)catalogue.upsert_many(many);
    REQUIRE(agrees());
    for (const int n : {3, 77, 150, 299})
        (void)catalogue.upsert(item_of(n, "Retitled " + std::to_string(n)));
    REQUIRE(agrees());
    for (const int n : {5, 77, 201})
        CHECK(catalogue.erase("movie:shard:" + std::to_string(n)));
    REQUIRE(agrees());
    (void)catalogue.upsert(item_of(1000, "Added"));
    const std::string index = R"({"status":"ok","schema_version":1,"streams":[]})";
    catalogue.put_media_index("macha:" + std::string(64, 'd'), Bytes(index.begin(), index.end()));
    REQUIRE(agrees());
    CHECK(catalogue.snapshot().items.size() == 300 - 3 + 1);
    CHECK(!catalogue.get("movie:shard:77").has_value());
    CHECK(catalogue.get("movie:shard:150")->title == "Retitled 150");
}

MACHA_FAST_TEST("hydration_catalogue", test_a_page_resumes_after_its_cursor_and_never_repeats) {
    const auto json_body_code = [](const HttpResponse& response) {
        const auto body = Json::parse(std::string(response.body.begin(), response.body.end()));
        return body.find("error")->find("code")->asString();
    };
    const auto page_of = [&](std::map<std::string, std::string, std::less<>> query) {
        HttpRequest request;
        for (auto& [name, value] : query)
            request.query[name] = value;
        PageQuery page;
        const auto bad = read_page_query(request, page);
        return std::pair{page,
                         bad ? std::optional<std::string>(json_body_code(*bad)) : std::nullopt};
    };
    const auto key = [](const std::string& entry) -> std::string_view { return entry; };

    // Without a limit, one page holds everything and says nothing follows.
    std::vector<std::string> keys{"a", "c", "e", "g"};
    auto range = page_range(keys, key, page_of({}).first);
    CHECK(range.begin == 0);
    CHECK(range.end == 4);
    CHECK(!range.next_cursor);

    // Pages of two; an entry inserted behind the cursor is not seen, one
    // ahead of it is, and none is seen twice.
    range = page_range(keys, key, page_of({{"limit", "2"}}).first);
    CHECK(range.begin == 0);
    CHECK(range.end == 2);
    REQUIRE(range.next_cursor.has_value());
    keys = {"a", "b", "c", "d", "e", "g"};
    auto [next, bad] = page_of({{"limit", "2"}, {"cursor", *range.next_cursor}});
    REQUIRE(!bad);
    range = page_range(keys, key, next);
    CHECK(keys[range.begin] == "d");
    CHECK(keys[range.end - 1] == "e");
    REQUIRE(range.next_cursor.has_value());
    range = page_range(keys, key, page_of({{"limit", "2"}, {"cursor", *range.next_cursor}}).first);
    CHECK(keys[range.begin] == "g");
    CHECK(range.end == keys.size());
    CHECK(!range.next_cursor);

    // A cursor whose entry was removed still resumes after its key.
    range = page_range(std::vector<std::string>{"a", "e"}, key,
                       page_of({{"cursor", page_cursor("c")}}).first);
    CHECK(range.begin == 1);

    CHECK(page_of({{"limit", "0"}}).second == "bad_limit");
    CHECK(page_of({{"limit", "1001"}}).second == "bad_limit");
    CHECK(page_of({{"limit", "ten"}}).second == "bad_limit");
    CHECK(page_of({{"cursor", "xyz"}}).second == "bad_cursor");
    CHECK(page_of({{"cursor", "abc"}}).second == "bad_cursor");
    CHECK(page_cursor_key(page_cursor("any key / \xff")) == "any key / \xff");
}

MACHA_TEST("hydration_catalogue", test_catalogue_lists_page_in_title_order) {
    CatalogueNode node("catalogue-paging");
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy());
    for (int i = 0; i < 25; ++i)
        (void)node.upsert("movie:" + std::to_string(100 + i), CatalogueKind::movie,
                          "Paging " + std::string(1, static_cast<char>('z' - i)));
    const auto get = [&](std::string path, std::map<std::string, std::string, std::less<>> query) {
        auto request = api_request("GET", std::move(path));
        for (auto& [name, value] : query)
            request.query[name] = value;
        auto response = api.handle(request);
        REQUIRE(response.status == 200);
        return Json::parse(std::string(response.body.begin(), response.body.end()));
    };
    const auto ids = [](const Json& body) {
        std::vector<std::string> out;
        for (const auto& item : body.find("items")->asArray())
            out.push_back(item.find("id")->asString());
        return out;
    };

    // Whole, in title order (the titles run against the ids), with nothing to
    // follow.
    const auto whole = get("/api/v1/catalogue/items", {});
    const auto all = ids(whole);
    CHECK(all.size() == 25);
    CHECK(std::is_sorted(all.rbegin(), all.rend()));
    CHECK(whole.find("next_cursor")->isNull());

    // Pages of ten give every item once, in the same order.
    std::vector<std::string> paged;
    std::map<std::string, std::string, std::less<>> query{{"limit", "10"}};
    size_t pages = 0;
    for (;;) {
        const auto body = get("/api/v1/catalogue/items", query);
        const auto page = ids(body);
        CHECK(page.size() <= 10);
        paged.insert(paged.end(), page.begin(), page.end());
        ++pages;
        if (body.find("next_cursor")->isNull())
            break;
        query["cursor"] = body.find("next_cursor")->asString();
        REQUIRE(pages < 10);
    }
    CHECK(pages == 3);
    CHECK(paged == all);

    // Search pages through its ranking the same way.
    std::vector<std::string> found;
    query = {{"q", "Paging"}, {"limit", "7"}};
    for (pages = 0;; ++pages) {
        REQUIRE(pages < 10);
        const auto body = get("/api/v1/catalogue/search", query);
        const auto page = ids(body);
        CHECK(body.find("total")->asInt64() == 25);
        found.insert(found.end(), page.begin(), page.end());
        if (body.find("next_cursor")->isNull())
            break;
        query["cursor"] = body.find("next_cursor")->asString();
    }
    auto sorted = found;
    std::sort(sorted.rbegin(), sorted.rend());
    CHECK(sorted == all);

    auto bad = api_request("GET", "/api/v1/catalogue/items");
    bad.query["cursor"] = "not-hex";
    CHECK(api.handle(bad).status == 400);
}

MACHA_TEST("hydration_catalogue", test_the_items_route_sorts_filters_and_places_a_page) {
    CatalogueNode node("catalogue-items-route");
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy());
    using Query = std::map<std::string, std::string, std::less<>>;
    const auto ask = [&](Query query) {
        auto request = api_request("GET", "/api/v1/catalogue/items");
        for (auto& [name, value] : query) {
            request.query[name] = value;
            request.query_all[name] = {value};
        }
        return api.handle(request);
    };
    const auto get = [&](Query query) {
        const auto response = ask(std::move(query));
        REQUIRE(response.status == 200);
        return api_body(response);
    };
    const auto refusal = [&](Query query) {
        const auto response = ask(std::move(query));
        CHECK(response.status == 400);
        return api_body(response).find("error")->asString();
    };
    const auto ids = [](const Json& body) {
        std::vector<std::string> out;
        for (const auto& item : body.find("items")->asArray())
            out.push_back(item.find("id")->asString());
        return out;
    };
    using Ids = std::vector<std::string>;

    const auto put = [&](std::string id, CatalogueKind kind, std::string title,
                         std::optional<int32_t> year = {}, std::optional<std::string> parent = {},
                         std::optional<int32_t> number = {}) {
        CatalogueItem item;
        item.id = std::move(id);
        item.kind = kind;
        item.title = std::move(title);
        item.year = year;
        item.parent_id = std::move(parent);
        if (kind == CatalogueKind::season)
            item.season_number = number;
        else
            item.track_number = number;
        (void)node.catalogue().upsert(item);
    };
    put("movie:1", CatalogueKind::movie, "The Copper Lantern", 2004);
    put("movie:2", CatalogueKind::movie, "Amber Tide 10", 1999);
    put("movie:3", CatalogueKind::movie, "Amber Tide 9");
    put("movie:4", CatalogueKind::movie, "Dunlin", 2011);
    put("artist:1", CatalogueKind::artist, "The Quarry Hands");
    put("album:1", CatalogueKind::album, "Slate", 2010, "artist:1");
    put("album:2", CatalogueKind::album, "Tallow", 2001, "artist:1");
    put("track:1", CatalogueKind::track, "Zinc", {}, "album:1", 1);
    put("track:2", CatalogueKind::track, "Alder", {}, "album:1", 2);

    // By title: the article dropped, digits as numbers.
    const Ids by_title{"movie:3", "movie:2", "movie:1", "movie:4"};
    const auto whole = get({{"type", "movie"}});
    CHECK(ids(whole) == by_title);
    CHECK(whole.find("total")->asInt64() == 4);
    CHECK(whole.find("offset")->asInt64() == 0);
    CHECK(whole.find("next_cursor")->isNull());
    CHECK(whole.find("root")->asString() == to_string(*node.catalogue().status().root));
    CHECK(ids(get({{"type", "movie"}, {"sort", "-title"}})) ==
          Ids(by_title.rbegin(), by_title.rend()));
    CHECK((ids(get({{"type", "movie"}, {"sort", "year"}})) ==
           Ids{"movie:2", "movie:1", "movie:4", "movie:3"}));
    CHECK((ids(get({{"type", "movie"}, {"sort", "-year"}})) ==
           Ids{"movie:4", "movie:1", "movie:2", "movie:3"}));
    CHECK((ids(get({{"type", "movie"}, {"sort", "added"}})) ==
           Ids{"movie:1", "movie:2", "movie:3", "movie:4"}));
    CHECK(ids(get({{"type", "movie"}, {"sort", "-added"}, {"limit", "1"}})) == Ids{"movie:4"});

    // A prefix is of the title as sorted, and `total` counts what it keeps.
    const auto amber = get({{"type", "movie"}, {"title_prefix", "amber"}, {"limit", "1"}});
    CHECK(ids(amber) == Ids{"movie:3"});
    CHECK(amber.find("total")->asInt64() == 2);
    CHECK(ids(get({{"type", "movie"}, {"title_prefix", "copper"}})) == Ids{"movie:1"});
    CHECK((ids(get({{"type", "movie"}, {"title_from", "c"}})) == Ids{"movie:1", "movie:4"}));
    CHECK(get({{"type", "movie"}, {"title_from", "c"}}).find("offset")->asInt64() == 2);

    // A window at an offset, and the cursor that goes on from it.
    const auto window = get({{"type", "movie"}, {"offset", "1"}, {"limit", "2"}});
    CHECK((ids(window) == Ids{"movie:2", "movie:1"}));
    CHECK(window.find("offset")->asInt64() == 1);
    const auto cursor = window.find("next_cursor")->asString();
    const auto rest = get({{"type", "movie"}, {"cursor", cursor}});
    CHECK(ids(rest) == Ids{"movie:4"});
    CHECK(rest.find("offset")->asInt64() == 3);
    const auto past = get({{"type", "movie"}, {"offset", "9"}});
    CHECK(ids(past).empty());
    CHECK(past.find("total")->asInt64() == 4);

    // Within a set: by number, but an artist's albums by year. An entry names
    // what it is within, nearest first.
    const auto tracks = get({{"parent", "album:1"}});
    CHECK((ids(tracks) == Ids{"track:1", "track:2"}));
    CHECK((ids(get({{"parent", "album:1"}, {"sort", "title"}})) == Ids{"track:2", "track:1"}));
    CHECK((ids(get({{"parent", "artist:1"}})) == Ids{"album:2", "album:1"}));
    const auto& track = tracks.find("items")->asArray().front();
    CHECK(track.find("added_ns")->asInt64() > 0);
    const auto& ancestors = track.find("ancestors")->asArray();
    REQUIRE(ancestors.size() == 2);
    CHECK(ancestors[0].find("id")->asString() == "album:1");
    CHECK(ancestors[0].find("kind")->asString() == "album");
    CHECK(ancestors[0].find("title")->asString() == "Slate");
    CHECK(ancestors[0].find("year")->asInt64() == 2010);
    CHECK(ancestors[1].find("id")->asString() == "artist:1");
    CHECK(ancestors[1].find("year")->isNull());

    // Refused, each by its own code.
    CHECK(refusal({{"sort", "size"}}) == "bad_sort");
    CHECK(refusal({{"sort", "number"}}) == "bad_sort");
    CHECK(refusal({{"sort", "number"}, {"author", "author:1"}}) == "bad_sort");
    CHECK(refusal({{"offset", "-1"}}) == "bad_offset");
    CHECK(refusal({{"offset", "two"}}) == "bad_offset");
    CHECK(refusal({{"offset", "1"}, {"cursor", cursor}}) == "bad_query");
    CHECK(refusal({{"title_from", "a"}, {"cursor", cursor}}) == "bad_query");
    CHECK(refusal({{"title_from", "a"}, {"offset", "1"}}) == "bad_query");
    CHECK(refusal({{"title_from", "a"}, {"sort", "year"}}) == "bad_query");
    CHECK(refusal({{"title_prefix", std::string(257, 'a')}}) == "bad_query");
    CHECK(refusal({{"cursor", "beef"}}) == "bad_cursor");
    CHECK(refusal({{"sort", "year"}, {"cursor", cursor}}) == "bad_cursor");

    // Other articles order the list otherwise, so the cursor is refused.
    node.catalogue().set_articles({"dunlin"});
    CHECK(refusal({{"type", "movie"}, {"cursor", cursor}}) == "stale_cursor");
    CHECK(ids(get({{"type", "movie"}, {"title_prefix", "the c"}})) == Ids{"movie:1"});
}

MACHA_TEST("hydration_catalogue", test_the_items_route_answers_named_items) {
    CatalogueNode node("catalogue-items-named");
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy());
    CatalogueItem author;
    author.id = "author:1";
    author.kind = CatalogueKind::author;
    author.title = "Orla Fennick";
    (void)node.catalogue().upsert(author);
    CatalogueItem book;
    book.id = "book:1";
    book.kind = CatalogueKind::book;
    book.title = "Salt Roads";
    book.author_ids = {"author:1", "author:gone"};
    (void)node.catalogue().upsert(book);

    auto request = api_request("GET", "/api/v1/catalogue/items");
    const auto name = [&](std::vector<std::string> wanted) {
        request.query["ids"] = wanted.front();
        request.query_all["ids"] = std::move(wanted);
    };
    // In the order asked for; one that is not here is left out.
    name({"book:1", "movie:none", "author:1"});
    const auto body = api_body(api.handle(request));
    const auto& items = body.find("items")->asArray();
    REQUIRE(items.size() == 2);
    CHECK(items[0].find("id")->asString() == "book:1");
    CHECK(items[1].find("id")->asString() == "author:1");
    CHECK(body.find("total")->asInt64() == 2);
    CHECK(body.find("next_cursor")->isNull());

    // A book names the authors and series the catalogue has.
    const auto& references = items[0].find("references")->asArray();
    REQUIRE(references.size() == 1);
    CHECK(references[0].find("id")->asString() == "author:1");
    CHECK(references[0].find("kind")->asString() == "author");
    CHECK(references[0].find("title")->asString() == "Orla Fennick");

    name(std::vector<std::string>(101, "book:1"));
    CHECK(api_body(api.handle(request)).find("error")->asString() == "bad_query");
    // A limit may stand beside them, but not leave one out.
    const auto limited = [&](const std::string& limit) {
        request.query["limit"] = limit;
        request.query_all["limit"] = {limit};
        return api_body(api.handle(request));
    };
    name({"book:1", "author:1"});
    const auto both = limited("2");
    REQUIRE(both.find("items") != nullptr);
    CHECK(both.find("items")->asArray().size() == 2);
    for (const auto* bad : {"1", "x"}) {
        const auto answer = limited(bad);
        REQUIRE(answer.find("status") != nullptr);
        CHECK(answer.find("status")->asString() == "bad_limit");
    }
    request.query.erase("limit");
    request.query_all.erase("limit");

    name({"book:1"});
    request.query["type"] = "book";
    CHECK(api_body(api.handle(request)).find("error")->asString() == "bad_query");
}

MACHA_TEST("hydration_catalogue", test_the_shard_feed_changes_only_where_the_catalogue_did) {
    CatalogueNode node("catalogue-shards");
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy());
    for (int i = 0; i < 20; ++i)
        (void)node.upsert("movie:" + std::to_string(i), CatalogueKind::movie,
                          "Feed " + std::to_string(i));
    (void)node.catalogue().put_artwork("movie:3", "poster", "image/jpeg", Bytes{1, 2, 3});

    const auto list = [&] {
        const auto response = api.handle(api_request("GET", "/api/v1/catalogue/shards"));
        REQUIRE(response.status == 200);
        return api_body(response);
    };
    const auto shard = [&](const std::string& id) {
        return api.handle(api_request("GET", "/api/v1/catalogue/shards/" + id));
    };
    const auto ids_of = [](const Json& body) {
        std::vector<std::string> out;
        for (const auto& entry : body.find("shards")->asArray())
            out.push_back(entry.find("id")->isNull() ? "" : entry.find("id")->asString());
        return out;
    };

    const auto before = list();
    CHECK(before.find("root")->asString() == to_string(*node.catalogue().status().root));
    CHECK(before.find("articles")->asArray().size() == 3);
    const auto old_ids = ids_of(before);
    REQUIRE(old_ids.size() == catalogue_shard_count);

    // Every item is in the shard its id hashes to, with nothing in it that
    // could change while the shard does not.
    std::set<std::string> seen;
    for (size_t slot = 0; slot < old_ids.size(); ++slot) {
        CHECK(before.find("shards")->asArray()[slot].find("index")->asInt64() ==
              static_cast<int64_t>(slot));
        if (old_ids[slot].empty())
            continue;
        const auto response = shard(old_ids[slot]);
        REQUIRE(response.status == 200);
        CHECK(response.headers.at("Cache-Control") == "private, max-age=31536000, immutable");
        const auto body = api_body(response);
        for (const auto& item : body.find("items")->asArray()) {
            const auto id = item.find("id")->asString();
            CHECK(catalogue_shard(id) == slot);
            CHECK(seen.insert(id).second);
            CHECK(item.find("added_ns")->asInt64() > 0);
            for (const auto* name :
                 {"availability", "effective_artwork", "ancestors", "references"})
                CHECK(item.find(name) == nullptr);
            for (const auto& art : item.find("artwork")->asArray())
                CHECK(art.find("url") == nullptr);
            CHECK(item.find("artwork")->asArray().size() == (id == "movie:3" ? 1u : 0u));
        }
    }
    CHECK(seen.size() == 20);

    // One item's change moves the root and that item's shard alone; the shard
    // it replaced is gone.
    (void)node.upsert("movie:7", CatalogueKind::movie, "Feed changed");
    const auto after = list();
    CHECK(after.find("root")->asString() != before.find("root")->asString());
    const auto new_ids = ids_of(after);
    for (size_t slot = 0; slot < new_ids.size(); ++slot)
        CHECK((new_ids[slot] != old_ids[slot]) == (slot == catalogue_shard("movie:7")));
    const auto gone = shard(old_ids[catalogue_shard("movie:7")]);
    CHECK(gone.status == 404);
    CHECK(api_body(gone).find("error")->asString() == "stale_shard");
    CHECK(shard("not-an-id").status == 404);
}

MACHA_TEST("hydration_catalogue", test_the_media_routes_say_why_the_engine_could_not_answer) {
    // The keyframe and profile routes over an engine that fails in each way
    // it can: a failure the engine names is 422 with its code and the
    // engine's reason; an engine that is not here, media that is not here,
    // and an identity that is not immutable each have their own code. None
    // is a 5xx: the client decides whether another node is worth asking.
    CatalogueNode node("catalogue-media-errors");
    const std::map<std::string, MediaFailure> failures{
        {"macha:unreadable", MediaFailure::unreadable},
        {"macha:unsupported", MediaFailure::unsupported},
        {"macha:timed-out", MediaFailure::timed_out}};
    const std::map<std::string, std::string> reasons{{"macha:unreadable", "source_unreadable"},
                                                     {"macha:unsupported", "source_unsupported"},
                                                     {"macha:timed-out", "source_read_timed_out"}};
    const auto engine = [&](const std::string& id) {
        if (const auto found = failures.find(id); found != failures.end())
            throw MediaError(found->second, "the engine could not read " + id);
    };
    std::vector<std::string> asked;
    CatalogueApi api(
        node.catalogue(), node.hints(), node.orders(), counting_entropy(),
        [&](const std::vector<std::string>& ids) -> size_t {
            // Background profiling takes only this one.
            return ids == std::vector<std::string>{"macha:queued"} ? 1 : 0;
        },
        [&](const std::string& id) -> std::optional<MediaProbeResult> {
            asked.push_back(id);
            engine(id);
            if (id == "macha:no-engine")
                throw MediaEngineUnavailable();
            if (id == "macha:broken")
                throw std::runtime_error("the profile could not be stored");
            return std::nullopt;
        },
        std::chrono::hours(24 * 30), {},
        [&](const std::string& id) -> std::optional<Bytes> {
            asked.push_back(id);
            engine(id);
            return std::nullopt;
        });
    const auto get = [&](const std::string& id, const std::string& route) {
        return api.handle(api_request("GET", "/api/v1/catalogue/media/" + id + "/" + route));
    };
    const auto refusal = [](const HttpResponse& response) {
        const auto body = api_body(response);
        CHECK(!body.find("message")->asString().empty());
        return body;
    };

    for (const auto& [id, reason] : reasons) {
        const auto keyframes = get(id, "keyframes");
        CHECK(keyframes.status == 422);
        auto body = refusal(keyframes);
        CHECK(body.find("error")->asString() == "keyframes_failed");
        CHECK(body.find("reason")->asString() == reason);
        CHECK(body.find("message")->asString() == "the engine could not read " + id);

        const auto profile = get(id, "profile");
        CHECK(profile.status == 422);
        body = refusal(profile);
        CHECK(body.find("error")->asString() == "profile_failed");
        CHECK(body.find("reason")->asString() == reason);
    }

    // A failure the engine does not name has no reason to give.
    {
        const auto broken = get("macha:broken", "profile");
        CHECK(broken.status == 422);
        const auto body = refusal(broken);
        CHECK(body.find("error")->asString() == "profile_failed");
        CHECK(body.find("reason") == nullptr);
    }
    // No engine on this node: not here, as for media it has no file of.
    {
        const auto elsewhere = get("macha:no-engine", "profile");
        CHECK(elsewhere.status == 404);
        CHECK(refusal(elsewhere).find("error")->asString() == "media_engine_unavailable");
    }
    // Media this node cannot find: background profiling took it, or nothing did.
    {
        const auto queued = get("macha:queued", "profile");
        CHECK(queued.status == 202);
        const auto body = api_body(queued);
        CHECK(body.find("status")->asString() == "pending");
        CHECK(body.find("media_id")->asString() == "macha:queued");
        CHECK(queued.headers.at("Retry-After") == "1");
        CHECK(queued.headers.at("Location") == "/api/v1/catalogue/media/macha:queued/profile");
        for (const auto* route : {"profile", "segments", "keyframes", "content"}) {
            const auto missing = get("macha:gone", route);
            CHECK(missing.status == 404);
            CHECK(refusal(missing).find("error")->asString() == "not_found");
        }
    }
    // An encoded identity is decoded before it is looked up.
    CHECK(get("macha%3Aunreadable", "keyframes").status == 422);

    // An identity that is not immutable is refused before the engine is asked.
    asked.clear();
    for (const auto* id : {"path:%2FMovies%2Fx.mkv", "tmdb:movie:1", "", "MACHA:upper"}) {
        for (const auto* route : {"profile", "segments", "keyframes", "content"}) {
            const auto refused = get(id, route);
            CHECK(refused.status == 400);
            CHECK(refusal(refused).find("error")->asString() == "bad_media_id");
        }
        const auto conversion = api.handle(
            api_request("GET", "/api/v1/catalogue/media/" + std::string(id) + "/conversions/epub"));
        CHECK(conversion.status == 400);
        CHECK(refusal(conversion).find("error")->asString() == "bad_media_id");
    }
    CHECK(asked.empty());
}

MACHA_FAST_TEST("hydration_catalogue", test_chapter_titles_name_skip_segments) {
    // The words chapters use for the parts a viewer skips, in any case; anything
    // else names nothing.
    for (const auto& [title, kind] : std::vector<std::pair<std::string, SkipSegmentKind>>{
             {"Intro", SkipSegmentKind::intro},
             {"Opening Credits", SkipSegmentKind::intro},
             {"INTRODUCTION", SkipSegmentKind::intro},
             {"OP", SkipSegmentKind::intro},
             {"op 2", SkipSegmentKind::intro},
             {"Recap", SkipSegmentKind::recap},
             {"Previously On", SkipSegmentKind::recap},
             {"End Credits", SkipSegmentKind::credits},
             {"Credits", SkipSegmentKind::credits},
             {"Ending", SkipSegmentKind::credits},
             {"ED", SkipSegmentKind::credits},
             {"Outro", SkipSegmentKind::credits},
             {"Preview", SkipSegmentKind::preview},
             {"Next Time", SkipSegmentKind::preview},
             {"Next Episode Preview", SkipSegmentKind::preview},
         })
        CHECK(skip_segment_kind_for_chapter(title) == kind);
    for (const auto& [title, kind] : std::vector<std::pair<std::string, SkipSegmentKind>>{
             {"Intro (cont.)", SkipSegmentKind::intro},
             {"Opening Titles", SkipSegmentKind::intro},
             {"Ending 2", SkipSegmentKind::credits},
             {"Closing Credits", SkipSegmentKind::credits},
             {"Previously on the Show", SkipSegmentKind::recap},
         })
        CHECK(skip_segment_kind_for_chapter(title) == kind);
    for (const auto* title : {"Chapter 1", "Ed's Story", "The Opening Move", "Operation",
                              "Prologue", "Episode", "Credits Roll Over the Harbour Scene", ""})
        CHECK(!skip_segment_kind_for_chapter(title).has_value());

    // In start order, adjacent chapters of one kind joined, empty chapters dropped.
    const auto segments = chapter_skip_segments({
        {600'000, 660'000, "Credits"},
        {0, 30'000, "Recap"},
        {30'000, 90'000, "Intro"},
        {90'000, 95'000, "Intro (cont.)"},
        {95'000, 560'000, "Chapter 2"},
        {560'000, 600'000, "End Credits"},
        {700'000, 700'000, "Preview"},
    });
    REQUIRE(segments.size() == 3);
    CHECK((segments[0] ==
           SkipSegment{SkipSegmentKind::recap, 0, 30'000, SkipSegmentSource::chapter}));
    CHECK((segments[1] ==
           SkipSegment{SkipSegmentKind::intro, 30'000, 95'000, SkipSegmentSource::chapter}));
    CHECK((segments[2] ==
           SkipSegment{SkipSegmentKind::credits, 560'000, 660'000, SkipSegmentSource::chapter}));
    CHECK(skip_segment_kind_name(SkipSegmentKind::preview) == "preview");
    CHECK(skip_segment_source_name(SkipSegmentSource::fingerprint) == "fingerprint");
}

MACHA_TEST("hydration_catalogue", test_the_segments_route_serves_a_medias_chapter_segments) {
    CatalogueNode node("catalogue-segments");
    MediaProbeResult chaptered;
    chaptered.format = "matroska,webm";
    chaptered.duration_seconds = 1500.0;
    chaptered.chapters = {{0, 61'000, "Cold Open"},
                          {61'000, 151'000, "Opening Credits"},
                          {151'000, 1'440'000, "Part One"},
                          {1'440'000, 1'500'000, "End Credits"}};
    MediaProbeResult plain = chaptered;
    plain.chapters.clear();
    CatalogueApi api(
        node.catalogue(), node.hints(), node.orders(), counting_entropy(),
        [](const std::vector<std::string>&) -> size_t { return 0; },
        [&](const std::string& id) -> std::optional<MediaProbeResult> {
            if (id == "macha:chaptered")
                return chaptered;
            if (id == "macha:plain")
                return plain;
            return std::nullopt;
        });
    const auto get = [&](const std::string& id) {
        return api.handle(api_request("GET", "/api/v1/catalogue/media/" + id + "/segments"));
    };

    const auto answered = get("macha:chaptered");
    REQUIRE(answered.status == 200);
    CHECK(answered.headers.at("Cache-Control") == "private, no-cache");
    const auto body = api_body(answered);
    CHECK(body.find("status")->asString() == "ok");
    CHECK(body.find("media_id")->asString() == "macha:chaptered");
    const auto& segments = body.find("segments")->asArray();
    REQUIRE(segments.size() == 2);
    CHECK(segments[0].find("kind")->asString() == "intro");
    CHECK(segments[0].find("start_ms")->asInt64() == 61'000);
    CHECK(segments[0].find("end_ms")->asInt64() == 151'000);
    CHECK(segments[0].find("source")->asString() == "chapter");
    CHECK(segments[1].find("kind")->asString() == "credits");
    CHECK(segments[1].find("start_ms")->asInt64() == 1'440'000);

    // No chapters that name a segment: an empty list, not an error.
    const auto none = get("macha:plain");
    REQUIRE(none.status == 200);
    CHECK(api_body(none).find("segments")->asArray().empty());
    // An encoded identity is decoded.
    CHECK(get("macha%3Achaptered").status == 200);
}

MACHA_TEST("hydration_catalogue", test_catalogue_api_edits_searches_and_signs_artwork) {
    // CatalogueApi over one node's catalogue: item edits keep files unless
    // named and validate parents; search filters before its limit; effective
    // artwork is display-only; artwork URLs are signed, stable, capability
    // exempt and refuse tampering or expiry; media indexes are served immutably.
    CatalogueNode node("catalogue-api");
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy());
    const auto call = [&](CatalogueApi& on, std::string method, std::string path,
                          std::string body = {},
                          std::map<std::string, std::string, std::less<>> headers = {}) {
        return on.handle(api_request(std::move(method), std::move(path),
                                     Bytes(body.begin(), body.end()), std::move(headers)));
    };

    // A whole PUT that leaves out media_ids keeps the item's files; PATCH
    // changes only what it names; parents are checked; a bad body is a 400;
    // and a hand edit is locked against the scanner unless it says otherwise.
    {
        (void)node.upsert("show:edit-test", CatalogueKind::show, "Edit Show");
        CatalogueItem movie;
        movie.id = "movie:edit-test";
        movie.kind = CatalogueKind::movie;
        movie.title = "Edit Movie";
        movie.media_ids = {"macha:file-a", "macha:file-b"};
        movie = node.catalogue().upsert(movie);
        const auto item_call = [&](std::string method, std::string id, std::string body) {
            return call(api, std::move(method), "/api/v1/catalogue/items/" + id, std::move(body));
        };
        REQUIRE(
            item_call("PUT", "movie%3Aedit-test", R"({"kind":"movie","title":"Renamed"})").status ==
            200);
        auto stored = node.catalogue().get(movie.id);
        REQUIRE(stored.has_value());
        CHECK(stored->title == "Renamed");
        CHECK((stored->media_ids == std::vector<std::string>{"macha:file-a", "macha:file-b"}));
        CHECK(stored->external_ids.at("macha_metadata_locked") == "1");
        REQUIRE(item_call("PATCH", "movie%3Aedit-test", R"({"year":1999,"lock":false})").status ==
                200);
        stored = node.catalogue().get(movie.id);
        CHECK(stored->title == "Renamed");
        CHECK(stored->year == std::optional<int32_t>{1999});
        CHECK(stored->media_ids.size() == 2);
        CHECK(!stored->external_ids.contains("macha_metadata_locked"));
        // A rename takes a sort title nobody chose with it, and leaves a chosen one.
        const auto sorted_as = [&](std::string body) {
            CHECK(item_call("PATCH", "movie%3Aedit-test", std::move(body)).status == 200);
            return node.catalogue().get(movie.id)->sort_title;
        };
        CHECK(sorted_as(R"({"sort_title":""})").empty());
        CHECK(sorted_as(R"({"title":"Second Name"})") == "Second Name");
        CHECK(sorted_as(R"({"title":"Third Name"})") == "Third Name");
        CHECK(sorted_as(R"({"year":2001})") == "Third Name");
        CHECK(sorted_as(R"({"title":"Fourth Name","sort_title":"Third Name"})") == "Third Name");
        CHECK(sorted_as(R"({"title":"Fifth Name"})") == "Third Name");
        CHECK(item_call("PATCH", "movie%3Anope", R"({"year":2000})").status == 404);
        auto malformed = item_call("PATCH", "movie%3Aedit-test", "[1,2]");
        CHECK(malformed.status == 400);
        CHECK(api_body(malformed).find("error")->asString() == "bad_item");
        auto missing = item_call("PUT", "season%3Aedit-test",
                                 R"({"kind":"season","title":"S1","parent_id":"show:absent"})");
        CHECK(missing.status == 400);
        CHECK(api_body(missing).find("error")->asString() == "parent_not_found");
        CHECK(api_body(missing).find("parent_id")->asString() == "show:absent");
        auto wrong = item_call("PUT", "episode%3Aedit-test",
                               R"({"kind":"episode","title":"E1","parent_id":"show:edit-test"})");
        CHECK(wrong.status == 400);
        CHECK(api_body(wrong).find("error")->asString() == "bad_parent_kind");
        CHECK(api_body(wrong).find("kind")->asString() == "episode");
        CHECK(api_body(wrong).find("parent_kind")->asString() == "show");
        CHECK(!node.catalogue().get("episode:edit-test").has_value());
        CHECK(item_call("PUT", "season%3Aedit-test",
                        R"({"kind":"season","title":"S1","parent_id":"show:edit-test"})")
                  .status == 201);
    }

    // `kind` may repeat, `parent` keeps one item's children, both filter before
    // `limit`, and an unknown kind is a 400.
    {
        for (int i = 0; i < 5; ++i)
            (void)node.upsert("episode:ember-" + std::to_string(i), CatalogueKind::episode,
                              "Ember Episode " + std::to_string(i));
        (void)node.upsert("movie:ember", CatalogueKind::movie, "Ember");
        (void)node.upsert("show:ember", CatalogueKind::show, "Ember Show");
        (void)node.upsert("season:ember-1", CatalogueKind::season, "Ember Season", "show:ember");
        (void)node.upsert("season:other-1", CatalogueKind::season, "Ember Season Elsewhere",
                          "show:other");
        const auto search = [&](std::map<std::string, std::vector<std::string>, std::less<>> all) {
            auto request = api_request("GET", "/api/v1/catalogue/search");
            for (const auto& [key, values] : all)
                request.query[key] = values.back();
            request.query_all = std::move(all);
            return api.handle(request);
        };
        const auto ids = [](const HttpResponse& response) {
            std::set<std::string> out;
            const auto body = api_body(response);
            for (const auto& item : body.find("items")->asArray())
                out.insert(item.find("id")->asString());
            return out;
        };
        auto kinds = search({{"q", {"ember"}}, {"kind", {"movie", "show"}}, {"limit", {"2"}}});
        REQUIRE(kinds.status == 200);
        CHECK((ids(kinds) == std::set<std::string>{"movie:ember", "show:ember"}));
        auto children = search({{"q", {"ember"}}, {"parent", {"show:ember"}}});
        REQUIRE(children.status == 200);
        CHECK((ids(children) == std::set<std::string>{"season:ember-1"}));
        auto unknown = search({{"q", {"ember"}}, {"kind", {"film"}}});
        CHECK(unknown.status == 400);
        CHECK(std::string(unknown.body.begin(), unknown.body.end()).find("bad_kind") !=
              std::string::npos);
    }

    // A track inherits its album's cover as effective_artwork for display; it
    // is never canonical, so a round-tripped GET does not store it.
    {
        const auto artist = node.upsert("artist:api-test", CatalogueKind::artist, "API Artist");
        CatalogueItem album;
        album.id = "album:api-test";
        album.kind = CatalogueKind::album;
        album.title = "API Album";
        album.parent_id = artist.id;
        album.year = 2024;
        album = node.catalogue().upsert(album);
        const auto track =
            node.upsert("track:api-test", CatalogueKind::track, "API Track", album.id);
        const Bytes cover_bytes{0x10, 0x20, 0x30, 0x40};
        const auto cover = node.catalogue().put_artwork(album.id, "cover", "image/jpeg",
                                                        cover_bytes, album.revision);
        const auto track_response = call(api, "GET", "/api/v1/catalogue/items/track%3Aapi-test");
        REQUIRE(track_response.status == 200);
        const auto track_json = api_body(track_response);
        REQUIRE(track_json.find("artwork")->isArray());
        CHECK(track_json.find("artwork")->asArray().empty());
        REQUIRE(track_json.find("effective_artwork")->asArray().size() == 1);
        CHECK(track_json.find("effective_artwork")->asArray().front().find("id")->asString() ==
              to_string(cover.id));
        const auto artist_json =
            api_body(call(api, "GET", "/api/v1/catalogue/items/artist%3Aapi-test"));
        REQUIRE(artist_json.find("effective_artwork")->asArray().size() == 1);
        CHECK(artist_json.find("effective_artwork")->asArray().front().find("id")->asString() ==
              to_string(cover.id));
        auto artwork_response =
            call(api, "GET", "/api/v1/catalogue/artwork/" + to_string(cover.id));
        REQUIRE(artwork_response.status == 200);
        CHECK(artwork_response.body == cover_bytes);
        auto put = api.handle(
            api_request("PUT", "/api/v1/catalogue/items/track%3Aapi-test", track_response.body,
                        {{"if-match", "\"rev-" + std::to_string(track.revision) + "\""}}));
        REQUIRE(put.status == 200);
        auto stored = node.catalogue().get(track.id);
        REQUIRE(stored.has_value());
        CHECK(stored->artwork.empty());
    }

    // Artwork URLs: directly usable and signed, recognised by
    // capability_request() (which HttpServer consults to skip the bearer check)
    // only when signed, byte-identical across reads and routes so browsers can
    // cache them, valid for at least the TTL, and refused when tampered with or
    // expired.
    {
        CatalogueItem album;
        album.id = "album:signed-url-test";
        album.kind = CatalogueKind::album;
        album.title = "Signed URL Album";
        album = node.catalogue().upsert(album);
        const Bytes cover_bytes{0x01, 0x02, 0x03, 0x04};
        (void)node.catalogue().put_artwork(album.id, "cover", "image/png", cover_bytes,
                                           album.revision);
        CHECK(Config{}.catalogue.api.artwork_capability_ttl == std::chrono::hours(24 * 30));
        const std::chrono::milliseconds ttl = std::chrono::hours(24);
        CatalogueApi signing(node.catalogue(), node.hints(), node.orders(), counting_entropy(), {},
                             {}, ttl);
        const auto artwork_url = [&](CatalogueApi& on) {
            const auto response =
                call(on, "GET", "/api/v1/catalogue/items/album%3Asigned-url-test");
            REQUIRE(response.status == 200);
            const auto json = api_body(response);
            REQUIRE(json.find("artwork")->asArray().size() == 1);
            return json.find("artwork")->asArray().front().find("url")->asString();
        };
        const auto signed_request = [](const std::string& url) {
            const auto question = url.find('?');
            REQUIRE(question != std::string::npos);
            HttpRequest request;
            request.method = "GET";
            request.path = url.substr(0, question);
            request.query = parse_test_query(url.substr(question + 1));
            return request;
        };

        const auto first = artwork_url(signing);
        std::this_thread::sleep_for(5ms);
        CHECK(artwork_url(signing) == first);
        // The list route signs separately and must produce the same URL.
        const auto listed = api_body(call(signing, "GET", "/api/v1/catalogue/items"));
        bool found = false;
        for (const auto& item : listed.find("items")->asArray()) {
            if (item.find("id")->asString() != album.id)
                continue;
            found = true;
            CHECK(item.find("artwork")->asArray().front().find("url")->asString() == first);
        }
        CHECK(found);
        // The expiry is rounded up to the bucket after next, so a URL minted just
        // before a boundary still outlives the configured TTL.
        auto request = signed_request(first);
        REQUIRE(request.query.contains("exp"));
        const auto expires = std::stoull(request.query.at("exp"));
        const auto ttl_ms = static_cast<uint64_t>(ttl.count());
        CHECK(expires % ttl_ms == 0);
        const auto now = unix_ms();
        CHECK(expires >= now + ttl_ms);
        CHECK(expires <= now + 2 * ttl_ms);
        CHECK(signing.capability_request(request));
        const auto fetched = signing.handle(request);
        REQUIRE(fetched.status == 200);
        CHECK(fetched.body == cover_bytes);
        // Content-addressed: the id is the entity tag, the cache lifetime is the
        // capability's, and a revalidation is a bodiless 304.
        const auto tag = fetched.headers.at("ETag");
        CHECK(tag == "\"" + request.path.substr(request.path.rfind('/') + 1) + "\"");
        CHECK(fetched.headers.at("Cache-Control") ==
              "public, max-age=" + std::to_string(ttl_ms / 1000) + ", immutable");
        CHECK(fetched.headers.at("Timing-Allow-Origin") == "*");
        auto revalidation = request;
        revalidation.headers["if-none-match"] = tag;
        const auto not_modified = signing.handle(revalidation);
        CHECK(not_modified.status == 304);
        CHECK(not_modified.body.empty());
        CHECK(not_modified.headers.at("ETag") == tag);
        auto stale = request;
        stale.headers["if-none-match"] = "\"not-this-one\"";
        const auto refetched = signing.handle(stale);
        CHECK(refetched.status == 200);
        CHECK(refetched.body == cover_bytes);

        // The default-TTL API's URL is a capability too, and only when signed.
        auto default_request = signed_request(artwork_url(api));
        REQUIRE(default_request.query.contains("sig"));
        CHECK(api.capability_request(default_request));
        const auto default_fetched = api.handle(default_request);
        REQUIRE(default_fetched.status == 200);
        CHECK(default_fetched.headers.at("Cache-Control").find("immutable") != std::string::npos);
        auto with = [&](std::map<std::string, std::string, std::less<>> query) {
            auto tampered = default_request;
            tampered.query = std::move(query);
            return tampered;
        };
        auto tampered_sig = default_request.query;
        tampered_sig["sig"][0] = (tampered_sig["sig"][0] == '0') ? '1' : '0';
        CHECK(!api.capability_request(with(tampered_sig)));
        auto tampered_exp = default_request.query;
        tampered_exp["exp"] = std::to_string(std::stoull(tampered_exp["exp"]) + 1);
        CHECK(!api.capability_request(with(tampered_exp)));
        auto missing_sig = default_request.query;
        missing_sig.erase("sig");
        CHECK(!api.capability_request(with(missing_sig)));
        CHECK(!api.capability_request(with({})));
        // A correctly signed but expired URL is refused: expiry itself is
        // enforced. Minted through the real signing path with a 1 ms TTL.
        CatalogueApi short_lived(node.catalogue(), node.hints(), node.orders(), counting_entropy(),
                                 {}, {}, 1ms);
        const auto expired = signed_request(artwork_url(short_lived));
        std::this_thread::sleep_for(20ms);
        CHECK(!api.capability_request(expired));
    }

    // A media index is referenced DATA (live to GC), served immutably by the
    // keyframes route with its error codes, and goes with its media's profile.
    {
        const std::string media_id = "macha:" + std::string(64, 'c');
        const std::string body = R"({"status":"ok","schema_version":1,"streams":[]})";
        node.catalogue().put_media_index(media_id, Bytes(body.begin(), body.end()));
        auto stored = node.catalogue().media_index(media_id);
        REQUIRE(stored.has_value());
        CHECK(std::string(stored->begin(), stored->end()) == body);
        CHECK(maintenance_inventory(node.catalogue())
                  .live.contains(object_id(Bytes(body.begin(), body.end()))));
        // A catalogue loaded from its root has the index too.
        {
            CatalogueManager from_root(node.node(), node.node().metadata_server(),
                                       node.node().store_context(), node.metadata());
            from_root.repair_once();
            auto loaded = from_root.media_index(media_id);
            REQUIRE(loaded.has_value());
            CHECK(std::string(loaded->begin(), loaded->end()) == body);
        }
        int calls = 0;
        CatalogueApi index_api(node.catalogue(), node.hints(), node.orders(), counting_entropy(),
                               {}, {}, std::chrono::hours(24 * 30), {},
                               [&](const std::string& id) -> std::optional<Bytes> {
                                   ++calls;
                                   if (id == media_id)
                                       return node.catalogue().media_index(id);
                                   if (id == "macha:mpegts")
                                       throw KeyframeIndexUnsupported("no byte index");
                                   return std::nullopt;
                               });
        const auto get = [&](const std::string& id) {
            return call(index_api, "GET", "/api/v1/catalogue/media/" + id + "/keyframes");
        };
        auto served = get(media_id);
        REQUIRE(served.status == 200);
        CHECK(std::string(served.body.begin(), served.body.end()) == body);
        CHECK(served.headers.at("Cache-Control").find("immutable") != std::string::npos);
        CHECK(served.headers.at("ETag") == "\"" + media_id + "\"");
        CHECK(get("path:/Movies/x.mkv").status == 400);
        CHECK(get("macha:gone").status == 404);
        auto unsupported = get("macha:mpegts");
        CHECK(unsupported.status == 422);
        CHECK(std::string(unsupported.body.begin(), unsupported.body.end())
                  .find("keyframes_not_supported") != std::string::npos);
        CHECK(calls == 3);
        (void)node.catalogue().prune_media_profiles({});
        CHECK(!node.catalogue().media_index(media_id).has_value());
    }
}

MACHA_HEAVY_TEST("hydration_catalogue", test_catalogue_sync_search_and_artwork_gc) {
    TestCluster cluster;
    const auto& keys = cluster.keys();
    uint16_t p1 = free_port();
    uint16_t p2 = free_port();
    uint16_t p3 = free_port();

    auto c1 = config_for(cluster.path() / "cat1", cluster.keyfile(), p1);
    auto c2 = config_for(cluster.path() / "cat2", cluster.keyfile(), p2, {{"127.0.0.1", p1}});
    auto c3 = config_for(cluster.path() / "cat3", cluster.keyfile(), p3, {{"127.0.0.1", p1}});
    c1.replication = c2.replication = c3.replication = 1;
    c1.metadata_write_copies = c2.metadata_write_copies = c3.metadata_write_copies = 1;
    c1.maintenance.garbage_grace = 0ms;
    c1.maintenance.collect_garbage = true;
    c2.maintenance.garbage_grace = 0ms;
    c2.maintenance.collect_garbage = true;
    c3.maintenance.garbage_grace = 0ms;
    c3.maintenance.collect_garbage = true;
    // Production defaults back settled maintenance off for 30 seconds. This
    // fixture deliberately exercises cluster GC at the scheduler's 5-second
    // minimum so its 10-second convergence assertion does not depend on the
    // production no-progress interval.
    c1.maintenance.no_progress_backoff = 1000ms;
    c2.maintenance.no_progress_backoff = 1000ms;
    c3.maintenance.no_progress_backoff = 1000ms;
    CHECK(maintenance_background_interval(c1.maintenance) == 5000ms);

    Service s1(c1, keys, test_durability_window);
    s1.start();
    REQUIRE(wait_until([&] {
        try {
            s1.catalogue().repair_once();
            return s1.catalogue().status().ready;
        } catch (...) {
            return false;
        }
    }));

    CatalogueItem show;
    show.id = "show:test";
    show.kind = CatalogueKind::show;
    show.title = "Test Programme";
    show.synopsis = "A deliberately small distributed catalogue test.";
    show.external_ids["tmdb"] = "1234";
    show = s1.catalogue().upsert(show);

    CatalogueItem episode;
    episode.id = "episode:test:1:1";
    episode.kind = CatalogueKind::episode;
    episode.title = "The Pilot";
    episode.parent_id = show.id;
    episode.season_number = 1;
    episode.episode_number = 1;
    episode = s1.catalogue().upsert(episode);

    auto first_art_bytes = pattern(64 * 1024 + 17);
    auto first_art =
        s1.catalogue().put_artwork(show.id, "poster", "image/jpeg", first_art_bytes, show.revision);
    show = *s1.catalogue().get(show.id);
    CHECK(s1.catalogue().search("pilot").front().id == episode.id);

    // A node joining after the catalogue already exists must become
    // browse/search capable without provider access. Artwork is ordinary DATA:
    // with R=1 it is not copied to every joining node, but every node must still
    // be able to read it from the elected/fallback owner.
    Service s2(c2, keys, test_durability_window);
    s2.start();
    REQUIRE(wait_until(
        [&] {
            auto status = s2.catalogue().status();
            return status.ready && status.items == 2 && status.artwork_objects == 1;
        },
        10s));
    REQUIRE(s2.catalogue().get(episode.id).has_value());
    CHECK(s2.catalogue().search("test programme").front().id == show.id);
    // status.artwork_objects counts what this node's CATALOGUE knows about.
    // The bytes behind it are a DATA object the node may still be fetching, so
    // the count going to 1 does not mean artwork() can answer yet. Wait for the
    // fetch itself rather than for the count that precedes it.
    REQUIRE(wait_until(
        [&] {
            try {
                return s2.catalogue().artwork(first_art.id).has_value();
            } catch (...) {
                return false;
            }
        },
        10s));
    auto s2_first_art = s2.catalogue().artwork(first_art.id);
    REQUIRE(s2_first_art.has_value());
    CHECK(s2_first_art->bytes == first_art_bytes);

    Service s3(c3, keys, test_durability_window);
    s3.start();
    REQUIRE(wait_until(
        [&] {
            auto status = s3.catalogue().status();
            return status.ready && status.items == 2 && status.artwork_objects == 1;
        },
        10s));
    CHECK(s3.catalogue().list(CatalogueKind::episode).size() == 1);
    REQUIRE(wait_until(
        [&] {
            try {
                return s3.catalogue().artwork(first_art.id).has_value();
            } catch (...) {
                return false;
            }
        },
        10s));
    auto s3_first_art = s3.catalogue().artwork(first_art.id);
    REQUIRE(s3_first_art.has_value());
    CHECK(s3_first_art->bytes == first_art_bytes);

    // Catalogue metadata can arrive through the bootstrap node before the
    // joining nodes have learned routes to one another.  R=1 placement and
    // fallback reads are only meaningful against a common membership view, so
    // establish that precondition rather than racing topology dissemination.
    REQUIRE(wait_until(
        [&] {
            return s1.node().membership().active().size() == 3 &&
                   s2.node().membership().active().size() == 3 &&
                   s3.node().membership().active().size() == 3;
        },
        10s));

    // Replacing the poster retires the old DATA object in committed metadata.
    // With a zero grace period, reachability GC must delete the old authoritative
    // copy while preserving exactly the normal R=1 placement semantics for the
    // replacement.
    auto second_art_bytes = pattern(96 * 1024 + 3);
    second_art_bytes[0] ^= 0xa5;
    auto second_art = s2.catalogue().put_artwork(show.id, "poster", "image/jpeg", second_art_bytes,
                                                 show.revision);
    auto has_second_artwork_reference = [&](Service& service) {
        try {
            // Namespace and catalogue share Service's MetadataManager. Force the
            // known metadata generation into that manager, then run catalogue
            // convergence explicitly instead of waiting for background cadence.
            (void)service.filesystem().getattr("/");
            service.catalogue().repair_once();
            auto item = service.catalogue().get(show.id);
            return item && std::any_of(item->artwork.begin(), item->artwork.end(),
                                       [&](const CatalogueArtwork& art) {
                                           return art.id == second_art.id;
                                       });
        } catch (...) {
            return false;
        }
    };
    // `ready` means the node has a usable catalogue, not that it has observed
    // the just-committed generation.  Wait for the replacement reference to
    // converge before testing distributed DATA reads for that ObjectId.
    REQUIRE(wait_until(
        [&] {
            return has_second_artwork_reference(s1) && has_second_artwork_reference(s2) &&
                   has_second_artwork_reference(s3);
        },
        10s));
    auto s1_second_art = s1.catalogue().artwork(second_art.id);
    auto s2_second_art = s2.catalogue().artwork(second_art.id);
    auto s3_second_art = s3.catalogue().artwork(second_art.id);
    REQUIRE(s1_second_art.has_value());
    REQUIRE(s2_second_art.has_value());
    REQUIRE(s3_second_art.has_value());
    CHECK(s1_second_art->bytes == second_art_bytes);
    CHECK(s2_second_art->bytes == second_art_bytes);
    CHECK(s3_second_art->bytes == second_art_bytes);
    // All known metadata replicas are online and have converged past the
    // replacement, so the inherited retention claim may now be causally released
    // and ordinary DATA GC must reclaim the old artwork. If a replica were
    // offline, that claim would remain as the physical safety barrier for a
    // potentially unseen accepted branch.
    REQUIRE(wait_until(
        [&] {
            return !s1.store_node().data().has(first_art.id) &&
                   !s2.store_node().data().has(first_art.id) &&
                   !s3.store_node().data().has(first_art.id);
        },
        10s));

    TitleCollator collator;
    CatalogueOrders orders(collator);
    CatalogueApi api(s3.catalogue(), s3.catalogue_hints(), orders, counting_entropy());
    CHECK(!s3.catalogue().definitely_absent(show.id));
    CHECK(s3.catalogue().definitely_absent("show:does-not-exist"));
    auto missing_clear =
        api.handle({.method = "DELETE",
                    .path = "/api/v1/catalogue/items/show%3Adoes-not-exist/metadata",
                    .query = {},
                    .headers = {},
                    .body = {},
                    .session = {}});
    CHECK(missing_clear.status == 404);
    auto status_response = api.handle({.method = "GET",
                                       .path = "/api/v1/catalogue/status",
                                       .query = {},
                                       .headers = {},
                                       .body = {},
                                       .session = {}});
    CHECK(status_response.status == 200);
    std::string status_body(status_response.body.begin(), status_response.body.end());
    CHECK(status_body.find("\"ready\":true") != std::string::npos);
    auto status_json = Json::parse(status_body);
    REQUIRE(status_json.find("server_version") != nullptr);
    CHECK(status_json.find("server_version")->asString() == kServerVersion);
    auto search_response = api.handle({.method = "GET",
                                       .path = "/api/v1/catalogue/search",
                                       .query = {{"q", "pilot"}},
                                       .headers = {},
                                       .body = {},
                                       .session = {}});
    CHECK(search_response.status == 200);
    std::string search_body(search_response.body.begin(), search_response.body.end());
    CHECK(search_body.find("episode:test:1:1") != std::string::npos);

    // Clear Metadata is an atomic catalogue reset. Clearing a hierarchy parent
    // also removes its descendants, so a leaf's binding cannot keep the old
    // match alive.
    const auto clear = [&](uint64_t revision) {
        return s3.manage_api().handle(
            {.method = "DELETE",
             .path = "/api/v1/catalogue/items/show:test/metadata",
             .query = {},
             .headers = {{"if-match", "\"rev-" + std::to_string(revision) + "\""}},
             .body = {},
             .session = {}});
    };
    auto clear_response = clear(show.revision + 1);
    // The poster replacement did not mutate the copy of `show`; use the current
    // revision if the optimistic request raced a catalogue refresh.
    if (clear_response.status == 409) {
        auto current_show = s3.catalogue().get(show.id);
        REQUIRE(current_show.has_value());
        clear_response = clear(current_show->revision);
    }
    CHECK(clear_response.status == 204);
    CHECK(!s3.catalogue().get(show.id).has_value());
    CHECK(!s3.catalogue().get(episode.id).has_value());

    s3.stop();
    s2.stop();
    s1.stop();
}

MACHA_TEST("hydration_catalogue", test_catalogue_uses_final_state_after_coalesced_metadata_burst) {
    TestCluster cluster;
    const auto& keys = cluster.keys();
    const auto p1 = free_port();
    const auto p2 = free_port();

    auto c1 = config_for(cluster.path() / "catalogue-burst-n1", cluster.keyfile(), p1,
                         {{"127.0.0.1", p2}});
    auto c2 = config_for(cluster.path() / "catalogue-burst-n2", cluster.keyfile(), p2,
                         {{"127.0.0.1", p1}});
    for (auto* config : {&c1, &c2}) {
        config->replication = 1;
        config->metadata_write_copies = 1;
        config->maintenance.garbage_grace = 0ms;
        config->maintenance.collect_garbage = true;
        config->maintenance.foreground_quiet = 10ms;
        config->maintenance.no_progress_backoff = 500ms;
        // This case tests burst coalescing and GC, not failure detection: keep
        // liveness above scheduler jitter so a descheduled process cannot
        // cause a false topology edge, which would fence destructive GC.
        config->dead_after = 5s;
        config->catalogue.scanner.enabled = false;
        config->catalogue.api.enabled = false;
        config->ingest.enabled = false;
        config->torrent.enabled = false;
    }

    TestGate metadata_gate;
    std::atomic_bool gate_metadata{};
    std::atomic_bool gate_once{};
    // Convergence counters as each metadata run begins once the gate is set:
    // the first is the gated run, the second the burst's follow-up.
    std::atomic<Service*> observed{nullptr};
    std::mutex run_begins_mutex;
    std::vector<ConvergenceDemandDiagnostics> run_begins;
    Service s1(c1, keys, test_durability_window, {}, [&](std::string_view stage) {
        if (stage == "metadata-repair-begin" && gate_metadata.load(std::memory_order_acquire)) {
            if (auto* service = observed.load(std::memory_order_acquire)) {
                std::lock_guard lock(run_begins_mutex);
                run_begins.push_back(service->metadata_convergence_diagnostics());
            }
        }
        if (stage == "metadata-repair-begin" && gate_metadata.load(std::memory_order_acquire) &&
            !gate_once.exchange(true, std::memory_order_acq_rel)) {
            metadata_gate.enter_and_wait();
        }
    });
    observed.store(&s1, std::memory_order_release);
    Service s2(c2, keys, test_durability_window);
    struct GateOpener {
        TestGate& gate;
        ~GateOpener() {
            gate.open();
        }
    } open_on_exit{metadata_gate};

    s1.start();
    s2.start();
    (void)s1.filesystem();
    (void)s2.filesystem();
    REQUIRE(wait_until([&] {
        return s1.node().membership().active().size() >= 2 &&
               s2.node().membership().active().size() >= 2;
    }));

    CatalogueItem item;
    item.id = "movie:coalesced-catalogue";
    item.kind = CatalogueKind::movie;
    item.title = "Initial Catalogue Title";
    item = s2.catalogue().upsert(item);
    auto initial_bytes = pattern(32 * 1024 + 11, 41);
    auto initial_art =
        s2.catalogue().put_artwork(item.id, "poster", "image/jpeg", initial_bytes, item.revision);
    item = *s2.catalogue().get(item.id);

    REQUIRE(wait_until(
        [&] {
            try {
                const auto found = s1.catalogue().get(item.id);
                return found && found->title == "Initial Catalogue Title" &&
                       !s1.catalogue().search("initial catalogue").empty();
            } catch (...) {
                return false;
            }
        },
        10s));
    // The baseline is s1 at s2's root, artwork included: the title alone
    // arrives a commit earlier.
    REQUIRE(wait_until([&] { return s1.catalogue().status().root == s2.catalogue().status().root; },
                       10s));
    // The baseline must be the snapshot that satisfied quiescence: a second
    // sample can catch a newly scheduled run and put every delta off by one.
    ConvergenceDemandDiagnostics convergence_before{};
    REQUIRE(wait_until(
        [&] {
            const auto d = s1.metadata_convergence_diagnostics();
            if (d.scheduled || d.runs_scheduled != d.runs_completed)
                return false;
            convergence_before = d;
            return true;
        },
        5s));
    const auto convergence_events = [&] {
        return s1.resources().events.count(node_event::metadata) +
               s1.resources().events.count(node_event::membership);
    };
    const auto events_before = convergence_events();

    const auto installs_before = s1.catalogue().installs();
    // Every catalogue root the burst commits on s2: s1 installs each at most
    // once, and the latest of several at once.
    std::set<std::optional<ObjectId>> burst_roots;
    gate_metadata.store(true, std::memory_order_release);

    item.title = "Intermediate Catalogue Title";
    item = s2.catalogue().upsert(item, item.revision);
    burst_roots.insert(s2.catalogue().status().root);
    REQUIRE(metadata_gate.wait_for_entries(1, 5s));

    std::vector<ObjectId> superseded{initial_art.id};
    for (uint8_t index = 1; index <= 4; ++index) {
        item = *s2.catalogue().get(item.id);
        item.title = index == 4 ? "Final Catalogue Title"
                                : "Intermediate Catalogue Title " + std::to_string(index);
        item = s2.catalogue().upsert(item, item.revision);
        burst_roots.insert(s2.catalogue().status().root);
        auto bytes = pattern(32 * 1024 + index, static_cast<uint8_t>(41 + index));
        auto art =
            s2.catalogue().put_artwork(item.id, "poster", "image/jpeg", bytes, item.revision);
        burst_roots.insert(s2.catalogue().status().root);
        if (index < 4)
            superseded.push_back(art.id);
        else {
            initial_bytes = std::move(bytes);
            initial_art = art;
        }
    }
    const auto final_generation = s2.local_state().replica().committed_generation();
    REQUIRE(wait_until([&] { return s1.metadata_server().known_generation() >= final_generation; },
                       5s));
    metadata_gate.open();
    const bool final_state_ready = wait_until(
        [&] {
            try {
                const auto status = s1.catalogue().status();
                const auto found = s1.catalogue().get(item.id);
                // Reconciliation may publish a later merge/retention generation
                // after the writer-side generation captured above. A newer cached
                // view is valid only when it also contains the exact final item and
                // artwork state asserted below.
                return status.metadata_generation >= final_generation && found &&
                       found->title == "Final Catalogue Title" &&
                       std::any_of(
                           found->artwork.begin(), found->artwork.end(),
                           [&](const CatalogueArtwork& art) { return art.id == initial_art.id; });
            } catch (...) {
                return false;
            }
        },
        10s);
    if (!final_state_ready) {
        const auto status = s1.catalogue().status();
        const auto found = s1.catalogue().get(item.id);
        const auto convergence = s1.metadata_convergence_diagnostics();
        const auto available = s1.metadata_manager().available_snapshot_view();
        std::string artwork;
        if (found) {
            for (const auto& candidate : found->artwork) {
                if (!artwork.empty())
                    artwork += ',';
                artwork += to_string(candidate.id);
            }
        }
        throw std::runtime_error(
            "catalogue final state missing: cached_generation=" +
            std::to_string(status.metadata_generation) +
            " known_generation=" + std::to_string(status.known_metadata_generation) +
            " available_generation=" + std::to_string(available ? available->generation : 0) +
            " expected_generation=" + std::to_string(final_generation) +
            " title=" + (found ? found->title : std::string("<missing>")) + " artwork=" + artwork +
            " expected_artwork=" + to_string(initial_art.id) +
            " convergence_requested=" + std::to_string(convergence.requested_epoch) +
            " convergence_completed=" + std::to_string(convergence.completed_epoch) +
            " convergence_scheduled=" + (convergence.scheduled ? "true" : "false"));
    }

    const auto final_search = s1.catalogue().search("final catalogue");
    REQUIRE(!final_search.empty());
    CHECK(final_search.front().id == item.id);
    CHECK(s1.catalogue().search("intermediate catalogue").empty());
    const auto final_artwork = s1.catalogue().artwork(initial_art.id);
    REQUIRE(final_artwork.has_value());
    CHECK(final_artwork->bytes == initial_bytes);

    // Measured as the burst's follow-up run begins: the gated run has
    // completed and the burst has become that one run, with at most one more
    // scheduled by reconciliation publishing its own accepted metadata. Later
    // metadata (artwork and retention commits replicating) is not this burst.
    // The pure one-follow-up state-machine contract is covered by the
    // dedicated ConvergenceDemand test.
    REQUIRE(wait_until(
        [&] {
            std::lock_guard lock(run_begins_mutex);
            return run_begins.size() >= 2;
        },
        10s));
    ConvergenceDemandDiagnostics follow_up{};
    {
        std::lock_guard lock(run_begins_mutex);
        follow_up = run_begins[1];
    }
    const auto events_delta = convergence_events() - events_before;
    const auto scheduled_delta = follow_up.runs_scheduled - convergence_before.runs_scheduled;
    const auto completed_delta = follow_up.runs_completed - convergence_before.runs_completed;
    if (completed_delta != 1 || scheduled_delta < 2 || scheduled_delta > 3 ||
        scheduled_delta >= events_delta) {
        throw std::runtime_error(
            "unexpected convergence run count for one coalesced burst: before_scheduled=" +
            std::to_string(convergence_before.runs_scheduled) +
            " before_completed=" + std::to_string(convergence_before.runs_completed) +
            " follow_up_scheduled=" + std::to_string(follow_up.runs_scheduled) +
            " follow_up_completed=" + std::to_string(follow_up.runs_completed) +
            " events=" + std::to_string(events_delta) +
            " installs=" + std::to_string(s1.catalogue().installs() - installs_before));
    }
    // The installer follows s1's head, not its maintenance pass: the gate
    // does not hold it. Each install is of a root the burst committed, never
    // the same root twice, so the burst costs at most one install per root
    // and at least one.
    const auto installs_delta = s1.catalogue().installs() - installs_before;
    if (installs_delta < 1 || installs_delta > burst_roots.size()) {
        throw std::runtime_error("unexpected catalogue install count for one burst: installs=" +
                                 std::to_string(installs_delta) +
                                 " burst_roots=" + std::to_string(burst_roots.size()) +
                                 " scheduled_delta=" + std::to_string(scheduled_delta) +
                                 " completed_delta=" + std::to_string(completed_delta) +
                                 " events=" + std::to_string(events_delta));
    }

    const auto unreclaimed = [&] {
        return std::none_of(superseded.begin(), superseded.end(), [&](const ObjectId& id) {
            return s1.store_node().data().has(id) || s2.store_node().data().has(id);
        });
    };
    const auto gc_started = Clock::now();
    const auto s2_wakeups_at_gc_start = s2.maintenance_wakeups();
    const std::string s2_stage_at_gc_start =
        std::string(s2.maintenance_stage()) + " " + s2.maintenance_sleep_diagnostic();
    if (!wait_until(unreclaimed, 12s)) {
        // A bounded second chance only classifies the failure as slow or
        // stuck; it never turns it into a pass.
        const bool eventually = wait_until(unreclaimed, 15s);
        const auto total_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - gc_started)
                .count();
        // Name what is left and on which node.
        std::string remaining;
        for (const auto& id : superseded) {
            const bool on1 = s1.store_node().data().has(id);
            const bool on2 = s2.store_node().data().has(id);
            if (!on1 && !on2)
                continue;
            if (!remaining.empty())
                remaining += ' ';
            remaining += to_string(id).substr(0, 12);
            remaining += on1 && on2 ? "=both" : (on1 ? "=s1" : "=s2");
        }
        const auto status1 = s1.catalogue().status();
        const auto status2 = s2.catalogue().status();
        // The facts that decide whether s2's retention claims can ever be
        // released: a claim is erased only by a release clock that dominates
        // it, and release only runs when destructive GC is enabled.
        std::string claims;
        for (const auto& id : superseded) {
            if (!claims.empty())
                claims += ' ';
            claims += to_string(id).substr(0, 12);
            claims += ":s1=";
            claims += s1.store_node().claims().retained(RetentionClass::data, id) ? "held" : "free";
            claims += ",s2=";
            claims += s2.store_node().claims().retained(RetentionClass::data, id) ? "held" : "free";
            const auto state = s2.store_node().claims().claims(RetentionClass::data, id);
            claims += "(adds:";
            for (const auto& [origin, sequence] : state.adds)
                claims += to_string(origin).substr(0, 6) + "=" + std::to_string(sequence) + ";";
            claims += " removed:";
            for (const auto& [origin, sequence] : state.removed)
                claims += to_string(origin).substr(0, 6) + "=" + std::to_string(sequence) + ";";
            claims += ")";
        }
        const auto view2 = s2.metadata_manager().retention_release_view();
        std::string clock2;
        if (view2) {
            for (const auto& [node, sequence] : view2->snapshot->mutation_sequences) {
                if (!clock2.empty())
                    clock2 += ',';
                clock2 += to_string(node).substr(0, 6) + "=" + std::to_string(sequence);
            }
        }
        const auto cluster2 = s2.metadata_manager().cluster_status();
        throw std::runtime_error(
            "GC_DIAG s2_maintenance_passes_during_wait=" +
            std::to_string(s2.maintenance_wakeups() - s2_wakeups_at_gc_start) +
            " s2_stage_at_gc_start=" + s2_stage_at_gc_start +
            " s2_stage_now=" + s2.maintenance_stage() + " " + s2.maintenance_sleep_diagnostic() +
            " claims=[" + claims + "] s2_release_view=" +
            (view2 ? std::to_string(view2->generation) : std::string("none")) +
            " s2_release_clock=[" + clock2 +
            "] s2_committed=" + std::to_string(s2.local_state().replica().committed_generation()) +
            " s2_known=" + std::to_string(s2.metadata_server().known_generation()) +
            " s2_all_reachable=" + (s2.node().membership().all_known_reachable() ? "yes" : "no") +
            " s2_stable=" + (cluster2.stable ? "yes" : "no") +
            " s2_heads=" + std::to_string(s2.local_state().replica().accepted_heads().size()) +
            " s1_heads=" + std::to_string(s1.local_state().replica().accepted_heads().size()) +
            " s2_self=" + to_string(s2.node().node_id()).substr(0, 6) +
            " s1_self=" + to_string(s1.node().node_id()).substr(0, 6) + " | " +

            "superseded catalogue artwork was not reclaimed within 12s: remaining=[" + remaining +
            "] superseded_count=" + std::to_string(superseded.size()) +
            " s1_catalogue_generation=" + std::to_string(status1.metadata_generation) +
            " s1_known=" + std::to_string(status1.known_metadata_generation) +
            " s1_artwork_objects=" + std::to_string(status1.artwork_objects) +
            " s2_catalogue_generation=" + std::to_string(status2.metadata_generation) +
            " s2_artwork_objects=" + std::to_string(status2.artwork_objects) +
            " installs_delta=" + std::to_string(installs_delta) + " reclaimed_eventually=" +
            (eventually ? "yes" : "no") + " total_ms=" + std::to_string(total_ms));
    }

    s2.stop();
    s1.stop();
}

MACHA_FAST_TEST("hydration_catalogue", test_a_failed_hint_outlives_the_job_that_raised_it) {
    // A settled outcome goes with its job; a failure stays, as the only record
    // that the file was never catalogued.
    TempDir dir;
    CatalogueHintQueue hints(dir.path());
    const auto failed_id =
        hints.submit("/TV/Show/S01E01.mkv", "ingest", "job-1", CatalogueHintPriority::ingest);
    const auto matched_id =
        hints.submit("/TV/Show/S01E02.mkv", "ingest", "job-1", CatalogueHintPriority::ingest);
    auto first = hints.claim_next();
    auto second = hints.claim_next();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    hints.fail(failed_id, "catalogue_error", "provider lookup failed");
    hints.mark_no_match(matched_id, "tv", "macha:e02", "no match");
    CHECK(hints.erase_origin("ingest", "job-1") == 2);
    const auto kept = hints.get(failed_id);
    REQUIRE(kept.has_value());
    CHECK(kept->state == CatalogueHintState::failed);
    CHECK(kept->origins.empty());
    CHECK(!hints.get(matched_id).has_value());
}

// Staging is there only while its directory is: Macha does not make one
// outside its state directory, and says whether it exists.
MACHA_FAST_TEST("hydration_catalogue", test_staging_is_available_only_while_its_directory_exists) {
    TempDir dir;
    IngestConfig config;
    config.staging_path = dir.path() / "disk" / "ingest";
    config.staging_limit = 1ull << 30;
    StagingArea staging(config);
    CHECK(!std::filesystem::exists(config.staging_path));
    CHECK(!staging.available());
    CHECK(!staging.status().available);
    CHECK(!staging_capacity_json(staging.status()).find("available")->asBool());
    std::filesystem::create_directories(config.staging_path);
    CHECK(staging.available());
    CHECK(staging.status().available);
}

// A staged source whose staging directory goes (its disk absent) blocks as
// staging_unavailable, writes nothing under the mount point, and the import
// completes by itself once the directory is back.
MACHA_TEST("hydration_catalogue", test_an_ingest_waits_out_a_missing_staging_directory) {
    CatalogueNode node("staging-missing");
    constexpr size_t file_bytes = 256 * 1024;
    // Canonical, as submit_path resolves the source (macOS's /var is a link).
    const auto staging_path = std::filesystem::canonical(node.path()) / "disk" / "ingest";
    const auto staged = staging_path / "torrents" / "job" / "Staged Movie 2024.mkv";
    (void)write_host_file(staged, pattern(file_bytes));

    IngestConfig config;
    config.enabled = true;
    config.staging_path = staging_path;
    config.blocked_retry = 200ms;
    IngestManager ingest(node.node(), node.filesystem(), node.hints(), config);
    const auto id = ingest.submit_path(staged.parent_path(), "torrent", "job", "Staged Movie",
                                       false, true, true);
    // The disk goes before the job runs.
    auto away = staging_path;
    away += ".away";
    std::filesystem::rename(staging_path, away);
    ingest.start();
    REQUIRE(wait_until(
        [&] {
            const auto job = ingest.job(id);
            return job && job->state == IngestJobState::blocked;
        },
        20s));
    CHECK(ingest.job(id)->error_code == "staging_unavailable");
    CHECK(!std::filesystem::exists(staging_path));

    std::filesystem::rename(away, staging_path);
    REQUIRE(wait_until([&] { return all_imports_copied(ingest, {id}); }, 30s));
    CHECK(read_whole(node.filesystem(), ingest.job(id)->files.front().destination_path,
                     file_bytes) == pattern(file_bytes));
    ingest.stop();
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_discarded_payload_leaves_at_once_and_is_deleted_later) {
    // A discarded payload is renamed into staging's trash, still counted, and
    // deleted when the trash is emptied.
    TempDir dir;
    IngestConfig config;
    config.staging_path = dir.path() / "staging";
    config.staging_limit = 1ull << 30;
    StagingArea staging(config);
    const auto payload = config.staging_path / "torrents" / "job";
    std::filesystem::create_directories(payload / "Season 1");
    {
        std::ofstream out(payload / "Season 1" / "episode.mkv", std::ios::binary);
        out << std::string(4096, 'x');
    }
    const auto before = staging.status().disk_bytes;
    CHECK(staging.discard(payload));
    CHECK(!std::filesystem::exists(payload));
    CHECK(staging.status().disk_bytes == before); // counted until deleted
    CHECK(staging.empty_trash() == 1);
    CHECK(staging.status().disk_bytes < before);
    CHECK(std::filesystem::is_empty(staging.trash_path()));
    CHECK(!staging.discard(dir.path() / "outside")); // never outside staging
}

#if MACHA_HAVE_BOOKS
MACHA_TEST("hydration_catalogue",
           test_books_are_catalogued_from_their_files_and_served_as_content) {
    // Books over one node: an EPUB's own record and a path-only PDF become
    // books, authors and series; nothing is profiled; the API filters by
    // author and series, checks references, answers a book's profile with
    // profile_not_applicable and serves the file's bytes with ranges; an
    // author or series goes with its last book.
    CatalogueNode node("books");
    auto& fs = node.filesystem();
    const auto fixture_bytes = [](const char* name) {
        auto path = std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" / name;
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input.good());
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        return Bytes(bytes.begin(), bytes.end());
    };
    node.mkdir("/Books");
    node.mkdir("/Books/Tessa Pembrooke");
    node.mkdir("/Books/Tessa Pembrooke/Lanterns! Lanterns!");
    node.mkdir("/Books/Neil Garrow & Tessa Pembrooke");
    node.mkdir("/Books/Neil Garrow & Tessa Pembrooke/Fair Portents (1990)");
    const std::string epub_path = "/Books/Tessa Pembrooke/Lanterns! Lanterns!/lanterns.epub";
    const std::string pdf_path =
        "/Books/Neil Garrow & Tessa Pembrooke/Fair Portents (1990)/Fair Portents.pdf";
    const auto epub_bytes = fixture_bytes("lanterns.epub");
    const auto epub_id = node.write(epub_path, epub_bytes);
    const auto pdf_id = node.write(pdf_path, pattern(8192, 7));

    // The file's own record wins: title, author with the author's role, ISBN,
    // both series with their positions, and the cover.
    {
        FakeHttpClient http;
        CatalogueBookProviderConfig config;
        config.enabled = true;
        config.openlibrary.enabled = false;
        BookScanProvider books(http, config);
        auto probed = books.probe_file(fs, "/Books", epub_path, fs.getattr(epub_path));
        REQUIRE(!probed.candidates.empty());
        const auto& probe = probed.candidates.front().probe;
        CHECK(probed.candidates.front().generator == "book-embedded");
        CHECK(probe.kind == MediaProbeKind::book);
        CHECK(probe.title == "Lanterns! Lanterns!");
        CHECK((probe.authors == std::vector<std::string>{"Tessa Pembrooke"}));
        CHECK(probe.isbn == std::optional<std::string>{"9780552134620"});
        CHECK(probe.language == std::optional<std::string>{"en"});
        CHECK(probe.publisher == std::optional<std::string>{"Crane"});
        CHECK(probe.year == std::optional<int32_t>{1990});
        REQUIRE(probe.book_series.size() == 2);
        CHECK(probe.book_series[0].name == "Fenmoor");
        CHECK(probe.book_series[0].index == std::optional<double>{8});
        CHECK(probe.book_series[1].name == "Harbour Guard");
        CHECK(probe.book_series[1].index == std::optional<double>{1});
        REQUIRE(probed.artwork.size() == 1);
        CHECK(probed.artwork.front().role == "cover");
        CHECK(probed.artwork.front().mime_type == "image/png");

        auto by_path = books.probe_file(fs, "/Books", pdf_path, fs.getattr(pdf_path));
        REQUIRE(!by_path.candidates.empty());
        CHECK(by_path.candidates.front().generator == "book-structured-path");
        CHECK(by_path.candidates.front().probe.title == "Fair Portents");
        CHECK(by_path.candidates.front().probe.year == std::optional<int32_t>{1990});
        CHECK((by_path.candidates.front().probe.authors ==
               std::vector<std::string>{"Neil Garrow", "Tessa Pembrooke"}));
        CHECK(by_path.artwork.empty());
        CHECK(!books.profiles_media());
    }

    // The scan writes the book, its authors and its series, stores the cover,
    // and asks for no media profile.
    CatalogueScannerConfig scanner_config;
    scanner_config.enabled = true;
    scanner_config.movies.enabled = false;
    scanner_config.tv.enabled = false;
    scanner_config.music.enabled = false;
    scanner_config.books.enabled = true;
    scanner_config.books.openlibrary.enabled = false;
    auto profile_engine = std::make_shared<FakeMediaEngine>();
    CatalogueScanner scanner(node.node(), node.node().metadata_server(), fs, node.catalogue(),
                             node.hints(), scanner_config, std::make_unique<FakeHttpClient>(), 5s,
                             profile_engine);
    CHECK(scanner.scan_once() == 2);
    CHECK(profile_engine->probes() == 0);
    auto guards = node.catalogue().get("book:isbn:9780552134620");
    REQUIRE(guards.has_value());
    CHECK(guards->kind == CatalogueKind::book);
    CHECK(guards->title == "Lanterns! Lanterns!");
    CHECK((guards->author_ids == std::vector<std::string>{"author:tessa-pembrooke"}));
    REQUIRE(guards->series.size() == 2);
    CHECK(guards->series[0].series_id == "series:fenmoor");
    CHECK(guards->series[0].index == std::optional<double>{8});
    CHECK(guards->series[1].series_id == "series:harbour-guard");
    CHECK(guards->external_ids.at("isbn13") == "9780552134620");
    CHECK(guards->language == std::optional<std::string>{"en"});
    CHECK(guards->published == std::optional<std::string>{"1990-11-01"});
    CHECK(guards->synopsis == "The lantern is lit.");
    CHECK(guards->media_ids == std::vector<std::string>{epub_id});
    REQUIRE(guards->artwork.size() == 1);
    CHECK(node.node().local_store().has(guards->artwork.front().id));
    CHECK(!node.catalogue().media_profile(epub_id).has_value());
    auto pembrooke = node.catalogue().get("author:tessa-pembrooke");
    REQUIRE(pembrooke.has_value());
    CHECK(pembrooke->kind == CatalogueKind::author);
    CHECK(pembrooke->title == "Tessa Pembrooke");
    CHECK(pembrooke->media_ids.empty());
    REQUIRE(node.catalogue().get("series:fenmoor").has_value());
    CHECK(node.catalogue().get("series:fenmoor")->title == "Fenmoor");
    auto omens = node.catalogue().get("book:fair-portents:neil-garrow");
    REQUIRE(omens.has_value());
    CHECK((omens->author_ids ==
           std::vector<std::string>{"author:neil-garrow", "author:tessa-pembrooke"}));
    CHECK(omens->year == std::optional<int32_t>{1990});
    CHECK(omens->series.empty());
    CHECK(omens->media_ids == std::vector<std::string>{pdf_id});
    CHECK(scanner.scan_once() == 0);

    // The API: filters by author and series, reference checks, the book's
    // fields in its JSON, the author's effective artwork, the profile
    // answer and the content route.
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy(), {}, {},
                     std::chrono::hours(1), {}, {}, {},
                     [&](const std::string& media_id) -> std::optional<MediaContentSource> {
                         auto found = fs.find_media(media_id);
                         if (!found)
                             return std::nullopt;
                         auto handle = fs.open_read(found->second, found->first, false);
                         return MediaContentSource{
                             found->second.size,
                             found->first.substr(found->first.find_last_of('/') + 1),
                             [handle](uint64_t offset, std::span<uint8_t> into) {
                                 return handle->read(offset, into);
                             }};
                     });
    const auto call = [&](std::string method, std::string path,
                          std::map<std::string, std::string, std::less<>> query = {},
                          std::string body = {},
                          std::map<std::string, std::string, std::less<>> headers = {}) {
        auto request = api_request(std::move(method), std::move(path),
                                   Bytes(body.begin(), body.end()), std::move(headers));
        request.query = std::move(query);
        return api.handle(request);
    };
    const auto ids = [](const HttpResponse& response) {
        std::set<std::string> out;
        const auto body = api_body(response);
        for (const auto& item : body.find("items")->asArray())
            out.insert(item.find("id")->asString());
        return out;
    };
    auto by_author = call("GET", "/api/v1/catalogue/items",
                          {{"type", "book"}, {"author", "author:tessa-pembrooke"}});
    REQUIRE(by_author.status == 200);
    CHECK((ids(by_author) ==
           std::set<std::string>{"book:isbn:9780552134620", "book:fair-portents:neil-garrow"}));
    auto by_series = call("GET", "/api/v1/catalogue/items",
                          {{"type", "book"}, {"series", "series:harbour-guard"}});
    REQUIRE(by_series.status == 200);
    CHECK((ids(by_series) == std::set<std::string>{"book:isbn:9780552134620"}));
    auto searched = call("GET", "/api/v1/catalogue/search",
                         {{"q", "guards"}, {"kind", "book"}, {"author", "author:neil-garrow"}});
    REQUIRE(searched.status == 200);
    CHECK(ids(searched).empty());
    auto item = call("GET", "/api/v1/catalogue/items/book%3Aisbn%3A9780552134620");
    REQUIRE(item.status == 200);
    const auto item_json = api_body(item);
    CHECK(item_json.find("kind")->asString() == "book");
    CHECK(item_json.find("parent_id")->isNull());
    REQUIRE(item_json.find("author_ids")->asArray().size() == 1);
    REQUIRE(item_json.find("series")->asArray().size() == 2);
    CHECK(item_json.find("series")->asArray().front().find("series_id")->asString() ==
          "series:fenmoor");
    CHECK(item_json.find("series")->asArray().front().find("index")->asInt64() == 8);
    CHECK(item_json.find("language")->asString() == "en");
    CHECK(item_json.find("publisher")->asString() == "Crane");
    CHECK(item_json.find("published")->asString() == "1990-11-01");
    auto author_json = api_body(call("GET", "/api/v1/catalogue/items/author%3Atessa-pembrooke"));
    CHECK(author_json.find("artwork")->asArray().empty());
    REQUIRE(author_json.find("effective_artwork")->asArray().size() == 1);
    CHECK(author_json.find("effective_artwork")->asArray().front().find("id")->asString() ==
          to_string(guards->artwork.front().id));
    CHECK(author_json.find("author_ids")->asArray().empty());
    CHECK(author_json.find("language")->isNull());

    auto missing = call("PUT", "/api/v1/catalogue/items/book%3Ahand", {},
                        R"({"kind":"book","title":"Hand Book","author_ids":["author:nobody"]})");
    CHECK(missing.status == 400);
    CHECK(api_body(missing).find("error")->asString() == "reference_not_found");
    CHECK(api_body(missing).find("reference_id")->asString() == "author:nobody");
    auto wrong = call(
        "PUT", "/api/v1/catalogue/items/book%3Ahand", {},
        R"({"kind":"book","title":"Hand Book","series":[{"series_id":"author:tessa-pembrooke","index":2.5}]})");
    CHECK(wrong.status == 400);
    CHECK(api_body(wrong).find("error")->asString() == "bad_reference_kind");
    CHECK(api_body(wrong).find("reference_kind")->asString() == "author");
    auto not_a_book =
        call("PUT", "/api/v1/catalogue/items/movie%3Ahand", {},
             R"({"kind":"movie","title":"Film","author_ids":["author:tessa-pembrooke"]})");
    CHECK(not_a_book.status == 400);
    auto hand = call(
        "PUT", "/api/v1/catalogue/items/book%3Ahand", {},
        R"({"kind":"book","title":"Hand Book","author_ids":["author:tessa-pembrooke"],"series":[{"series_id":"series:fenmoor","index":8.5}],"language":"en-GB"})");
    REQUIRE(hand.status == 201);
    CHECK(api_body(hand).find("series")->asArray().front().find("index")->asNumber() == 8.5);
    CHECK(node.catalogue().get("book:hand")->language == std::optional<std::string>{"en-GB"});

    auto profile = call("GET", "/api/v1/catalogue/media/" + epub_id + "/profile");
    CHECK(profile.status == 422);
    CHECK(api_body(profile).find("error")->asString() == "profile_not_applicable");
    CHECK(api_body(profile).find("kind")->asString() == "book");

    auto whole = call("GET", "/api/v1/catalogue/media/" + epub_id + "/content");
    REQUIRE(whole.status == 200);
    CHECK(whole.content_type == "application/epub+zip");
    CHECK(whole.headers.at("Accept-Ranges") == "bytes");
    CHECK(whole.headers.at("ETag") == "\"" + epub_id + "\"");
    CHECK(!whole.headers.contains("Content-Disposition"));
    REQUIRE(whole.stream);
    CHECK(whole.stream->size() == epub_bytes.size());
    auto ranged = call("GET", "/api/v1/catalogue/media/" + epub_id + "/content",
                       {{"download", "1"}}, {}, {{"range", "bytes=0-3"}});
    REQUIRE(ranged.status == 206);
    CHECK(ranged.headers.at("Content-Range") == "bytes 0-3/" + std::to_string(epub_bytes.size()));
    CHECK(ranged.headers.at("Content-Disposition") == "attachment; filename=\"lanterns.epub\"");
    REQUIRE(ranged.stream);
    Bytes head(4);
    REQUIRE(ranged.stream->read(0, head) == 4);
    CHECK((head == Bytes{'P', 'K', 3, 4}));
    auto pdf = call("GET", "/api/v1/catalogue/media/" + pdf_id + "/content");
    REQUIRE(pdf.status == 200);
    CHECK(pdf.content_type == "application/pdf");
    CHECK(call("GET", "/api/v1/catalogue/media/" + epub_id + "/content", {}, {},
               {{"range", "bytes=99999999-"}})
              .status == 416);
    CHECK(call("GET", "/api/v1/catalogue/media/macha%3Aabsent/content").status == 404);
    CHECK(call("GET", "/api/v1/catalogue/media/path%3A%2Fx/content").status == 400);

    // The last book of an author or series takes it along; a shared author
    // stays. The hand-made book is locked and keeps its references.
    fs.unlink(pdf_path);
    (void)scanner.scan_once();
    CHECK(!node.catalogue().get("book:fair-portents:neil-garrow").has_value());
    CHECK(!node.catalogue().get("author:neil-garrow").has_value());
    CHECK(node.catalogue().get("author:tessa-pembrooke").has_value());
    auto unbound =
        node.catalogue().unbind_media(std::string_view("book:isbn:9780552134620"), epub_id, {});
    CHECK(unbound.bound);
    CHECK(!node.catalogue().get("book:isbn:9780552134620").has_value());
    CHECK(!node.catalogue().get("series:harbour-guard").has_value());
    CHECK(node.catalogue().get("series:fenmoor").has_value());
    CHECK(node.catalogue().get("author:tessa-pembrooke").has_value());
    CHECK(node.catalogue().get("book:hand").has_value());
}

MACHA_FAST_TEST("hydration_catalogue",
                test_open_library_enriches_a_book_and_the_probe_alone_catalogues_it) {
    // OpenLibraryProvider over a fake HTTP client: an ISBN finds the edition,
    // its work and its authors; a title and author search needs the author to
    // agree; the editor's search and artwork options; and the ids a probe
    // alone gives, so a provider match and a file-only match meet.
    FakeHttpClient http;
    http.add(
        "/isbn/9780552134620.json", 200, "application/json",
        R"({"key":"/books/OL1M","title":"Lanterns! Lanterns!","authors":[{"key":"/authors/OL2A"}],"works":[{"key":"/works/OL3W"}],"publishers":["Crane"],"publish_date":"1990","languages":[{"key":"/languages/eng"}],"covers":[123,-1],"isbn_13":["9780552134620"]})");
    http.add("/authors/OL2A.json", 200, "application/json",
             R"({"key":"/authors/OL2A","name":"Tessa Pembrooke"})");
    http.add("/books/OL1M.json", 200, "application/json",
             R"({"key":"/books/OL1M","title":"Lanterns! Lanterns!","covers":[123]})");
    http.add(
        "/works/OL3W.json", 200, "application/json",
        R"({"key":"/works/OL3W","title":"Lanterns! Lanterns!","description":{"type":"/type/text","value":"The lantern is lit."},"authors":[{"author":{"key":"/authors/OL2A"}}],"covers":[456]})");
    http.add(
        "/search.json", 200, "application/json",
        R"({"docs":[{"key":"/works/OL9W","title":"Hob","author_name":["Tessa Pembrooke"],"author_key":["OL2A"],"first_publish_year":1987,"cover_i":789},{"key":"/works/OL10W","title":"Hob","author_name":["Someone Else"],"first_publish_year":2001}]})");
    http.add(
        "/works/OL9W.json", 200, "application/json",
        R"({"key":"/works/OL9W","title":"Hob","authors":[{"author":{"key":"/authors/OL2A"}}]})");
    http.add("/works/OL10W.json", 200, "application/json",
             R"({"key":"/works/OL10W","title":"Hob"})");
    CatalogueOpenLibraryConfig config;
    OpenLibraryProvider provider(http, config,
                                 std::make_shared<ProviderGate>(std::chrono::milliseconds(0)));
    CHECK(provider.supports(MediaProbeKind::book));
    CHECK(!provider.supports(MediaProbeKind::track));

    MediaProbe probe;
    probe.kind = MediaProbeKind::book;
    probe.media_id = "macha:guards";
    probe.title = "Lanterns Lanterns";
    probe.isbn = "9780552134620";
    probe.book_series = {{"Fenmoor", 8.0}};
    auto match = provider.lookup(probe);
    REQUIRE(match.has_value());
    REQUIRE(match->items.size() == 3);
    const auto& author = match->items[0];
    const auto& series = match->items[1];
    const auto& book = match->items[2];
    CHECK(author.id == "author:tessa-pembrooke");
    CHECK(author.external_ids.at("openlibrary_author") == "OL2A");
    CHECK(series.id == "series:fenmoor");
    CHECK(book.id == "book:isbn:9780552134620");
    CHECK(book.title == "Lanterns! Lanterns!");
    CHECK(book.external_ids.at("openlibrary_edition") == "OL1M");
    CHECK(book.external_ids.at("openlibrary_work") == "OL3W");
    CHECK(book.external_ids.at("isbn13") == "9780552134620");
    CHECK(book.publisher == std::optional<std::string>{"Crane"});
    CHECK(book.published == std::optional<std::string>{"1990"});
    CHECK(book.language == std::optional<std::string>{"en"});
    CHECK(book.year == std::optional<int32_t>{1990});
    CHECK(book.synopsis == "The lantern is lit.");
    CHECK((book.author_ids == std::vector<std::string>{"author:tessa-pembrooke"}));
    CHECK(book.media_ids == std::vector<std::string>{"macha:guards"});
    REQUIRE(match->artwork.size() == 1);
    CHECK(match->artwork.front().item_id == book.id);
    CHECK(match->artwork.front().role == "cover");
    CHECK(match->artwork.front().url == "https://covers.openlibrary.org/b/id/123-L.jpg");
    CHECK(http.requests_containing("/isbn/") == 1);
    (void)provider.lookup(probe);
    CHECK(http.requests_containing("/isbn/") == 1);

    // By title and author: the doc whose author agrees, not the first.
    MediaProbe hob;
    hob.kind = MediaProbeKind::book;
    hob.media_id = "macha:hob";
    hob.title = "Hob";
    hob.authors = {"Tessa Pembrooke"};
    auto found = provider.lookup(hob);
    REQUIRE(found.has_value());
    CHECK(found->items.back().id == "book:hob:tessa-pembrooke");
    CHECK(found->items.back().external_ids.at("openlibrary_work") == "OL9W");
    CHECK(!found->items.back().external_ids.contains("openlibrary_edition"));
    CHECK(found->items.back().year == std::optional<int32_t>{1987});
    REQUIRE(found->artwork.size() == 1);
    CHECK(found->artwork.front().url == "https://covers.openlibrary.org/b/id/789-L.jpg");
    MediaProbe stranger = hob;
    stranger.authors = {"Nobody Known"};
    CHECK(!provider.lookup(stranger).has_value());
    MediaProbe alone;
    alone.kind = MediaProbeKind::book;
    alone.title = "Hob";
    CHECK(!provider.lookup(alone).has_value());

    ProviderSearchQuery query;
    query.kind = "book";
    query.text = "Hob";
    query.artist = "Pembrooke";
    auto results = provider.search(query);
    REQUIRE(results.size() == 2);
    CHECK(results[0].ref == "openlibrary:work:OL9W");
    CHECK(results[0].kind == "book");
    CHECK(results[0].artist == "Tessa Pembrooke");
    CHECK(results[0].year == std::optional<int32_t>{1987});
    CHECK(results[0].catalogue_id == "book:hob:tessa-pembrooke");
    auto options = provider.artwork_options("work", "OL3W", "cover", {});
    REQUIRE(options.size() == 1);
    CHECK(options.front().option_id == "456");
    CHECK(options.front().preview_url == "https://covers.openlibrary.org/b/id/456-S.jpg");
    CHECK(options.front().url == "https://covers.openlibrary.org/b/id/456-L.jpg");
    auto edition_options = provider.artwork_options("edition", "OL1M", "cover", {});
    REQUIRE(edition_options.size() == 1);
    CHECK(edition_options.front().option_id == "123");

    // The probe alone: the same ids without the provider; no author, no book.
    auto local = book_match_from_probe(probe);
    REQUIRE(!local.has_value());
    probe.authors = {"Tessa Pembrooke"};
    local = book_match_from_probe(probe);
    REQUIRE(local.has_value());
    CHECK(local->items.back().id == "book:isbn:9780552134620");
    CHECK(local->items.front().id == "author:tessa-pembrooke");
    CHECK(local->items.back().title == "Lanterns Lanterns");
    CHECK(local->artwork.empty());
    MediaProbe no_isbn = probe;
    no_isbn.isbn.reset();
    CHECK(book_match_from_probe(no_isbn)->items.back().id ==
          "book:lanterns-lanterns:tessa-pembrooke");
}

MACHA_TEST("hydration_catalogue",
           test_mobi_books_in_title_author_folders_are_read_and_old_matches_replaced) {
    // The layout that caught 0.92.0: /Books/<Title>/<Author>/<Title - Author>.mobi
    // with cover.jpg beside it. The MOBI header gives the record and the
    // cover; a path-only book reads its title from the file name the folders
    // confirm and takes the folder's cover.jpg; Calibre's metadata.opf adds a
    // series; a book catalogued under older rules is replaced by itself with
    // its wrong author; a hand-edited one is left.
    CatalogueNode node("books-mobi");
    auto& fs = node.filesystem();
    const auto fixture = [](const char* name) {
        auto path = std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" / name;
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input.good());
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        return Bytes(bytes.begin(), bytes.end());
    };
    for (const auto* dir :
         {"/Books", "/Books/A Cup Full of Ink", "/Books/A Cup Full of Ink/Tessa Pembrooke",
          "/Books/Ewan", "/Books/Ewan/Tessa Pembrooke", "/Books/Tessa Pembrooke",
          "/Books/Tessa Pembrooke/Hob (12)", "/Books/Hand", "/Books/Hand/Someone"})
        node.mkdir(dir);
    const std::string hat =
        "/Books/A Cup Full of Ink/Tessa Pembrooke/A Cup Full of Ink - Tessa Pembrooke.mobi";
    const auto hat_id = node.write(hat, fixture("cup-full-of-ink.mobi"));
    (void)node.write("/Books/A Cup Full of Ink/Tessa Pembrooke/cover.jpg",
                     Bytes{0xFF, 0xD8, 0xFF, 1, 2});
    const std::string ewan = "/Books/Ewan/Tessa Pembrooke/Ewan - Tessa Pembrooke.pdf";
    const auto ewan_id = node.write(ewan, pattern(4096, 3));
    const Bytes ewan_cover{0xFF, 0xD8, 0xFF, 9, 9, 9};
    (void)node.write("/Books/Ewan/Tessa Pembrooke/cover.jpg", ewan_cover);
    const std::string hob = "/Books/Tessa Pembrooke/Hob (12)/Hob - Tessa Pembrooke.pdf";
    const auto hob_id = node.write(hob, pattern(4096, 4));
    const std::string opf =
        R"(<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" version="2.0">)"
        R"(<metadata xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:opf="http://www.idpf.org/2007/opf">)"
        R"(<dc:title>Hob</dc:title><dc:creator opf:role="aut">Tessa Pembrooke</dc:creator>)"
        R"(<meta name="calibre:series" content="Fenmoor"/><meta name="calibre:series_index" content="4"/>)"
        R"(</metadata></package>)";
    (void)node.write("/Books/Tessa Pembrooke/Hob (12)/metadata.opf", Bytes(opf.begin(), opf.end()));
    const std::string hand = "/Books/Hand/Someone/Hand - Someone.pdf";
    const auto hand_id = node.write(hand, pattern(4096, 5));

    // What 0.92.0 made of two of them: title and author swapped, no stamp.
    // And a book the operator edited, which stays as it is.
    {
        CatalogueItem wrong_author;
        wrong_author.id = "author:a-cup-full-of-ink";
        wrong_author.kind = CatalogueKind::author;
        wrong_author.title = "A Cup Full of Ink";
        wrong_author.external_ids["macha_scanner"] = "1";
        CatalogueItem wrong_book;
        wrong_book.id = "book:tessa-pembrooke:a-cup-full-of-ink";
        wrong_book.kind = CatalogueKind::book;
        wrong_book.title = "Tessa Pembrooke";
        wrong_book.author_ids = {wrong_author.id};
        wrong_book.media_ids = {hat_id};
        wrong_book.external_ids["macha_scanner"] = "1";
        CatalogueItem ewan_author = wrong_author;
        ewan_author.id = "author:ewan";
        ewan_author.title = "Ewan";
        CatalogueItem ewan_book = wrong_book;
        ewan_book.id = "book:tessa-pembrooke:ewan";
        ewan_book.author_ids = {ewan_author.id};
        ewan_book.media_ids = {ewan_id};
        CatalogueItem hand_author = wrong_author;
        hand_author.id = "author:hand";
        hand_author.title = "Hand";
        CatalogueItem hand_book = wrong_book;
        hand_book.id = "book:someone:hand";
        hand_book.title = "Edited By Hand";
        hand_book.author_ids = {hand_author.id};
        hand_book.media_ids = {hand_id};
        hand_book.external_ids["macha_metadata_locked"] = "1";
        node.catalogue().upsert_many(
            {wrong_author, wrong_book, ewan_author, ewan_book, hand_author, hand_book});
    }

    CatalogueScannerConfig config;
    config.enabled = true;
    config.movies.enabled = false;
    config.tv.enabled = false;
    config.music.enabled = false;
    config.books.enabled = true;
    config.books.openlibrary.enabled = false;
    CatalogueScanner scanner(node.node(), node.node().metadata_server(), fs, node.catalogue(),
                             node.hints(), config, std::make_unique<FakeHttpClient>());
    CHECK(scanner.scan_once() == 3);

    // The MOBI header: title, author, ISBN, publisher, date, and its own
    // cover, not the folder's.
    auto hat_book = node.catalogue().get("book:isbn:9780552551441");
    REQUIRE(hat_book.has_value());
    CHECK(hat_book->title == "A Cup Full of Ink");
    CHECK((hat_book->author_ids == std::vector<std::string>{"author:tessa-pembrooke"}));
    CHECK(hat_book->publisher == std::optional<std::string>{"Crane"});
    CHECK(hat_book->published == std::optional<std::string>{"2004-05-01"});
    CHECK(hat_book->language == std::optional<std::string>{"en"});
    CHECK(hat_book->media_ids == std::vector<std::string>{hat_id});
    CHECK(hat_book->external_ids.at("macha_book_rules") == std::string(catalogue_book_rules));
    REQUIRE(hat_book->artwork.size() == 1);
    CHECK(hat_book->artwork.front().mime_type == "image/jpeg");
    auto hat_cover = node.catalogue().artwork(hat_book->artwork.front().id);
    REQUIRE(hat_cover.has_value());
    CHECK(hat_cover->bytes.size() == 66);

    // A path-only PDF: the file name the folders confirm, the folder's cover.
    auto ewan_book = node.catalogue().get("book:ewan:tessa-pembrooke");
    REQUIRE(ewan_book.has_value());
    CHECK(ewan_book->title == "Ewan");
    CHECK((ewan_book->author_ids == std::vector<std::string>{"author:tessa-pembrooke"}));
    REQUIRE(ewan_book->artwork.size() == 1);
    CHECK(node.catalogue().artwork(ewan_book->artwork.front().id)->bytes == ewan_cover);

    // Calibre's folder: the library id is not part of the title, and the
    // sidecar gives the series.
    auto hob_book = node.catalogue().get("book:hob:tessa-pembrooke");
    REQUIRE(hob_book.has_value());
    CHECK(hob_book->title == "Hob");
    CHECK(hob_book->media_ids == std::vector<std::string>{hob_id});
    REQUIRE(hob_book->series.size() == 1);
    CHECK(hob_book->series.front().series_id == "series:fenmoor");
    CHECK(hob_book->series.front().index == std::optional<double>{4});

    // The swapped items are gone, their wrong authors with them; the edited
    // book and its author stay.
    CHECK(!node.catalogue().get("book:tessa-pembrooke:a-cup-full-of-ink").has_value());
    CHECK(!node.catalogue().get("author:a-cup-full-of-ink").has_value());
    CHECK(!node.catalogue().get("book:tessa-pembrooke:ewan").has_value());
    CHECK(!node.catalogue().get("author:ewan").has_value());
    REQUIRE(node.catalogue().get("book:someone:hand").has_value());
    CHECK(node.catalogue().get("book:someone:hand")->title == "Edited By Hand");
    CHECK(node.catalogue().get("author:hand").has_value());
    CHECK(node.catalogue().list(CatalogueKind::book).size() == 4);
    // Settled: nothing more to read.
    CHECK(scanner.scan_once() == 0);
}

MACHA_TEST("hydration_catalogue", test_books_are_converted_through_the_catalogue_api) {
    // The conversion routes over a stand-in mobitool: refused for a file
    // that is not a book, an unknown format or the book's own format;
    // started, polled and served with ranges; deleted; and conversion_unavailable
    // where the node has none.
    CatalogueNode node("books-convert");
    auto& fs = node.filesystem();
    node.mkdir("/Books");
    node.mkdir("/Movies");
    const auto book_id = node.write("/Books/Hob.mobi", pattern(2048, 6));
    const auto movie_id = node.write("/Movies/film.mkv", pattern(2048, 7));
    CatalogueItem author;
    author.id = "author:x";
    author.kind = CatalogueKind::author;
    author.title = "X";
    CatalogueItem book;
    book.id = "book:hob";
    book.kind = CatalogueKind::book;
    book.title = "Hob";
    book.author_ids = {author.id};
    book.media_ids = {book_id};
    CatalogueItem movie;
    movie.id = "movie:film";
    movie.kind = CatalogueKind::movie;
    movie.title = "Film";
    movie.media_ids = {movie_id};
    node.catalogue().upsert_many({author, book, movie});

    const auto converter = node.path() / "mobitool";
    {
        std::ofstream out(converter);
        out << "#!/bin/sh\nname=$(basename \"$4\")\n{ printf 'EPUB:'; cat \"$4\"; } > "
               "\"$3/${name%.*}.epub\"\n";
    }
    std::filesystem::permissions(converter, std::filesystem::perms::owner_all);
    BookConversionConfig conversion;
    conversion.enabled = true;
    conversion.mobitool = converter;
    BookConversions conversions(conversion, node.path() / "conversion-state");
    conversions.start();
    const auto content = [&](const std::string& media_id) -> std::optional<MediaContentSource> {
        auto found = fs.find_media(media_id);
        if (!found)
            return std::nullopt;
        auto handle = fs.open_read(found->second, found->first, false);
        return MediaContentSource{found->second.size,
                                  found->first.substr(found->first.find_last_of('/') + 1),
                                  [handle](uint64_t offset, std::span<uint8_t> into) {
                                      return handle->read(offset, into);
                                  }};
    };
    CatalogueApi api(node.catalogue(), node.hints(), node.orders(), counting_entropy(), {}, {},
                     std::chrono::hours(1), {}, {}, {}, content, &conversions);
    CatalogueApi without(node.catalogue(), node.hints(), node.orders(), counting_entropy(), {}, {},
                         std::chrono::hours(1), {}, {}, {}, content);
    const auto call = [](CatalogueApi& on, std::string method, std::string path,
                         std::map<std::string, std::string, std::less<>> query = {},
                         std::map<std::string, std::string, std::less<>> headers = {}) {
        auto request = api_request(std::move(method), std::move(path), {}, std::move(headers));
        request.query = std::move(query);
        return on.handle(request);
    };
    const auto base = "/api/v1/catalogue/media/" + book_id + "/conversions/";

    auto unavailable = call(without, "PUT", base + "epub");
    CHECK(unavailable.status == 503);
    CHECK(api_body(unavailable).find("error")->find("code")->asString() ==
          "conversion_unavailable");
    CHECK(call(api, "PUT", base + "docx").status == 400);
    CHECK(api_body(call(api, "PUT", base + "mobi")).find("error")->asString() == "bad_format");
    auto not_book = call(api, "PUT", "/api/v1/catalogue/media/" + movie_id + "/conversions/epub");
    CHECK(not_book.status == 422);
    CHECK(api_body(not_book).find("error")->asString() == "not_a_book");
    CHECK(call(api, "GET", base + "epub").status == 404);

    auto started = call(api, "PUT", base + "epub");
    REQUIRE((started.status == 202 || started.status == 200));
    CHECK(api_body(started).find("format")->asString() == "epub");
    CHECK(api_body(started).find("mime_type")->asString() == "application/epub+zip");
    REQUIRE(wait_until(
        [&] {
            auto state = call(api, "GET", base + "epub");
            return state.status == 200 && api_body(state).find("status")->asString() == "ready";
        },
        10s));
    auto state = api_body(call(api, "GET", base + "epub"));
    CHECK(state.find("size")->asUInt64() == 2048 + 5);
    CHECK(state.find("error_code")->isNull());
    CHECK(call(api, "PUT", base + "epub").status == 200);

    auto whole = call(api, "GET", base + "epub/content", {{"download", "1"}});
    REQUIRE(whole.status == 200);
    CHECK(whole.content_type == "application/epub+zip");
    CHECK(whole.headers.at("Content-Disposition") == "attachment; filename=\"Hob.epub\"");
    REQUIRE(whole.stream);
    CHECK(whole.stream->size() == 2048 + 5);
    auto head = call(api, "GET", base + "epub/content", {}, {{"range", "bytes=0-4"}});
    REQUIRE(head.status == 206);
    Bytes prefix(5);
    REQUIRE(head.stream->read(0, prefix) == 5);
    CHECK((prefix == Bytes{'E', 'P', 'U', 'B', ':'}));

    CHECK(call(api, "DELETE", base + "epub").status == 204);
    CHECK(call(api, "GET", base + "epub").status == 404);
    CHECK(call(api, "GET", base + "epub/content").status == 404);
    conversions.stop();
}

MACHA_TEST("hydration_catalogue", test_ingest_files_a_book_under_its_first_author) {
    // A host EPUB is read for its record and planned under the books root.
    CatalogueNode node("ingest-books",
                       [](Config& config) { config.catalogue.scanner.books.enabled = true; });
    auto& fs = node.filesystem();
    node.mkdir("/Books");
    const auto fixture =
        std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" / "lanterns.epub";
    std::ifstream input(fixture, std::ios::binary);
    REQUIRE(input.good());
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto external = node.path() / "external-books";
    (void)write_host_file(external / "lanterns.epub", Bytes(text.begin(), text.end()));
    (void)write_host_file(external / "Neil Garrow - Elsewhen.pdf", pattern(4096, 9));

    auto host_candidates = probe_host_media_candidates(external / "lanterns.epub", text.size());
    REQUIRE(!host_candidates.empty());
    CHECK(host_candidates.front().probe.kind == MediaProbeKind::book);
    CHECK(host_candidates.front().probe.title == "Lanterns! Lanterns!");
    CHECK((host_candidates.front().probe.authors == std::vector<std::string>{"Tessa Pembrooke"}));

    IngestConfig config;
    config.enabled = true;
    config.staging_path = node.path() / "staging";
    config.source_roots = {external};
    IngestManager ingest(node.node(), fs, node.hints(), config);
    ingest.start();
    const auto id = ingest.submit_path(external);
    REQUIRE(wait_until(
        [&] {
            auto job = ingest.job(id);
            return job && job->state == IngestJobState::cataloguing;
        },
        10s));
    auto job = ingest.job(id);
    REQUIRE(job.has_value());
    std::set<std::string> destinations;
    for (const auto& file : job->files)
        destinations.insert(file.destination_path);
    CHECK((destinations ==
           std::set<std::string>{"/Books/Tessa Pembrooke/Lanterns! Lanterns!/lanterns.epub",
                                 "/Books/Neil Garrow/Elsewhen/Neil Garrow - Elsewhen.pdf"}));
    CHECK(fs.getattr("/Books/Tessa Pembrooke/Lanterns! Lanterns!/lanterns.epub").size ==
          text.size());
    ingest.stop();
}

#endif

constexpr std::string_view kTorznabUrl =
    "http://indexer.example.net/api/v2.0/indexers/all/results/torznab";

TorrentSearchProviderConfig torznab_provider(std::string name, std::string url) {
    TorrentSearchProviderConfig provider;
    provider.name = std::move(name);
    provider.url = std::move(url);
    return provider;
}

// A Torznab feed around the given items, shaped as Prowlarr and Jackett answer.
std::string torznab_feed(std::string_view items) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<rss version=\"2.0\" xmlns:torznab=\"http://torznab.com/schemas/2015/feed\">"
           "<channel><title>Indexer</title><description>Search</description>" +
           std::string(items) + "</channel></rss>";
}

// An item whose magnet is a torznab:attr, its ampersand escaped as XML has it.
std::string torznab_magnet_item(std::string_view title, char hash_digit) {
    return "<item><title>" + std::string(title) +
           "</title><torznab:attr name=\"magneturl\" value=\"magnet:?xt=urn:btih:" +
           std::string(40, hash_digit) + "&amp;dn=item\"/></item>";
}

// The magnet a result built from torznab_magnet_item carries.
std::optional<std::string> torznab_magnet(char hash_digit) {
    return sanitize_magnet_uri("magnet:?xt=urn:btih:" + std::string(40, hash_digit) + "&dn=item");
}

std::string torznab_search_error(TorrentSearchProvider& provider, std::string_view query) {
    try {
        (void)provider.search(query);
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

// A Torznab indexer on loopback, for the code that builds its own HTTP client:
// each path answers what it was given, and every request's query is kept.
class LoopbackIndexer {
    struct Answer {
        int status{};
        std::string content_type;
        std::string body;
    };
    using Query = std::map<std::string, std::string, std::less<>>;
    mutable std::mutex mutex_;
    std::map<std::string, Answer, std::less<>> answers_;
    std::vector<std::pair<std::string, Query>> asked_;
    std::unique_ptr<HttpServer> server_;

    HttpResponse respond(const HttpRequest& request) {
        std::lock_guard lock(mutex_);
        asked_.emplace_back(request.path, request.query);
        const auto found = answers_.find(request.path);
        if (found == answers_.end())
            return http_error(404, "not_found", "no such feed");
        const auto& answer = found->second;
        return HttpResponse(answer.status, answer.content_type, {},
                            Bytes(answer.body.begin(), answer.body.end()));
    }

  public:
    LoopbackIndexer() {
        CatalogueApiConfig config;
        config.enabled = true;
        config.listen = "127.0.0.1";
        config.port = 0;
        config.workers = 2;
        config.control_workers = 1;
        config.max_connections = 64;
        config.stream_chunk_bytes = 64 * 1024;
        server_ = std::make_unique<HttpServer>(
            config, [this](const HttpRequest& request) { return respond(request); });
        server_->start();
        REQUIRE(wait_until([&] { return server_->bound_port() != 0; }, 1s));
    }
    ~LoopbackIndexer() {
        server_->stop();
    }
    LoopbackIndexer(const LoopbackIndexer&) = delete;
    LoopbackIndexer& operator=(const LoopbackIndexer&) = delete;

    void answer(std::string path, int status, std::string content_type, std::string body) {
        std::lock_guard lock(mutex_);
        answers_[std::move(path)] = {status, std::move(content_type), std::move(body)};
    }
    std::string url(std::string_view path) const {
        return "http://127.0.0.1:" + std::to_string(server_->bound_port()) + std::string(path);
    }
    std::vector<Query> queries(std::string_view path) const {
        std::lock_guard lock(mutex_);
        std::vector<Query> out;
        for (const auto& [asked_path, query] : asked_)
            if (asked_path == path)
                out.push_back(query);
        return out;
    }
};

// Takes each connection and closes it without a byte of answer: an indexer
// that sends nothing.
class SilentListener {
    int fd_{-1};
    uint16_t port_{};
    std::atomic_bool stop_{};
    std::jthread thread_;

  public:
    SilentListener() {
        fd_ = socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE(fd_ >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(bind(fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        REQUIRE(listen(fd_, 8) == 0);
        socklen_t length = sizeof(address);
        REQUIRE(getsockname(fd_, reinterpret_cast<sockaddr*>(&address), &length) == 0);
        port_ = ntohs(address.sin_port);
        thread_ = std::jthread([this] {
            while (!stop_.load()) {
                pollfd ready{fd_, POLLIN, 0};
                if (poll(&ready, 1, 20) <= 0)
                    continue;
                const int client = accept(fd_, nullptr, nullptr);
                if (client >= 0)
                    close(client);
            }
        });
    }
    ~SilentListener() {
        stop_.store(true);
        thread_.join();
        close(fd_);
    }
    SilentListener(const SilentListener&) = delete;
    SilentListener& operator=(const SilentListener&) = delete;

    uint16_t port() const noexcept {
        return port_;
    }
};

MACHA_FAST_TEST("hydration_catalogue", test_a_torznab_answer_lists_its_items_in_provider_order) {
    // Proves each item of a feed becomes one result, in the order the feed
    // lists them, named for its provider and carrying the magnet from its
    // torznab:attr with the attribute's "&amp;" decoded (the dn survives). The
    // channel's own title is no item; an item with no title, or nothing to
    // download, is left out. References are the manager's, not the provider's.
    auto http = std::make_unique<FakeHttpClient>();
    http->add("t=search", 200, "application/rss+xml",
              torznab_feed(torznab_magnet_item("Zebra 2001", 'a') +
                           "<item><title>No Download</title><guid>1</guid></item>"
                           "<item><torznab:attr name=\"magneturl\" value=\"magnet:?xt=urn:btih:" +
                           std::string(40, 'f') + "\"/></item>" +
                           torznab_magnet_item("Apple 1999", 'b') +
                           torznab_magnet_item("Mango 2010", 'c')));
    TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                   std::move(http));
    CHECK(provider.name() == "prowlarr");

    const auto results = provider.search("fruit");
    REQUIRE(results.size() == 3);
    CHECK(results[0].title == "Zebra 2001");
    CHECK(results[1].title == "Apple 1999");
    CHECK(results[2].title == "Mango 2010");
    const std::array<char, 3> hashes{'a', 'b', 'c'};
    for (size_t i = 0; i < results.size(); ++i) {
        CHECK(results[i].provider == "prowlarr");
        CHECK(results[i].magnet_uri == torznab_magnet(hashes[i]));
        CHECK(results[i].magnet_uri->find("dn=item") != std::string::npos);
        CHECK(!results[i].torrent_url);
        CHECK(results[i].acquisition_ref.empty());
    }
}

MACHA_FAST_TEST("hydration_catalogue", test_torznab_entities_and_cdata_in_a_title_are_decoded) {
    // Proves the five XML entities in a title read as their characters, a CDATA
    // title is taken without its markers, and control characters are dropped.
    auto http = std::make_unique<FakeHttpClient>();
    http->add("t=search", 200, "application/rss+xml",
              torznab_feed("<item><title>Tom &amp; Jerry &lt;1940&gt; &quot;Cat&quot; "
                           "&apos;n&apos; Mouse</title><link>magnet:?xt=urn:btih:" +
                           std::string(40, '1') +
                           "</link></item>"
                           "<item><title><![CDATA[Fast & Furious <Extended>]]></title>"
                           "<link>magnet:?xt=urn:btih:" +
                           std::string(40, '2') +
                           "</link></item>"
                           "<item><title>Bell\x07 Title\x01</title><link>magnet:?xt=urn:btih:" +
                           std::string(40, '3') + "</link></item>"));
    TorznabSearchProvider provider(torznab_provider("jackett", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto results = provider.search("tom");
    REQUIRE(results.size() == 3);
    CHECK(results[0].title == "Tom & Jerry <1940> \"Cat\" 'n' Mouse");
    CHECK(results[1].title == "Fast & Furious <Extended>");
    CHECK(results[2].title == "Bell Title");
}

MACHA_FAST_TEST("hydration_catalogue", test_an_escaped_entity_in_a_torznab_title_is_decoded_once) {
    // Proves decoding is a single pass: "&amp;lt;" in a title is the text
    // "&lt;", never "<"; and a CDATA section's text is taken as written, so
    // its "&amp;" stays "&amp;".
    auto http = std::make_unique<FakeHttpClient>();
    http->add("t=search", 200, "application/rss+xml",
              torznab_feed("<item><title>Escaped &amp;lt;tag&amp;gt; Title</title>"
                           "<link>magnet:?xt=urn:btih:" +
                           std::string(40, '1') +
                           "</link></item>"
                           "<item><title><![CDATA[R&amp;D Documentary]]></title>"
                           "<link>magnet:?xt=urn:btih:" +
                           std::string(40, '2') + "</link></item>"));
    TorznabSearchProvider provider(torznab_provider("jackett", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto results = provider.search("escaped");
    REQUIRE(results.size() == 2);
    CHECK(results[0].title == "Escaped &lt;tag&gt; Title");
    CHECK(results[1].title == "R&amp;D Documentary");
}

MACHA_FAST_TEST("hydration_catalogue", test_torznab_attributes_give_size_seeders_and_peers) {
    // Proves an item's size, seeders and peers come from its torznab:attr
    // elements, quoted either way; a <size> element is preferred to the
    // attribute and a non-numeric one falls back to it; a value that is not a
    // number is "not said", never zero; and pubDate is kept as written.
    auto http = std::make_unique<FakeHttpClient>();
    http->add(
        "t=search", 200, "application/rss+xml",
        torznab_feed(
            "<item><title>Both Sizes</title><pubDate>Mon, 01 Sep 2026 12:00:00 +0000</pubDate>"
            "<size>1000</size><link>magnet:?xt=urn:btih:" +
            std::string(40, '1') +
            "</link><torznab:attr name=\"size\" value=\"2000\"/>"
            "<torznab:attr name=\"seeders\" value=\"12\"/>"
            "<torznab:attr name=\"peers\" value=\"3\"/>"
            "<torznab:attr name=\"infohash\" value=\"" +
            std::string(40, '1') +
            "\"/></item>"
            "<item><title>Attribute Size</title><link>magnet:?xt=urn:btih:" +
            std::string(40, '2') +
            "</link><torznab:attr name='size' value='8589934592'/>"
            "<torznab:attr name='seeders' value='many'/></item>"
            "<item><title>Unreadable Element</title><size>big</size>"
            "<link>magnet:?xt=urn:btih:" +
            std::string(40, '3') + "</link><torznab:attr name=\"size\" value=\"42\"/></item>"));
    TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto results = provider.search("size");
    REQUIRE(results.size() == 3);

    CHECK(results[0].size_bytes == uint64_t{1000});
    CHECK(results[0].seeders == uint64_t{12});
    CHECK(results[0].leechers == uint64_t{3});
    CHECK(results[0].published == "Mon, 01 Sep 2026 12:00:00 +0000");

    CHECK(results[1].size_bytes == uint64_t{8589934592});
    CHECK(!results[1].seeders);
    CHECK(!results[1].leechers);
    CHECK(results[1].published.empty());

    CHECK(results[2].size_bytes == uint64_t{42});
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torznab_download_link_is_kept_only_on_the_providers_own_origin) {
    // Proves a .torrent link is made absolute on the provider's origin when
    // relative, kept when it is on that origin, and refused when it names any
    // other host or scheme; an enclosure is the fallback for a refused link; a
    // magnet link is sanitised (its file: tracker dropped); and a magneturl
    // attribute wins over the link.
    auto http = std::make_unique<FakeHttpClient>();
    http->add(
        "t=search", 200, "application/rss+xml",
        torznab_feed("<item><title>Relative</title><link>/dl/one.torrent?file=One</link></item>"
                     "<item><title>Same Origin</title>"
                     "<link>http://indexer.example.net/dl/two.torrent</link></item>"
                     "<item><title>Foreign</title>"
                     "<link>http://elsewhere.example.net/dl/three.torrent</link></item>"
                     "<item><title>Enclosure</title><link>http://elsewhere.example.net/page</link>"
                     "<enclosure url=\"/dl/four.torrent\" length=\"1\" "
                     "type=\"application/x-bittorrent\"/></item>"
                     "<item><title>Magnet Link</title><link>magnet:?xt=urn:btih:" +
                     std::string(40, '5') + "&amp;tr=file%3A%2F%2F%2Fetc%2Fpasswd</link></item>" +
                     "<item><title>Attribute Wins</title><link>/dl/six.torrent</link>"
                     "<torznab:attr name=\"magneturl\" value=\"magnet:?xt=urn:btih:" +
                     std::string(40, '6') +
                     "\"/></item>"
                     "<item><title>Wrong Scheme</title>"
                     "<link>ftp://indexer.example.net/seven.torrent</link></item>"));
    TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto results = provider.search("links");
    REQUIRE(results.size() == 5);

    CHECK(results[0].title == "Relative");
    CHECK(results[0].torrent_url == "http://indexer.example.net/dl/one.torrent?file=One");
    CHECK(!results[0].magnet_uri);
    CHECK(results[1].title == "Same Origin");
    CHECK(results[1].torrent_url == "http://indexer.example.net/dl/two.torrent");
    CHECK(results[2].title == "Enclosure");
    CHECK(results[2].torrent_url == "http://indexer.example.net/dl/four.torrent");
    CHECK(results[3].title == "Magnet Link");
    CHECK(results[3].magnet_uri ==
          sanitize_magnet_uri("magnet:?xt=urn:btih:" + std::string(40, '5')));
    CHECK(!results[3].torrent_url);
    CHECK(results[4].title == "Attribute Wins");
    CHECK(results[4].magnet_uri ==
          sanitize_magnet_uri("magnet:?xt=urn:btih:" + std::string(40, '6')));
    CHECK(!results[4].torrent_url);
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torznab_request_carries_the_query_the_limit_and_the_key_from_its_file) {
    // Proves the search URL is the provider's URL (joined with "&" after its
    // own query, "?" otherwise) plus t=search, the URL-encoded query, the
    // provider's max_results as limit, and the API key read from its file with
    // surrounding whitespace trimmed; max_results also caps the results kept;
    // without a key file no apikey is sent; and an empty query asks nothing.
    TempDir dir;
    auto keyed = torznab_provider("keyed", "http://indexer.example.net/api?cat=2000");
    keyed.max_results = 2;
    keyed.api_key_file = write_token(dir.path() / "torznab.key", "  s3cr3t key  ");
    auto keyed_http = std::make_unique<FakeHttpClient>();
    auto* keyed_requests = keyed_http.get();
    keyed_http->add("t=search", 200, "application/rss+xml",
                    torznab_feed(torznab_magnet_item("One", 'a') + torznab_magnet_item("Two", 'b') +
                                 torznab_magnet_item("Three", 'c')));
    TorznabSearchProvider keyed_provider(keyed, std::move(keyed_http));

    const auto results = keyed_provider.search("Some Film & Co");
    REQUIRE(results.size() == 2);
    CHECK(results[0].title == "One");
    CHECK(results[1].title == "Two");
    CHECK(keyed_requests->requests() == 1);
    CHECK(keyed_requests->requests_containing(
              "http://indexer.example.net/api?cat=2000&t=search&q=Some%20Film%20%26%20Co"
              "&limit=2&apikey=s3cr3t%20key") == 1);

    CHECK(keyed_provider.search("").empty());
    CHECK(keyed_requests->requests() == 1);

    auto open_http = std::make_unique<FakeHttpClient>();
    auto* open_requests = open_http.get();
    open_http->add("t=search", 200, "application/rss+xml", torznab_feed(""));
    TorznabSearchProvider open_provider(torznab_provider("open", "http://indexer.example.net/api"),
                                        std::move(open_http));
    CHECK(open_provider.search("film").empty());
    CHECK(open_requests->requests_containing(
              "http://indexer.example.net/api?t=search&q=film&limit=100") == 1);
    CHECK(open_requests->requests_containing("apikey") == 0);
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torznab_item_naming_only_its_info_hash_gets_a_magnet) {
    // Proves an item with no magnet, link or enclosure but an infohash attribute is
    // reached through a magnet built from the hash (hex or base32), named by its title;
    // a hash that is not one is dropped with the item.
    auto http = std::make_unique<FakeHttpClient>();
    http->add("t=search", 200, "application/rss+xml",
              torznab_feed("<item><title>Hex Only</title><torznab:attr name=\"infohash\" value=\"" +
                           std::string(40, 'a') +
                           "\"/></item>"
                           "<item><title>Base32 Only</title><torznab:attr name=\"infohash\" "
                           "value=\"" +
                           std::string(32, 'B') +
                           "\"/></item>"
                           "<item><title>Bad Hash</title><torznab:attr name=\"infohash\" "
                           "value=\"not-a-hash\"/></item>"));
    TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto results = provider.search("hash");
    REQUIRE(results.size() == 2);
    REQUIRE(results[0].magnet_uri.has_value());
    CHECK(results[0].magnet_uri->find(std::string(40, 'a')) != std::string::npos);
    CHECK(results[0].magnet_uri->find("dn=Hex") != std::string::npos);
    REQUIRE(results[1].magnet_uri.has_value());
    CHECK(results[1].magnet_uri->find(std::string(32, 'B')) != std::string::npos);
    CHECK(!results[0].torrent_url.has_value());
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torznab_key_file_that_cannot_be_read_refuses_the_provider) {
    // Proves a configured API key file that cannot be read refuses the
    // provider with an error naming the file, rather than searching without
    // the key.
    TempDir dir;
    auto config = torznab_provider("keyed", std::string(kTorznabUrl));
    config.api_key_file = dir.path() / "missing.key";
    std::string error;
    try {
        TorznabSearchProvider provider(config, std::make_unique<FakeHttpClient>());
    } catch (const std::runtime_error& e) {
        error = e.what();
    }
    CHECK(error.find("API key file") != std::string::npos);
    CHECK(error.find("missing.key") != std::string::npos);

    // The node still starts: the manager keeps the provider, and every search names
    // why it gave nothing.
    TorrentConfig torrents;
    torrents.search_providers.push_back(config);
    TorrentSearchManager manager(torrents);
    CHECK(manager.enabled());
    const auto response = manager.search("film");
    CHECK(response.results.empty());
    REQUIRE(response.errors.contains("keyed"));
    CHECK(response.errors.at("keyed").find("missing.key") != std::string::npos);
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_torznab_failure_status_or_html_page_is_the_providers_error) {
    // Proves a non-2xx answer fails the search naming the status, and a page
    // of HTML where a feed should be (a login or error page) fails it as HTML.
    auto http = std::make_unique<FakeHttpClient>();
    http->add("/broken", 502, "text/plain", "bad gateway");
    TorznabSearchProvider broken(torznab_provider("broken", "http://indexer.example.net/broken"),
                                 std::move(http));
    CHECK(torznab_search_error(broken, "film") == "Torznab returned HTTP 502");

    for (const auto* path : {"/doctype", "/bare", "/upper"}) {
        auto pages = std::make_unique<FakeHttpClient>();
        pages->add("/doctype", 200, "text/html", "<!DOCTYPE html><html><body>Login</body></html>");
        pages->add("/bare", 200, "text/html", "\n  <html><body>Error</body></html>");
        pages->add("/upper", 200, "text/html", "<HTML><BODY>Error</BODY></HTML>");
        TorznabSearchProvider page(
            torznab_provider("page", "http://indexer.example.net" + std::string(path)),
            std::move(pages));
        CHECK(torznab_search_error(page, "film") ==
              "Torznab provider returned HTML instead of XML");
    }
}

MACHA_FAST_TEST("hydration_catalogue", test_a_torznab_error_document_is_the_providers_error) {
    // Proves an indexer's <error> answer, sent with HTTP 200 as Torznab
    // indexers send a refused API key, fails the search with the indexer's
    // description instead of passing for a search that found nothing.
    auto http = std::make_unique<FakeHttpClient>();
    http->add("t=search", 200, "application/xml",
              "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
              "<error code=\"100\" description=\"Invalid API Key\"/>");
    TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                   std::move(http));
    const auto error = torznab_search_error(provider, "film");
    CHECK(!error.empty());
    CHECK(error.find("Invalid API Key") != std::string::npos);
}

MACHA_FAST_TEST("hydration_catalogue",
                test_a_truncated_or_foreign_torznab_answer_keeps_whole_items_and_never_crashes) {
    // Proves malformed answers are read without a crash or an out-of-range
    // read: a feed cut off inside an item keeps the whole items before it; an
    // unclosed "<item" tag, a JSON body and an empty body list nothing.
    const auto whole = torznab_feed(torznab_magnet_item("Whole", 'a'));
    const std::array<std::pair<std::string, size_t>, 5> answers{{
        {whole.substr(0, whole.find("</channel>")) +
             "<item><title>Cut off</title><link>magnet:?xt=urn:btih:",
         1},
        {"<rss><channel><item", 0},
        {"<rss><channel><item><title>No end", 0},
        {R"({"error":"not a feed"})", 0},
        {"", 0},
    }};
    for (const auto& [body, expected] : answers) {
        auto http = std::make_unique<FakeHttpClient>();
        http->add("t=search", 200, "application/rss+xml", body);
        TorznabSearchProvider provider(torznab_provider("prowlarr", std::string(kTorznabUrl)),
                                       std::move(http));
        const auto results = provider.search("film");
        CHECK(results.size() == expected);
        if (expected == 1)
            CHECK(results.front().title == "Whole");
    }
}

MACHA_TEST("hydration_catalogue",
           test_a_search_asks_every_enabled_provider_and_keeps_their_order_and_failures) {
    // Proves TorrentSearchManager::search, over real HTTP to a loopback
    // indexer, asks each enabled provider once with the query, lists results
    // in configured provider order, reports a failed provider by name without
    // failing the search, never asks a disabled one, and gives each result a
    // distinct reference that resolve turns back into its magnet or its
    // absolute .torrent URL, as often as asked.
    LoopbackIndexer indexer;
    indexer.answer("/first", 200, "application/rss+xml",
                   torznab_feed(torznab_magnet_item("First One", 'a') +
                                "<item><title>First Two</title>"
                                "<link>/dl/second.torrent</link></item>"));
    indexer.answer("/broken", 502, "text/plain", "bad gateway");
    indexer.answer("/disabled", 200, "application/rss+xml",
                   torznab_feed(torznab_magnet_item("Never Asked", 'd')));
    indexer.answer("/last", 200, "application/rss+xml",
                   torznab_feed(torznab_magnet_item("Last One", 'c')));

    TorrentConfig config;
    config.search_providers.push_back(torznab_provider("first", indexer.url("/first")));
    config.search_providers.push_back(torznab_provider("broken", indexer.url("/broken")));
    auto disabled = torznab_provider("disabled", indexer.url("/disabled"));
    disabled.enabled = false;
    config.search_providers.push_back(disabled);
    config.search_providers.push_back(torznab_provider("last", indexer.url("/last")));
    TorrentSearchManager search(config);
    CHECK(search.enabled());

    const auto response = search.search("some film");
    REQUIRE(response.results.size() == 3);
    CHECK(response.results[0].title == "First One");
    CHECK(response.results[0].provider == "first");
    CHECK(response.results[1].title == "First Two");
    CHECK(response.results[1].provider == "first");
    CHECK(response.results[2].title == "Last One");
    CHECK(response.results[2].provider == "last");
    REQUIRE(response.errors.size() == 1);
    CHECK(response.errors.at("broken") == "Torznab returned HTTP 502");

    for (const auto* path : {"/first", "/broken", "/last"}) {
        const auto asked = indexer.queries(path);
        REQUIRE(asked.size() == 1);
        CHECK(asked.front().at("t") == "search");
        CHECK(asked.front().at("q") == "some film");
    }
    CHECK(indexer.queries("/disabled").empty());

    std::set<std::string> refs;
    for (const auto& result : response.results) {
        CHECK(!result.acquisition_ref.empty());
        refs.insert(result.acquisition_ref);
    }
    CHECK(refs.size() == 3);
    CHECK(search.resolve(response.results[0].acquisition_ref) == torznab_magnet('a'));
    CHECK(search.resolve(response.results[1].acquisition_ref) == indexer.url("/dl/second.torrent"));
    CHECK(search.resolve(response.results[2].acquisition_ref) == torznab_magnet('c'));
    CHECK(search.resolve(response.results[0].acquisition_ref) == torznab_magnet('a'));
}

MACHA_TEST("hydration_catalogue",
           test_a_provider_that_refuses_the_connection_or_sends_nothing_is_a_provider_error) {
    // Proves a provider whose port refuses the connection, and one that
    // accepts and closes without answering, are each reported as that
    // provider's HTTP failure, while a working provider beside them still
    // answers; with no provider at all a search is empty and not enabled.
    const auto refused_port = free_port(); // probed free: nothing listens there
    SilentListener silent;
    LoopbackIndexer indexer;
    indexer.answer("/ok", 200, "application/rss+xml",
                   torznab_feed(torznab_magnet_item("Still Here", 'a')));

    TorrentConfig config;
    config.search_providers.push_back(
        torznab_provider("refused", "http://127.0.0.1:" + std::to_string(refused_port) + "/api"));
    config.search_providers.push_back(
        torznab_provider("silent", "http://127.0.0.1:" + std::to_string(silent.port()) + "/api"));
    config.search_providers.push_back(torznab_provider("working", indexer.url("/ok")));
    TorrentSearchManager search(config);

    const auto response = search.search("film");
    REQUIRE(response.results.size() == 1);
    CHECK(response.results.front().title == "Still Here");
    CHECK(response.results.front().provider == "working");
    REQUIRE(response.errors.size() == 2);
    CHECK(response.errors.at("refused").starts_with("HTTP GET failed: "));
    CHECK(response.errors.at("silent").starts_with("HTTP GET failed: "));

    TorrentSearchManager none(TorrentConfig{});
    CHECK(!none.enabled());
    const auto empty = none.search("film");
    CHECK(empty.results.empty());
    CHECK(empty.errors.empty());
}

MACHA_TEST("hydration_catalogue",
           test_search_references_are_bounded_and_unknown_ones_resolve_to_nothing) {
    // Proves resolve answers nothing for an empty or never-issued reference,
    // and that the references held are bounded without handing out a dead one:
    // five providers of 1000 results each give the first 4096, every one of
    // which resolves; a second search retires the first's references, not its own.
    std::string items;
    for (int i = 0; i < 1000; ++i)
        items += "<item><title>Item " + std::to_string(i) + "</title><link>/dl/" +
                 std::to_string(i) + ".torrent</link></item>";
    LoopbackIndexer indexer;
    indexer.answer("/many", 200, "application/rss+xml", torznab_feed(items));

    TorrentConfig config;
    for (int i = 0; i < 5; ++i) {
        auto provider = torznab_provider("many-" + std::to_string(i), indexer.url("/many"));
        provider.max_results = 1000;
        config.search_providers.push_back(provider);
    }
    TorrentSearchManager search(config);
    CHECK(!search.resolve(""));
    CHECK(!search.resolve("0123456789abcdef0123456789abcdef"));

    const auto response = search.search("many");
    CHECK(response.errors.empty());
    REQUIRE(response.results.size() == 4096);
    for (const auto& result : response.results)
        CHECK(search.resolve(result.acquisition_ref).has_value());

    std::this_thread::sleep_for(2ms);
    const auto again = search.search("many");
    REQUIRE(again.results.size() == 4096);
    for (const auto& result : again.results)
        CHECK(search.resolve(result.acquisition_ref).has_value());
    CHECK(!search.resolve(response.results.front().acquisition_ref));
}

MACHA_TEST("hydration_catalogue",
           test_the_search_route_hides_download_links_and_an_add_takes_a_result_by_reference) {
    // Proves GET /api/v1/torrents/search answers each result's documented
    // fields (null where the indexer said nothing) and each failed provider's
    // message, never the magnet or .torrent URL behind a result; and that a
    // POST of an acquisition_ref resolves it: a magnet result is taken as a
    // cluster request, a .torrent result with no node to read it is refused
    // as add_failed, and an unknown reference is 404 not_found.
    const std::string hash = "1234567890123456789012345678901234567890";
    LoopbackIndexer indexer;
    indexer.answer("/feed", 200, "application/rss+xml",
                   torznab_feed("<item><title>Magnet Result</title>"
                                "<pubDate>Mon, 01 Sep 2026 12:00:00 +0000</pubDate>"
                                "<size>4096</size>"
                                "<torznab:attr name=\"seeders\" value=\"7\"/>"
                                "<torznab:attr name=\"peers\" value=\"2\"/>"
                                "<torznab:attr name=\"magneturl\" value=\"magnet:?xt=urn:btih:" +
                                hash +
                                "&amp;dn=Found\"/></item>"
                                "<item><title>Torrent Result</title>"
                                "<link>/dl/result.torrent</link></item>"));
    indexer.answer("/down", 503, "text/plain", "maintenance");

    TestNode fixture("torrent-search");
    fixture.prepare();
    fixture.start();
    CatalogueHintQueue hints(fixture.config().state_path / "catalogue-hints");
    IngestConfig ingest_config;
    ingest_config.enabled = true;
    ingest_config.staging_path = fixture.path() / "staging";
    IngestManager ingest(fixture.node(), fixture.filesystem(), hints, ingest_config);
    TorrentConfig torrent_config;
    torrent_config.search_providers.push_back(torznab_provider("indexer", indexer.url("/feed")));
    torrent_config.search_providers.push_back(torznab_provider("down", indexer.url("/down")));
    TorrentSearchManager search(torrent_config);
    SubsystemRegistry registry;
    ClusterJobView cluster_jobs(fixture.node(), ingest, registry);
    TorrentCoordinator coordinator(fixture.node(), fixture.metadata(), registry, cluster_jobs,
                                   fixture.config().state_path);
    AcquisitionApi acquisition(ingest, registry, search, cluster_jobs, coordinator);

    auto request = api_request("GET", "/api/v1/torrents/search");
    request.query["q"] = "result";
    const auto found = acquisition.handle(request);
    REQUIRE(found.status == 200);
    const std::string text(found.body.begin(), found.body.end());
    CHECK(text.find("urn:btih") == std::string::npos);
    CHECK(text.find("/dl/result.torrent") == std::string::npos);
    const auto body = api_body(found);
    const auto& results = body.find("results")->asArray();
    REQUIRE(results.size() == 2);

    const auto& magnet = results[0];
    CHECK(magnet.find("provider")->asString() == "indexer");
    CHECK(magnet.find("title")->asString() == "Magnet Result");
    CHECK(magnet.find("size_bytes")->asUInt64() == 4096);
    CHECK(magnet.find("seeders")->asUInt64() == 7);
    CHECK(magnet.find("leechers")->asUInt64() == 2);
    CHECK(magnet.find("published")->asString() == "Mon, 01 Sep 2026 12:00:00 +0000");
    CHECK(magnet.find("magnet_uri") == nullptr);
    CHECK(magnet.find("torrent_url") == nullptr);

    const auto& torrent = results[1];
    CHECK(torrent.find("title")->asString() == "Torrent Result");
    CHECK(torrent.find("size_bytes")->isNull());
    CHECK(torrent.find("seeders")->isNull());
    CHECK(torrent.find("leechers")->isNull());
    CHECK(torrent.find("published")->isNull());

    const auto* provider_errors = body.find("provider_errors");
    REQUIRE(provider_errors != nullptr);
    REQUIRE(provider_errors->find("down") != nullptr);
    CHECK(provider_errors->find("down")->asString() == "Torznab returned HTTP 503");
    CHECK(provider_errors->find("indexer") == nullptr);

    const auto add = [&](std::string_view ref) {
        const auto json = R"({"acquisition_ref":")" + std::string(ref) + R"("})";
        return acquisition.handle(
            api_request("POST", "/api/v1/torrents/jobs", Bytes(json.begin(), json.end())));
    };
    const auto taken = add(magnet.find("acquisition_ref")->asString());
    REQUIRE(taken.status == 202);
    CHECK(api_body(taken).find("info_hash")->asString() == hash);
    CHECK(api_body(taken).find("job")->find("phase")->asString() == "awaiting_node");

    const auto unreadable = add(torrent.find("acquisition_ref")->asString());
    CHECK(unreadable.status == 409);
    CHECK(api_body(unreadable).find("error")->find("code")->asString() == "placement_failed");
    CHECK(api_body(unreadable).find("error")->find("reason")->asString() == "add_failed");

    const auto unknown = add("0123456789abcdef0123456789abcdef");
    CHECK(unknown.status == 404);
    CHECK(api_body(unknown).find("error")->find("code")->asString() == "not_found");
}

} // namespace
