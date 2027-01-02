// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/media_information.hpp"
#include "catalogue/skip_segments.hpp"
#include "json.hpp"
#include "log.hpp"
#include "metadata/namespace_tree.hpp"

#include "diagnostics.hpp"
#include "log.hpp"
#include "supervised.hpp"

#include <algorithm>
#include <stdexcept>

namespace macha {
namespace {

class InformationInput final : public MediaInput {
    std::shared_ptr<ReadHandle> handle_;
    uint64_t size_{};

  public:
    InformationInput(std::shared_ptr<ReadHandle> handle, uint64_t size)
        : handle_(std::move(handle)), size_(size) {}
    uint64_t size() const override {
        return size_;
    }
    size_t read(uint64_t offset, std::span<uint8_t> destination, Clock::time_point deadline,
                std::shared_ptr<std::atomic_bool> cancelled) override {
        if (offset >= size_)
            return 0;
        const auto wanted =
            static_cast<size_t>(std::min<uint64_t>(destination.size(), size_ - offset));
        return handle_->read(offset, destination.first(wanted), deadline, cancelled);
    }
};

class InformationPreempted final : public std::runtime_error {
  public:
    InformationPreempted() : std::runtime_error("media information scan yielded to playback") {}
};

bool pending(CatalogueHintState state) {
    return state == CatalogueHintState::queued || state == CatalogueHintState::processing ||
           state == CatalogueHintState::deferred;
}

size_t profile_weight(std::string_view media_id, const MediaProbeResult& probe) {
    size_t bytes = media_id.size() + sizeof(probe) + probe.format.capacity();
    for (const auto& stream : probe.streams)
        bytes += sizeof(stream) + stream.codec.capacity() + stream.profile.capacity() +
                 stream.language.capacity();
    return bytes;
}

} // namespace

struct MediaInformationService::Flight {
    Mutex mutex;
    std::condition_variable cv;
    bool owner MACHA_GUARDED_BY(mutex){};
    bool owner_foreground MACHA_GUARDED_BY(mutex){};
    bool foreground_takeover MACHA_GUARDED_BY(mutex){};
    bool complete MACHA_GUARDED_BY(mutex){};
    std::optional<MediaProbeResult> result MACHA_GUARDED_BY(mutex);
    std::exception_ptr error MACHA_GUARDED_BY(mutex);
    std::shared_ptr<std::atomic_bool> cancelled MACHA_GUARDED_BY(mutex);
};

MediaInformationService::MediaInformationService(FileSystem& fs, CatalogueManager& catalogue,
                                                 std::shared_ptr<MediaEngine> engine,
                                                 const std::filesystem::path& state_path,
                                                 ProfilePublisher profile_publisher,
                                                 std::string sweep_key)
    : fs_(fs), catalogue_(catalogue), engine_(std::move(engine)),
      hints_(state_path / "media-information"), profile_publisher_(std::move(profile_publisher)),
      sweep_key_(std::move(sweep_key)) {}

MediaInformationService::~MediaInformationService() {
    stop();
}

void MediaInformationService::queue_publication_locked(std::string media_id,
                                                       MediaProbeResult probe) {
    const auto weight = profile_weight(media_id, probe);
    if (weight > max_pending_publication_bytes_) {
        flights_.erase(media_id);
        return;
    }
    if (auto found = pending_publications_.find(media_id); found != pending_publications_.end()) {
        pending_publication_bytes_ -= profile_weight(found->first, found->second);
        found->second = std::move(probe);
        pending_publication_bytes_ += weight;
        return;
    }
    while (!pending_publications_.empty() &&
           (pending_publications_.size() >= max_pending_publications_ ||
            pending_publication_bytes_ > max_pending_publication_bytes_ - weight)) {
        auto victim = pending_publications_.begin();
        pending_publication_bytes_ -= profile_weight(victim->first, victim->second);
        flights_.erase(victim->first);
        pending_publications_.erase(victim);
    }
    pending_publications_.emplace(std::move(media_id), std::move(probe));
    pending_publication_bytes_ += weight;
}

void MediaInformationService::start() {
    if (started_ || !engine_ || !engine_->status().available)
        return;
    worker_ = std::jthread([this](const std::stop_token& stop) {
        run_supervised_loop("media-information", stop, [this, stop] { loop(stop); });
    });
    started_ = true;
}

void MediaInformationService::request_stop() {
    if (worker_.joinable()) {
        worker_.request_stop();
        cv_.notify_all();
    }
}

void MediaInformationService::stop() {
    request_stop();
    if (worker_.joinable())
        worker_.join();
    started_ = false;
}

std::optional<std::pair<std::string, FsEntry>>
MediaInformationService::source_for(std::string_view media_id) const {
    // The filesystem's index from media id to path: no walk.
    auto found = fs_.find_media(media_id);
    if (!found || found->second.type != EntryType::file || !found->second.size)
        return {};
    return found;
}

bool MediaInformationService::media_is_live(std::string_view media_id) const {
    return source_for(media_id).has_value();
}

size_t MediaInformationService::request(const std::vector<std::string>& media_ids, int priority,
                                        const std::string& source) {
    if (media_ids.empty() || !engine_ || !engine_->status().available)
        return 0;
    std::set<std::string> wanted(media_ids.begin(), media_ids.end());
    for (auto it = wanted.begin(); it != wanted.end();) {
        if (catalogue_.media_profile(*it))
            it = wanted.erase(it);
        else
            ++it;
    }
    if (wanted.empty())
        return 0;
    auto view = fs_.available_snapshot_view();
    if (!view)
        return 0;

    const auto existing = hints_.list();
    std::map<std::string, CatalogueHint, std::less<>> by_path;
    for (const auto& hint : existing)
        by_path.emplace(hint.path, hint);
    std::vector<CatalogueHintSubmission> submissions;
    size_t outstanding = 0;
    for (const auto& media_id : wanted) {
        const auto source_file = source_for(media_id);
        if (!source_file)
            continue;
        const auto& path = source_file->first;
        if (auto found = by_path.find(path); found != by_path.end()) {
            const auto& hint = found->second;
            const bool same =
                std::any_of(hint.origins.begin(), hint.origins.end(), [&](const auto& origin) {
                    return origin.source.starts_with("media-information") &&
                           origin.source_ref == media_id;
                });
            if (same) {
                if (pending(hint.state)) {
                    ++outstanding;
                    if (priority > hint.priority)
                        submissions.push_back({path, source, media_id, priority});
                }
                continue;
            }
        }
        submissions.push_back({path, source, media_id, priority});
    }
    outstanding += hints_.submit_many(std::move(submissions)).size();
    cv_.notify_all();
    return outstanding;
}

bool MediaInformationService::request_path(std::string path, int priority, std::string source) {
    path = normalize_path(path);
    auto view = fs_.available_snapshot_view();
    if (!view)
        return false;
    auto nodes = fs_.namespace_nodes();
    auto found = namespace_entry(*view->snapshot, &nodes, path);
    if (!found || found->type != EntryType::file || !found->size)
        return false;
    const auto media_id = file_media_id(*found);
    if (catalogue_.media_profile(media_id))
        return true;
    (void)hints_.submit(path, std::move(source), media_id, priority);
    cv_.notify_all();
    return true;
}

MediaProbeResult MediaInformationService::resolve(const std::string& media_id,
                                                  const std::string& path, const FsEntry& entry,
                                                  bool foreground, Clock::time_point deadline) {
    if (auto stored = catalogue_.media_profile(media_id))
        return *stored;
    if (!engine_ || !engine_->status().available)
        throw MediaEngineUnavailable();

    std::shared_ptr<Flight> flight;
    {
        Lock lock(mutex_);
        auto [it, _] = flights_.try_emplace(media_id, std::make_shared<Flight>());
        flight = it->second;
    }

    for (;;) {
        bool owner = false;
        {
            Lock lock(flight->mutex);
            if (flight->complete) {
                if (flight->error)
                    std::rethrow_exception(flight->error);
                auto result = flight->result;
                if (!result)
                    throw std::logic_error("media scan completed without a result");
                return std::move(*result);
            }
            if (!flight->owner) {
                flight->owner = true;
                flight->owner_foreground = foreground;
                flight->foreground_takeover = false;
                flight->cancelled = std::make_shared<std::atomic_bool>(false);
                owner = true;
            } else if (foreground && !flight->owner_foreground) {
                flight->foreground_takeover = true;
                if (flight->cancelled)
                    flight->cancelled->store(true);
                flight->cv.wait_until(lock.native(), deadline, [&]() MACHA_REQUIRES(flight->mutex) {
                    return flight->complete || !flight->owner;
                });
                if (!flight->complete && flight->owner)
                    throw std::runtime_error("timed out taking over speculative media scan");
                continue;
            } else {
                if (!flight->cv.wait_until(
                        lock.native(), deadline,
                        [&]() MACHA_REQUIRES(flight->mutex) { return flight->complete; }))
                    throw std::runtime_error("timed out waiting for concurrent media scan");
                if (flight->error)
                    std::rethrow_exception(flight->error);
                auto result = flight->result;
                if (!result)
                    throw std::logic_error("media scan completed without a result");
                return std::move(*result);
            }
        }
        if (!owner)
            continue;

        try {
            const auto frame = foreground ? FrameType::foreground : FrameType::speculative;
            std::shared_ptr<std::atomic_bool> cancellation;
            {
                Lock lock(flight->mutex);
                cancellation = flight->cancelled;
            }
            MediaSource source{
                media_id, path, entry.size,
                [this, entry, path, frame](MediaReadPurpose) -> std::shared_ptr<MediaInput> {
                    return std::make_shared<InformationInput>(
                        fs_.open_read(entry, path, frame == FrameType::foreground, frame),
                        entry.size);
                },
                cancellation};
            auto remaining = std::max(
                std::chrono::milliseconds(1),
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()));
            auto result = engine_->probe(source, remaining);
            {
                Lock lock(flight->mutex);
                if (!foreground && flight->foreground_takeover)
                    throw InformationPreempted();
                flight->result = result;
                flight->complete = true;
                flight->owner = false;
            }
            flight->cv.notify_all();
            {
                Lock lock(mutex_);
                queue_publication_locked(media_id, result);
            }
            cv_.notify_all();
            return result;
        } catch (const InformationPreempted&) {
            {
                Lock lock(flight->mutex);
                flight->owner = false;
            }
            flight->cv.notify_all();
            throw;
        } catch (...) {
            bool preempted = false;
            {
                Lock lock(flight->mutex);
                preempted = !foreground && flight->cancelled && flight->cancelled->load() &&
                            flight->foreground_takeover;
                flight->owner = false;
                if (!preempted) {
                    flight->error = std::current_exception();
                    flight->complete = true;
                }
            }
            flight->cv.notify_all();
            if (preempted)
                throw InformationPreempted();
            {
                Lock lock(mutex_);
                auto it = flights_.find(media_id);
                if (it != flights_.end() && it->second == flight)
                    flights_.erase(it);
            }
            throw;
        }
    }
}

