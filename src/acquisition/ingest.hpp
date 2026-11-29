// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "acquisition/clear_source.hpp"
#include "catalogue/catalogue_hints.hpp"
#include "config.hpp"
#include "filesystem/filesystem.hpp"
#include "json.hpp"
#include "torrent/torrent_extent_journal.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace macha {

class MediaInformationService;
enum class MediaProbeKind;

enum class IngestJobState {
    queued,
    scanning,
    importing,
    cataloguing,
    paused,
    blocked,
    completed,
    cancelled,
    failed,
};

std::string ingest_job_state_name(IngestJobState);
std::optional<IngestJobState> parse_ingest_job_state(std::string_view);

// What the user asked of one file in a job: run it, hold it, or leave it out.
enum class IngestFileControl { active, paused, cancelled };

struct IngestFileProgress {
    std::string source_path;
    std::string destination_path;
    std::string temporary_path;
    uint64_t size{};
    uint64_t copied{};
    int64_t source_mtime_ns{};
    bool completed{};
    bool skipped{};
    bool catalogue_candidate{true};
    IngestFileControl control{IngestFileControl::active};
    // Why this file alone could not be imported: the code clients act on, and
    // its English message. The job goes on without it.
    std::string error_code;
    std::string error;
    bool failed() const noexcept {
        return !error_code.empty();
    }
};

struct IngestJob {
    std::string id;
    std::string source_type{"filesystem"};
    std::string source_ref;
    std::string display_name;
    std::filesystem::path source_path;
    bool source_owned{};
    bool delete_source_on_clear{};
    IngestJobState state{IngestJobState::queued};
    uint64_t bytes_total{};
    uint64_t bytes_completed{};
    size_t files_total{};
    size_t files_completed{};
    size_t files_failed{};
    size_t catalogue_total{};
    size_t catalogue_pending{};
    size_t catalogue_catalogued{};
    size_t catalogue_no_match{};
    size_t catalogue_failed{};
    std::string current_file;
    std::string current_destination;
    uint64_t rate_bytes_per_second{};
    std::optional<uint64_t> eta_seconds;
    uint64_t created_unix_ms{};
    uint64_t updated_unix_ms{};
    // Why the job is blocked or failed: the code clients act on, and its
    // English message.
    std::string error_code;
    std::string error;
    // Paused because every file left is paused, not by a job pause: resuming
    // one of those files resumes the job.
    bool held_by_files{};
    std::vector<IngestFileProgress> files;
};

// A job failure with its code, thrown from the import path.
class IngestError : public std::runtime_error {
  public:
    IngestError(std::string code, const std::string& message)
        : std::runtime_error(message), code_(std::move(code)) {}
    const std::string& code() const noexcept {
        return code_;
    }

  private:
    std::string code_;
};

// An error belonging to one file: that file fails and the job goes on.
class IngestFileError final : public IngestError {
  public:
    using IngestError::IngestError;
};

// API JSON for an ingest job, shared by the HTTP handler and the cluster RPC
// so remote and local jobs render alike. The on-disk jobs.json shape is
// job_json()/parse_job() in ingest.cpp.
Json optional_u64(const std::optional<uint64_t>&);
Json catalogue_summary_json(const IngestJob&, const CatalogueHintSummary* detail = nullptr);
Json ingest_job_json(const IngestJob&, bool include_files,
                     const CatalogueHintSummary* catalogue_detail = nullptr);
// The cluster RPC shape: persistence plus the transient rate and ETA.
Json ingest_job_wire_json(const IngestJob&);
IngestJob parse_ingest_job_wire(const Json&);

struct ClusterIngestJob {
    NodeId node_id;
    IngestJob job;
    CatalogueHintSummary catalogue;
};

std::string ingest_file_state_name(const IngestJob&, size_t index);

// A file a clear would delete the source of although it failed to import.
struct IngestFailedFile {
    size_t index{};
    std::string source_path;
    std::string error_code;
    std::string error;
};
Json ingest_failed_files_json(const std::vector<IngestFailedFile>&);
std::vector<IngestFailedFile> parse_ingest_failed_files(const Json&);

struct IngestActionResult {
    bool exists{};
    bool changed{};
    // The job's node could not be reached.
    bool unreachable{};
    // A clear refused: its owned source would go with these failed files.
    std::vector<IngestFailedFile> failed_files;
    std::optional<ClusterIngestJob> updated;
};

struct StagingStatus {
    std::filesystem::path path;
    // The staging directory exists. Macha creates it only under its own state
    // directory; one configured elsewhere is made once, on the disk meant to
    // hold it, so an absent disk leaves it missing instead of staging onto
    // whatever lies under the mount point.
    bool available{};
    uint64_t limit{};
    uint64_t disk_bytes{};
    uint64_t reserved_bytes{};
    uint64_t accounted_bytes{};
};
// Staging limit, bytes on disk, bytes reserved by running downloads, their
// sum, and what is left.
Json staging_capacity_json(const StagingStatus&);

