// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_session.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace macha {

using std::chrono::milliseconds;
using State = LiveSessionStatus::State;

// One connection's output. It ends the connection once nobody watches.
class LiveSession::Sink final : public LiveIngestSink {
  public:
    Sink(LiveSession& session, std::stop_source& stop) : session_(session), stop_(stop) {}

    void tracks(std::vector<LiveTrack> tracks) override {
        Lock lock(session_.mutex_);
        session_.tracks_ = std::move(tracks);
    }
    bool wants(MediaContainer container) override {
        Lock lock(session_.mutex_);
        return session_.wanted_.contains(container) && !session_.refused_.contains(container);
    }
    void cannot(MediaContainer container, std::string reason) override {
        session_.logger_.warn("live channel " + session_.name_ + " cannot be shown in " +
                              media_container_name(container) + ": " + reason);
        {
            Lock lock(session_.mutex_);
            session_.refused_.insert_or_assign(container, std::move(reason));
        }
        session_.window(container).finish();
    }
    void init(MediaContainer container, Bytes init) override {
        session_.window(container).start_run(std::move(init));
    }
    void segment(MediaContainer container, Bytes segment, milliseconds duration,
                 int64_t start_unix_ms) override {
        session_.window(container).publish(std::move(segment), duration, start_unix_ms);
        if (!std::exchange(live_, true)) {
            session_.retry_.succeeded();
            session_.moments_.before_segment_lock();
            {
                Lock lock(session_.mutex_);
                if (session_.status_.state == State::ended)
                    return;
                session_.status_ = {State::live, false, {}};
            }
            session_.logger_.info("live channel " + session_.name_ + " is live");
        }
        if (session_.end_if_unwatched())
            stop_.request_stop();
    }

  private:
    LiveSession& session_;
    std::stop_source& stop_;
    bool live_{};
};

LiveSession::LiveSession(std::string name, std::string channel, LiveSource& source,
                         LiveIngest& ingest, LiveWindowLimits limits, RetainedMemoryLedger& ledger,
                         const TimeSource& time, Logger& logger, LiveSessionTimes times,
                         LiveSessionMoments moments)
    : name_(std::move(name)), channel_(std::move(channel)), source_(source), ingest_(ingest),
      time_(time), logger_(logger), times_(times), moments_(std::move(moments)),
      fmp4_(name_, MediaContainer::fmp4, limits, ledger, logger),
      mpegts_(name_, MediaContainer::mpegts, limits, ledger, logger),
      mailbox_(std::make_shared<Mailbox>()), watched_(time.now()) {}

bool LiveSession::join(MediaContainer container) {
    Lock lock(mutex_);
    if (refused_.contains(container))
        return false;
    wanted_.insert(container);
    watched_ = time_.now();
    return status_.state != State::ended;
}

LiveWindow::Awaited LiveSession::object(MediaContainer container, std::string_view name,
                                        std::function<void()> wake) {
    join(container);
    return window(container).object(name, std::move(wake));
}

LiveWindow::Awaited LiveSession::playlist(MediaContainer container, std::function<void()> wake) {
    join(container);
    return window(container).playlist(std::move(wake));
}

LiveWindow& LiveSession::window(MediaContainer container) {
    return container == MediaContainer::mpegts ? mpegts_ : fmp4_;
}

const LiveWindow& LiveSession::window(MediaContainer container) const {
    return container == MediaContainer::mpegts ? mpegts_ : fmp4_;
}

bool LiveSession::ready(MediaContainer container) const {
    return window(container).ready();
}

void LiveSession::finish_windows() {
    fmp4_.finish();
    mpegts_.finish();
}

LiveSessionStatus LiveSession::status() const {
    Lock lock(mutex_);
    return status_;
}

LiveSessionStatus LiveSession::status(MediaContainer container) const {
    Lock lock(mutex_);
    if (const auto refused = refused_.find(container); refused != refused_.end())
        return {State::ended, true, refused->second};
    return status_;
}

std::vector<LiveTrack> LiveSession::tracks() const {
    Lock lock(mutex_);
    return tracks_;
}

uint64_t LiveSession::held_bytes() const {
    return fmp4_.held_bytes() + mpegts_.held_bytes();
}

void LiveSession::close(const std::string& reason) {
    end(false, reason);
    moments_.before_stop_request();
    closing_.request_stop();
    {
        // run() is either before its check or already waiting.
        const Lock lock(mailbox_->mutex);
    }
    mailbox_->changed.notify_all();
}

