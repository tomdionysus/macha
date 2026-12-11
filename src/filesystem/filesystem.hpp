// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "cluster/data_work.hpp"
#include "cluster/membership.hpp"
#include "contract/retention_class.hpp"
#include "contract/thread_safety.hpp"
#include "dagda/context.h"
#include "dagda/ledger/object_trie.h"
#include "dagda/ledger/reference_counts.h"
#include "metadata/metadata_manager.hpp"
#include "metadata/metadata_server.hpp"
#include "metadata/namespace_control_store.hpp"
#include "write_behind.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>
namespace macha {
class FsError : public std::runtime_error {
    int c_;

  public:
    FsError(int c, const std::string& s) : std::runtime_error(s), c_(c) {}
    int code() const {
        return c_;
    }
};
// A commit whose basis is stale: the entry's content changed since the
// handle opened (another writer, or a reconciliation merge rolling the file
// back to an earlier state of its own writes). EAGAIN like any FsError to a
// caller that reads only the code; a writer that can re-base catches this.
class FsStaleBasis final : public FsError {
  public:
    explicit FsStaleBasis(const std::string& s) : FsError(EAGAIN, s) {}
};
// No node present could take the bytes (a write that landed nowhere): EIO to
// a caller that reads only the code; a writer that can wait catches this.
class FsStorageUnavailable final : public FsError {
  public:
    explicit FsStorageUnavailable(const std::string& s) : FsError(EIO, s) {}
};
class FileSystem;
class PlaybackTracker;

// What a namespace tree refers to, frozen at one root: its DATA extents and
// the tree's own nodes (control objects). A record's value is its count.
struct NamespaceReferences {
    dagda::ledger::ObjectTrie::Snapshot extents;
    dagda::ledger::ObjectTrie::Snapshot nodes;
};

// The same, listed: each sorted and distinct.
struct NamespaceListing {
    std::vector<ObjectId> extents;
    std::vector<ObjectId> nodes;
};

struct MaintenanceObjects {
    // What the namespace of the head read refers to: its DATA
    // extents and the tree's own nodes (empty for an inline namespace).
    dagda::ledger::ObjectTrie::Snapshot referenced_extents;
    dagda::ledger::ObjectTrie::Snapshot referenced_nodes;
    // The extents of unresolved conflict alternatives, sorted and distinct:
    // live until resolved.
    std::vector<ObjectId> conflict_live;
    // Every tombstone, inline and in batches, the latest per object, sorted.
    std::vector<GarbageRef> garbage;
    // The head's tombstone batches: control objects, collected whole.
    std::vector<TombstoneBatch> tombstone_batches;
    // The same head's catalogue root, and every root it names.
    std::optional<ObjectId> catalogue_root;
    std::set<ObjectId> catalogue_roots;
    // The replica's heads_revision(), read before the head was.
    uint64_t heads_revision{};
    RetentionClock observed_mutations;
    size_t entries{};
    size_t extents{};
};

struct WriteHandleDiagnostics {
    uint64_t id{};
    uint64_t logical_size{};
    uint64_t staged_size{};
    size_t buffer_size{};
    bool sequential{};
    bool temp_open{};
    uint64_t temp_size{};
    size_t append_tail_fetches{};
    size_t materialize_source_reads{};
    size_t new_extent_puts{};
    size_t rebuild_reused_extents{};
    size_t rebuild_put_extents{};
    size_t pending_extent_puts{};
    size_t peak_pending_extent_puts{};
    FrameType work_frame_type{FrameType::loader};
    uint64_t work_quantum_bytes{};
    uint64_t materialize_source_bytes{};
    size_t materialize_steps{};
    uint64_t rebuild_source_bytes{};
    size_t rebuild_steps{};
};

struct WritePreparation {
    bool ready{};
    uint64_t bytes_processed{};
};

struct ExtentExecutorDiagnostics {
    uint64_t workers{};
    uint64_t queued{};
    uint64_t active{};
    uint64_t peak_queued{};
    uint64_t peak_active{};
    uint64_t submitted{};
};

struct FilesystemNamespaceMutation {
    enum class Kind : uint8_t { mkdir, create, rmdir, unlink, rename, chmod, chown, utimens };
    Kind kind{};
    std::string from;
    std::string to;
    bool noreplace{};
    uint32_t mode{};
    uint32_t uid{};
    uint32_t gid{};
    bool set_uid{};
    bool set_gid{};
    int64_t mtime_ns{};
};

struct FilesystemNamespaceBatchResult {
    MetadataRecord record;
    size_t applied{};
    std::vector<std::optional<FsEntry>> entries;
    std::optional<int> failure_code;
    std::string failure_message;
};

class ReadHandle {
    dagda::Context& c_;
    // e_, playback_ and playback_session_ are fixed at construction.
    const FsEntry e_;
    PlaybackTracker* const playback_{};
    uint64_t playback_session_{};
    std::atomic<FrameType> frame_type_{FrameType::read_ahead};
    // Held across extent fetches from the store.
    IoMutex m_;
    uint64_t last_ MACHA_GUARDED_BY(m_){};
    size_t cached_index_ MACHA_GUARDED_BY(m_){static_cast<size_t>(-1)};
    // The store's own buffer, shared: kept until the next extent is wanted.
    dagda::store::ObjectData cached_extent_ MACHA_GUARDED_BY(m_);
    const Bytes& extent(size_t, Clock::time_point, const std::shared_ptr<std::atomic_bool>&)
        MACHA_REQUIRES(m_);

