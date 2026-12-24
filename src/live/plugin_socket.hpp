// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/plugin_process.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace macha {

// Two joined stream sockets, close-on-exec; {-1, -1} with errno set on failure.
std::array<int, 2> plugin_socket_pair() noexcept;
// Closes `fd` when it is one, and forgets it.
void close_descriptor(int& fd) noexcept;

// The descriptors a PluginProcess speaks over, with its reads, writes and
// wake-ups as that port has them.
class PluginSocket {
  public:
    PluginSocket(); // throws std::system_error
    ~PluginSocket();
    PluginSocket(const PluginSocket&) = delete;
    PluginSocket& operator=(const PluginSocket&) = delete;

    // Takes over both; `errors`, the plugin's standard error, may be -1.
    void open(int channel, int errors) noexcept;
    void close() noexcept;

    bool write(std::string_view bytes) noexcept;
    // An end is told without its reason, which is the caller's to give.
    PluginProcess::Read read(std::optional<std::chrono::milliseconds> max_wait);
    void wake() noexcept;
    // The last of its standard error, printable, once nothing writes there.
    std::string last_errors();

  private:
    // One read of the errors into the tail; false when there was none.
    bool read_errors();

    std::array<int, 2> wake_; // read() waits on the first
    int channel_{-1};
    int errors_{-1};
    std::string error_tail_;
};

} // namespace macha
