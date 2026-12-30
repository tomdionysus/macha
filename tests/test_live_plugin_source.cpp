// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_plugin_source.hpp"
#include "stepped_time.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <chrono>
#include <deque>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

using Event = PluginProcess::Event;

// A plugin whose every event the test gives. A read with none left passes the
// whole wait on the stepped clock.
class FakePlugin final : public PluginProcess {
  public:
    explicit FakePlugin(SteppedTime& time) : time_(time) {}

    std::optional<std::string> start() override {
        ++starts;
        running = !start_error;
        return start_error;
    }
    bool write(std::string_view bytes) override {
        written += bytes;
        return reads_input;
    }
    Read read(std::optional<std::chrono::milliseconds> max_wait) override {
        last_wait = max_wait;
        if (running && !events.empty()) {
            auto next = std::move(events.front());
            events.pop_front();
            return next;
        }
        if (std::exchange(woken_, false) || !max_wait)
            return {Event::woken, {}};
        time_.advance(*max_wait);
        return {Event::timed_out, {}};
    }
    void wake() noexcept override {
        woken_ = true;
    }
    void stop() override {
        running = false;
        events.clear();
    }

    std::deque<Read> events;
    std::optional<std::string> start_error;
    std::optional<std::chrono::milliseconds> last_wait;
    std::string written;
    size_t starts{};
    bool running{};
    bool reads_input{true};

  private:
    SteppedTime& time_;
    bool woken_{};
};

constexpr size_t detail_bytes = 2048;
const std::string hello = R"({"type":"hello","version":1,"name":"Quay"})"
                          "\n";
const std::string two_channels = R"({"type":"channels","channels":[{"id":"a","name":"A"},)"
                                 R"({"id":"b","name":"B"}]})"
                                 "\n";

struct Rig {
    SteppedTime time;
    CapturingLogger logger{LogLevel::info};
    LiveChannels channels{{"quay"}, detail_bytes};
    FakePlugin plugin{time};
    LivePluginTimes times;
    LivePluginSource source{"quay", {{"list", "tides"}}, plugin, channels, time, logger, times};
    std::vector<LiveOpenResult> answers;

    // The first thing it says is there as soon as it is started.
    void says(const std::string& text) {
        plugin.events.push_back({Event::output, text});
        source.step();
    }
    // Started, greeted and with its two channels.
    void ready() {
        says(hello);
        says(two_channels);
    }
    uint64_t open(const std::string& channel) {
        return source.open(channel,
                           [this](LiveOpenResult answer) { answers.push_back(std::move(answer)); });
    }
    bool available() const {
        const auto entry = channels.find("quay:a");
        return entry && entry->available;
    }
    size_t logged(LogLevel level) const {
        return static_cast<size_t>(
            std::ranges::count(logger.records, level, &std::pair<LogLevel, std::string>::first));
    }
    bool failed(size_t answer, LiveOpenFailed::Why why) const {
        const auto* failure = std::get_if<LiveOpenFailed>(&answers.at(answer));
        return failure && failure->why == why;
    }
};

std::string stream_line(uint64_t request) {
    return R"({"type":"stream","request":)" + std::to_string(request) +
           R"(,"url":"https://quay.example/a.m3u8","headers":{"Referer":"r"}})" + "\n";
}

} // namespace

MACHA_FAST_TEST("live_plugin", test_a_plugin_greets_and_its_channels_are_listed) {
    Rig rig;
    rig.says(hello);
    CHECK(rig.plugin.starts == 1);
    CHECK(rig.plugin.written == live_hello_line({{"list", "tides"}}));
    // Its channels come in two reads, the second with a guide behind them.
    rig.says(two_channels.substr(0, 20));
    CHECK(rig.channels.list().empty());
    rig.says(two_channels.substr(20) + R"({"type":"guide","channel":"a","programmes":[)"
                                       R"({"start_unix_ms":1,"end_unix_ms":2,"title":"Tides"}]})"
                                       "\n");
    CHECK(rig.channels.list().size() == 2);
    CHECK(rig.available());
    REQUIRE(rig.channels.guide("quay:a")->size() == 1);
    CHECK(rig.plugin.starts == 1);
}

MACHA_FAST_TEST("live_plugin", test_a_silent_plugin_is_ended_and_started_again_after_the_backoff) {
    Rig rig;
    rig.source.step();
    CHECK(rig.plugin.last_wait == rig.times.hello);
    rig.source.step(); // the hello is late; then the backoff passes
    CHECK(!rig.plugin.running);
    CHECK(rig.plugin.last_wait == rig.times.restart.initial_backoff);
    CHECK(rig.logged(LogLevel::warn) == 1);
    rig.source.step();
    CHECK(rig.plugin.starts == 2);
    CHECK(rig.plugin.running);
}

MACHA_FAST_TEST("live_plugin", test_a_plugin_that_breaks_the_protocol_is_ended) {
    const auto ends_it = [](const std::vector<std::string>& texts) {
        Rig rig;
        for (const auto& text : texts)
            rig.says(text);
        return !rig.plugin.running && rig.logged(LogLevel::warn) == 1;
    };
    CHECK(ends_it({two_channels}));    // before its hello
    CHECK(ends_it({hello, hello}));    // twice
    CHECK(ends_it({hello, "tide\n"})); // no message
    // A line without an end is given up at the bound, not kept for ever.
    CHECK(!ends_it({hello, std::string(live_line_max_bytes, ' ')}));
    CHECK(ends_it({hello, std::string(live_line_max_bytes, ' '), " "}));
}

MACHA_FAST_TEST("live_plugin", test_nothing_after_a_broken_line_is_taken) {
    Rig rig;
    rig.says(hello + "tide\n" + two_channels);
    CHECK(rig.channels.list().empty());
}