  public:
    ReadHandle(dagda::Context&, FsEntry, PlaybackTracker* = nullptr, std::string path = {},
               FrameType frame_type = FrameType::read_ahead);
    ~ReadHandle();
    // Copies into `out` on the caller's thread, before returning. `cancelled` is co-owned
    // with the store, which may check it after a read has returned.
    size_t read(uint64_t, std::span<uint8_t>, Clock::time_point deadline = {},
                const std::shared_ptr<std::atomic_bool>& cancelled = {});
};
enum class WriteDurability : uint8_t {
    immediate,
    publication_generation,
};

// One file generation being published from durable local input: its extents
// are staged provisionally, drained, and committed to the namespace. Every
// operation is thread_safe; a publication drives one writer from one worker
// at a time.
class PublicationWriter {
  public:
    virtual ~PublicationWriter() = default;

    // Stage the existing generation a write at `offset` overlaps, within
    // `byte_budget` (zero: to completion); !ready asks the caller to yield.
    static constexpr Waits prepare_write_waits = Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety prepare_write_safety = ThreadSafety::thread_safe;
    virtual WritePreparation prepare_write(uint64_t offset, uint64_t byte_budget) = 0;

    static constexpr Waits prepare_commit_waits =
        Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety prepare_commit_safety = ThreadSafety::thread_safe;
    virtual WritePreparation prepare_commit(uint64_t byte_budget) = 0;

    static constexpr Waits write_waits = Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety write_safety = ThreadSafety::thread_safe;
    virtual size_t write(uint64_t offset, std::span<const uint8_t>) = 0;

    static constexpr Waits truncate_waits = Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety truncate_safety = ThreadSafety::thread_safe;
    virtual void truncate(uint64_t size) = 0;

    // Waits for every staged extent put; a failure here is retryable and
    // leaves the writer usable.
    static constexpr Waits drain_staging_waits = Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety drain_staging_safety = ThreadSafety::thread_safe;
    virtual void drain_staging() = 0;

    // The mtime the next commit publishes.
    static constexpr Waits set_committed_mtime_waits = Waits::locks;
    static constexpr ThreadSafety set_committed_mtime_safety = ThreadSafety::thread_safe;
    virtual void set_committed_mtime(int64_t mtime_ns) = 0;

    static constexpr Waits commit_waits = Waits::data_device | Waits::network | Waits::locks;
    static constexpr ThreadSafety commit_safety = ThreadSafety::thread_safe;
    virtual void commit() = 0;

    // The entry the last commit published; its content dot is that commit's.
    static constexpr Waits committed_entry_waits = Waits::locks;
    static constexpr ThreadSafety committed_entry_safety = ThreadSafety::thread_safe;
    virtual FsEntry committed_entry() const = 0;

    static constexpr Waits diagnostics_waits = Waits::locks;
    static constexpr ThreadSafety diagnostics_safety = ThreadSafety::thread_safe;
    virtual WriteHandleDiagnostics diagnostics() const = 0;
};

// Where the FUSE frontend publishes spooled file data. FileSystem is the
// production target.
class PublicationTarget {
  public:
    virtual ~PublicationTarget() = default;

