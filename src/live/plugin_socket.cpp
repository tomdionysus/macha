// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/plugin_socket.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>

namespace macha {
namespace {

using Event = PluginProcess::Event;

constexpr size_t read_max_bytes = size_t{64} * 1024;
constexpr size_t error_tail_bytes = 400;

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

} // namespace

void close_descriptor(int& fd) noexcept {
    if (fd >= 0)
        ::close(fd);
    fd = -1;
}

std::array<int, 2> plugin_socket_pair() noexcept {
    std::array<int, 2> fds{-1, -1};
#ifdef SOCK_CLOEXEC
    constexpr int type = SOCK_STREAM | SOCK_CLOEXEC;
#else
    constexpr int type = SOCK_STREAM;
#endif
    if (::socketpair(AF_UNIX, type, 0, fds.data()) != 0)
        return {-1, -1};
    for (const int fd : fds)
        (void)::fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fds;
}

PluginSocket::PluginSocket() : wake_(plugin_socket_pair()) {
    if (wake_[0] < 0)
        throw std::system_error(errno, std::generic_category(), "socketpair");
}

PluginSocket::~PluginSocket() {
    close();
    close_descriptor(wake_[0]);
    close_descriptor(wake_[1]);
}

void PluginSocket::open(int channel, int errors) noexcept {
    close();
    channel_ = channel;
#ifdef SO_NOSIGPIPE
    const int yes = 1;
    (void)::setsockopt(channel_, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    errors_ = errors;
    error_tail_.clear();
}

void PluginSocket::close() noexcept {
    close_descriptor(channel_);
    close_descriptor(errors_);
}

bool PluginSocket::write(std::string_view bytes) noexcept {
    const auto sent = send_now(channel_, bytes);
    if (sent < 0)
        return errno == EPIPE || errno == ECONNRESET;
    return static_cast<size_t>(sent) == bytes.size();
}

PluginProcess::Read PluginSocket::read(std::optional<std::chrono::milliseconds> max_wait) {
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
        return {Event::ended, {}};
    }
}

void PluginSocket::wake() noexcept {
    // A full socket already holds a wake-up.
    (void)send_now(wake_[1], "w");
}

bool PluginSocket::read_errors() {
    std::array<char, 4096> bytes{};
    const auto got = ::recv(errors_, bytes.data(), bytes.size(), MSG_DONTWAIT);
    if (got == 0)
        close_descriptor(errors_);
    if (got <= 0)
        return false;
    error_tail_.append(bytes.data(), static_cast<size_t>(got));
    if (error_tail_.size() > error_tail_bytes)
        error_tail_.erase(0, error_tail_.size() - error_tail_bytes);
    return true;
}

std::string PluginSocket::last_errors() {
    while (errors_ >= 0 && read_errors()) {
    }
    auto tail = error_tail_;
    std::ranges::replace_if(tail, [](unsigned char c) { return c < 0x20 || c >= 0x7f; }, ' ');
    return tail;
}

} // namespace macha