MediaProbeResult MediaInformationService::resolve_playback(const std::string& media_id,
                                                           const std::string& path,
                                                           const FsEntry& entry,
                                                           Clock::time_point deadline) {
    return resolve(media_id, path, entry, true, deadline);
}

void MediaInformationService::process_hint(const CatalogueHint& hint, const std::stop_token& stop) {
    auto origin = std::find_if(hint.origins.begin(), hint.origins.end(), [](const auto& value) {
        return value.source.starts_with("media-information");
    });
    if (origin == hint.origins.end()) {
        hints_.fail(hint.id, "no_immutable_identity",
                    "media-information hint has no immutable identity");
        return;
    }
    const auto media_id = origin->source_ref;
    try {
        if (catalogue_.media_profile(media_id)) {
            hints_.mark_catalogued(hint.id, "media-information", media_id, {}, "already_stored");
            return;
        }
        auto source = source_for(media_id);
        if (!source) {
            hints_.mark_no_match(hint.id, "media-information", media_id, "media_not_live");
            request_prune();
            return;
        }
        auto deadline = Clock::now() + std::chrono::seconds(30);
        (void)resolve(media_id, source->first, source->second, false, deadline);
        hints_.mark_catalogued(hint.id, "media-information", media_id, {}, "profile_prepared");
        {
            Lock lock(mutex_);
            skip_sweep_requested_ = true;
        }
        // Prebuild the keyframe index; on failure the route builds it on demand.
        try {
            (void)keyframe_index(media_id, Clock::now() + std::chrono::seconds(30));
            // NOLINTNEXTLINE(bugprone-empty-catch): no index for this media, nothing to build
        } catch (const KeyframeIndexUnsupported&) {
        } catch (const std::exception& e) {
            if (!stop.stop_requested())
                Log::debug("media keyframe index deferred media=" + media_id +
                           " error=" + e.what());
        }
    } catch (const InformationPreempted&) {
        hints_.defer(hint.id, "yielded_to_playback", "yielded to playback", 0);
    } catch (const std::exception& e) {
        if (!stop.stop_requested())
            hints_.record_failure(hint.id, "media_information_error", e.what(), 0, 3);
    }
}

