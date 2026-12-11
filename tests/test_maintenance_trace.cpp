// SPDX-License-Identifier: GPL-3.0-or-later
//
// Decision traces of the maintenance pass. A fixture drives one node through a
// scripted history on a manual clock and records gate verdicts and every
// action; the trace must match tests/fixtures/maintenance-traces/, so any
// change to a gate, an order or a release fails here.
// MACHA_WRITE_TRACE_FIXTURES=1 rewrites the files instead of comparing.
#include "service/maintenance_clock.hpp"
#include "test_backend_support.hpp"

#include <fstream>
#include <regex>
#include <set>
#include <sstream>

using namespace macha;
using namespace std::chrono_literals;
using namespace macha::test_support;

namespace {

// Ids differ on every run, so each distinct object (64 hex) or node (32 hex)
// id becomes #1, #2, ... in order of first appearance.
std::vector<std::string> normalise(const std::vector<std::string>& lines) {
    static const std::regex id("[0-9a-f]{64}|[0-9a-f]{32}");
    std::map<std::string, std::string> names;
    std::vector<std::string> out;
    for (const auto& line : lines) {
        std::string result;
        auto rest = line.cbegin();
        for (std::sregex_iterator it(line.begin(), line.end(), id), end; it != end; ++it) {
            result.append(rest, line.cbegin() + it->position());
            auto [named, inserted] =
                names.try_emplace(it->str(), "#" + std::to_string(names.size() + 1));
            result += named->second;
            rest = line.cbegin() + it->position() + it->length();
        }
        result.append(rest, line.cend());
        out.push_back(std::move(result));
    }
    return out;
}

// A gate's node-state inputs, without the scheduling ones (open/shut, due,
// rebuilt, share, quiescent), which depend on how many passes ran.
std::string node_conditions(std::string_view detail) {
    std::istringstream words{std::string(detail)};
    std::string kept;
    for (std::string word; words >> word;) {
        if (word == "open" || word == "shut" || word.starts_with("due=") ||
            word.starts_with("rebuilt=") || word.starts_with("share=") ||
            word.starts_with("quiescent="))
            continue;
        kept += (kept.empty() ? "" : " ") + word;
    }
    return kept;
}

// Per step: the outcome (store and claim counts, named objects), the actions
// since the previous step grouped by kind, then the settled state: each gate's
// verdict and the inventory and release horizon last built. How many passes
// ran between steps depends on when asynchronous events land, so only actions
// and settled verdicts are compared.
class TraceLog {
    std::mutex mutex_;
    std::set<std::string, std::less<>> ignored_;
    std::vector<std::string> lines_;
    std::vector<std::string> actions_;
    std::map<std::string, std::string, std::less<>> gates_;
    std::map<std::string, std::string, std::less<>> verdicts_;
    bool compare_verdicts_ = true;