    // Opens a writer for one generation of the file at `path`; ENOENT when
    // the path is absent. `pipeline_bytes` bounds provisional extent data in
    // flight.
    static constexpr Waits open_publication_waits = Waits::network | Waits::locks;
    static constexpr ThreadSafety open_publication_safety = ThreadSafety::thread_safe;
    virtual std::shared_ptr<PublicationWriter> open_publication(const std::string& path,
                                                                bool cache_puts,
                                                                uint64_t pipeline_bytes,
                                                                DataWorkContext) = 0;

    // Advances whenever the nodes or the storage a publication depends on
    // change: a publication that kept failing is worth another attempt. An
    // atomic read.
    virtual uint64_t reachability_epoch() const noexcept {
        return 0;
    }
};

class WriteHandle final : public PublicationWriter {
    friend class FileSystem;
    class PlaybackTracker;

    // Held across the temp file's I/O, extent puts and fetches, durability
    // barriers and the metadata commit.
    mutable IoMutex m_;
    FileSystem& fs_;
    // Written by FileSystem under fs_.open_writes_mutex_; read through
    // current_path(), which takes it.
    std::string path_;
    FsEntry base_ MACHA_GUARDED_BY(m_);
    uint64_t expected_ MACHA_GUARDED_BY(m_){};
    bool sequential_ MACHA_GUARDED_BY(m_){};
    bool dirty_ MACHA_GUARDED_BY(m_){};
    const bool cache_puts_{};
    const WriteDurability durability_{WriteDurability::immediate};
    const DataWorkContext work_context_{};
    // A deferred extent and the ticket its barrier is asked through.
    struct Durability {
        ObjectId id;
        dagda::Ticket ticket;
    };
    std::vector<Durability> deferred_extents_ MACHA_GUARDED_BY(m_);
    // One wait over the extents' tickets. `lost`: copies a barrier refused for
    // good (BarrierLoss) or tickets the store forgot, to be put again;
    // `unmet`: anything else short of its level, a transient failure.
    struct DurabilityOutcome {
        bool unmet{};
        std::vector<Durability> extents;
    };
    DurabilityOutcome await_durability(const std::vector<Durability>& extents) MACHA_REQUIRES(m_);
    struct StagedExtentResult {
        ExtentRef extent;
        dagda::Ticket ticket;
        std::chrono::milliseconds elapsed{};
    };
    struct PendingExtent {
        uint64_t bytes{};
        uint64_t offset{};
        bool cache_put{};
        std::shared_ptr<const Bytes> payload;
        std::future<StagedExtentResult> result;
        // The running put's own cancel; a relaunch has a new one.
        std::shared_ptr<std::atomic_bool> cancelled;
        std::optional<RetainedMemoryLedger::Lease> memory;
    };
    std::deque<PendingExtent> pending_extents_ MACHA_GUARDED_BY(m_);
    uint64_t pending_extent_bytes_ MACHA_GUARDED_BY(m_){};
    const uint64_t publication_pipeline_bytes_{};
    size_t peak_pending_extents_ MACHA_GUARDED_BY(m_){};
    uint64_t logical_ MACHA_GUARDED_BY(m_){};
    uint64_t staged_ MACHA_GUARDED_BY(m_){};
    std::vector<ExtentRef> extents_ MACHA_GUARDED_BY(m_);
    Bytes buffer_ MACHA_GUARDED_BY(m_);
    std::optional<RetainedMemoryLedger::Lease> buffer_memory_ MACHA_GUARDED_BY(m_);
    std::optional<ExtentRef> append_tail_ MACHA_GUARDED_BY(m_);
    int temp_ MACHA_GUARDED_BY(m_){-1};
    std::filesystem::path temp_path_ MACHA_GUARDED_BY(m_);
    // The staging file shares the control filesystem: its dirty data is kept
    // small (write_behind.hpp).
    WriteBehind temp_write_behind_ MACHA_GUARDED_BY(m_);
    const uint64_t diagnostic_id_{};
    uint64_t diagnostic_write_sequence_ MACHA_GUARDED_BY(m_){};
    size_t diagnostic_completed_extents_ MACHA_GUARDED_BY(m_){};
    size_t append_tail_fetches_ MACHA_GUARDED_BY(m_){};
    size_t materialize_source_reads_ MACHA_GUARDED_BY(m_){};
    uint64_t materialize_source_bytes_ MACHA_GUARDED_BY(m_){};
    size_t materialize_steps_ MACHA_GUARDED_BY(m_){};
    bool materializing_ MACHA_GUARDED_BY(m_){};
    uint64_t materialize_offset_ MACHA_GUARDED_BY(m_){};
    size_t materialize_extent_index_ MACHA_GUARDED_BY(m_){};
    size_t new_extent_puts_ MACHA_GUARDED_BY(m_){};
    size_t rebuild_reused_extents_ MACHA_GUARDED_BY(m_){};
    size_t rebuild_put_extents_ MACHA_GUARDED_BY(m_){};
    uint64_t rebuild_source_bytes_ MACHA_GUARDED_BY(m_){};
    size_t rebuild_steps_ MACHA_GUARDED_BY(m_){};
    bool rebuilding_ MACHA_GUARDED_BY(m_){};
    bool rebuild_prepared_ MACHA_GUARDED_BY(m_){};
    // Edit a canonical committed manifest as a sparse changed-range overlay;
    // unchanged extents stay references and are never copied to the temp file.
    bool sparse_overlay_ MACHA_GUARDED_BY(m_){};
    std::optional<int64_t> committed_mtime_ MACHA_GUARDED_BY(m_);
    struct ChangedRange {
        uint64_t begin{};
        uint64_t end{};
    };
    std::vector<ChangedRange> changed_ranges_ MACHA_GUARDED_BY(m_);
    uint64_t rebuild_offset_ MACHA_GUARDED_BY(m_){};
    size_t rebuild_index_ MACHA_GUARDED_BY(m_){};
    std::vector<ExtentRef> rebuild_handle_extents_ MACHA_GUARDED_BY(m_);
    struct DiagnosticWriteRange {
        uint64_t sequence{};
        uint64_t offset{};
        size_t length{};
        Hash256 hash{};
    };
    std::map<std::pair<uint64_t, size_t>, std::pair<uint64_t, Hash256>>
        diagnostic_exact_writes_ MACHA_GUARDED_BY(m_);
    // Trace-only; bounded so it never records every write of a bulk transfer.
    std::deque<DiagnosticWriteRange> diagnostic_writes_ MACHA_GUARDED_BY(m_);
    static constexpr size_t diagnostic_write_limit_ = 4096;
    std::chrono::milliseconds flush() MACHA_REQUIRES(m_);
    std::chrono::milliseconds drain_one_extent() MACHA_REQUIRES(m_);
    std::chrono::milliseconds drain_staging_locked() MACHA_REQUIRES(m_);
    void prepare_append_tail() MACHA_REQUIRES(m_);
    bool canonical_base() const MACHA_REQUIRES(m_);
    void stage_temp(std::span<const uint8_t>, uint64_t offset) MACHA_REQUIRES(m_);
    void begin_sparse_overlay() MACHA_REQUIRES(m_);
    void note_changed_range(uint64_t, uint64_t) MACHA_REQUIRES(m_);
    bool range_changed(uint64_t, uint64_t) const MACHA_REQUIRES(m_);
    WritePreparation materialize_step(uint64_t) MACHA_REQUIRES(m_);
    void materialize() MACHA_REQUIRES(m_);
    WritePreparation rebuild_step(uint64_t) MACHA_REQUIRES(m_);
    void rebuild() MACHA_REQUIRES(m_);
    void cleanup() MACHA_REQUIRES(m_);
    void diagnostic_stage_extent(const char*, size_t, uint64_t, size_t) MACHA_REQUIRES(m_);
    void diagnostic_stage_checkpoint(const char*) MACHA_REQUIRES(m_);
    void launch_pending_extent(PendingExtent&) MACHA_REQUIRES(m_);
    void ensure_buffer_memory() MACHA_REQUIRES(m_);
    std::string current_path() const;

