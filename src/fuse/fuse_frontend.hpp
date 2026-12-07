// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "config.hpp"
#include "contract/thread_safety.hpp"
#include "filesystem/filesystem.hpp"
#include "filesystem/hydration.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace macha {

class SpoolRetirementRateEstimator {
  public:
    using TimePoint = std::chrono::steady_clock::time_point;
    struct Sample {
        uint64_t bytes{};
        std::chrono::milliseconds elapsed{};
        double bytes_per_second{};
    };

  private:
    std::optional<TimePoint> started_;
    uint64_t bytes_{};

  public:
    void start(TimePoint now) {
        if (!started_)
            started_ = now;
    }
    std::optional<Sample> retire(uint64_t bytes, TimePoint now) {
        if (!bytes)
            return {};
        if (!started_)
            started_ = now;
        bytes_ = bytes > std::numeric_limits<uint64_t>::max() - bytes_
                     ? std::numeric_limits<uint64_t>::max()
                     : bytes_ + bytes;
        const auto elapsed = now - *started_;
        const auto seconds = std::chrono::duration<double>(elapsed).count();
        if (seconds <= 0.0)
            return {};
        return Sample{bytes_, std::chrono::duration_cast<std::chrono::milliseconds>(elapsed),
                      static_cast<double>(bytes_) / seconds};
    }
    void reset() {
        started_.reset();
        bytes_ = 0;
    }
};

// Duty-cycle gate for loader publication while viewers are active: a bounded
// loader burst earns a cooldown proportional to viewer:loader weight (relative
// active time, not a bandwidth cap). With no viewer the loader is always
// admitted. Both weights are at least 1: the loader is paced, never stopped.
class WeightedLoaderService {
  public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

  private:
    mutable Mutex mutex_;
    const size_t viewer_weight_;
    const size_t loader_weight_;
    const std::chrono::milliseconds slice_;
    std::optional<TimePoint> burst_started_ MACHA_GUARDED_BY(mutex_);
    TimePoint slice_deadline_ MACHA_GUARDED_BY(mutex_){};
    TimePoint not_before_ MACHA_GUARDED_BY(mutex_){};
    size_t active_loaders_ MACHA_GUARDED_BY(mutex_){};

    void reset_locked() MACHA_REQUIRES(mutex_) {
        burst_started_.reset();
        slice_deadline_ = {};
        not_before_ = {};
    }

  public:
    explicit WeightedLoaderService(size_t viewer_weight = 95, size_t loader_weight = 5,
                                   std::chrono::milliseconds slice = std::chrono::milliseconds(25))
        : viewer_weight_(viewer_weight), loader_weight_(loader_weight), slice_(slice) {
        if (!viewer_weight_ || !loader_weight_)
            throw std::invalid_argument("weighted loader service weights must be at least 1");
    }

    bool can_start(TimePoint now, bool viewer_active) {
        Lock lock(mutex_);
        if (!viewer_active) {
            reset_locked();
            return true;
        }
        if (now < not_before_)
            return false;
        return !burst_started_ || now < slice_deadline_;
    }

    void started(TimePoint now, bool viewer_active, bool begin_service = true) {
        Lock lock(mutex_);
        ++active_loaders_;
        if (!viewer_active) {
            reset_locked();
            return;
        }
        if (!begin_service)
            return;
        if (!burst_started_) {
            burst_started_ = now;
            slice_deadline_ = now + slice_;
        }
    }

    // A loader admitted before its writer is ready counts as active at once but
    // starts its service slice only here, when it can do useful work.
    void service_started(TimePoint now, bool viewer_active) {
        Lock lock(mutex_);
        if (!viewer_active) {
            reset_locked();
            return;
        }
        if (!burst_started_) {
            burst_started_ = now;
            slice_deadline_ = now + slice_;
        }
    }

    bool should_yield(TimePoint now, bool viewer_active) {
        Lock lock(mutex_);
        if (!viewer_active) {
            reset_locked();
            return false;
        }
        // A viewer arriving mid-quantum yields at the next chunk; the pipeline
        // drain counts as the first contended burst before the cooldown.
        if (!burst_started_) {
            burst_started_ = now;
            slice_deadline_ = now;
            return true;
        }
        return now >= slice_deadline_;
    }

