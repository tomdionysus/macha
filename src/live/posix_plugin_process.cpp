// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/posix_plugin_process.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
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

constexpr size_t read_max_bytes = size_t{64} * 1024;
constexpr size_t error_tail_bytes = 400;
constexpr int child_nice = 10;

void close_fd(int& fd) noexcept {
    if (fd >= 0)
        ::close(fd);
    fd = -1;
}

// Two joined sockets that no other child of this process inherits; false with
// errno set.
bool socket_pair(std::array<int, 2>& fds) {
#ifdef SOCK_CLOEXEC
    constexpr int type = SOCK_STREAM | SOCK_CLOEXEC;
#else
    constexpr int type = SOCK_STREAM;
#endif
    if (::socketpair(AF_UNIX, type, 0, fds.data()) != 0) {
        fds = {-1, -1};
        return false;
    }
    for (const int fd : fds) {
        (void)::fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
        const int yes = 1;
        (void)::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    }
    return true;
}

ssize_t send_now(int fd, std::string_view bytes) noexcept {
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_DONTWAIT | MSG_NOSIGNAL;
#else
    constexpr int flags = MSG_DONTWAIT;
#endif
    ssize_t sent = 0;
    do
        sent = ::send(fd, bytes.data(), bytes.size(), flags);
    while (sent < 0 && errno == EINTR);
    return sent;
}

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
    if (!socket_pair(wake_))
        throw std::system_error(errno, std::generic_category(), "socketpair");
}

PosixPluginProcess::~PosixPluginProcess() {
    stop();
    close_fd(wake_[0]);
    close_fd(wake_[1]);
}

std::optional<std::string> PosixPluginProcess::start() {
    std::array<int, 2> channel{-1, -1};
    std::array<int, 2> errors{-1, -1};
    pid_t pid = -1;
    if (socket_pair(channel) && socket_pair(errors)) {
        const auto args = pointers(argv_);
        const auto variables = pointers(environment_);
        const auto descriptors = static_cast<int>(std::clamp(sysconf(_SC_OPEN_MAX), 256L, 65536L));
        pid = fork();
        if (pid == 0)
            become(channel[1], errors[1], args.data(), variables.data(), descriptors);
    }
    const int error = errno;
    close_fd(channel[1]);
    close_fd(errors[1]);
    if (pid < 0) {
        close_fd(channel[0]);
        close_fd(errors[0]);
        return std::generic_category().message(error);
    }
    setpgid(pid, pid); // in both, so the group is there whichever runs first
    pid_ = pid;
    channel_ = channel[0];
    errors_ = errors[0];
    error_tail_.clear();
    return std::nullopt;
}

bool PosixPluginProcess::write(std::string_view bytes) {
    const auto sent = send_now(channel_, bytes);
    if (sent < 0)
        return errno == EPIPE || errno == ECONNRESET;
    return static_cast<size_t>(sent) == bytes.size();
}

PluginProcess::Read PosixPluginProcess::read(std::optional<std::chrono::milliseconds> max_wait) {
    using RealClock = std::chrono::steady_clock;
    using std::chrono::milliseconds;
    const auto begun = RealClock::now();
    for (;;) {
        int timeout = -1;
        if (max_wait) {
            const auto left =
                *max_wait - std::chrono::floor<milliseconds>(RealClock::now() - begun);
            timeout = static_cast<int>(
                std::clamp(left, milliseconds{0}, milliseconds{std::chrono::hours{1}}).count());
        }
        // poll() passes over a descriptor of -1.
        std::array<pollfd, 3> fds{
            {{wake_[0], POLLIN, 0}, {channel_, POLLIN, 0}, {errors_, POLLIN, 0}}};
        const int ready = ::poll(fds.data(), fds.size(), timeout);
        if (ready < 0 && errno != EINTR)
            throw std::system_error(errno, std::generic_category(), "poll");
        if (ready < 0)
            continue;
        if (ready == 0) {
            if (timeout == 0)
                return {Event::timed_out, {}};
            continue;
        }
        if (fds[0].revents != 0) {
            std::array<char, 64> drained{};
            while (::recv(wake_[0], drained.data(), drained.size(), MSG_DONTWAIT) > 0) {
            }
            return {Event::woken, {}};
        }
        if (fds[2].revents != 0)
            (void)read_errors();
        if (fds[1].revents == 0)
            continue;
        std::string text(read_max_bytes, '\0');
        const auto got = ::recv(channel_, text.data(), text.size(), MSG_DONTWAIT);
        if (got > 0) {
            text.resize(static_cast<size_t>(got));
            return {Event::output, std::move(text)};
        }
        if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            continue;
        return {Event::ended, why_it_ended()};
    }
}

void PosixPluginProcess::wake() noexcept {
    // A full socket already holds a wake-up.
    (void)send_now(wake_[1], "w");
}

void PosixPluginProcess::stop() {
    (void)reap();
    close_fd(channel_);
    close_fd(errors_);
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

bool PosixPluginProcess::read_errors() {
    std::array<char, 4096> bytes{};
    const auto got = ::recv(errors_, bytes.data(), bytes.size(), MSG_DONTWAIT);
    if (got == 0)
        close_fd(errors_);
    if (got <= 0)
        return false;
    error_tail_.append(bytes.data(), static_cast<size_t>(got));
    if (error_tail_.size() > error_tail_bytes)
        error_tail_.erase(0, error_tail_.size() - error_tail_bytes);
    return true;
}

std::string PosixPluginProcess::why_it_ended() {
    // A child already ending keeps its own status: the signal comes too late.
    const int status = reap();
    // The group is gone, so what is left to read is bounded by the socket.
    while (errors_ >= 0 && read_errors()) {
    }
    std::string why = "it closed its output";
    if (status != -1 && WIFEXITED(status))
        why = "it ended with status " + std::to_string(WEXITSTATUS(status));
    else if (status != -1 && WIFSIGNALED(status) && WTERMSIG(status) != SIGKILL)
        why = "it was ended by signal " + std::to_string(WTERMSIG(status));
    if (error_tail_.empty())
        return why;
    auto tail = error_tail_;
    std::ranges::replace_if(tail, [](unsigned char c) { return c < 0x20 || c >= 0x7f; }, ' ');
    return why + "; its last words: " + tail;
}

} // namespace macha
