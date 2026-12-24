// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace macha {

// A plugin's program, run any number of times, one at a time. One thread uses
// it; only wake() may come from another.
class PluginProcess {
  public:
    enum class Event {
        output,    // text: what it wrote
        ended,     // text: why, for the log; stop() is still to be called
        woken,     // by wake()
        timed_out, // max_wait passed
    };
    struct Read {
        Event event{Event::timed_out};
        std::string text;
    };

    virtual ~PluginProcess() = default;

    // Why it could not be started, or nothing. Not called while one runs.
    virtual std::optional<std::string> start() = 0;
    // Never waits: false when the program has not made room for all of it. One
    // that has ended takes anything; read() says that it ended.
    virtual bool write(std::string_view bytes) = 0;
    // The next event, waiting without limit when max_wait is unset. With no
    // program running it only waits.
    virtual Read read(std::optional<std::chrono::milliseconds> max_wait) = 0;
    // Ends a read(), or the next one when none is waiting.
    virtual void wake() noexcept = 0;
    // Ends the program and all it started. Nothing when none runs.
    virtual void stop() = 0;
};

} // namespace macha