void MediaInformationService::publish_one(const std::string& media_id, MediaProbeResult probe) {
    if (!media_is_live(media_id)) {
        request_prune();
        Lock lock(mutex_);
        flights_.erase(media_id);
        return;
    }
    if (profile_publisher_)
        profile_publisher_(media_id, std::move(probe));
    else
        catalogue_.put_media_profile(media_id, std::move(probe));
    Lock lock(mutex_);
    flights_.erase(media_id);
}

namespace {

Bytes encode_keyframe_index(std::string_view media_id, const MediaKeyframeIndex& index) {
    Json::Array streams;
    for (const auto& stream : index.streams) {
        Json::Array entries;
        entries.reserve(stream.entries.size());
        for (const auto& [ms, pos] : stream.entries)
            entries.emplace_back(
                Json::Array{Json(static_cast<int64_t>(ms)), Json(static_cast<uint64_t>(pos))});
        streams.emplace_back(Json::Object{{"index", static_cast<int64_t>(stream.index)},
                                          {"type", media_stream_type_name(stream.type)},
                                          {"codec", stream.codec},
                                          {"entries", Json(std::move(entries))}});
    }
    Json::Object out{{"status", "ok"},
                     {"schema_version", 1},
                     {"media_id", std::string(media_id)},
                     {"container", index.container},
                     {"offsets", index.exact_offsets ? "sample" : "cluster"},
                     {"size_bytes", index.size_bytes},
                     {"duration_ms", static_cast<int64_t>(index.duration_ms)},
                     {"streams", Json(std::move(streams))}};
    const auto text = Json(std::move(out)).dump();
    return Bytes(text.begin(), text.end());
}

} // namespace

