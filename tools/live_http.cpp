// SPDX-License-Identifier: GPL-3.0-or-later
//
// macha-live-http
//
// The live plugin for sources read over HTTP. Speaks the live protocol on its
// standard input and output, and ends when Macha closes them. Its configuration
// comes in Macha's hello: see LiveHttpConfig.
#include "live/http_source.hpp"
#include "live/live_protocol.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>

namespace {

using namespace macha;

// Macha's lines, one at a time, without the newline.
class Lines {
  public:
    // Nothing when Macha has closed the connection.
    std::optional<std::string> next() {
        for (;;) {
            if (const auto end = held_.find('\n', looked_); end != std::string::npos) {
                auto line = held_.substr(0, end);
                held_.erase(0, end + 1);
                looked_ = 0;
                return line;
            }
            looked_ = held_.size();
            if (held_.size() > live_line_max_bytes)
                throw LiveProtocolError("Macha sent a line that is too long");
            char piece[16384];
            const auto got = ::read(STDIN_FILENO, piece, sizeof piece);
            if (got > 0)
                held_.append(piece, static_cast<size_t>(got));
            else if (got == 0 || errno != EINTR)
                return std::nullopt;
        }
    }

  private:
    std::string held_;
    size_t looked_{};
};

void note(const std::string& what) {
    std::fprintf(stderr, "macha-live-http: %s\n", what.c_str());
}

// Ends the program at once, whatever its other thread is in.
[[noreturn]] void end(int status) {
    ::_exit(status);
}

void say(const std::string& line) {
    for (std::string_view left = line; !left.empty();) {
        const auto put = ::write(STDOUT_FILENO, left.data(), left.size());
        if (put > 0)
            left.remove_prefix(static_cast<size_t>(put));
        else if (put == 0 || errno != EINTR)
            end(0);
    }
}

void keep_fresh(LiveHttpSource& source) {
    try {
        for (;;) {
            const auto unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch());
            std::this_thread::sleep_until(
                source.refresh(LiveHttpSource::Clock::now(), unix_ms.count()));
        }
    } catch (const std::exception& error) {
        note(error.what());
        end(1);
    }
}

} // namespace

int main() {
    try {
        Lines lines;
        const auto hello = lines.next();
        if (!hello)
            return 0;
        CurlHttpFetcher fetcher;
        LiveHttpSource source(live_http_config(*hello), fetcher, say, note);
        source.greet();
        std::thread([&source] { keep_fresh(source); }).detach();
        try {
            while (const auto line = lines.next())
                source.hear(*line);
        } catch (const std::exception& error) {
            note(error.what());
            end(1);
        }
        end(0); // never returns past `source`, which the other thread uses
    } catch (const std::exception& error) {
        note(error.what());
        return 1;
    }
}