    std::chrono::milliseconds finished(TimePoint now, bool viewer_active) {
        Lock lock(mutex_);
        if (active_loaders_)
            --active_loaders_;
        if (!viewer_active) {
            reset_locked();
            return {};
        }
        if (active_loaders_ || !burst_started_)
            return {};
        auto active = std::chrono::duration_cast<std::chrono::milliseconds>(now - *burst_started_);
        active = std::max(active, std::chrono::milliseconds(1));
        const auto ratio =
            static_cast<long double>(viewer_weight_) / static_cast<long double>(loader_weight_);
        const auto raw = static_cast<long double>(active.count()) * ratio;
        const auto capped =
            std::min<long double>(raw, static_cast<long double>(std::chrono::hours(24).count()) *
                                           60.0L * 60.0L * 1000.0L);
        const auto cooldown = std::chrono::milliseconds(static_cast<int64_t>(capped));
        not_before_ = now + cooldown;
        burst_started_.reset();
        slice_deadline_ = {};
        return cooldown;
    }

    std::chrono::milliseconds wait_for(TimePoint now, bool viewer_active) {
        Lock lock(mutex_);
        if (!viewer_active) {
            reset_locked();
            return {};
        }
        if (now >= not_before_)
            return {};
        return std::chrono::duration_cast<std::chrono::milliseconds>(not_before_ - now);
    }
};

// When the FUSE frontend may run loader publication (law 2: the viewer
// before the loader). The frontend asks before starting and between chunks of
// loader work and reports each burst; it owns the admission it is given. All
// operations are thread_safe and wait on nothing.
class LoaderAdmission {
  public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    virtual ~LoaderAdmission() = default;

    static constexpr Waits can_start_waits = Waits::none;
    static constexpr ThreadSafety can_start_safety = ThreadSafety::thread_safe;
    virtual bool can_start(TimePoint now) = 0;

    // A loader admitted with `begin_service` false counts as active at once
    // but starts its service slice only at service_started().
    static constexpr Waits started_waits = Waits::none;
    static constexpr ThreadSafety started_safety = ThreadSafety::thread_safe;
    virtual void started(TimePoint now, bool begin_service) = 0;

    static constexpr Waits service_started_waits = Waits::none;
    static constexpr ThreadSafety service_started_safety = ThreadSafety::thread_safe;
    virtual void service_started(TimePoint now) = 0;

    static constexpr Waits should_yield_waits = Waits::none;
    static constexpr ThreadSafety should_yield_safety = ThreadSafety::thread_safe;
    virtual bool should_yield(TimePoint now) = 0;

    static constexpr Waits finished_waits = Waits::none;
    static constexpr ThreadSafety finished_safety = ThreadSafety::thread_safe;
    virtual void finished(TimePoint now) = 0;

    // Whether a namespace batch may publish now. A wake follows a change.
    static constexpr Waits namespace_can_start_waits = Waits::none;
    static constexpr ThreadSafety namespace_can_start_safety = ThreadSafety::thread_safe;
    virtual bool namespace_can_start(TimePoint now) = 0;

    // How long until can_start() may change with time alone: zero when it
    // may already, nullopt when only a wake can change it.
    static constexpr Waits retry_after_waits = Waits::none;
    static constexpr ThreadSafety retry_after_safety = ThreadSafety::thread_safe;
    virtual std::optional<std::chrono::milliseconds> retry_after(TimePoint now) = 0;

    // Called whenever admission changes other than with time. Set once, by
    // the owner, before any other call.
    static constexpr Waits set_wake_callback_waits = Waits::none;
    static constexpr ThreadSafety set_wake_callback_safety = ThreadSafety::single_owner;
    virtual void set_wake_callback(std::function<void()>) = 0;
};

// Production admission: a viewer is active while the foreground clock, which
// only HTTP playback advances, has moved within `publication_quiet`; loader
// work then runs at its weighted share (WeightedLoaderService). Admission
// changes only with time, so it never wakes. A namespace batch is one bounded
// local commit, as any other caller's is, and is always admitted: the share
// is of the bytes.
class ViewerWeightedAdmission final : public LoaderAdmission {
    FileSystem& fs_;
    const std::chrono::milliseconds quiet_;
    WeightedLoaderService share_;

    bool viewer_active() const;

  public:
    ViewerWeightedAdmission(FileSystem&, const FuseConfig&);

