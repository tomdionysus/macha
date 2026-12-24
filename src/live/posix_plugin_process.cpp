// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/posix_plugin_process.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

namespace macha {
namespace {

constexpr int child_nice = 10;

std::vector<char*> pointers(const std::vector<std::string>& strings) {
    std::vector<char*> out;
    out.reserve(strings.size() + 1);
    for (const auto& text : strings)
        out.push_back(const_cast<char*>(text.c_str()));
    out.push_back(nullptr);
    return out;
}

// In the child, between fork and execve: only async-signal-safe calls.
[[noreturn]] void become(int channel, int errors, char* const* argv, char* const* environment,
                         [[maybe_unused]] int descriptors) {
    setpgid(0, 0);
    setpriority(PRIO_PROCESS, 0, child_nice);
    if (dup2(channel, STDIN_FILENO) < 0 || dup2(channel, STDOUT_FILENO) < 0 ||
        dup2(errors, STDERR_FILENO) < 0)
        _exit(127);
    // Not every descriptor of this process is close-on-exec.
#if defined(__linux__) && defined(SYS_close_range)
    if (syscall(SYS_close_range, 3U, ~0U, 0U) != 0)
#endif
        for (int fd = 3; fd < descriptors; ++fd)
            ::close(fd);
    // Blocked and ignored signals would pass through execve.
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    signal(SIGPIPE, SIG_DFL);
    execve(argv[0], argv, environment);
    _exit(127);
}

} // namespace

PosixPluginProcess::PosixPluginProcess(std::vector<std::string> argv,
                                       std::vector<std::string> environment)
    : argv_(std::move(argv)), environment_(std::move(environment)) {
    if (argv_.empty() || !argv_.front().starts_with('/'))
        throw std::invalid_argument("a plugin's program is named by its absolute path");
}

PosixPluginProcess::~PosixPluginProcess() {
    stop();
}

std::optional<std::string> PosixPluginProcess::start() {
    auto channel = plugin_socket_pair();
    std::array<int, 2> errors{-1, -1};
    if (channel[0] >= 0)
        errors = plugin_socket_pair();
    pid_t pid = -1;
    if (errors[0] >= 0) {
        const auto args = pointers(argv_);
        const auto variables = pointers(environment_);
        const auto descriptors = static_cast<int>(std::clamp(sysconf(_SC_OPEN_MAX), 256L, 65536L));
        pid = fork();
        if (pid == 0)
            become(channel[1], errors[1], args.data(), variables.data(), descriptors);
    }
    const int error = errno;
    close_descriptor(channel[1]);
    close_descriptor(errors[1]);
    if (pid < 0) {
        close_descriptor(channel[0]);
        close_descriptor(errors[0]);
        return std::generic_category().message(error);
    }
    setpgid(pid, pid); // in both, so the group is there whichever runs first
    pid_ = pid;
    socket_.open(channel[0], errors[0]);
    return std::nullopt;
}

bool PosixPluginProcess::write(std::string_view bytes) {
    return socket_.write(bytes);
}

PluginProcess::Read PosixPluginProcess::read(std::optional<std::chrono::milliseconds> max_wait) {
    auto read = socket_.read(max_wait);
    if (read.event == Event::ended)
        read.text = why_it_ended();
    return read;
}

void PosixPluginProcess::wake() noexcept {
    socket_.wake();
}

void PosixPluginProcess::stop() {
    (void)reap();
    socket_.close();
}

int PosixPluginProcess::reap() {
    if (pid_ < 0)
        return -1;
    // The child is not reaped yet, so its number still names its group.
    ::kill(-pid_, SIGKILL);
    int status = -1;
    while (::waitpid(pid_, &status, 0) < 0) {
        if (errno != EINTR) {
            status = -1;
            break;
        }
    }
    pid_ = -1;
    return status;
}

std::string PosixPluginProcess::why_it_ended() {
    // A child already ending keeps its own status: the signal comes too late.
    const int status = reap();
    std::string why = "it closed its output";
    if (status != -1 && WIFEXITED(status))
        why = "it ended with status " + std::to_string(WEXITSTATUS(status));
    else if (status != -1 && WIFSIGNALED(status) && WTERMSIG(status) != SIGKILL)
        why = "it was ended by signal " + std::to_string(WTERMSIG(status));
    // The group is gone, so nothing writes there any more.
    const auto errors = socket_.last_errors();
    return errors.empty() ? why : why + "; its last words: " + errors;
}

} // namespace macha
