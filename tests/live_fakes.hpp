// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/live_ingest.hpp"
#include "live/live_source.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace macha::test_support {

// Does `act` when the scope ends, however it ends: a failed REQUIRE included.
struct AtScopeEnd {
    explicit AtScopeEnd(std::function<void()> at_end) : act(std::move(at_end)) {}
    AtScopeEnd(const AtScopeEnd&) = delete;
    AtScopeEnd& operator=(const AtScopeEnd&) = delete;
    ~AtScopeEnd() {
        act();
    }

  private:
    std::function<void()> act;
};

// Answers an open at once with `next`, or holds it for the test when unset.
struct FakeSource final : LiveSource {
    uint64_t open(std::string channel, Opened opened) override {
        if (fails)
            throw std::runtime_error("the source fell over");
        channels.push_back(std::move(channel));
        if (next)
            opened(*next);
        else
            held.push_back(std::move(opened));
        if (on_open)
            on_open();
        return channels.size();
    }
    void close(uint64_t request) override {
        closed.push_back(request);
        if (close_fails)
            throw std::runtime_error("the source fell over");
    }

    std::optional<LiveOpenResult> next{
        LiveStream{"https://quay.example/a.m3u8", {{"Referer", "r"}}}};
    std::function<void()> on_open;
    bool fails{};
    bool close_fails{};
    std::vector<std::string> channels;
    std::vector<Opened> held;
    std::vector<uint64_t> closed;
};

// Each connection is what the test says it is.
struct FakeIngest final : LiveIngest {
    LiveIngestEnd read(const LiveStream& stream, LiveIngestSink& sink,
                       const std::stop_token& stop) override {
        streams.push_back(stream);
        return connection(sink, stop);
    }

    std::function<LiveIngestEnd(LiveIngestSink&, const std::stop_token&)> connection;
    std::vector<LiveStream> streams;
};

inline Bytes bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

} // namespace macha::test_support