    bool can_start(TimePoint now) override;
    bool namespace_can_start(TimePoint) override {
        return true;
    }
    void started(TimePoint now, bool begin_service) override;
    void service_started(TimePoint now) override;
    bool should_yield(TimePoint now) override;
    void finished(TimePoint now) override;
    std::optional<std::chrono::milliseconds> retry_after(TimePoint now) override;
    void set_wake_callback(std::function<void()>) override {}
};

enum class FuseOperationClass : uint8_t {
    lookup,
    namespace_mutation,
    read,
    write,
    sync,
    lifecycle,
};

enum class FuseRequestState : uint8_t {
    queued,
    running,
    cancelled,
    complete,
};

struct FuseEntryAttributes {
    EntryType type{EntryType::file};
    uint32_t mode{0644}, uid{}, gid{};
    uint64_t size{};
    int64_t ctime_ns{}, mtime_ns{};
    uint64_t version{1};
};

class FuseReadSession;

struct FuseOpenHandle {
    uint64_t inode{};
    bool readable{};
    bool writable{};
    bool append{};
    std::shared_ptr<FuseReadSession> read_session;
};

struct FuseFrontendStatus {
    size_t broker_pending{};
    size_t pending_namespace{};
    size_t pending_data{};
    size_t pending_recovery_data{};
    size_t active_data{};
    size_t active_recovery_data{};
    uint64_t timed_out_requests{};
    uint64_t merged_publications{};
    uint64_t data_publication_requests{};
    uint64_t data_publication_notifications_suppressed{};
    uint64_t spool_pressure_publication_sweeps{};
    uint64_t data_publication_coalesced_queued{};
    uint64_t data_publication_coalesced_running{};
    uint64_t data_publication_coalesced_unconfirmed{};
    uint64_t data_publications_started{};
    uint64_t data_publications_completed{};
    uint64_t data_publication_peak_active{};
    uint64_t data_publication_quanta{};
    uint64_t data_publication_yields{};
    uint64_t data_publication_peak_inflight_bytes{};
    uint64_t data_publication_pipeline_limit_bytes{};
    uint64_t data_publication_peak_pipeline_extents{};
    uint64_t data_closed_priority_selections{};
    uint64_t data_retirement_priority_selections{};
    uint64_t open_publications{};
    uint64_t peak_open_publications{};
    uint64_t publication_max_open_writers{};
    uint64_t data_publication_selections_under_writer_cap{};
    // Events that released publication-owned retained memory (an extent
    // retiring into the manifest, a handle committing): the measure of whether
    // the pipeline is moving. Quanta are not, since a failure also frees a slot.
    uint64_t data_publication_progress_events{};
    uint64_t data_publication_bytes_read{};
    uint64_t data_publication_bytes_committed{};
    uint64_t data_publication_bytes_confirmed{};
    uint64_t data_publication_completed_spool_bytes_read{};
    uint64_t data_publication_completed_source_bytes_read{};
    uint64_t data_publication_completed_reused_extents{};
    uint64_t data_publication_completed_put_extents{};
    uint64_t data_overlay_read_queries{};
    uint64_t data_overlay_ranges_examined{};
    uint64_t data_overlay_descriptors_copied{};
    uint64_t retained_data_operations{};
    uint64_t retained_data_operation_bytes{};
    uint64_t retained_overlay_ranges{};
    uint64_t retained_overlay_bytes{};
    uint64_t retained_publication_operations{};
    uint64_t retained_publication_operation_bytes{};
    uint64_t operation_metadata_bytes{};
    uint64_t peak_operation_metadata_bytes{};
    uint64_t operation_metadata_limit_bytes{};
    uint64_t operation_metadata_waits{};
    uint64_t retained_durability_tickets{};
    uint64_t data_publication_inflight_bytes{};
    uint64_t backend_failures{};
    uint64_t durability_batches{};
    uint64_t durability_writes{};
    uint64_t namespace_operations_admitted{};
    uint64_t namespace_operations_recovered{};
    uint64_t namespace_publication_attempts{};
    uint64_t namespace_publication_batches{};
    uint64_t namespace_operations_batched{};
    uint64_t namespace_operations_published{};
    uint64_t namespace_operations_confirmed{};
    uint64_t journal_append_batches{};
    uint64_t journal_records_appended{};
    uint64_t journal_durability_barriers{};
    uint64_t spool_bytes{};
    uint64_t spool_limit_bytes{};
    uint64_t spool_publish_rate_bytes_per_second{};
    uint64_t spool_publish_rate_window_bytes{};
    uint64_t spool_publish_rate_window_ms{};
    uint64_t spool_throttle_waits{};
    uint64_t spool_throttle_wait_ms{};
    uint64_t pending_write_request_bytes{};
    uint64_t peak_pending_write_request_bytes{};
    uint64_t pending_write_request_limit_bytes{};
    uint64_t extent_executor_workers{};
    uint64_t extent_executor_queued{};
    uint64_t extent_executor_active{};
    uint64_t extent_executor_peak_queued{};
    uint64_t extent_executor_peak_active{};
    uint64_t extent_executor_submitted{};
    // The table owns namespace-visible inodes, and detached ones only while a
    // handle, operation, publication or recovery still refers to them.
    uint64_t inode_count{};
    uint64_t detached_inode_count{};
    uint64_t peak_inode_count{};
    uint64_t reclaimed_inode_count{};
};

