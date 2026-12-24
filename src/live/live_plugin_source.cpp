// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_plugin_source.hpp"

#include <algorithm>
#include <utility>

namespace macha {
namespace {

LiveOpenResult unavailable(std::string reason) {
    return LiveOpenFailed{LiveOpenFailed::Why::unavailable, std::move(reason)};
}

template <class... F> struct Overloaded : F... {
    using F::operator()...;
};
template <class... F> Overloaded(F...) -> Overloaded<F...>;

} // namespace

LivePluginSource::LivePluginSource(std::string name, const Json::Object& config,
                                   PluginProcess& process, LiveChannels& channels,
                                   const TimeSource& time, Logger& logger, LivePluginTimes times)
    : name_(std::move(name)), hello_(live_hello_line(config)), process_(process),
      channels_(channels), time_(time), logger_(logger), times_(times) {}

uint64_t LivePluginSource::open(std::string channel, Opened opened) {
    uint64_t request = 0;
    {
        Lock lock(mutex_);
        request = ++last_request_;
        if (!finished_) {
            asked_.emplace(
                request, Request{std::move(channel), std::move(opened), time_.now() + times_.open});
            opened = nullptr;
        }
    }
    if (opened)
        opened(unavailable("the source is stopped"));
    else
        process_.wake();
    return request;
}

void LivePluginSource::close(uint64_t request) {
    {
        Lock lock(mutex_);
        if (finished_ || asked_.erase(request) != 0)
            return;
        closed_.push_back(request);
    }
    process_.wake();
}

void LivePluginSource::run(const std::stop_token& stop) {
    const std::stop_callback wake(stop, [this] { process_.wake(); });
    while (!stop.stop_requested())
        step();
    finish();
}

void LivePluginSource::finish() {
    {
        Lock lock(mutex_);
        finished_ = true;
    }
    end_plugin("the source is stopped");
}

void LivePluginSource::step() {
    if (state_ == State::down && time_.now() >= due_)
        start_plugin();
    take_requests();
    expire_requests();
    if (state_ == State::greeting && time_.now() >= due_)
        fail("it did not say hello in time");
    const auto read = process_.read(time_to_next());
    if (state_ == State::down)
        return;
    if (read.event == PluginProcess::Event::ended)
        fail(read.text);
    else if (read.event == PluginProcess::Event::output)
        take_output(read.text);
}

void LivePluginSource::start_plugin() {
    if (const auto error = process_.start()) {
        fail("it could not be started: " + *error);
        return;
    }
    state_ = State::greeting;
    due_ = time_.now() + times_.hello;
    send(hello_);
}

void LivePluginSource::take_requests() {
    std::map<uint64_t, Request> asked;
    std::vector<uint64_t> closed;
    {
        Lock lock(mutex_);
        asked.swap(asked_);
        closed.swap(closed_);
    }
    for (const auto request : closed)
        if (waiting_.erase(request) + streams_.erase(request) != 0)
            send(live_close_line(request));
    for (auto& [number, request] : asked) {
        if (state_ != State::ready) {
            request.opened(unavailable("the source is not running"));
            continue;
        }
        const auto line = live_open_line(number, request.channel);
        waiting_.emplace(number, std::move(request));
        send(line);
    }
}

void LivePluginSource::expire_requests() {
    const auto now = time_.now();
    std::vector<std::pair<uint64_t, Request>> late;
    for (auto at = waiting_.begin(); at != waiting_.end();) {
        if (now < at->second.deadline) {
            ++at;
            continue;
        }
        late.emplace_back(at->first, std::move(at->second));
        at = waiting_.erase(at);
    }
    for (auto& [number, request] : late) {
        request.opened(unavailable("the source did not answer in time"));
        send(live_close_line(number));
    }
}

// How long nothing is due; unset when only an event can bring work.
std::optional<std::chrono::milliseconds> LivePluginSource::time_to_next() const {
    std::optional<Clock::time_point> next;
    if (state_ != State::ready)
        next = due_;
    for (const auto& [number, request] : waiting_)
        next = next ? std::min(*next, request.deadline) : request.deadline;
    if (!next)
        return std::nullopt;
    return std::max(std::chrono::milliseconds{0},
                    std::chrono::ceil<std::chrono::milliseconds>(*next - time_.now()));
}

void LivePluginSource::take_output(std::string_view bytes) {
    // A message can end the plugin, and the rest of its output with it.
    while (state_ != State::down) {
        const auto end = bytes.find('\n');
        const auto part = bytes.substr(0, end);
        if (part.size() > live_line_max_bytes - line_.size()) {
            fail("it sent a line that is too long");
            return;
        }
        line_ += part;
        if (end == std::string_view::npos)
            return;
        bytes.remove_prefix(end + 1);
        try {
            take_message(parse_live_message(std::exchange(line_, {})));
        } catch (const LiveProtocolError& error) {
            fail(std::string("it broke the protocol: ") + error.what());
        }
    }
}

void LivePluginSource::take_message(LiveMessage message) {
    if (std::holds_alternative<LiveHello>(message) != (state_ == State::greeting))
        throw LiveProtocolError("hello is its first message and said once");
    const auto answer = [this](uint64_t number, LiveOpenResult result) {
        // One no longer waiting was closed or answered late.
        if (auto request = waiting_.extract(number))
            request.mapped().opened(std::move(result));
    };
    std::visit(Overloaded{
                   [&](LiveHello&) {
                       state_ = State::ready;
                       retry_.succeeded();
                       channels_.set_available(name_, true);
                       logger_.info("live source " + name_ + " is running");
                   },
                   [&](LiveChannelsUpdate& update) {
                       channels_.set_channels(name_, std::move(update.channels));
                   },
                   [&](LiveGuideUpdate& update) {
                       if (!channels_.set_guide(name_, std::move(update)))
                           not_kept("a guide");
                   },
                   [&](LiveGraphicsUpdate& update) {
                       if (!channels_.set_graphics(name_, std::move(update)))
                           not_kept("graphics");
                   },
                   [&](LiveStreamOpened& opened) {
                       if (waiting_.contains(opened.request))
                           streams_.insert(opened.request);
                       answer(opened.request,
                              LiveStream{std::move(opened.url), std::move(opened.headers)});
                   },
                   [&](LiveStreamRefused& refused) {
                       answer(refused.request, LiveOpenFailed{LiveOpenFailed::Why::refused,
                                                              std::move(refused.reason)});
                   },
               },
               message);
}

void LivePluginSource::send(const std::string& line) {
    if (state_ != State::down && !process_.write(line))
        fail("it does not read what it is sent");
}

void LivePluginSource::fail(const std::string& why) {
    end_plugin("the source stopped running");
    const auto now = time_.now();
    const auto backoff = retry_.failed(times_.restart, now);
    due_ = now + backoff.value_or(times_.restart.failure_window);
    const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(due_ - now).count();
    const auto text = "live source " + name_ + " is down: " + why + "; it is started again in " +
                      std::to_string(wait) + " ms";
    if (backoff)
        logger_.warn(text);
    else
        logger_.error(text);
}

void LivePluginSource::end_plugin(const std::string& why) {
    process_.stop();
    state_ = State::down;
    line_ = {};
    streams_.clear();
    told_not_kept_ = false;
    channels_.set_available(name_, false);
    auto unanswered = std::exchange(waiting_, {});
    {
        Lock lock(mutex_);
        unanswered.merge(asked_);
        closed_.clear();
    }
    for (auto& [number, request] : unanswered)
        request.opened(unavailable(why));
}

void LivePluginSource::not_kept(std::string_view what) {
    if (std::exchange(told_not_kept_, true))
        return;
    logger_.warn("live source " + name_ + " sent " + std::string(what) +
                 " that is not kept: the channel is not in its list, or it has sent too much");
}

} // namespace macha
