// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/posix_plugin_process.hpp"
#include "test_framework.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>

using namespace macha;
using namespace std::chrono_literals;

namespace {

using Event = PluginProcess::Event;
constexpr auto long_enough = 20s; // a bound for a hang, never waited out

PosixPluginProcess shell(const std::string& script) {
    return PosixPluginProcess({"/bin/sh", "-c", script}, {"PATH=/usr/bin:/bin", "TIDE=high"});
}

// What it writes until the first event of another kind, which `last` gets.
std::string output_of(PosixPluginProcess& process, PluginProcess::Read& last) {
    std::string out;
    for (;;) {
        last = process.read(long_enough);
        if (last.event != Event::output)
            return out;
        out += last.text;
    }
}

} // namespace

MACHA_FAST_TEST("live_plugin_process", test_a_program_reads_and_writes_and_its_end_is_told) {
    auto process = shell("read line; echo \"$line $TIDE $HOME.\"; echo 'no anchor' >&2; exit 3");
    // A program that has ended is started again.
    for (int run = 0; run < 2; ++run) {
        REQUIRE(!process.start());
        CHECK(process.write("ahoy\n"));
        PluginProcess::Read last;
        CHECK(output_of(process, last) == "ahoy high .\n");
        CHECK(last.event == Event::ended);
        CHECK(last.text.find("status 3") != std::string::npos);
        CHECK(last.text.find("no anchor") != std::string::npos);
        process.stop();
    }
}

MACHA_FAST_TEST("live_plugin_process", test_a_program_that_is_not_there_ends_at_once) {
    PosixPluginProcess process({"/nonexistent/quay"}, {});
    PluginProcess::Read last;
    if (!process.start()) {
        CHECK(output_of(process, last).empty());
        CHECK(last.event == Event::ended);
        CHECK(last.text.find("status 127") != std::string::npos);
    }
    bool refused = false;
    try {
        const PosixPluginProcess relative({"quay"}, {});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    CHECK(refused);
}

MACHA_FAST_TEST("live_plugin_process", test_a_program_gets_no_other_descriptor) {
    const int open_here = ::open("/dev/null", O_RDONLY); // not close-on-exec
    REQUIRE(open_here > 2);
    auto process = shell("if [ -e /dev/fd/" + std::to_string(open_here) +
                         " ]; then echo leaked; else echo none; fi");
    REQUIRE(!process.start());
    PluginProcess::Read last;
    CHECK(output_of(process, last) == "none\n");
    ::close(open_here);
}

MACHA_FAST_TEST("live_plugin_process", test_a_read_ends_when_woken_or_at_its_time) {
    auto process = shell("sleep 1000");
    // The same with a program running and without.
    for (const bool running : {false, true}) {
        if (running)
            REQUIRE(!process.start());
        process.wake();
        process.wake();
        CHECK(process.read(long_enough).event == Event::woken);
        CHECK(process.read(5ms).event == Event::timed_out);
        std::jthread waker([&] { process.wake(); });
        CHECK(process.read(std::nullopt).event == Event::woken);
    }
}

MACHA_FAST_TEST("live_plugin_process", test_a_write_the_program_has_no_room_for_does_not_wait) {
    auto process = shell("sleep 1000");
    REQUIRE(!process.start());
    CHECK(!process.write(std::string(size_t{16} * 1024 * 1024, 'x')));
}

MACHA_FAST_TEST("live_plugin_process", test_stopping_ends_what_the_program_started) {
    auto process = shell("sleep 1000 & echo $!; wait");
    REQUIRE(!process.start());
    const auto said = process.read(long_enough);
    REQUIRE(said.event == Event::output);
    const auto grandchild = static_cast<pid_t>(std::stol(said.text));
    REQUIRE(::kill(grandchild, 0) == 0);
    process.stop();
    process.stop(); // nothing runs: nothing to do
    // It is gone once whoever inherited it has reaped it.
    const auto until = std::chrono::steady_clock::now() + long_enough;
    while (::kill(grandchild, 0) == 0 && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(5ms);
    CHECK(::kill(grandchild, 0) != 0);
    CHECK(errno == ESRCH);
}