  public:
    // Gate verdicts are compared only where the fixture controls when a gate
    // falls due; a reason at the call site.
    void skip_verdicts() {
        std::lock_guard lock(mutex_);
        compare_verdicts_ = false;
    }
    // A kind the fixture does not compare, with its reason at the call site.
    void ignore(std::string kind) {
        std::lock_guard lock(mutex_);
        ignored_.insert(std::move(kind));
    }
    void add(std::string_view kind, std::string_view detail) {
        std::lock_guard lock(mutex_);
        if (ignored_.contains(kind))
            return;
        // Gates and the two derived views are state: the last value before a
        // step is the settled one. Repair's gate is scheduling only; what
        // repair did is in the actions.
        if (kind == "gate.repair")
            return;
        if (kind.starts_with("gate.")) {
            // Per gate: the node conditions it last saw, and its verdict on
            // the last pass where it was due and its inventory not rebuilt in
            // that pass ("not yet" until such a pass).
            const bool decided = detail.find("due=1") != std::string_view::npos &&
                                 detail.find("rebuilt=1") == std::string_view::npos;
            auto& verdict = verdicts_[std::string(kind)];
            if (decided)
                verdict = std::string(detail.substr(0, 4)) + " when " + node_conditions(detail);
            else if (verdict.empty())
                verdict = "not yet decided";
            gates_[std::string(kind)] = compare_verdicts_
                                            ? node_conditions(detail) + "; decided " + verdict
                                            : node_conditions(detail);
            return;
        }
        // Stopping for credit is pacing on real CPU load, so timing; what was
        // restored, and in what order, is compared.
        else if (kind == "claim-walk" && detail.ends_with("waiting-for-credit"))
            return;
        else if (kind == "inventory" || kind == "release-horizon")
            gates_[std::string(kind)] = std::string(detail);
        else
            actions_.push_back(std::string(kind) + ": " + std::string(detail));
    }
    void step(std::string_view name, const std::vector<std::string>& state) {
        std::lock_guard lock(mutex_);
        lines_.push_back("step: " + std::string(name));
        for (const auto& line : state)
            lines_.push_back("  " + line);
        // Order within a kind is decision order; across kinds it is timing. An
        // action repeated by later passes is kept once, where first taken.
        std::stable_sort(actions_.begin(), actions_.end(), [](const auto& a, const auto& b) {
            return a.substr(0, a.find(':')) < b.substr(0, b.find(':'));
        });
        std::set<std::string> seen;
        std::erase_if(actions_,
                      [&](const std::string& action) { return !seen.insert(action).second; });
        for (auto& action : actions_)
            lines_.push_back("  " + std::move(action));
        actions_.clear();
        for (const auto& [gate, verdict] : gates_)
            lines_.push_back("  " + gate + " = " + verdict);
    }
    std::vector<std::string> lines() {
        std::lock_guard lock(mutex_);
        return lines_;
    }
};

// One isolated node whose maintenance pass runs on a manual clock and reports
// to a TraceLog; steps are marked ("step: ...") so a difference says where.
class TracedNode {
    TempDir temp_;
    ClusterKeys keys_;
    Config config_;
    std::shared_ptr<ManualMaintenanceClock> clock_ = std::make_shared<ManualMaintenanceClock>();
    TraceLog trace_;
    std::unique_ptr<Service> service_;
    Service::MaintenanceStageHook stage_hook_;
    std::function<void(std::string_view, std::string_view)> trace_hook_;
    std::vector<std::pair<std::string, ObjectId>> watched_;

    // Whether a CONTROL object is a namespace tree node. A node carries its
    // entries' times and authors, so how many nodes a tree has, and which a
    // later tree shares, differs from run to run: a trace counts the rest.
    static bool namespace_node(const std::optional<Bytes>& bytes) {
        static constexpr std::array<std::string_view, 4> magics{"MNL1", "MNB1", "MNX1", "MNY1"};
        if (!bytes || bytes->size() < 4)
            return false;
        const std::string_view head(reinterpret_cast<const char*>(bytes->data()), 4);
        return std::find(magics.begin(), magics.end(), head) != magics.end();
    }

    // Objects held and claimed per store and class (CONTROL without the
    // namespace tree), and for each named object whether it is held and
    // claimed.
    std::vector<std::string> state() {
        auto& store = service_->store_node();
        size_t control_claims = 0;
        for (const auto& id : store.claims().retained_ids(RetentionClass::control))
            if (!namespace_node(store.control().get(id)))
                ++control_claims;
        std::vector<std::string> lines{
            "state: data_objects=" + std::to_string(store.data().list().size()) + " data_claims=" +
            std::to_string(store.claims().retained_ids(RetentionClass::data).size()) +
            " control_claims=" + std::to_string(control_claims)};
        for (const auto& [name, id] : watched_)
            lines.push_back(
                "object " + name + ": held=" + (store.data().has(id) ? "1" : "0") +
                " claimed=" + (store.claims().retained(RetentionClass::data, id) ? "1" : "0"));
        return lines;
    }

