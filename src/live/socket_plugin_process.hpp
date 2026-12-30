// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/plugin_process.hpp"
#include "live/plugin_socket.hpp"

#include <string>
#include <string_view>

namespace macha {

// A plugin another program runs, one for each connection to a Unix socket:
// connecting starts it, and closing the connection tells that program to end it.
class SocketPluginProcess final : public PluginProcess {
  public:
    // Whether a socket's address can hold this path, which is absolute.
    static bool can_reach(std::string_view path) noexcept;

    // Throws std::invalid_argument for a path that is not can_reach().
    explicit SocketPluginProcess(std::string path);

    std::optional<std::string> start() override;
    bool write(std::string_view bytes) override;
    Read read(std::optional<std::chrono::milliseconds> max_wait) override;
    void wake() noexcept override;
    void stop() override;

  private:
    const std::string path_;
    PluginSocket socket_;
};

} // namespace macha