  public:
    WriteHandle(FileSystem&, std::string, FsEntry, bool, bool cache_puts = false,
                WriteDurability = WriteDurability::immediate,
                uint64_t publication_pipeline_bytes = 0,
                DataWorkContext work_context = DataWorkContext{});
    ~WriteHandle() override;
    // Prepares any existing generation needed for a write at `offset`. Zero
    // budget runs to completion; non-zero is a hard DATA byte quantum and may
    // return !ready so the caller can yield.
    WritePreparation prepare_write(uint64_t offset, uint64_t byte_budget = 0) override;
    WritePreparation prepare_commit(uint64_t byte_budget = 0) override;
    size_t write(uint64_t, std::span<const uint8_t>) override;
    void truncate(uint64_t) override;
    void commit() override;
    // The mtime the next commit publishes. The FUSE frontend sets the inode's
    // visible mtime so a utimens after the writes (rsync's order) is not
    // overwritten by the asynchronous publication's own timestamp.
    void set_committed_mtime(int64_t mtime_ns) override {
        Lock lock(m_);
        committed_mtime_ = mtime_ns;
    }
    void drain_staging() override;
    WriteHandleDiagnostics diagnostics() const override;
    FsEntry committed_entry() const override {
        Lock lock(m_);
        return base_;
    }
    uint64_t diagnostic_id() const noexcept {
        return diagnostic_id_;
    }
    uint64_t size() const {
        Lock lock(m_);
        return logical_;
    }
};
class FileSystem final : public PublicationTarget {
    friend class WriteHandle;