// Lock-free process-lifetime totals for Status. Separate from
// FuseFrontendStatus, which may inspect live inode state; this stays O(1).
struct FuseFrontendDiagnostics {
    uint64_t timed_out_requests{};
    uint64_t merged_publications{};
    uint64_t data_publication_requests{};
    uint64_t data_publication_notifications_suppressed{};
    uint64_t spool_pressure_publication_sweeps{};
    uint64_t data_publication_coalesced_queued{};
    uint64_t data_publication_coalesced_running{};
    uint64_t data_publication_coalesced_unconfirmed{};
    uint64_t data_publications_started{};
    uint64_t data_publications_completed{};
    uint64_t data_publication_peak_active{};
    uint64_t data_publication_quanta{};
    uint64_t data_publication_yields{};
    uint64_t data_publication_peak_inflight_bytes{};
    uint64_t data_publication_pipeline_limit_bytes{};
    uint64_t data_publication_peak_pipeline_extents{};
    uint64_t data_closed_priority_selections{};
    uint64_t data_retirement_priority_selections{};
    // Inodes holding a provisional publication writer, its peak, its bound, and
    // queue selections made under the bound. Each writer retains up to one
    // extent plus the pipeline, so peak x (extent_size + pipeline limit) is the
    // worst-case ledger claim. Selections rising with completions at zero means
    // the open set is stuck.
    uint64_t open_publications{};
    uint64_t peak_open_publications{};
    uint64_t publication_max_open_writers{};
    uint64_t data_publication_selections_under_writer_cap{};
    // Events that released publication-owned retained memory; see
    // FuseFrontendStatus::data_publication_progress_events.
    uint64_t data_publication_progress_events{};
    uint64_t data_publication_bytes_read{};
    uint64_t data_publication_bytes_committed{};
    uint64_t data_publication_bytes_confirmed{};
    uint64_t data_publication_completed_spool_bytes_read{};
    uint64_t data_publication_completed_source_bytes_read{};
    uint64_t data_publication_completed_reused_extents{};
    uint64_t data_publication_completed_put_extents{};
    uint64_t data_overlay_read_queries{};
    uint64_t data_overlay_ranges_examined{};
    uint64_t data_overlay_descriptors_copied{};
    uint64_t retained_data_operations{};
    uint64_t retained_data_operation_bytes{};
    uint64_t retained_overlay_ranges{};
    uint64_t retained_overlay_bytes{};
    uint64_t retained_publication_operations{};
    uint64_t retained_publication_operation_bytes{};
    uint64_t operation_metadata_bytes{};
    uint64_t peak_operation_metadata_bytes{};
    uint64_t operation_metadata_limit_bytes{};
    uint64_t operation_metadata_waits{};
    uint64_t retained_durability_tickets{};
    uint64_t data_publication_inflight_bytes{};
    uint64_t backend_failures{};
    uint64_t durability_batches{};
    uint64_t durability_writes{};
    uint64_t namespace_operations_admitted{};
    uint64_t namespace_operations_recovered{};
    uint64_t namespace_publication_attempts{};
    uint64_t namespace_publication_batches{};
    uint64_t namespace_operations_batched{};
    uint64_t namespace_operations_published{};
    uint64_t namespace_operations_confirmed{};
    uint64_t journal_append_batches{};
    uint64_t journal_records_appended{};
    uint64_t journal_durability_barriers{};
    uint64_t spool_bytes{};
    uint64_t spool_limit_bytes{};
    uint64_t spool_publish_rate_bytes_per_second{};
    uint64_t spool_publish_rate_window_bytes{};
    uint64_t spool_publish_rate_window_ms{};
    uint64_t spool_throttle_waits{};
    uint64_t spool_throttle_wait_ms{};
    uint64_t pending_write_request_bytes{};
    uint64_t peak_pending_write_request_bytes{};
    uint64_t pending_write_request_limit_bytes{};
    uint64_t extent_executor_workers{};
    uint64_t extent_executor_queued{};
    uint64_t extent_executor_active{};
    uint64_t extent_executor_peak_queued{};
    uint64_t extent_executor_peak_active{};
    uint64_t extent_executor_submitted{};
    uint64_t inode_count{};
    uint64_t peak_inode_count{};
    uint64_t reclaimed_inode_count{};
    // Namespace revision the mount last adopted versus the newest decoded;
    // refreshed < available means the mount shows a stale namespace.
    uint64_t namespace_refreshed_revision{};
    uint64_t namespace_available_revision{};
    // Details via FuseFrontend::parked_publications().
    uint64_t parked_publications{};
    uint64_t publication_retries_backed_off{};
    // Failure runs past the escalation threshold (reported at WARN) whose
    // retry budget is not yet exhausted.
    uint64_t publications_retrying_persistently{};
    // Discipline 3, what recovery resolved rather than refused: journal frames
    // skipped, bytes quarantined after mid-journal corruption, operations
    // dropped for an inode with no descriptor, publications abandoned because
    // their file left the namespace.
    uint64_t journal_recovery_skipped_frames{};
    uint64_t journal_recovery_quarantined_bytes{};
    uint64_t recovery_dropped_operations{};
    uint64_t publications_abandoned{};
    // An idle inode holds no extent list: how often one was loaded for use (an
    // open, a read) and dropped again when the inode went idle.
    uint64_t extent_lists_loaded{};
    uint64_t extent_lists_released{};
};

