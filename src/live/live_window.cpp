// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_window.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace macha {

namespace {

using std::chrono::milliseconds;

constexpr std::string_view segment_prefix = "segment-";

std::string init_name(uint64_t run) {
    return "init-" + std::to_string(run) + ".mp4";
}

std::string utc(int64_t unix_ms) {
    const std::chrono::sys_time<milliseconds> at{milliseconds{unix_ms}};
    const auto day = std::chrono::floor<std::chrono::days>(at);
    const std::chrono::year_month_day date{day};
    const std::chrono::hh_mm_ss time{at - day};
    char text[64];
    std::snprintf(
        text, sizeof text, "%04d-%02u-%02uT%02d:%02d:%02d.%03dZ", static_cast<int>(date.year()),
        static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
        static_cast<int>(time.hours().count()), static_cast<int>(time.minutes().count()),
        static_cast<int>(time.seconds().count()), static_cast<int>(time.subseconds().count()));
    return text;
}

std::string seconds_of(milliseconds duration) {
    char text[32];
    std::snprintf(text, sizeof text, "%lld.%03d", static_cast<long long>(duration.count() / 1000),
                  static_cast<int>(duration.count() % 1000));
    return text;
}

LiveWindowLimits checked(LiveWindowLimits limits) {
    if (limits.target < std::chrono::seconds{1})
        throw std::invalid_argument("a live window's target is under a second");
    if (limits.listed < 3 * limits.target)
        throw std::invalid_argument("a live window lists less than three targets");
    return limits;
}

struct Charged {
    RetainedMemoryLedger::Lease lease;
    Bytes bytes;
};

} // namespace

LiveWindow::LiveWindow(std::string name, MediaContainer container, LiveWindowLimits limits,
                       RetainedMemoryLedger& ledger, Logger& logger)
    : name_(std::move(name)), container_(container), limits_(checked(limits)), ledger_(ledger),
      logger_(logger) {}

std::shared_ptr<const Bytes> LiveWindow::charged(Bytes bytes, milliseconds coming) {
    if (bytes.empty())
        return std::make_shared<const Bytes>();
    constexpr auto work = WorkClass::foreground;
    constexpr auto owner = MemoryOwner::playback_segment;
    auto lease = ledger_.try_acquire(work, owner, bytes.size());
    while (!lease) {
        bool listed = false;
        {
            Lock lock(mutex_);
            listed = unlisted_ == 0;
            if (!shorten(coming))
                break;
        }
        if (listed && !std::exchange(short_, true))
            logger_.warn("live channel " + name_ + " keeps less than its " +
                         std::to_string(limits_.listed.count()) +
                         " s: the node's retained memory is full");
        lease = ledger_.try_acquire(work, owner, bytes.size());
    }
    // At its shortest the window takes the bytes all the same. They are on the
    // heap already, so the ledger is told and others wait for them to go.
    if (!lease)
        lease = ledger_.restore(work, owner, bytes.size());
    auto held = std::make_shared<const Charged>(Charged{std::move(*lease), std::move(bytes)});
    return {held, &held->bytes};
}

void LiveWindow::start_run(Bytes init) {
    auto held = charged(std::move(init), milliseconds{0});
    Lock lock(mutex_);
    // A run that gave no segment was in no playlist, so its number is used again.
    uint64_t number = 0;
    if (!segments_.empty())
        number = segments_.back().run->number + 1;
    run_ = std::make_shared<const Run>(Run{number, std::move(held)});
}

void LiveWindow::publish(Bytes segment, milliseconds duration, int64_t start_unix_ms) {
    if (duration <= milliseconds{0} || duration > limits_.target)
        throw std::invalid_argument("a live segment's duration does not fit the target");
    auto bytes = charged(std::move(segment), duration);
    Wakers wakers;
    bool full = false;
    {
        Lock lock(mutex_);
        if (!run_ || finished_)
            throw std::logic_error("a live segment outside a run");
        const bool first = segments_.empty() || segments_.back().run != run_;
        bytes_ += bytes->size() + (first ? run_->init->size() : 0);
        listed_ += duration;
        held_ += duration;
        segments_.push_back({next_++, run_, first, std::move(bytes), duration, start_unix_ms});
        full = trim();
        wakers.swap(wakers_);
    }
    if (full && std::exchange(short_, false))
        logger_.info("live channel " + name_ + " is back to its full length");
    for (const auto& wake : wakers)
        wake();
}

void LiveWindow::finish() {
    Wakers wakers;
    {
        Lock lock(mutex_);
        finished_ = true;
        wakers.swap(wakers_);
    }
    for (const auto& wake : wakers)
        wake();
}