  public:
    explicit TracedNode(std::string_view name) {
        const auto keyfile = temp_.path() / "cluster.key";
        write_key(keyfile);
        keys_ = load_cluster_keys(keyfile);
        configure(config_for(temp_.path() / std::string(name), keyfile, free_port(), {},
                             ConfigProfile::isolated));
    }
    // A node of a cluster the fixture builds itself.
    TracedNode(Config config, ClusterKeys keys) : keys_(keys) {
        configure(std::move(config));
    }
    // Settings for every node of a trace fixture, traced or not.
    static void apply_trace_settings(Config& config) {
        config.replication = 1;
        config.metadata_write_copies = 1;
        config.write_copies = 1;
        // On the manual clock; the fixture steps past it explicitly.
        config.maintenance.foreground_quiet = 50ms;
        config.maintenance.garbage_grace = 1h;
        config.maintenance.collect_garbage = true;
        config.maintenance.no_progress_backoff = 5min;
        // Traces compare decisions, not retry timing: a convergence retry
        // runs on its first trigger, as the steps expect.
        config.maintenance.convergence_settle = 0ms;
        config.maintenance.convergence_max_delay = 0ms;
        config.maintenance.scrub_fraction = 0.0;
    }

  private:
    void configure(Config config) {
        config_ = std::move(config);
        apply_trace_settings(config_);
    }

  public:
    ~TracedNode() {
        if (service_)
            service_->stop();
    }

    Config& config() {
        return config_;
    }
    // Called at each maintenance stage that names one; set before start().
    void stage_hook(Service::MaintenanceStageHook hook) {
        stage_hook_ = std::move(hook);
    }
    // Called with each trace line, on the maintenance thread; set before start().
    void trace_hook(std::function<void(std::string_view, std::string_view)> hook) {
        trace_hook_ = std::move(hook);
    }
    ManualMaintenanceClock& clock() {
        return *clock_;
    }
    Service& start() {
        // How many claims a pass releases counts superseded tree nodes too
        // (see namespace_node); what is left claimed is in the state.
        trace_.ignore("release.control");
        ServiceInstruments instruments;
        instruments.clock = clock_;
        instruments.trace = [this](std::string_view kind, std::string_view detail) {
            trace_.add(kind, detail);
            if (trace_hook_)
                trace_hook_(kind, detail);
        };
        service_ = std::make_unique<Service>(config_, keys_, test_durability_window,
                                             NodeRuntime::StartupStageHook{}, stage_hook_,
                                             Service::StartupStallHandler{}, instruments);
        service_->start();
        (void)service_->filesystem();
        // Whether a startup event precedes the first pass varies; past the
        // quiet window both histories agree, so recording starts there.
        advance(config_.maintenance.foreground_quiet * 2);
        step("started");
        return *service_;
    }
    Service& service() {
        return *service_;
    }
    void step(std::string_view name) {
        settle();
        trace_.step(name, state());
    }
    // Names the first extent of `path` in every later step's state.
    void watch(std::string name, const std::string& path) {
        const auto entry = service_->filesystem().getattr(path);
        REQUIRE(!entry.extents.empty());
        watched_.emplace_back(std::move(name), entry.extents.front().id);
    }
    void ignore(std::string kind) {
        trace_.ignore(std::move(kind));
    }
    void skip_verdicts() {
        trace_.skip_verdicts();
    }
    const std::filesystem::path& backend() const {
        return config_.storage_backends.front().path;
    }
    // Settling first lets every raised event reset its quiet window; stepping
    // past the window (idle_for runs on this clock) makes the next pass idle.
    // An inventory rebuild schedules a follow-up a quiet window later, and a
    // repair pass that spanned a change is followed by another an interval
    // later. A commit that lands ahead of the survey makes the push leave its
    // list and return to it, so two such passes can be owed; the final steps
    // make them all happen here, whichever way the commit raced the pass.
    void advance(Clock::duration by) {
        const auto quiet = config_.maintenance.foreground_quiet * 2;
        const auto follow_up = std::max<Clock::duration>(quiet, config_.maintenance.interval);
        settle();
        clock_->advance(quiet);
        settle();
        clock_->advance(by);
        settle();
        clock_->advance(follow_up);
        settle();
        clock_->advance(follow_up);
        settle();
    }

    // Moves the clock by `by` alone, with no quiet window or follow-up around it.
    void advance_exactly(Clock::duration by) {
        settle();
        clock_->advance(by);
        settle();
    }