struct FuseDirtyRange {
    uint64_t offset{};
    uint64_t length{};
    auto operator<=>(const FuseDirtyRange&) const = default;
};

// A durable namespace operation stuck on a non-retryable backend error. The
// worker never drops one itself (see namespace_loop()); only
// FuseFrontend::skip_blocked_namespace_operation() does.
struct BlockedNamespaceOperation {
    uint64_t sequence{};
    std::string kind;
    std::string path;
    std::string secondary_path; // rename's destination, otherwise empty
    int error_code{};
    std::string error_message;
    std::chrono::milliseconds blocked_for{};
};

// A file whose data publication exhausted fuse.publication_retry. Its bytes
// stay in the durable spool until it is retried (budget reset) or abandoned
// (spool retired).
struct ParkedPublication {
    uint64_t inode{};
    std::string path;
    int error_code{};
    std::string error_message;
    size_t attempts{};
    std::chrono::milliseconds failing_for{};
    std::chrono::milliseconds parked_for{};
    uint64_t pending_bytes{};
};

// Bounded local frontend for the kernel-facing filesystem. FUSE callbacks enter
// here, never MetadataManager or the store directly; distributed namespace
// and data publication queue behind the local inode/namespace state.
//
// FUSE traffic is loader traffic: mount reads use FrameType::loader and never
// advance the foreground clock that gates loader publication (law 2). Only HTTP
// playback drives that clock (FileSystem::note_foreground_activity()); the
// LoaderAdmission the frontend is given decides when loader publication runs,
// and the PublicationTarget receives the published data.
class FuseFrontend final : public HydrationHintProvider {
    struct State;
    std::unique_ptr<State> state_;

    std::chrono::milliseconds timeout_for(FuseOperationClass) const;
    bool submit_task(FuseOperationClass, Clock::time_point, std::shared_ptr<std::atomic_bool>,
                     std::function<void(Clock::time_point, std::atomic_bool&)>);
    size_t read_impl(uint64_t inode, const std::shared_ptr<FuseReadSession>&, uint64_t offset,
                     std::span<uint8_t>);