bool LiveWindow::trim() {
    bool full = false;
    while (listed_ - segments_[unlisted_].duration >= limits_.listed) {
        listed_ -= segments_[unlisted_++].duration;
        full = true;
    }
    // A playlist read just before a segment left it is still being played for
    // as long as that playlist and the segment last (RFC 8216, 6.2.2).
    while (unlisted_ > 0 &&
           held_ - listed_ - segments_.front().duration >= limits_.listed + limits_.target)
        drop_oldest();
    while (bytes_ > limits_.max_bytes) {
        full = true;
        if (!shorten(milliseconds{0}))
            break;
    }
    return full;
}

bool LiveWindow::shorten(milliseconds coming) {
    if (unlisted_ == 0) {
        if (segments_.empty() || listed_ + coming - segments_.front().duration < 3 * limits_.target)
            return false;
        listed_ -= segments_.front().duration;
        ++unlisted_;
    }
    drop_oldest();
    return true;
}

void LiveWindow::drop_oldest() {
    const auto oldest = std::move(segments_.front());
    segments_.pop_front();
    --unlisted_;
    held_ -= oldest.duration;
    bytes_ -= oldest.bytes->size();
    if (segments_.front().run != oldest.run)
        bytes_ -= oldest.run->init->size();
}

std::string LiveWindow::segment_name(uint64_t number) const {
    char digits[24];
    std::snprintf(digits, sizeof digits, "%06llu", static_cast<unsigned long long>(number));
    return std::string(segment_prefix) + digits +
           (container_ == MediaContainer::mpegts ? ".ts" : ".m4s");
}

LiveWindow::Awaited LiveWindow::object(std::string_view name, std::function<void()> wake) {
    if (!name.starts_with(segment_prefix)) {
        Lock lock(mutex_);
        // Named only by a playlist that lists its run, so it is here or gone.
        for (const auto& segment : segments_)
            if (container_ != MediaContainer::mpegts && init_name(segment.run->number) == name)
                return {segment.run->init, false};
        return {nullptr, true};
    }
    const auto digits = name.substr(segment_prefix.size());
    uint64_t number = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    if (parsed.ec != std::errc{} || segment_name(number) != name)
        return {nullptr, true};
    Lock lock(mutex_);
    const uint64_t first = next_ - segments_.size();
    if (number >= first && number < next_)
        return {segments_[number - first].bytes, false};
    // A player asks at most for the one after the last it was told of.
    if (number != next_ || finished_)
        return {nullptr, true};
    wakers_.push_back(std::move(wake));
    return {};
}

LiveWindow::Awaited LiveWindow::playlist(std::function<void()> wake) {
    Lock lock(mutex_);
    if (segments_.empty()) {
        if (!finished_)
            wakers_.push_back(std::move(wake));
        return {nullptr, finished_};
    }
    const auto text = playlist_text();
    return {std::make_shared<const Bytes>(text.begin(), text.end()), false};
}

std::string LiveWindow::playlist_text() const {
    const auto& oldest = segments_[unlisted_];
    // How many discontinuity marks have left the playlist: every run but the
    // first has one, at its first segment.
    const auto runs_left = oldest.run->number - (oldest.first_of_run && oldest.run->number ? 1 : 0);
    const bool mpegts = container_ == MediaContainer::mpegts;
    std::string out = "#EXTM3U\n#EXT-X-VERSION:";
    out += mpegts ? "3" : "7";
    out += "\n#EXT-X-TARGETDURATION:" + std::to_string(limits_.target.count());
    out += "\n#EXT-X-MEDIA-SEQUENCE:" + std::to_string(oldest.number);
    out += "\n#EXT-X-DISCONTINUITY-SEQUENCE:" + std::to_string(runs_left) + "\n";
    for (size_t at = unlisted_; at < segments_.size(); ++at) {
        const auto& segment = segments_[at];
        if (segment.first_of_run && segment.run->number)
            out += "#EXT-X-DISCONTINUITY\n";
        if (!mpegts && (at == unlisted_ || segment.first_of_run))
            out += "#EXT-X-MAP:URI=\"" + init_name(segment.run->number) + "\"\n";
        out += "#EXT-X-PROGRAM-DATE-TIME:" + utc(segment.start_unix_ms) + "\n";
        out += "#EXTINF:" + seconds_of(segment.duration) + ",\n";
        out += segment_name(segment.number) + "\n";
    }
    if (finished_)
        out += "#EXT-X-ENDLIST\n";
    return out;
}

bool LiveWindow::ready() const {
    Lock lock(mutex_);
    return !segments_.empty() && !finished_;
}

uint64_t LiveWindow::held_bytes() const {
    Lock lock(mutex_);
    return bytes_;
}

} // namespace macha