    const Config& config_;
    NodeId node_id_;
    const Membership& membership_;
    LocalState& local_;
    MetadataServer& metadata_server_;
    RetainedMemoryLedger& retained_memory_;
    // The store, through the contract Macha's code calls.
    dagda::Context& context_;
    // The namespace's reference counts, the store node's: the census is their
    // single owner, on the maintenance thread.
    dagda::ledger::ReferenceCounts& references_;
    MetadataView& m_;
    PlaybackTracker* playback_{};
    // Held across open_write()'s path resolution and getattr, and the rename
    // fix-up's logging.
    IoMutex open_writes_mutex_;
    std::vector<std::weak_ptr<WriteHandle>> open_writes_ MACHA_GUARDED_BY(open_writes_mutex_);
    // Group commit of namespace batches. A batch that arrives while a commit
    // is in flight waits in the queue; whoever commits next takes every
    // waiting batch into its one metadata commit. A batch whose operations
    // fail is undone within that commit and fails alone.
    struct QueuedNamespaceBatch {
        std::span<const FilesystemNamespaceMutation> operations;
        bool atomic{};
        FilesystemNamespaceBatchResult result;
        std::exception_ptr error;
        bool done{};
    };
    Mutex namespace_batch_queue_mutex_;
    std::vector<QueuedNamespaceBatch*>
        namespace_batch_queue_ MACHA_GUARDED_BY(namespace_batch_queue_mutex_);
    // Held across the metadata commit by the thread committing the queue.
    IoMutex namespace_batch_commit_mutex_;
    void apply_namespace_batch_to(QueuedNamespaceBatch&, NamespaceWorkingSet&, MetadataSnapshot&,
                                  MetadataDelta&);
    // Cooperative cancellation of mount I/O at shutdown; extent transfers carry
    // it into the store.
    // Co-owned with the store's reads, which may check it after a call returns.
    std::shared_ptr<std::atomic_bool> io_cancelled_ = std::make_shared<std::atomic_bool>(false);
    // One extent `id` through the Context under the mount's cancel: deferred
    // for a publication generation, else at once; `budget` carries a
    // no-progress budget and its counter when set. Failures are FsErrors
    // (EINTR cancelled, FsStorageUnavailable when no node took it); the
    // ticket is a deferred write's, for the barrier. `cancelled`, when given,
    // ends this put alone; the mount's cancel sets it too.
    dagda::Ticket put_extent(const ObjectId& id, std::span<const uint8_t> bytes, bool deferred,
                             FrameType frame, const DataWorkContext* budget,
                             const std::shared_ptr<std::atomic_bool>& cancelled = {});
    // The cancels of the puts now in the store that have one of their own: the
    // store watches one flag per write, so the mount's cancel sets each.
    Mutex put_cancels_mutex_;
    std::vector<std::shared_ptr<std::atomic_bool>>
        put_cancels_ MACHA_GUARDED_BY(put_cancels_mutex_);
    // An existing extent through the Context, under the mount's cancel and no
    // deadline: null when it could not be read.
    dagda::store::ObjectData get_extent(const ObjectId& id, size_t stripe, FrameType frame);
    // Fixed process-lifetime executor for publication extents: a thread per
    // extent makes glibc's per-thread arenas retain gigabytes. The queue holds
    // two tasks per worker, matching the default per-publication pipeline.
    using ExtentTask = std::packaged_task<WriteHandle::StagedExtentResult()>;
    mutable Mutex extent_tasks_mutex_;
    std::condition_variable_any extent_tasks_cv_;
    std::deque<std::shared_ptr<ExtentTask>> extent_tasks_ MACHA_GUARDED_BY(extent_tasks_mutex_);
    // Fixed at construction.
    size_t extent_worker_limit_{};
    size_t extent_task_limit_{};
    std::atomic_uint64_t extent_tasks_active_{};
    std::atomic_uint64_t extent_tasks_peak_queued_{};
    std::atomic_uint64_t extent_tasks_peak_active_{};
    std::atomic_uint64_t extent_tasks_submitted_{};
    // Counts releases of MemoryOwner::publication leases (an extent retiring
    // into the manifest, a handle committing): the only events that can end a
    // retained-memory admission wait. Admitted quanta must not count, or a
    // failing node re-arms every no-progress deadline and never parks.
    // Co-owned with the store writes that read it as their progress.
    std::shared_ptr<std::atomic_uint64_t> write_progress_ =
        std::make_shared<std::atomic_uint64_t>(0);
    std::vector<std::jthread> extent_workers_ MACHA_GUARDED_BY(extent_tasks_mutex_);
    void extent_worker(const std::stop_token&);
    std::future<WriteHandle::StagedExtentResult>
        submit_extent_task(std::function<WriteHandle::StagedExtentResult()>);
    // A path as the namespace stores it. `ambiguous` when two stored names
    // are canonically equivalent to the one asked for.
    struct ResolvedPath {
        std::optional<std::string> path;
        bool ambiguous{};
    };
    static ResolvedPath resolve_in(const MetadataSnapshot&, const NamespaceNodeStore&,
                                   const std::string& normalized);
    std::optional<std::string> resolve_existing_path(const std::string&);
    std::string resolve_new_path(const std::string&);