    // What dispatch passes an operation for its cancellation: the request's shared flag
    // when the operation takes it co-owned (it hands it to the store), else a reference.
    template <class Fn>
    static constexpr bool TakesToken =
        std::is_invocable_v<Fn, Clock::time_point, const std::shared_ptr<std::atomic_bool>&>;
    template <class Fn>
    using DispatchResult = typename std::conditional_t<
        TakesToken<Fn>,
        std::invoke_result<Fn, Clock::time_point, const std::shared_ptr<std::atomic_bool>&>,
        std::invoke_result<Fn, Clock::time_point, std::atomic_bool&>>::type;

    template <class Fn> auto dispatch(FuseOperationClass operation, Fn&& fn) -> DispatchResult<Fn> {
        using Result = DispatchResult<Fn>;
        const auto timeout = std::min(timeout_for(operation), absolute_timeout());
        const auto deadline = Clock::now() + timeout;
        const bool complete_once_started =
            operation != FuseOperationClass::lookup && operation != FuseOperationClass::read;
        auto cancelled = std::make_shared<std::atomic_bool>(false);
        auto request_state =
            std::make_shared<std::atomic<FuseRequestState>>(FuseRequestState::queued);
        auto promise = std::make_shared<std::promise<Result>>();
        auto future = promise->get_future();

        auto task = [promise, cancelled, request_state, complete_once_started,
                     fn = std::forward<Fn>(fn)](Clock::time_point task_deadline,
                                                std::atomic_bool& task_cancelled) mutable {
            // A mutation may time out only while queued; once started it has
            // exactly one observable outcome, else the kernel cannot know
            // whether it happened. Reads stay cancellable after they begin.
            if (Clock::now() >= task_deadline) {
                auto expected = FuseRequestState::queued;
                if (request_state->compare_exchange_strong(expected, FuseRequestState::cancelled,
                                                           std::memory_order_acq_rel)) {
                    task_cancelled.store(true, std::memory_order_relaxed);
                    try {
                        promise->set_exception(std::make_exception_ptr(
                            FsError(ETIMEDOUT, "FUSE request deadline exceeded before execution")));
                        // NOLINTNEXTLINE(bugprone-empty-catch): promise already satisfied
                    } catch (...) {
                    }
                }
                return;
            }

            auto expected = FuseRequestState::queued;
            if (!request_state->compare_exchange_strong(expected, FuseRequestState::running,
                                                        std::memory_order_acq_rel))
                return;

            try {
                const auto effective_deadline =
                    complete_once_started ? Clock::time_point::max() : task_deadline;
                // An operation that hands the request's cancellation to the store takes it
                // co-owned: the broker's flag is this same shared one.
                const auto run = [&]() -> decltype(auto) {
                    if constexpr (TakesToken<Fn>)
                        return fn(effective_deadline, cancelled);
                    else
                        return fn(effective_deadline, task_cancelled);
                };
                if constexpr (std::is_void_v<Result>) {
                    run();
                    request_state->store(FuseRequestState::complete, std::memory_order_release);
                    promise->set_value();
                } else {
                    auto result = run();
                    request_state->store(FuseRequestState::complete, std::memory_order_release);
                    promise->set_value(std::move(result));
                }
            } catch (...) {
                request_state->store(FuseRequestState::complete, std::memory_order_release);
                try {
                    promise->set_exception(std::current_exception());
                    // NOLINTNEXTLINE(bugprone-empty-catch): promise already satisfied
                } catch (...) {
                }
            }
        };

        if (!submit_task(operation, deadline, cancelled, std::move(task)))
            throw FsError(EAGAIN, "FUSE request broker saturated");

        if (future.wait_until(deadline) != std::future_status::ready) {
            auto expected = FuseRequestState::queued;
            if (request_state->compare_exchange_strong(expected, FuseRequestState::cancelled,
                                                       std::memory_order_acq_rel)) {
                cancelled->store(true, std::memory_order_relaxed);
                note_timeout();
                throw FsError(ETIMEDOUT, "FUSE request deadline exceeded before execution");
            }

            if (!complete_once_started && expected == FuseRequestState::running) {
                cancelled->store(true, std::memory_order_relaxed);
                note_timeout();
                throw FsError(ETIMEDOUT, "FUSE request deadline exceeded");
            }

            // A started mutation: wait for its real result.
            future.wait();
        }
        if constexpr (std::is_void_v<Result>) {
            future.get();
            return;
        } else {
            return future.get();
        }
    }