class StagingArea {
    // staging_path is fixed at construction; the limit lives in limit_.
    const IngestConfig config_;
    std::atomic<uint64_t> limit_;
    // Held across the staging directory walk (disk_usage_locked).
    mutable IoMutex mutex_;
    std::map<std::string, uint64_t, std::less<>> reservations_ MACHA_GUARDED_BY(mutex_);

    uint64_t disk_usage_locked() const MACHA_REQUIRES(mutex_);

  public:
    explicit StagingArea(IngestConfig);
    const std::filesystem::path& path() const noexcept {
        return config_.staging_path;
    }
    // Whether the staging directory exists; nothing is staged while it does not.
    bool available() const;
    uint64_t limit() const noexcept {
        return limit_.load(std::memory_order_relaxed);
    }
    void reconfigure_limit(uint64_t limit);
    bool contains(const std::filesystem::path&) const;
    bool reserve(std::string owner, uint64_t bytes);
    void release(std::string_view owner);
    StagingStatus status() const;

    // Deletes a staging payload without waiting: renames it into `.trash`
    // (instant on one filesystem) for empty_trash(); until then it counts
    // against the limit. False when outside staging or not movable.
    bool discard(const std::filesystem::path&);
    // Deletes what it can of `.trash`; returns the number of entries removed.
    size_t empty_trash();
    std::filesystem::path trash_path() const;
    // Waits for discard() to trash something, the interval, or stop.
    void wait_for_trash(std::stop_token, std::chrono::milliseconds);

  private:
    Mutex trash_mutex_;
    std::condition_variable_any trash_cv_;
    bool trash_pending_ MACHA_GUARDED_BY(trash_mutex_){true};
};

class IngestManager {
    NodeRuntime& node_;
    FileSystem& fs_;
    CatalogueHintQueue& hints_;
    MediaInformationService* media_information_{};
    // Held across the job state file's write and fsync (save_state_locked).
    mutable IoMutex mutex_;
    // Reconfigurable; enabled, staging_path and max_concurrent_jobs are fixed
    // at construction and also kept in the const members below.
    IngestConfig config_ MACHA_GUARDED_BY(mutex_);
    const bool enabled_;
    const size_t max_concurrent_jobs_;
    StagingArea staging_;
    const std::filesystem::path state_file_;
    // Held across the resume listener callback.
    IoMutex resume_listener_mutex_;
    std::function<void(std::string_view)> resume_listener_ MACHA_GUARDED_BY(resume_listener_mutex_);
    bool resume_locked(std::string_view id) MACHA_REQUIRES(mutex_);
    std::condition_variable_any cv_;
    std::map<std::string, IngestJob, std::less<>> jobs_ MACHA_GUARDED_BY(mutex_);
    // Jobs claimed by a worker, inserted under mutex_ in the section that
    // selects them: no job is claimed twice, and cancel() knows whether
    // cleanup is its own or the worker's.
    std::set<std::string, std::less<>> active_job_ids_ MACHA_GUARDED_BY(mutex_);
    // Cleanup owed by a clear() of a claimed job: the worker removes its
    // partials (and, per the clear, its source) as it releases the job.
    struct ClearedWhileActive {
        IngestJob job;
        bool delete_source{};
    };
    std::map<std::string, ClearedWhileActive, std::less<>>
        cleared_while_active_ MACHA_GUARDED_BY(mutex_);
    // High-water mark of concurrently claimed jobs; shows parallelism without
    // catching it in a sample.
    size_t peak_active_jobs_ MACHA_GUARDED_BY(mutex_){};
    // The worker threads belong to the instantiator's thread (start/stop).
    std::vector<std::jthread> workers_;
    // Polls the hint queue for catalogue completion; its own thread so busy
    // import workers cannot starve it.
    std::jthread catalogue_worker_;
    std::jthread trash_worker_;