    // Waits until the pass is parked in its wait with no wake-up for a
    // stretch of real time.
    void settle() {
        const auto deadline = Clock::now() + 20s;
        uint64_t seen = service_->maintenance_wakeups();
        int quiet = 0;
        while (Clock::now() < deadline && quiet < 5) {
            std::this_thread::sleep_for(20ms);
            // Parked, not finished: work deferred to a manual-clock deadline
            // waits for the fixture to move time.
            const auto wakeups = service_->maintenance_wakeups();
            const bool parked = std::string_view(service_->maintenance_stage()) == "wait";
            quiet = parked && wakeups == seen ? quiet + 1 : 0;
            seen = wakeups;
        }
        REQUIRE(quiet >= 5);
    }

    std::vector<std::string> trace() {
        return normalise(trace_.lines());
    }
};

std::filesystem::path fixture_path(std::string_view name) {
    return std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" /
           "maintenance-traces" / (std::string(name) + ".txt");
}

void check_against_fixture(std::string_view name, const std::vector<std::string>& trace) {
    const auto path = fixture_path(name);
    if (const char* write = std::getenv("MACHA_WRITE_TRACE_FIXTURES"); write && *write == '1') {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::trunc);
        for (const auto& line : trace)
            out << line << '\n';
        return;
    }
    std::ifstream in(path);
    REQUIRE(in.is_open());
    std::vector<std::string> expected;
    for (std::string line; std::getline(in, line);)
        expected.push_back(line);
    if (trace != expected) {
        std::cerr << "trace differs from " << path << "\n--- expected\n";
        for (const auto& line : expected)
            std::cerr << line << '\n';
        std::cerr << "--- actual\n";
        for (const auto& line : trace)
            std::cerr << line << '\n';
    }
    CHECK(trace == expected);
}