    void note_timeout();

  public:
    // The stop token cancels the wait for the initial namespace, the one
    // unbounded wait in construction, so Service::stop() can join the
    // lifecycle thread if the metadata replica never arrives. The publication
    // target must outlive the frontend.
    FuseFrontend(FileSystem&, RetainedMemoryLedger&, FuseConfig, std::unique_ptr<LoaderAdmission>,
                 PublicationTarget&, std::stop_token = {});
    ~FuseFrontend() override;
    FuseFrontend(const FuseFrontend&) = delete;
    FuseFrontend& operator=(const FuseFrontend&) = delete;

    std::string_view name() const override {
        return "fuse";
    }
    std::vector<HydrationHint> hints() override;
    void set_wake_callback(std::function<void()> callback) override;
    // Called by a namespace refresh after it takes its metadata view and before
    // it confirms or adopts it, on the refreshing thread: a test holds a refresh
    // there. Unset by default.
    void set_refresh_view_taken(std::function<void()> stage);
    // Called by a data publication after its metadata commit returns and before
    // the inode takes the committed entry as its base, on the publishing
    // thread, with the inode's id: a test holds a publication there. Unset by
    // default.
    void set_publication_committed(std::function<void(uint64_t inode)> stage);

    std::chrono::milliseconds absolute_timeout() const;
    const FuseConfig& config() const;

    FuseEntryAttributes getattr(std::string_view path);
    std::vector<std::pair<std::string, FuseEntryAttributes>> readdir(std::string_view path);
    void mkdir(std::string_view path, uint32_t mode, uint32_t uid, uint32_t gid);
    void rmdir(std::string_view path);
    void unlink(std::string_view path);
    void rename(std::string_view from, std::string_view to, bool noreplace = false);
    void chmod(std::string_view path, uint32_t mode);
    void chown(std::string_view path, uint32_t uid, uint32_t gid, bool set_uid, bool set_gid);
    void utimens(std::string_view path, int64_t mtime_ns);

    FuseOpenHandle open(std::string_view path, bool readable, bool writable, bool append,
                        bool truncate);
    FuseOpenHandle create(std::string_view path, uint32_t mode, uint32_t uid, uint32_t gid,
                          bool readable, bool writable, bool append);
    size_t read(uint64_t inode, uint64_t offset, std::span<uint8_t>);
    size_t read(const FuseOpenHandle&, uint64_t offset, std::span<uint8_t>);
    size_t write(uint64_t inode, uint64_t offset, std::span<const uint8_t>, bool append = false);
    void truncate(uint64_t inode, uint64_t size);
    void truncate(std::string_view path, uint64_t size);
    void flush(uint64_t inode);
    // Waits for the file's namespace change and durable data to be published.
    void fsync(uint64_t inode);
    // Waits for every namespace change acknowledged so far to be published.
    void fsyncdir();
    void release(uint64_t inode, bool writable);

    std::pair<uint64_t, uint64_t> logical_capacity() const;
    std::string path_for_inode(uint64_t inode) const;
    std::optional<uint64_t> inode_for_path(std::string_view path);
    std::vector<FuseDirtyRange> dirty_ranges(uint64_t inode) const;
    FuseFrontendStatus status() const;
    FuseFrontendDiagnostics diagnostics() const noexcept;
    std::optional<BlockedNamespaceOperation> blocked_namespace_operation() const;
    // Abandons the blocked operation only if its sequence still matches;
    // false if no such operation is blocked.
    bool skip_blocked_namespace_operation(uint64_t sequence);
    std::vector<ParkedPublication> parked_publications() const;
    bool retry_parked_publication(uint64_t inode);
    bool abandon_parked_publication(uint64_t inode);
    bool wait_for_idle(std::chrono::milliseconds timeout = std::chrono::seconds(10));
    // Fails every publication wait with EIO before unmount: a stopping node's
    // store writes are cancelled, so an fsync could never finish. The data is
    // durable in the local journal and recovery publishes it after restart.
    void interrupt_waits();
    void stop();
};

} // namespace macha