    // Held across namespace walks and entry lookups that read tree nodes
    // from the control store, which may fetch them from peers.
    IoMutex media_index_mutex_;
    uint64_t media_index_namespace_revision_ MACHA_GUARDED_BY(media_index_mutex_){};
    bool media_index_valid_ MACHA_GUARDED_BY(media_index_mutex_){};
    // Owns the entries media_index_ refers to. Content-addressed media ids stay
    // valid across generations; only a miss inspects newer metadata.
    std::shared_ptr<const MetadataSnapshot>
        media_index_snapshot_ MACHA_GUARDED_BY(media_index_mutex_);
    // Media id to every path holding that content.
    std::map<std::string, std::vector<std::string>, std::less<>>
        media_index_ MACHA_GUARDED_BY(media_index_mutex_);
    // The tree the index was built from, when the namespace is a tree.
    std::optional<ObjectId> media_index_root_ MACHA_GUARDED_BY(media_index_mutex_);
    void refresh_media_index(const MetadataSnapshotView&) MACHA_REQUIRES(media_index_mutex_);
    // Held across a census: the reference counts (LocalState's) brought to a
    // namespace's tree, by a walk of the whole namespace the first time and
    // by tree diff after, across restarts.
    IoMutex maintenance_build_mutex_;
    // Brings the counts to `snapshot`'s namespace.
    // `pause` runs between entries, and may throw to leave the counts as they
    // stood.
    void census_count(const MetadataSnapshot&, const std::function<void()>& pause = {})
        MACHA_REQUIRES(maintenance_build_mutex_);
    void census_walk(const MetadataSnapshot&, const std::function<void()>& pause)
        MACHA_REQUIRES(maintenance_build_mutex_);
    // False when the counts cannot be brought to `root` from where they stand.
    bool census_follow(const ObjectId& root, const std::function<void()>& pause)
        MACHA_REQUIRES(maintenance_build_mutex_);
    MaintenanceObjects maintenance_objects_from(const MetadataSnapshotView&)
        MACHA_REQUIRES(maintenance_build_mutex_);
    Mutex maintenance_index_mutex_;
    std::shared_ptr<const MaintenanceObjects>
        maintenance_index_ MACHA_GUARDED_BY(maintenance_index_mutex_);
    // Decoded local replica record, cached apart from MetadataManager's
    // authoritative read path, which local snapshot views must never enter.
    // Held across the replica's materialisation, which reads history frames
    // from disk.
    IoMutex local_snapshot_mutex_;
    uint64_t local_snapshot_generation_ MACHA_GUARDED_BY(local_snapshot_mutex_){};
    Hash256 local_snapshot_hash_ MACHA_GUARDED_BY(local_snapshot_mutex_){};
    std::shared_ptr<const MetadataSnapshot>
        local_snapshot_cache_ MACHA_GUARDED_BY(local_snapshot_mutex_);
    void commit_write(WriteHandle&, const FsEntry&, uint64_t, const std::vector<ExtentRef>&,
                      FsEntry*, std::optional<int64_t> mtime_override = {});
    static void require_parent(const NamespaceWorkingSet&, const std::string&);
    static std::optional<FsEntry> apply_namespace_mutation(NamespaceWorkingSet&, MetadataDelta&,
                                                           const FilesystemNamespaceMutation&);

