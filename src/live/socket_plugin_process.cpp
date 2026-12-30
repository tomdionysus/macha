// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/socket_plugin_process.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/un.h>
#include <system_error>
#include <utility>

namespace macha {

bool SocketPluginProcess::can_reach(std::string_view path) noexcept {
    return path.starts_with('/') && path.size() < sizeof(sockaddr_un::sun_path);
}

SocketPluginProcess::SocketPluginProcess(std::string path) : path_(std::move(path)) {
    if (!can_reach(path_))
        throw std::invalid_argument("a plugin's socket is an absolute path that fits an address");
}

std::optional<std::string> SocketPluginProcess::start() {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::ranges::copy(path_, address.sun_path);
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    // Not blocking: a listener with no room is a failed start, not a wait.
    if (fd < 0 || ::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 || ::fcntl(fd, F_SETFL, O_NONBLOCK) != 0 ||
        ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        const int error = errno;
        close_descriptor(fd);
        return path_ + ": " + std::generic_category().message(error);
    }
    socket_.open(fd, -1);
    return std::nullopt;
}

bool SocketPluginProcess::write(std::string_view bytes) {
    return socket_.write(bytes);
}

PluginProcess::Read SocketPluginProcess::read(std::optional<std::chrono::milliseconds> max_wait) {
    auto read = socket_.read(max_wait);
    if (read.event == Event::ended)
        read.text = "it closed the connection";
    return read;
}

void SocketPluginProcess::wake() noexcept {
    socket_.wake();
}

void SocketPluginProcess::stop() {
    socket_.close();
}

} // namespace macha
