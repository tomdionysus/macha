// SPDX-License-Identifier: GPL-3.0-or-later
//
// macha-live-runner PROGRAM [ARGUMENT...]
//
// The main process of a live plugin's systemd unit. Standard input is the
// connection Macha made; the plugin gets it as its input and output. The runner
// ends as soon as either side does, and systemd then ends all that is left in
// the unit, so a plugin that hangs goes when Macha closes the connection.
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

int failed(const char* what) {
    std::fprintf(stderr, "macha-live-runner: %s: %s\n", what, std::strerror(errno));
    return 126;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || argv[1][0] != '/') {
        std::fputs("usage: macha-live-runner /absolute/program [argument...]\n", stderr);
        return 2;
    }
    const pid_t child = fork();
    if (child < 0)
        return failed("fork");
    if (child == 0) {
        setpgid(0, 0);
        execv(argv[1], argv + 1);
        _exit(failed(argv[1]));
    }
    setpgid(child, child); // in both, so the group is there whichever runs first

    const auto child_fd = static_cast<int>(syscall(SYS_pidfd_open, child, 0U));
    int error = child_fd < 0 ? errno : 0;
    pollfd waits[2]{{STDIN_FILENO, POLLRDHUP, 0}, {child_fd, POLLIN, 0}};
    while (error == 0 && ::poll(waits, 2, -1) < 0) {
        if (errno != EINTR)
            error = errno;
    }
    const bool ended_itself = waits[1].revents != 0;
    ::kill(-child, SIGKILL);
    int status = 0;
    while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    if (error != 0) {
        errno = error;
        return failed("waiting");
    }
    if (!ended_itself)
        return 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