void LiveSession::run(const std::stop_token& stop) {
    while (const auto wait = step(stop)) {
        Lock lock(mailbox_->mutex);
        mailbox_->changed.wait_for(
            lock.native(), stop, *wait, [this]() MACHA_REQUIRES(mailbox_->mutex) {
                return mailbox_->answer.has_value() || closing_.stop_requested();
            });
    }
}

std::optional<milliseconds> LiveSession::step(const std::stop_token& stop) {
    if (stop.stop_requested())
        end(false, "the node is stopping");
    if (end_if_unwatched() || status().state == State::ended) {
        close_request();
        return std::nullopt;
    }
    if (!request_) {
        if (time_.now() < due_)
            return until(due_);
        try {
            ask();
        } catch (const std::exception& error) {
            lost(error.what());
            return milliseconds{0};
        }
    }
    std::optional<LiveOpenResult> answer;
    {
        Lock lock(mailbox_->mutex);
        answer.swap(mailbox_->answer);
    }
    if (!answer) {
        Lock lock(mutex_);
        return until(watched_ + times_.linger);
    }
    if (const auto* failed = std::get_if<LiveOpenFailed>(&*answer)) {
        request_.reset();
        if (failed->why == LiveOpenFailed::Why::refused)
            end(true, failed->reason);
        else
            lost(failed->reason);
    } else {
        connect(std::get<LiveStream>(*answer), stop);
        close_request();
    }
    return milliseconds{0};
}

void LiveSession::ask() {
    uint64_t attempt = 0;
    {
        Lock lock(mailbox_->mutex);
        attempt = ++mailbox_->attempt;
        mailbox_->answer.reset();
    }
    request_ = source_.open(channel_, [mailbox = mailbox_, attempt](LiveOpenResult result) {
        {
            Lock lock(mailbox->mutex);
            if (mailbox->attempt != attempt)
                return;
            mailbox->answer = std::move(result);
        }
        mailbox->changed.notify_all();
    });
}

void LiveSession::connect(const LiveStream& stream, const std::stop_token& stop) {
    std::stop_source connection;
    const std::stop_callback pass_on(stop, [&connection] { connection.request_stop(); });
    const std::stop_callback closed(closing_.get_token(),
                                    [&connection] { connection.request_stop(); });
    Sink sink(*this, connection);
    LiveIngestEnd ended;
    try {
        ended = ingest_.read(stream, sink, connection.get_token());
    } catch (const std::exception& error) {
        // A segment on its way when close() finished the windows ends here too.
        ended = {LiveIngestEnd::Why::lost, error.what()};
    }
    if (connection.stop_requested())
        return;
    if (ended.why == LiveIngestEnd::Why::unusable)
        end(true, ended.reason);
    else
        lost(ended.reason);
}

void LiveSession::lost(const std::string& why) {
    const auto now = time_.now();
    const auto wait = retry_.failed(times_.reconnect, now).value_or(times_.reconnect.max_backoff);
    due_ = now + wait;
    {
        Lock lock(mutex_);
        if (status_.state == State::ended)
            return;
        status_ = {State::connecting, false, why};
    }
    logger_.warn("live channel " + name_ + " is not live: " + why + "; it is tried again in " +
                 std::to_string(wait.count()) + " ms");
}

void LiveSession::end(bool refused, const std::string& reason) {
    {
        Lock lock(mutex_);
        if (status_.state == State::ended)
            return;
        status_ = {State::ended, refused, reason};
    }
    finish_windows();
    if (refused)
        logger_.warn("live channel " + name_ + " cannot be shown: " + reason);
    else
        logger_.info("live channel " + name_ + " is closed: " + reason);
}

bool LiveSession::end_if_unwatched() {
    {
        // Decided under the lock join() takes, so a viewer is never let into a
        // session that is ending.
        Lock lock(mutex_);
        if (status_.state == State::ended || time_.now() < watched_ + times_.linger)
            return false;
        status_ = {State::ended, false, {}};
    }
    finish_windows();
    logger_.info("live channel " + name_ + " is closed: nobody is watching");
    return true;
}

// Never under a millisecond while `due` is still to come.
milliseconds LiveSession::until(Clock::time_point due) const {
    return std::max(milliseconds{0}, std::chrono::ceil<milliseconds>(due - time_.now()));
}

void LiveSession::close_request() {
    if (const auto request = std::exchange(request_, std::nullopt))
        source_.close(*request);
}

} // namespace macha
