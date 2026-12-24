// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "test_framework.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace macha::test {

// Gives each connection the next answer, and keeps what was asked.
class OneAnswerServer {
  public:
    explicit OneAnswerServer(std::vector<std::string> answers) : answers_(std::move(answers)) {
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE(listener_ >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof address;
        REQUIRE(::bind(listener_, reinterpret_cast<sockaddr*>(&address), size) == 0);
        REQUIRE(::listen(listener_, 4) == 0);
        REQUIRE(::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size) == 0);
        url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
        thread_ = std::thread([this] { serve(); });
    }
    ~OneAnswerServer() {
        ::shutdown(listener_, SHUT_RDWR);
        join();
        ::close(listener_);
    }
    // Every answer given; what was asked may then be read.
    void join() {
        if (thread_.joinable())
            thread_.join();
    }

    std::string url;
    std::vector<std::string> asked;

  private:
    void serve() {
        for (const auto& answer : answers_) {
            const int peer = ::accept(listener_, nullptr, nullptr);
            if (peer < 0)
                return;
            std::string request;
            char piece[4096];
            while (request.find("\r\n\r\n") == std::string::npos) {
                const auto got = ::read(peer, piece, sizeof piece);
                if (got <= 0)
                    break;
                request.append(piece, static_cast<size_t>(got));
            }
            asked.push_back(request);
            (void)::send(peer, answer.data(), answer.size(), 0);
            ::close(peer);
        }
    }

    std::vector<std::string> answers_;
    int listener_{-1};
    std::thread thread_;
};

inline std::string answer(std::string_view status, std::string_view headers,
                          std::string_view body) {
    return "HTTP/1.1 " + std::string(status) +
           "\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" +
           std::string(headers) + "\r\n" + std::string(body);
}

} // namespace macha::test
