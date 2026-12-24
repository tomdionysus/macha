// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "live/plugin_process.hpp"

#include <array>
#include <string>
#include <sys/types.h>
#include <vector>

namespace macha {

// Runs a plugin as a child process: one socket is its standard input and
// output, and the end of its standard error is kept to say why it ended. The
// child gets the given environment and no other descriptor of this process.
class PosixPluginProcess final : public PluginProcess {
  public:
    // `argv` names the program by its path; `environment` is "NAME=value"
    // entries. Throws std::invalid_argument or std::system_error.
    PosixPluginProcess(std::vector<std::string> argv, std::vector<std::string> environment);
    ~PosixPluginProcess() override;
    PosixPluginProcess(const PosixPluginProcess&) = delete;
    PosixPluginProcess& operator=(const PosixPluginProcess&) = delete;

    std::optional<std::string> start() override;
    bool write(std::string_view bytes) override;
    Read read(std::optional<std::chrono::milliseconds> max_wait) override;
    void wake() noexcept override;
    void stop() override;

  private:
    // Ends the group and reaps the child; its wait status, or -1.
    int reap();
    // One read of its standard error into the tail; false when there was none.
    bool read_errors();
    std::string why_it_ended();

    const std::vector<std::string> argv_;
    const std::vector<std::string> environment_;
    std::array<int, 2> wake_{-1, -1}; // read() waits on the first
    pid_t pid_{-1};
    int channel_{-1};
    int errors_{-1};
    std::string error_tail_;
};

} // namespace macha