// The fixtures' clock: time moves only when advanced, steady and wall time
// together, and a wait ends on its predicate, stop, or a deadline reached by
// an advance, never by real time. A clock before the epoch reads wall_ms 0.
MACHA_FAST_TEST("maintenance_trace", test_manual_clock_moves_and_wakes_only_when_told) {
    struct BeforeEpoch final : MaintenanceClock {
        Clock::time_point now() const noexcept override {
            return {};
        }
        int64_t wall_ns() const noexcept override {
            return -5;
        }
        void wait_until(NodeEvents&, std::stop_token, Clock::time_point,
                        const std::function<bool()>&) override {}
    } before_epoch;
    CHECK(before_epoch.wall_ms() == 0);

    ManualMaintenanceClock clock(1ms);
    const auto steady = clock.now();
    const auto wall = clock.wall_ns();
    CHECK(wall > 0);
    std::this_thread::sleep_for(5ms);
    CHECK(clock.now() == steady);
    CHECK(clock.wall_ns() == wall);
    clock.advance(1500ms);
    CHECK(clock.now() == steady + 1500ms);
    CHECK(clock.wall_ns() == wall + 1'500'000'000);
    CHECK(clock.wall_ms() == static_cast<uint64_t>(wall + 1'500'000'000) / 1'000'000);

    NodeEvents events;
    std::stop_source stop;

    // Ready already: no wait at all.
    clock.wait_until(events, stop.get_token(), Clock::time_point::max(), [] { return true; });
    // A deadline already reached in this clock's time.
    clock.wait_until(events, stop.get_token(), clock.now(), [] { return false; });
    // Reached only when another thread advances the clock, never by real time.
    {
        std::atomic_bool advanced{};
        std::jthread advancer([&] {
            std::this_thread::sleep_for(20ms);
            advanced = true;
            clock.advance(1h);
        });
        clock.wait_until(events, stop.get_token(), clock.now() + 1h, [] { return false; });
        CHECK(advanced.load());
    }
    // An unbounded wait ends when the predicate becomes true and an event says so.
    {
        std::atomic_bool ready{};
        std::jthread setter([&] {
            std::this_thread::sleep_for(20ms);
            ready = true;
            events.notify(node_event::storage);
        });
        clock.wait_until(events, stop.get_token(), Clock::time_point::max(),
                         [&] { return ready.load(); });
        CHECK(ready.load());
    }
    // Or when stop is requested.
    {
        std::jthread stopper([&] {
            std::this_thread::sleep_for(20ms);
            stop.request_stop();
        });
        clock.wait_until(events, stop.get_token(), Clock::time_point::max(), [] { return false; });
        CHECK(stop.stop_requested());
    }
}

MACHA_FAST_TEST("maintenance_trace", test_system_clock_reads_and_waits_in_real_time) {
    SystemMaintenanceClock clock;
    const auto before = Clock::now();
    CHECK(clock.now() >= before);
    const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    CHECK(std::llabs(clock.wall_ns() - wall) < 1'000'000'000);
    NodeEvents events;
    std::stop_source stop;
    {
        const auto started = Clock::now();
        clock.wait_until(events, stop.get_token(), started + 20ms, [] { return false; });
        CHECK(Clock::now() - started >= 20ms);
    }
    {
        // Still waiting after 50 ms, ended only by stop: a timed wait to
        // time_point::max() can overflow and return at once on some libraries.
        std::atomic_bool returned{};
        std::jthread waiter([&] {
            clock.wait_until(events, stop.get_token(), Clock::time_point::max(),
                             [] { return false; });
            returned = true;
        });
        std::this_thread::sleep_for(50ms);
        CHECK(!returned.load());
        stop.request_stop();
        waiter.join();
        CHECK(returned.load());
    }
}

MACHA_FAST_TEST("maintenance_trace", test_normalise_names_ids_by_first_appearance) {
    const std::string a(64, 'a');
    const std::string b(64, 'b');
    const std::string node(32, 'c');
    CHECK(normalise({"x " + b + " " + a, a + "," + b + " y", "none", "to " + node + " " + a}) ==
          (std::vector<std::string>{"x #1 #2", "#2,#1 y", "none", "to #3 #2"}));
}

// A node that has only started: what the pass decides with nothing to do,
// through the quiet window and past the no-progress back-off.
MACHA_TEST("maintenance_trace", test_trace_quiet_node) {
    TracedNode node("trace-quiet");
    node.start();
    node.advance(100ms);
    node.step("quiet window passed");
    node.advance(10min);
    node.step("back-off passed");
    check_against_fixture("quiet-node", node.trace());
}

// A file deleted: its tombstone is protected for the whole garbage grace and
// erased once it has matured, measured on the maintenance clock.
MACHA_TEST("maintenance_trace", test_trace_tombstones_maturing) {
    TracedNode node("trace-tombstones");
    auto& service = node.start();
    auto& fs = service.filesystem();
    write_file(fs, "/kept.bin", pattern(64 * 1024, 1));
    write_file(fs, "/deleted.bin", pattern(64 * 1024, 2));
    node.watch("kept", "/kept.bin");
    node.watch("deleted", "/deleted.bin");
    node.advance(100ms);
    node.step("two files written");
    fs.unlink("/deleted.bin");
    node.advance(100ms);
    node.step("one deleted");
    node.advance(30min);
    // An unrelated event wakes the pass mid-grace, so the grace check in
    // collect_garbage, not the armed deadline, must keep the tombstone.
    write_file(fs, "/unrelated.bin", pattern(64 * 1024, 30));
    node.advance(100ms);
    node.step("half the grace, an unrelated write");
    node.advance(31min);
    node.step("grace passed");
    node.advance(100ms);
    node.step("the sweep after the erasure");
    check_against_fixture("tombstones-maturing", node.trace());
}

// A deleted file's content is written again under another name before its
// tombstone matures: the object is live again, so the tombstone is stale and
// is erased at once, not collected.
MACHA_TEST("maintenance_trace", test_trace_revived_tombstone) {
    TracedNode node("trace-revived");
    auto& service = node.start();
    auto& fs = service.filesystem();
    write_file(fs, "/first.bin", pattern(64 * 1024, 4));
    node.watch("first", "/first.bin");
    node.advance(100ms);
    node.step("file written");
    fs.unlink("/first.bin");
    node.advance(100ms);
    node.step("file deleted");
    write_file(fs, "/again.bin", pattern(64 * 1024, 4));
    node.watch("again", "/again.bin");
    node.advance(100ms);
    node.step("same content written again");
    node.advance(100ms);
    node.step("the pass after");
    check_against_fixture("revived-tombstone", node.trace());
}

// The DATA backend disappears (its mount is lost) and comes back.
MACHA_TEST("maintenance_trace", test_trace_backend_offline_and_back) {
    TracedNode node("trace-backend");
    auto& service = node.start();
    write_file(service.filesystem(), "/on-the-backend.bin", pattern(64 * 1024, 3));
    node.watch("file", "/on-the-backend.bin");
    node.advance(100ms);
    node.step("file written");
    auto away = node.backend();
    away += ".away";
    std::filesystem::rename(node.backend(), away);
    REQUIRE(wait_until([&] { return service.store_node().data().online_backends() == 0; }, 5s));
    node.advance(100ms);
    node.step("backend offline");
    node.advance(10min);
    node.step("offline past the back-off");
    std::filesystem::rename(away, node.backend());
    REQUIRE(wait_until([&] { return service.store_node().data().online_backends() == 1; }, 5s));
    node.advance(100ms);
    node.step("backend back");
    check_against_fixture("backend-offline", node.trace());
}

// Claimed objects vanish from the only node that held them (a disk losing
// files). The claim walk and the pull pass each visit in their own order, with
// no peer to fetch from; a change to either order changes this trace.
MACHA_TEST("maintenance_trace", test_trace_claimed_objects_lost) {
    TracedNode node("trace-lost");
    auto& service = node.start();
    auto& fs = service.filesystem();
    for (int index = 0; index < 3; ++index) {
        const auto path = "/lost-" + std::to_string(index) + ".bin";
        write_file(fs, path, pattern(64 * 1024, static_cast<uint8_t>(10 + index)));
        node.watch("lost-" + std::to_string(index), path);
    }
    node.advance(100ms);
    node.step("three files written");
    for (const auto& id : service.store_node().claims().retained_ids(RetentionClass::data))
        REQUIRE(service.store_node().data().remove(id));
    node.advance(10min);
    // Nothing is walked: repair waits for an event, and a lost file is not one.
    node.step("their objects lost");
    write_file(fs, "/unrelated.bin", pattern(64 * 1024, 20));
    node.advance(100ms);
    node.step("an unrelated file written");
    check_against_fixture("claimed-objects-lost", node.trace());
}

// A peer drops out of a two-node cluster: every known node is no longer
// reachable, so nothing destructive runs, and a tombstone made while it is
// away waits for it. Reachability is judged on real time (dead_after).
MACHA_TEST("maintenance_trace", test_trace_peer_unreachable_and_back) {
    TestCluster cluster(ConfigProfile::isolated);
    const auto port_a = free_port();
    const auto port_b = free_port();
    auto config_b = cluster.node_config("trace-peer-b", port_b, {{"127.0.0.1", port_a}});
    TracedNode::apply_trace_settings(config_b);
    TracedNode node(cluster.node_config("trace-peer-a", port_a), cluster.keys());
    // Both nodes own every object; which copies first is a race by design, so
    // repair is not compared here (test_trace_claimed_objects_lost covers it).
    node.config().replication = 2;
    config_b.replication = 2;
    // Write claims on both, not on whichever the barrier found first.
    node.config().write_copies = 2;
    config_b.write_copies = 2;
    node.ignore("repair");
    // Whether a GC-due pass falls while the peer is away depends on topology
    // event timing; node conditions and every action are still compared.
    node.skip_verdicts();
    auto peer = std::make_unique<Service>(config_b, cluster.keys(), test_durability_window);
    auto& service = node.start();
    peer->start();
    REQUIRE(wait_until(
        [&] {
            return service.node().membership().all_known_reachable() &&
                   service.node().membership().active().size() == 2;
        },
        10s));
    write_file(service.filesystem(), "/doomed.bin", pattern(64 * 1024, 4));
    node.watch("doomed", "/doomed.bin");
    node.advance(100ms);
    node.step("peer joined, file written");

    peer->stop();
    peer.reset();
    REQUIRE(wait_until([&] { return !service.node().membership().all_known_reachable(); }, 10s));
    service.filesystem().unlink("/doomed.bin");
    node.advance(100ms);
    node.step("peer gone, file deleted");
    node.advance(2h);
    node.step("peer gone past the grace");

    peer = std::make_unique<Service>(config_b, cluster.keys(), test_durability_window);
    peer->start();
    // Rejoining runs on real time and restarts GC's quiet window, so step only
    // once the cluster has settled. The rejoin's convergence retry is
    // debounced on the pass's clock, which this fixture moves.
    REQUIRE(wait_until([&] { return service.node().membership().all_known_reachable(); }, 10s));
    node.advance(100ms);
    REQUIRE(wait_until([&] { return service.metadata_manager().cluster_status().stable; }, 10s));
    node.settle();
    node.advance(100ms);
    node.step("peer back");
    node.advance(100ms);
    node.step("the pass after the peer returned");
    peer->stop();
    check_against_fixture("peer-unreachable", node.trace());
}

// DATA nothing refers to, held by a node whose grace is short: an object's age
// is also its file's own, which the manual clock does not move.
struct Unreferenced {
    static constexpr auto grace = 750ms;
    TracedNode& node;
    std::vector<ObjectId> ids;

    static void settings(Config& config) {
        config.maintenance.garbage_grace = grace;
        config.maintenance.no_progress_backoff = 500ms;
    }
    // Puts the objects, lets a sweep see them, and waits out their files' age.
    Unreferenced(TracedNode& traced, size_t count) : node(traced) {
        auto& service = node.service();
        for (size_t index = 0; index < count; ++index) {
            const auto bytes = pattern(64 * 1024, static_cast<uint8_t>(200 + index));
            ids.push_back(object_id(bytes));
            REQUIRE(service.store_node().data().put(ids.back(), bytes));
        }
        // A write wakes the pass, which sees them a quiet window later.
        write_file(service.filesystem(), "/wakes-the-pass.bin", pattern(64 * 1024, 199));
        for (int pass = 0; pass < 3; ++pass)
            quiet_window();
        for (size_t index = 0; index < count; ++index)
            REQUIRE(held(index));
        std::this_thread::sleep_for(grace * 2);
    }
    void quiet_window() {
        node.advance_exactly(node.config().maintenance.foreground_quiet * 2);
    }
    bool held(size_t index) const {
        return node.service().store_node().data().has(ids[index]);
    }
};

// A node that knows of a generation it has not accepted deletes nothing,
// however long the object has gone without a reference; once it has caught up
// the sweep takes it.
MACHA_TEST("maintenance_trace", test_a_node_that_is_behind_deletes_nothing) {
    TestCluster cluster(ConfigProfile::isolated);
    const auto port_a = free_port();
    const auto port_b = free_port();
    auto config_b = cluster.node_config("behind-b", port_b, {{"127.0.0.1", port_a}});
    TracedNode::apply_trace_settings(config_b);
    Unreferenced::settings(config_b);
    TracedNode node(cluster.node_config("behind-a", port_a), cluster.keys());
    Unreferenced::settings(node.config());
    // The peer announces a generation it does not hold, which a node gives up
    // once no node present has backed it for dead_after.
    node.config().dead_after = 10min;
    auto& service = node.start();
    Service peer(config_b, cluster.keys(), test_durability_window);
    peer.start();
    REQUIRE(wait_until(
        [&] {
            return service.node().membership().all_known_reachable() &&
                   service.node().membership().active().size() == 2;
        },
        10s));
    Unreferenced objects(node, 1);

    auto& server = service.metadata_server();
    constexpr uint64_t ahead = 3;
    peer.node().announce_metadata_generation(service.local_state().replica().generation() + ahead);
    REQUIRE(wait_until(
        [&] { return server.known_collection_generation() > server.collection_generation(); }, 5s));
    for (int pass = 0; pass < 5; ++pass) {
        node.advance_exactly(Unreferenced::grace * 2);
        objects.quiet_window();
    }
    CHECK(server.known_collection_generation() > server.collection_generation());
    CHECK(objects.held(0));

    for (uint64_t index = 0; index <= ahead; ++index)
        write_file(service.filesystem(), "/caught-up-" + std::to_string(index),
                   pattern(4096, static_cast<uint8_t>(index)));
    CHECK(wait_until(
        [&] {
            node.advance_exactly(Unreferenced::grace * 2);
            objects.quiet_window();
            return !objects.held(0);
        },
        20s));
    peer.stop();
}

// A viewer arriving while a repair step runs makes the step yield. The pass
// began with no viewer, so neither its busy wake nor the share's next turn is
// set, and the credit is past an extent: repair must still come back within an
// interval, not sleep until an unrelated event.
MACHA_TEST("maintenance_trace",
           test_repair_resumes_after_yielding_to_a_viewer_that_arrived_mid_step) {
    TestCluster cluster(ConfigProfile::isolated);
    const auto port_a = free_port();
    const auto port_b = free_port();
    auto config_b = cluster.node_config("yield-b", port_b, {{"127.0.0.1", port_a}});
    TracedNode::apply_trace_settings(config_b);
    config_b.replication = 2;
    // B never pulls: at a byte a second its credit never covers an extent, so
    // only A's push can deliver the copy.
    config_b.maintenance.max_bandwidth = 1;
    TracedNode node(cluster.node_config("yield-a", port_a), cluster.keys());
    node.config().replication = 2;
    std::atomic<bool> viewer_arrives{false};
    std::atomic<Service*> a{nullptr};
    node.stage_hook([&](std::string_view stage) {
        if (stage == "network-repair-begin" && viewer_arrives.load())
            if (auto* service = a.load()) {
                // Past repair's 25 ms slice, so the step yields to the viewer
                // whether or not one was present when the pass began.
                node.clock().advance(30ms);
                service->filesystem().note_foreground_activity(64 * 1024);
            }
    });
    auto& service = node.start();
    a.store(&service);
    // Written while A is alone, so no prompt copy is owed to B.
    write_file(service.filesystem(), "/yield.bin", pattern(64 * 1024, 7));
    const auto id = service.filesystem().getattr("/yield.bin").extents.front().id;
    node.advance(100ms);

    viewer_arrives = true;
    auto peer = std::make_unique<Service>(config_b, cluster.keys(), test_durability_window);
    peer->start();
    REQUIRE(wait_until(
        [&] {
            return service.node().membership().all_known_reachable() &&
                   service.node().membership().active().size() == 2;
        },
        10s));
    node.advance(100ms);
    REQUIRE(!peer->store_node().data().has(id));
    // A pass that begins with no viewer present and meets one in its step.
    node.advance_exactly(node.config().maintenance.foreground_quiet * 4);
    REQUIRE(!peer->store_node().data().has(id));

    // The viewer has gone. Nothing else is due, so only repair's own wake can
    // deliver the copy.
    viewer_arrives = false;
    node.advance_exactly(node.config().maintenance.interval * 3);
    REQUIRE(wait_until([&] { return peer->store_node().data().has(id); }, 5s));
    peer->stop();
}

// The catalogue's manifest is lost from the only node that held it: the
// catalogue inventory is incomplete, so every destructive gate that needs it
// stays shut, and the release horizon cannot be completed either, so a file
// deleted afterwards keeps its claim.
MACHA_TEST("maintenance_trace", test_trace_incomplete_catalogue_and_release_horizon) {
    TracedNode node("trace-catalogue");
    auto& service = node.start();
    auto& fs = service.filesystem();
    CatalogueItem item;
    item.id = "movie:trace";
    item.kind = CatalogueKind::movie;
    item.title = "Trace";
    (void)service.catalogue().upsert(item);
    write_file(fs, "/claimed.bin", pattern(64 * 1024, 5));
    node.watch("claimed", "/claimed.bin");
    node.advance(100ms);
    node.step("catalogue item and a file added");
    const auto root = service.metadata_manager().snapshot().catalogue_root;
    REQUIRE(root.has_value());
    REQUIRE(service.store_node().control().remove(*root));
    fs.unlink("/claimed.bin");
    node.advance(100ms);
    node.step("catalogue root lost, file deleted");
    node.advance(2h);
    node.step("past the grace");
    check_against_fixture("incomplete-catalogue", node.trace());
}

} // namespace