std::optional<Bytes> MediaInformationService::keyframe_index(const std::string& media_id,
                                                             Clock::time_point deadline) {
    if (auto stored = catalogue_.media_index(media_id))
        return stored;
    if (!engine_ || !engine_->status().available)
        return {};
    Lock build(keyframe_index_mutex_);
    if (auto stored = catalogue_.media_index(media_id))
        return stored;
    auto found = fs_.find_media(media_id);
    if (!found)
        return {};
    const auto& [path, entry] = *found;
    MediaSource source{media_id,
                       path,
                       entry.size,
                       [this, entry, path](MediaReadPurpose) -> std::shared_ptr<MediaInput> {
                           return std::make_shared<InformationInput>(
                               fs_.open_read(entry, path, false, FrameType::speculative),
                               entry.size);
                       },
                       {}};
    auto remaining =
        std::max(std::chrono::milliseconds(1),
                 std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()));
    auto index = engine_->keyframe_index(source, remaining);
    if (!index)
        throw KeyframeIndexUnsupported("this container keeps no byte index");
    auto bytes = encode_keyframe_index(media_id, *index);
    catalogue_.put_media_index(media_id, bytes);
    return bytes;
}

bool MediaInformationService::fingerprint_media(const std::string& media_id) {
    if (fingerprint_attempted_.contains(media_id))
        return false;
    fingerprint_attempted_.insert(media_id);
    auto found = fs_.find_media(media_id);
    if (!found)
        return false;
    const auto& [path, entry] = *found;
    MediaSource source{media_id,
                       path,
                       entry.size,
                       [this, entry, path](MediaReadPurpose) -> std::shared_ptr<MediaInput> {
                           return std::make_shared<InformationInput>(
                               fs_.open_read(entry, path, false, FrameType::speculative),
                               entry.size);
                       },
                       {}};
    // The opening window: the first ten minutes, or the first quarter of a
    // shorter file.
    int64_t window_ms = 600'000;
    if (const auto profile = catalogue_.media_profile(media_id);
        profile && profile->duration_seconds > 0.0)
        window_ms =
            std::min<int64_t>(window_ms, static_cast<int64_t>(profile->duration_seconds * 250.0));
    const auto fingerprint =
        engine_->audio_fingerprint(source, 0, window_ms, std::chrono::seconds(30));
    if (!fingerprint || fingerprint->words.empty())
        return false;
    catalogue_.put_media_fingerprint(media_id, encode_media_fingerprint(*fingerprint));
    return true;
}

