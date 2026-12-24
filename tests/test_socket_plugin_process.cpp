// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/socket_plugin_process.hpp"
#include "test_backend_support.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace macha;
using namespace macha::test_support;
using namespace std::chrono_literals;

namespace {

using Event = PluginProcess::Event;
constexpr auto long_enough = 20s; // a bound for a hang, never waited out

// Stands where systemd does: a listener whose connections the test answers.
struct Listener {
    TempDir directory;
    std::string path{(directory.path() / "plugin.sock").string()};
    int fd{::socket(AF_UNIX, SOCK_STREAM, 0)};

    Listener() {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        REQUIRE(path.size() < sizeof(address.sun_path));
        std::ranges::copy(path, address.sun_path);
        REQUIRE(::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
        REQUIRE(::listen(fd, 4) == 0);
    }
    ~Listener() {
        ::close(fd);
    }
};

} // namespace

MACHA_FAST_TEST("live_plugin_socket", test_each_start_is_a_connection_of_its_own) {
    Listener listener;
    SocketPluginProcess process(listener.path);
    for (int run = 0; run < 2; ++run) {
        REQUIRE(!process.start());
        const int plugin = ::accept(listener.fd, nullptr, nullptr);
        REQUIRE(plugin >= 0);
        CHECK(process.write("ahoy\n"));
        std::string heard(5, '\0');
        CHECK(::recv(plugin, heard.data(), heard.size(), MSG_WAITALL) == 5);
        CHECK(heard == "ahoy\n");
        REQUIRE(::send(plugin, "aye\n", 4, 0) == 4);
        const auto said = process.read(long_enough);
        CHECK(said.event == Event::output);
        CHECK(said.text == "aye\n");
        if (run == 0) {
            // Stopping is the end of the plugin's input.
            process.stop();
            CHECK(::recv(plugin, heard.data(), heard.size(), 0) == 0);
            ::close(plugin);
        } else {
            ::close(plugin);
            const auto last = process.read(long_enough);
            CHECK(last.event == Event::ended);
            CHECK(!last.text.empty());
        }
    }
}

MACHA_FAST_TEST("live_plugin_socket", test_a_socket_nobody_listens_on_is_a_failed_start) {
    TempDir directory;
    SocketPluginProcess process((directory.path() / "none.sock").string());
    const auto error = process.start();
    REQUIRE(error.has_value());
    CHECK(error->find("none.sock") != std::string::npos);
    // It still waits, for the source's backoff.
    CHECK(process.read(5ms).event == Event::timed_out);
    process.wake();
    CHECK(process.read(long_enough).event == Event::woken);
}