MACHA_FAST_TEST("live_plugin", test_a_plugin_that_ends_keeps_its_channels_listed) {
    Rig rig;
    rig.ready();
    CHECK(rig.available());
    rig.open("a");
    rig.source.step();
    rig.plugin.events.push_back({Event::ended, "it ended with status 3"});
    rig.source.step();
    CHECK(rig.channels.list().size() == 2);
    CHECK(!rig.available());
    REQUIRE(rig.answers.size() == 1);
    CHECK(rig.failed(0, LiveOpenFailed::Why::unavailable));
    REQUIRE(rig.logged(LogLevel::warn) == 1);
    CHECK(rig.logger.records.back().second.find("it ended with status 3") != std::string::npos);
    // Asked while it is down, the answer is the same and at once.
    rig.open("a");
    rig.source.step();
    REQUIRE(rig.answers.size() == 2);
    CHECK(rig.failed(1, LiveOpenFailed::Why::unavailable));
}

MACHA_FAST_TEST("live_plugin", test_a_plugin_that_keeps_ending_rests_and_is_tried_again) {
    Rig rig;
    rig.plugin.start_error = "no such file";
    const auto budget = rig.times.restart.max_failures_in_window;
    for (size_t i = 0; i < budget; ++i)
        rig.source.step();
    CHECK(rig.logged(LogLevel::warn) == budget);
    CHECK(rig.logged(LogLevel::error) == 0);
    rig.source.step();
    CHECK(rig.logged(LogLevel::error) == 1);
    CHECK(rig.plugin.last_wait == rig.times.restart.failure_window);
    rig.plugin.start_error.reset();
    rig.ready();
    CHECK(rig.available());
}

MACHA_FAST_TEST("live_plugin", test_an_open_is_answered_with_the_stream_or_the_refusal) {
    Rig rig;
    rig.ready();
    rig.plugin.written.clear();
    const auto first = rig.open("a");
    const auto second = rig.open("b");
    rig.source.step();
    CHECK(rig.plugin.written == live_open_line(first, "a") + live_open_line(second, "b"));
    CHECK(rig.answers.empty());
    rig.says(R"({"type":"refused","request":)" + std::to_string(second) +
             R"(,"reason":"off the air"})" + "\n");
    rig.says(stream_line(first));
    REQUIRE(rig.answers.size() == 2);
    CHECK(rig.failed(0, LiveOpenFailed::Why::refused));
    const auto* stream = std::get_if<LiveStream>(&rig.answers[1]);
    REQUIRE(stream != nullptr);
    CHECK(stream->url == "https://quay.example/a.m3u8");
    CHECK(stream->headers.at("Referer") == "r");
    // The answer again is no second answer.
    rig.says(stream_line(first));
    CHECK(rig.answers.size() == 2);
    rig.plugin.written.clear();
    rig.source.close(first);
    rig.source.step();
    CHECK(rig.plugin.written == live_close_line(first));
}

MACHA_FAST_TEST("live_plugin", test_an_open_without_an_answer_is_unavailable_in_time) {
    Rig rig;
    rig.ready();
    const auto request = rig.open("a");
    rig.source.step(); // woken
    rig.source.step(); // waits out the deadline
    CHECK(rig.plugin.last_wait == rig.times.open);
    rig.plugin.written.clear();
    rig.source.step();
    REQUIRE(rig.answers.size() == 1);
    CHECK(rig.failed(0, LiveOpenFailed::Why::unavailable));
    CHECK(rig.plugin.written == live_close_line(request));
    rig.says(stream_line(request)); // too late
    CHECK(rig.answers.size() == 1);
    CHECK(rig.plugin.running);
}

MACHA_FAST_TEST("live_plugin", test_a_request_closed_before_its_answer_is_dropped) {
    Rig rig;
    rig.ready();
    rig.plugin.written.clear();
    rig.source.close(rig.open("a")); // never sent
    rig.source.step();
    CHECK(rig.plugin.written.empty());
    const auto request = rig.open("a");
    rig.source.step();
    rig.source.close(request);
    rig.source.step();
    CHECK(rig.plugin.written == live_open_line(request, "a") + live_close_line(request));
    rig.says(stream_line(request));
    CHECK(rig.answers.empty());
}

MACHA_FAST_TEST("live_plugin", test_a_plugin_that_does_not_read_is_ended) {
    Rig rig;
    rig.ready();
    rig.plugin.reads_input = false;
    rig.open("a");
    rig.open("b");
    rig.source.step();
    CHECK(!rig.plugin.running);
    CHECK(rig.answers.size() == 2);
    CHECK(rig.logged(LogLevel::warn) == 1);
}

MACHA_FAST_TEST("live_plugin", test_what_is_not_kept_is_logged_once_a_run) {
    Rig rig;
    rig.ready();
    const std::string graphics = R"({"type":"graphics","channel":"c","graphics":[]})"
                                 "\n";
    rig.says(graphics + graphics);
    rig.says(graphics);
    CHECK(rig.logged(LogLevel::warn) == 1);
    CHECK(rig.plugin.running);
}

MACHA_FAST_TEST("live_plugin", test_a_stopped_source_ends_its_plugin_and_answers_at_once) {
    Rig rig;
    rig.ready();
    rig.open("a");
    std::stop_source stop;
    stop.request_stop();
    rig.source.run(stop.get_token());
    rig.source.finish();
    CHECK(!rig.plugin.running);
    CHECK(!rig.available());
    CHECK(rig.answers.size() == 1);
    rig.open("a");
    REQUIRE(rig.answers.size() == 2);
    CHECK(rig.failed(1, LiveOpenFailed::Why::unavailable));
}