bool MediaInformationService::sweep_skip_segments(const std::stop_token& stop) {
    if (!engine_ || !engine_->status().available)
        return false;
    // Seasons, by their episodes' media. A season of fewer than three has no
    // intro to find: each needs two siblings sharing it.
    std::map<std::string, std::vector<std::string>, std::less<>> seasons;
    for (const auto& episode : catalogue_.list(CatalogueKind::episode))
        if (episode.parent_id)
            for (const auto& media_id : episode.media_ids)
                seasons[*episode.parent_id].push_back(media_id);
    std::vector<std::string> season_ids;
    season_ids.reserve(seasons.size());
    for (const auto& [season_id, _] : seasons)
        season_ids.push_back(season_id);
    for (const auto& season_id : season_walk_order(std::move(season_ids), sweep_key_)) {
        if (stop.stop_requested())
            return false;
        const auto& media_ids = seasons.at(season_id);
        if (media_ids.size() < 3)
            continue;
        std::map<std::string, ObjectId, std::less<>> stored;
        for (const auto& media_id : media_ids) {
            const auto skip = catalogue_.media_skip(media_id);
            if (skip && skip->fingerprint) {
                stored.emplace(media_id, *skip->fingerprint);
                continue;
            }
            // One fingerprint a turn: hints and publications go between.
            if (fingerprint_media(media_id))
                return true;
        }
        std::string signature;
        for (const auto& [media_id, object] : stored)
            signature += media_id + "=" + to_string(object) + ";";
        if (stored.size() < 3 || season_matched_[season_id] == signature)
            continue;
        std::map<std::string, MediaAudioFingerprint, std::less<>> season;
        for (const auto& [media_id, _] : stored)
            if (auto bytes = catalogue_.media_fingerprint(media_id))
                season.emplace(media_id, decode_media_fingerprint(*bytes));
        if (season.size() < 3)
            continue;
        catalogue_.put_media_skip_segments(season_intro_segments(season));
        season_matched_[season_id] = signature;
        return true;
    }
    return false;
}

void MediaInformationService::request_prune() {
    {
        Lock lock(mutex_);
        prune_requested_ = true;
    }
    cv_.notify_all();
}

void MediaInformationService::prune() {
    if (!fs_.available_snapshot_view())
        return;
    // The filesystem's media index names every file's id: no walk.
    const auto ids = fs_.media_ids();
    const std::set<std::string> live(ids.begin(), ids.end());
    const auto removed = catalogue_.prune_media_profiles(live);
    if (removed)
        Log::debug("media information pruned profiles=" + std::to_string(removed));
}

void MediaInformationService::loop(const std::stop_token& stop) {
    set_thread_name("macha-media-info");
    while (!stop.stop_requested()) {
        std::optional<std::pair<std::string, MediaProbeResult>> publication;
        bool do_prune = false;
        {
            Lock lock(mutex_);
            const auto now = Clock::now();
            if (!pending_publications_.empty() &&
                (!publication_retry_at_ || now >= *publication_retry_at_)) {
                auto it = pending_publications_.begin();
                publication = *it;
                pending_publication_bytes_ -= profile_weight(it->first, it->second);
                pending_publications_.erase(it);
                if (pending_publications_.empty())
                    publication_retry_at_.reset();
            } else if (prune_requested_) {
                prune_requested_ = false;
                do_prune = true;
            }
        }
        if (publication) {
            try {
                // Kept until publication commits, so a CAS conflict retries it
                // without a second scan.
                publish_one(publication->first, publication->second);
            } catch (const std::exception& e) {
                Log::warn("media information publication failed: " + std::string(e.what()));
                {
                    Lock lock(mutex_);
                    queue_publication_locked(publication->first, publication->second);
                    publication_retry_at_ = Clock::now() + publication_retry_delay_;
                }
                cv_.notify_all();
            }
            continue;
        }
        if (do_prune) {
            try {
                prune();
            } catch (const std::exception& e) {
                Log::warn("media information prune deferred: " + std::string(e.what()));
            }
            continue;
        }
        if (auto hint = hints_.claim_next()) {
            process_hint(*hint, stop);
            continue;
        }
        bool sweep = false;
        {
            Lock lock(mutex_);
            sweep = std::exchange(skip_sweep_requested_, false);
        }
        if (sweep) {
            bool more = false;
            try {
                more = sweep_skip_segments(stop);
            } catch (const std::exception& e) {
                if (!stop.stop_requested())
                    Log::warn("skip segment sweep deferred: " + std::string(e.what()));
            }
            if (more) {
                Lock lock(mutex_);
                skip_sweep_requested_ = true;
            }
            continue;
        }
        Lock lock(mutex_);
        const auto ready_delay = hints_.next_ready_delay();
        const auto changed = [&]() MACHA_REQUIRES(mutex_) {
            return prune_requested_ || skip_sweep_requested_ ||
                   (!pending_publications_.empty() &&
                    (!publication_retry_at_ || Clock::now() >= *publication_retry_at_));
        };
        std::optional<std::chrono::milliseconds> wait_delay = ready_delay;
        if (publication_retry_at_) {
            const auto retry_delay = std::max(std::chrono::milliseconds(0),
                                              std::chrono::duration_cast<std::chrono::milliseconds>(
                                                  *publication_retry_at_ - Clock::now()));
            if (!wait_delay || retry_delay < *wait_delay)
                wait_delay = retry_delay;
        }
        if (wait_delay)
            cv_.wait_for(lock.native(), stop, *wait_delay, changed);
        else
            cv_.wait(lock.native(), stop, changed);
    }
}

} // namespace macha
