// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/plugin_socket.hpp"
#include "test_framework.hpp"

#include <array>
#include <cerrno>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace macha;

namespace {

// The runner as systemd starts it, with a shell script as the plugin.
struct Runner {
    std::array<int, 2> connection{plugin_socket_pair()};
    std::array<int, 2> errors{plugin_socket_pair()};
    pid_t pid{-1};

    explicit Runner(const char* script) {
        REQUIRE(connection[0] >= 0 && errors[0] >= 0);
        pid = fork();
        if (pid == 0) {
            dup2(connection[1], STDIN_FILENO);
            dup2(connection[1], STDOUT_FILENO);
            dup2(errors[1], STDERR_FILENO);
            execl(MACHA_LIVE_RUNNER, MACHA_LIVE_RUNNER, "/bin/sh", "-c", script, nullptr);
            _exit(127);
        }
        close_descriptor(connection[1]);
        close_descriptor(errors[1]);
        REQUIRE(pid > 0);
    }
    ~Runner() {
        close_descriptor(connection[0]);
        close_descriptor(errors[0]);
    }

    int status() const {
        int status = -1;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        return status;
    }
};

// All that is said until nothing holds the other end.
std::string rest_of(int fd) {
    std::string all;
    char buffer[256];
    for (ssize_t n = 0; (n = ::recv(fd, buffer, sizeof(buffer), 0)) > 0;)
        all.append(buffer, static_cast<size_t>(n));
    return all;
}

} // namespace

MACHA_FAST_TEST("live_plugin_runner", test_a_closed_connection_ends_a_plugin_that_ignores_it) {
    Runner runner("trap '' HUP TERM INT; echo ready; sleep 1000");
    std::string ready(6, '\0');
    REQUIRE(::recv(runner.connection[0], ready.data(), ready.size(), MSG_WAITALL) == 6);
    close_descriptor(runner.connection[0]);
    const int status = runner.status();
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    // Its standard error ends only when the last of its processes is gone.
    CHECK(rest_of(runner.errors[0]).empty());
}

MACHA_FAST_TEST("live_plugin_runner",
                test_a_plugin_that_ends_closes_the_connection_with_its_status) {
    Runner runner("read line; echo \"heard $line\"; exit 3");
    REQUIRE(::send(runner.connection[0], "ahoy\n", 5, 0) == 5);
    CHECK(rest_of(runner.connection[0]) == "heard ahoy\n");
    const int status = runner.status();
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 3);
}