    void load_state();
    void save_state_locked() const MACHA_REQUIRES(mutex_);
    void loop(const std::stop_token&);
    void catalogue_loop(std::stop_token);
    // Picks the next job no worker holds, or empty. Caller must hold mutex_.
    std::string select_job_locked() const MACHA_REQUIRES(mutex_);
    void process_job(const std::string&, const std::stop_token&);
    bool plan_job(IngestJob&, const std::stop_token&);
    bool import_job(IngestJob&, const std::stop_token&);
    // Stores the worker's copy of the job. False if the job is gone, or was
    // paused or cancelled meanwhile: it is then stored under that state.
    bool record_progress(IngestJob&) MACHA_EXCLUDES(mutex_);
    // Gives every unfinished file of a planned job a destination no other
    // file of the job uses.
    void resolve_duplicate_destinations(IngestJob&);
    bool copy_file(IngestJob&, IngestFileProgress&, const std::stop_token&);
    // The manifest of a torrent-sourced file whose every extent the torrent
    // disk backend has published, from the job's TorrentExtentJournal.
    std::optional<std::vector<ExtentRef>> published_extents(const IngestJob&,
                                                            const IngestFileProgress&);
    // Held across loading a torrent extent journal from the source directory.
    IoMutex extent_journals_mutex_;
    // By job id; see process_job.
    std::map<std::string, std::map<std::string, TorrentExtentJournal::File>>
        extent_journals_ MACHA_GUARDED_BY(extent_journals_mutex_);
    void refresh_progress(IngestJob&, uint64_t sample_bytes = 0,
                          std::chrono::steady_clock::duration sample_time = {});
    void refresh_catalogue_jobs();
    // A job with no hints in the queue (its hints lost or cleared) submits them again.
    void enqueue_catalogue_hints(IngestJob&);
    // A landed file's hint, before the file is recorded complete: a submit that throws
    // leaves the file to be finished again.
    void submit_file_hint(const IngestJob&, const IngestFileProgress&);
    void cleanup_source(const IngestJob&);
    // `kind`, when a destination is chosen, is what the file probed as.
    std::string choose_destination(const std::filesystem::path&, uint64_t, MediaProbeKind& kind);
    // Where a file in an extras folder goes when no series in its import claims
    // it: under the title the folder above the extras folder names. A film of the
    // same import in that folder, by its destination folder; else a show the
    // library already has; else that folder's name read as a film. Nothing if
    // the file is in no extras folder.
    std::optional<std::string>
    title_extra_destination(const std::filesystem::path& root, const std::filesystem::path& source,
                            const std::map<std::filesystem::path, std::string>& film_folders);
    std::string with_existing_case(const std::string& destination);
    bool exists_ignoring_case(const std::string& path);
    bool allowed_external_source(const std::filesystem::path&) const;
    void ensure_namespace_parents(std::string_view path);
    void set_blocked(IngestJob&, std::string code, std::string message);
    void cleanup_partials(const IngestJob&);
    // Removes a file's partial from the namespace; it starts again from zero.
    void drop_partial(IngestFileProgress&);

  public:
    // The ingest job messages' handlers: this node's own jobs only;
    // ClusterJobView is built from these replies.
    Bytes handle_jobs_query(std::span<const uint8_t> request_payload) const;
    Bytes handle_job_action(std::span<const uint8_t> request_payload);
    // A job another node's API pinned here: {path, display_name?,
    // delete_source_on_clear?}. Answers {id} or {error}.
    Bytes handle_submit(std::span<const uint8_t> request_payload);
    IngestManager(NodeRuntime&, FileSystem&, CatalogueHintQueue&, IngestConfig,
                  MediaInformationService* media_information = nullptr);
    ~IngestManager();

    void start();
    void request_stop();
    void stop();
    void reconfigure(IngestConfig);
    bool enabled() const noexcept {
        return enabled_;
    }

    std::string submit_path(const std::filesystem::path& source,
                            std::string source_type = "filesystem", std::string source_ref = {},
                            std::string display_name = {},
                            std::optional<bool> delete_source_on_clear = {},
                            bool trusted_internal_source = false, bool source_owned = false);
    std::vector<IngestJob> jobs() const;
    std::optional<IngestJob> job(std::string_view id) const;
    bool pause(std::string_view id);
    bool resume(std::string_view id);
    // Told the id of every job resume() brings back, by any path, so a torrent
    // job that failed with its ingest follows it back. Called without the
    // ingest lock; set once, cleared before the listener goes away.
    void set_resume_listener(std::function<void(std::string_view)>);
    bool cancel(std::string_view id);
    // Removes a terminal job. `failed_files` non-empty: refused, because the
    // job's owned source would be deleted with files that failed to import and
    // the request did not say `keep` or `remove`.
    struct ClearOutcome {
        bool cleared{};
        std::vector<IngestFailedFile> failed_files;
    };
    ClearOutcome clear(std::string_view id, ClearSource source);
    bool clear(std::string_view id) {
        return clear(id, ClearSource::as_configured).cleared;
    }
    // One file of a job, by its index in `files`: `pause_file`, `resume_file`
    // or `cancel_file`. `exists` false: no such job or file.
    struct FileActionResult {
        bool exists{};
        bool changed{};
    };
    FileActionResult file_action(std::string_view id, size_t index, std::string_view action);
    CatalogueHintSummary catalogue_summary(std::string_view id) const;
    bool delete_owned_source_on_clear() const;
    bool delete_external_source_on_clear() const;
    bool delete_owned_source_on_cancel() const;
    StagingArea& staging() noexcept {
        return staging_;
    }
    // The store the ingest commits into; the torrent disk backend publishes
    // extents through it.
    FileSystem& filesystem() noexcept {
        return fs_;
    }
    const StagingArea& staging() const noexcept {
        return staging_;
    }
    size_t max_concurrent_jobs() const noexcept {
        return max_concurrent_jobs_;
    }
    size_t active_jobs() const;
    size_t peak_active_jobs() const;
};

} // namespace macha