  public:
    // Removes the write staging files `node` left in `state_path/tmp` when it
    // stopped without finishing them. Only that node's own, and only before
    // its filesystem exists, so no handle can hold one. Returns the files and
    // bytes removed.
    static std::pair<size_t, uint64_t>
    remove_abandoned_write_files(const std::filesystem::path& state_path, const NodeId& node);
    // Clears this node's abandoned write files first.
    FileSystem(const Config&, NodeId, const Membership&, LocalState&, MetadataServer&,
               dagda::Context&, dagda::ledger::ReferenceCounts&, MetadataView&,
               RetainedMemoryLedger&, PlaybackTracker* = nullptr);
    FsEntry getattr(const std::string&);
    std::vector<std::pair<std::string, FsEntry>> readdir(const std::string&);
    void mkdir(const std::string&, uint32_t, uint32_t, uint32_t);
    void rmdir(const std::string&);
    FsEntry create_file(const std::string&, uint32_t, uint32_t, uint32_t);
    void unlink(const std::string&);
    void rename(const std::string&, const std::string&, bool = false);
    void chmod(const std::string&, uint32_t);
    void chown(const std::string&, uint32_t, uint32_t, bool, bool);
    void utimens(const std::string&, int64_t);
    // `atomic`: all or nothing, so with an `identity` "clock advanced" means
    // the whole batch applied. Otherwise the largest valid prefix commits and
    // the failure is reported in the result.
    FilesystemNamespaceBatchResult
    apply_namespace_batch(std::span<const FilesystemNamespaceMutation>,
                          std::optional<MetadataMutationIdentity> identity = {},
                          bool atomic = false);
    void truncate_file(const std::string&, uint64_t);
    // A read nobody is viewing: speculative work.
    std::shared_ptr<ReadHandle> open_read(const std::string&);
    // Opens a resolved immutable entry, so a path replacement cannot change
    // the bytes under a playback session.
    std::shared_ptr<ReadHandle> open_read(const FsEntry&, const std::string& logical_path,
                                          bool track_playback = true,
                                          FrameType frame_type = FrameType::foreground);
    std::optional<std::pair<std::string, FsEntry>> find_media(std::string_view);
    // The media id of every file in this node's own head, in order.
    std::vector<std::string> media_ids();
    // Every file of this node's own head that has content, as (path, media
    // id) in path order, and the head they are of. From the index: no
    // namespace walk once it is built.
    std::vector<std::pair<std::string, std::string>> media_files(MetadataSnapshotView& of);
    // The file at `path` if its content is `id`, without its extents: an
    // index lookup and one stat-only read. None also when `path` is another
    // spelling of the name the file is kept under.
    std::optional<FsEntry> media_stat(std::string_view id, std::string_view path);
    // Every path in this node's own head whose content is `id`, in order. From
    // the index.
    std::vector<std::string> media_paths(std::string_view id);
    std::shared_ptr<WriteHandle>
    open_write(const std::string&, bool, bool cache_puts = false,
               WriteDurability = WriteDurability::immediate,
               uint64_t publication_pipeline_bytes = 0,
               const DataWorkContext& work_context = DataWorkContext{});
    // open_write() for a publication generation, never truncating.
    uint64_t reachability_epoch() const noexcept override;
    std::shared_ptr<PublicationWriter> open_publication(const std::string& path, bool cache_puts,
                                                        uint64_t pipeline_bytes,
                                                        DataWorkContext work_context) override;
    std::optional<uint64_t> active_write_size(const std::string&);
    // `stale_basis_is_replayable`: a mismatched basis is ESTALE, not EAGAIN. A
    // publication writer's basis is then permanently wrong, so the generation
    // must be replayed from the spool against a fresh writer. Foreground
    // handles keep EAGAIN, where retrying is meaningful.
    void commit_file(const std::string&, const FsEntry&, uint64_t, const std::vector<ExtentRef>&,
                     FsEntry*, std::optional<int64_t> mtime_override = {},
                     bool stale_basis_is_replayable = false);
    std::pair<uint64_t, uint64_t> logical_capacity() const;
    MetadataSnapshotView local_snapshot_view();
    std::optional<MetadataSnapshotView> available_snapshot_view() const;
    // Whether this node holds several heads to read, so a fold is coming.
    bool metadata_fold_pending() const {
        return local_.replica().usable_head_identities().size() > 1;
    }
    uint64_t available_snapshot_generation() const noexcept {
        return m_.current_generation();
    }
    uint64_t available_namespace_revision() const noexcept {
        return m_.current_namespace_revision();
    }
    uint64_t local_committed_metadata_generation() const noexcept {
        return local_.replica().committed_generation();
    }
    uint64_t known_metadata_generation() const noexcept {
        return metadata_server_.known_generation();
    }
    // Hashes namespace/content identity, excluding catalogue metadata, so the
    // catalogue scanner's own commits cannot trigger a rescan loop.
    Hash256 namespace_signature(uint64_t* metadata_generation = nullptr);
    std::optional<Hash256>
    available_namespace_signature(uint64_t* metadata_generation = nullptr) const;
    // What this node's own head refers to, built once for each set of heads.
    // `pause` runs between the entries a build walks, and may throw to end it.
    std::shared_ptr<const MaintenanceObjects>
    maintenance_objects_cached(const std::function<void()>& pause = {});
    // What the converged namespace refers to, from a walk of all of it and
    // apart from the counts: the reference for checking them.
    NamespaceListing walk_namespace_references();
    // What the namespace of `snapshot` refers to, from the counts brought to
    // its tree. None for a namespace that is not a tree.
    std::optional<NamespaceReferences> namespace_references(const MetadataSnapshot& snapshot);
    dagda::Context& context() {
        return context_;
    }
    // Read-only view of the namespace tree nodes. Cheap, so made per call
    // rather than cached, which also prevents writing through it.
    ControlNamespaceNodeStore namespace_nodes() {
        return ControlNamespaceNodeStore::for_reading(context_);
    }
    void note_interactive_activity(uint64_t bytes = 0) {
        context_.activity().note(FrameType::read_ahead, bytes);
    }
    void note_foreground_activity(uint64_t bytes = 0) {
        context_.activity().note(FrameType::foreground, bytes);
    }
    std::chrono::milliseconds idle_for(WorkClass work_class) const {
        return context_.activity().idle_for(work_class);
    }
    void reset_io_cancellation() {
        io_cancelled_->store(false, std::memory_order_relaxed);
    }
    void request_io_cancellation() {
        io_cancelled_->store(true, std::memory_order_relaxed);
        {
            Lock lock(put_cancels_mutex_);
            for (const auto& cancelled : put_cancels_)
                cancelled->store(true, std::memory_order_relaxed);
        }
        extent_tasks_cv_.notify_all();
    }
    bool io_cancellation_requested() const {
        return io_cancelled_->load(std::memory_order_relaxed);
    }
    ExtentExecutorDiagnostics extent_executor_diagnostics() const;
    const Config& config() const {
        return config_;
    }
    NodeId node_id() const {
        return node_id_;
    }
    size_t extent_size() const {
        return config_.extent_size;
    }
    // Process-wide: memory one writer releases can admit another, so any
    // writer's progress re-arms every no-progress window.
    std::shared_ptr<const std::atomic_uint64_t> write_progress() const noexcept {
        return write_progress_;
    }
    void note_write_progress() noexcept {
        write_progress_->fetch_add(1, std::memory_order_relaxed);
    }
};

// Derived only from logical size and the ordered extent manifest, so stable
// across renames.
std::string file_media_id(const FsEntry&);

} // namespace macha
