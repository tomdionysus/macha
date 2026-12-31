// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_inputs.hpp"
#include "live_fakes.hpp"
#include "stepped_time.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <condition_variable>
#include <deque>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <variant>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

// A plugin with one channel, which it opens when asked. Its reads wait for
// real, without a limit, so nothing in a test depends on how fast it runs.
class ReadyPlugin final : public PluginProcess {
  public:
    std::optional<std::string> start() override {
        std::lock_guard lock(mutex_);
        running_ = true;
        output_.emplace_back(R"({"type":"hello","version":1,"name":"Quay"})"
                             "\n"
                             R"({"type":"channels","channels":[{"id":"a","name":"A"}]})"
                             "\n");
        return std::nullopt;
    }
    bool write(std::string_view bytes) override {
        std::lock_guard lock(mutex_);
        if (bytes.find(R"("open")") != std::string_view::npos)
            output_.emplace_back(
                R"({"type":"stream","request":1,"url":"https://quay.example/a.m3u8","headers":{}})"
                "\n");
        return true;
    }
    Read read(std::optional<std::chrono::milliseconds>) override {
        std::unique_lock lock(mutex_);
        if (output_.empty() && !std::exchange(told_, true))
            heard.count_down();
        if (output_.empty() && breaks)
            throw std::runtime_error("the plugin's reader fell over");
        changed_.wait(lock, [this] { return woken_ || !output_.empty(); });
        if (std::exchange(woken_, false))
            return {Event::woken, {}};
        Read out{Event::output, std::move(output_.front())};
        output_.pop_front();
        return out;
    }
    void wake() noexcept override {
        {
            std::lock_guard lock(mutex_);
            woken_ = true;
        }
        changed_.notify_all();
    }
    void stop() override {
        std::lock_guard lock(mutex_);
        running_ = false;
        output_.clear();
    }
    bool running() {
        std::lock_guard lock(mutex_);
        return running_;
    }

    std::latch heard{1}; // the node has acted on all it said at its start
    bool breaks{};       // every read after that throws

  private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::string> output_;
    bool running_{};
    bool woken_{};
    bool told_{};
};

struct Rig {
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    RetainedMemoryLedger ledger{1 << 20, 1, 1, 1, 1};
    ReadyPlugin quay;
    FakeIngest ingest;
    LiveInputs inputs{
        {{"quay", {}, quay}}, {{2s, 6s, 3000}, {}, 1, 30s}, ingest, ledger, time, logger,
        LiveSessionMoments{[] {}, [] {}}};
};

} // namespace

MACHA_FAST_TEST("live_inputs", test_a_channel_is_listed_and_watched_until_the_node_stops) {
    Rig rig;
    std::latch connected{1};
    rig.ingest.connection = [&](LiveIngestSink&, const std::stop_token& stop) {
        std::latch stopped{1};
        const std::stop_callback on_stop(stop, [&] { stopped.count_down(); });
        connected.count_down();
        stopped.wait();
        return LiveIngestEnd{};
    };
    CHECK(rig.inputs.channels().list().empty());
    rig.inputs.start();
    rig.quay.heard.wait();
    const auto entry = rig.inputs.channels().find("quay:a");
    REQUIRE(entry);
    CHECK(entry->available);
    const auto watch = rig.inputs.sessions().watch("quay:a", MediaContainer::fmp4);
    REQUIRE(std::holds_alternative<std::shared_ptr<LiveSession>>(watch));
    connected.wait();

    rig.inputs.stop();
    CHECK(std::get<std::shared_ptr<LiveSession>>(watch)->status().state ==
          LiveSessionStatus::State::ended);
    CHECK(!rig.quay.running());
    CHECK(!rig.inputs.channels().find("quay:a")->available);
    REQUIRE(rig.ingest.streams.size() == 1);
    CHECK(rig.ingest.streams[0].url == "https://quay.example/a.m3u8");
    rig.inputs.stop(); // again is nothing
}

MACHA_FAST_TEST("live_inputs", test_a_plugin_ends_with_the_node_though_its_thread_had_a_fault) {
    Rig rig;
    rig.quay.breaks = true;
    rig.inputs.start();
    rig.quay.heard.wait();
    rig.inputs.stop();
    CHECK(!rig.quay.running());
}

MACHA_FAST_TEST("live_inputs", test_one_never_started_stops) {
    Rig rig;
    rig.inputs.stop();
    CHECK(!rig.quay.running());
}
