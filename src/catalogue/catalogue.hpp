// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/skip_segments.hpp"
#include "contract/thread_safety.hpp"
#include "dagda/context.h"
#include "dagda/contract/reachability.h"
#include "media/media_engine.hpp"
#include "metadata/metadata_manager.hpp"
#include "metadata/metadata_server.hpp"

#include <array>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace macha {

enum class CatalogueKind : uint8_t {
    movie = 1,
    show = 2,
    season = 3,
    episode = 4,
    artist = 5,
    album = 6,
    track = 7,
    // Books, their authors and their series. None has a parent: a book
    // names its authors and series by reference, since it may have several
    // of each.
    book = 8,
    author = 9,
    series = 10
};

// The kinds that hold files.
bool catalogue_leaf_kind(CatalogueKind) noexcept;
// The kinds a book refers to, kept only while some book refers to them.
bool catalogue_referenced_kind(CatalogueKind) noexcept;
struct CatalogueItem;
// Whether a hand edit locked the item against the scanner.
bool catalogue_item_locked(const CatalogueItem&) noexcept;

struct CatalogueArtwork {
    std::string role;
    ObjectId id{};
    std::string mime_type;
    auto operator<=>(const CatalogueArtwork&) const = default;
};

// A book's place in one series; `index` is the book's position, fractional
// for a novella between two numbered books.
struct CatalogueSeriesRef {
    std::string series_id;
    std::optional<double> index;
    auto operator<=>(const CatalogueSeriesRef&) const = default;
};

struct CatalogueItem {
    std::string id;
    CatalogueKind kind{CatalogueKind::movie};
    std::string title;
    std::string sort_title;
    std::string synopsis;
    std::optional<std::string> parent_id;
    std::optional<int32_t> year;
    std::optional<int32_t> season_number;
    std::optional<int32_t> episode_number;
    std::optional<int32_t> disc_number;
    std::optional<int32_t> track_number;
    std::vector<std::string> aliases;
    std::map<std::string, std::string> external_ids;
    std::vector<std::string> media_ids;
    std::vector<CatalogueArtwork> artwork;
    // A book's authors in credited order, and its series.
    std::vector<std::string> author_ids;
    std::vector<CatalogueSeriesRef> series;
    std::optional<std::string> language;
    std::optional<std::string> publisher;
    std::optional<std::string> published;
    uint64_t revision{1};
    int64_t updated_ns{};
    auto operator<=>(const CatalogueItem&) const = default;
    // Whether this item refers to `id` as an author or a series.
    bool refers_to(std::string_view id) const noexcept;
};

// Current stored media-profile schema; see CatalogueSnapshot::MediaProfile.
inline constexpr uint32_t catalogue_media_profile_schema = 4;

struct CatalogueSnapshot {
    std::map<std::string, CatalogueItem> items;
    struct MediaProfile {
        // Schema 2 adds each stream's codec level and colour transfer; schema 3
        // its Dolby Vision profile and base-layer compatibility; schema 4 the
        // container's chapters. Clients decide from these, so an older profile
        // with a video stream is stale and is regenerated on the media's next
        // playback.
        uint32_t schema_version{catalogue_media_profile_schema};
        bool complete{true};
        MediaProbeResult probe;
        auto operator<=>(const MediaProfile&) const = default;
    };
    std::map<std::string, MediaProfile, std::less<>> media_profiles;
    // A media's keyframe byte index: an immutable DATA object beside the profile.
    std::map<std::string, ObjectId, std::less<>> media_indexes;
    // What a media's audio gives its skip segments: its fingerprint (an immutable
    // DATA object) and the segments its season's fingerprints found in it.
    struct MediaSkip {
        std::optional<ObjectId> fingerprint;
        std::vector<SkipSegment> segments;
        auto operator<=>(const MediaSkip&) const = default;
    };
    std::map<std::string, MediaSkip, std::less<>> media_skip;
};

// The catalogue is stored as a manifest of this many content-addressed
// shards; an item, media profile or media index lives in the shard its id
// hashes to.
inline constexpr size_t catalogue_shard_count = 64;
size_t catalogue_shard(std::string_view id);

// A catalogue as installed: one decoded shard per manifest slot, immutable,
// shared by pointer with every other view whose manifest names the same
// shard. Iteration is shard by shard, not in id order.
class CatalogueView {
  public:
    using Shard = CatalogueSnapshot;
    using Shards = std::array<std::shared_ptr<const Shard>, catalogue_shard_count>;
    using ShardIds = std::array<std::optional<ObjectId>, catalogue_shard_count>;

    // Every value of one of a shard's maps, across the shards.
    template <class Map, const Map Shard::* Member> class Range {
      public:
        class iterator {
            const Shards* shards_{};
            size_t slot_{catalogue_shard_count};
            typename Map::const_iterator at_{};

            void settle() {
                while (slot_ < catalogue_shard_count) {
                    const auto& shard = (*shards_)[slot_];
                    if (shard && at_ != ((*shard).*Member).end())
                        return;
                    ++slot_;
                    if (slot_ < catalogue_shard_count && (*shards_)[slot_])
                        at_ = ((*(*shards_)[slot_]).*Member).begin();
                }
            }

          public:
            using value_type = typename Map::value_type;
            using reference = const value_type&;
            using difference_type = std::ptrdiff_t;
            iterator() = default;
            explicit iterator(const Shards* shards) : shards_(shards), slot_(0) {
                if ((*shards_)[0])
                    at_ = ((*(*shards_)[0]).*Member).begin();
                settle();
            }
            reference operator*() const {
                return *at_;
            }
            const value_type* operator->() const {
                return &*at_;
            }
            iterator& operator++() {
                ++at_;
                settle();
                return *this;
            }
            bool operator==(const iterator& other) const {
                return slot_ == other.slot_ && (slot_ == catalogue_shard_count || at_ == other.at_);
            }
        };
        explicit Range(const Shards& shards) : shards_(&shards) {}
        iterator begin() const {
            return iterator(shards_);
        }
        iterator end() const {
            return {};
        }

      private:
        const Shards* shards_;
    };

    CatalogueView() = default;
    CatalogueView(Shards shards, ShardIds ids);
    // A merged catalogue split into its shards, with no shard ids.
    static CatalogueView of(const CatalogueSnapshot&);

    const CatalogueItem* item(std::string_view id) const;
    const CatalogueSnapshot::MediaProfile* media_profile(std::string_view media_id) const;
    const ObjectId* media_index(std::string_view media_id) const;
    const CatalogueSnapshot::MediaSkip* media_skip(std::string_view media_id) const;
    size_t item_count() const noexcept {
        return item_count_;
    }

    Range<std::map<std::string, CatalogueItem>, &Shard::items> items() const {
        return Range<std::map<std::string, CatalogueItem>, &Shard::items>(shards_);
    }
    Range<std::map<std::string, CatalogueSnapshot::MediaProfile, std::less<>>,
          &Shard::media_profiles>
    media_profiles() const {
        return Range<std::map<std::string, CatalogueSnapshot::MediaProfile, std::less<>>,
                     &Shard::media_profiles>(shards_);
    }
    Range<std::map<std::string, ObjectId, std::less<>>, &Shard::media_indexes>
    media_indexes() const {
        return Range<std::map<std::string, ObjectId, std::less<>>, &Shard::media_indexes>(shards_);
    }
    Range<std::map<std::string, CatalogueSnapshot::MediaSkip, std::less<>>, &Shard::media_skip>
    media_skip() const {
        return Range<std::map<std::string, CatalogueSnapshot::MediaSkip, std::less<>>,
                     &Shard::media_skip>(shards_);
    }

    const Shards& shards() const noexcept {
        return shards_;
    }
    const ShardIds& shard_ids() const noexcept {
        return ids_;
    }
    // The whole catalogue as one snapshot: a copy.
    CatalogueSnapshot merged() const;

  private:
    Shards shards_{};
    ShardIds ids_{};
    size_t item_count_{};
};

// What requests look up in a catalogue by something other than an item's id,
// built once for a snapshot.
struct CatalogueIndexes {
    // Each artwork object's media type.
    std::map<ObjectId, std::string> artwork_types;
    // The items bound to each media id.
    std::map<std::string, std::vector<std::string>, std::less<>> media_bindings;
};

bool valid_catalogue_media_profile(std::string_view media_id,
                                   const CatalogueSnapshot::MediaProfile&);

struct CatalogueStatus {
    bool enabled{};
    bool ready{};
    uint64_t metadata_generation{};
    uint64_t known_metadata_generation{};
    std::optional<ObjectId> root;
    size_t items{};
    size_t artwork_objects{};
    size_t local_artwork_objects{};
    uint64_t last_sync_unix_ms{};
    std::string error_code; // converging, unavailable
    std::string error;
};

// The metadata head a catalogue maintenance inventory is taken against,
// captured before the repair runs.
struct CatalogueMaintenanceHead {
    std::optional<ObjectId> root;
    std::set<ObjectId> roots;
    uint64_t generation{};
    bool current{};
};

struct CatalogueMaintenance {
    // DATA objects the catalogue references, under ordinary placement, repair
    // and reachability GC.
    std::set<ObjectId> live;
    // Catalogue manifest and shards, kept and swept in the control store.
    std::set<ObjectId> control_live;
    // False: metadata did not fully converge, the live set is incomplete, and
    // physical GC must not run.
    bool complete{true};
};

struct CatalogueRetentionObjects {
    std::vector<ObjectId> data;
    std::vector<ObjectId> control;
};

struct CatalogueArtworkContent {
    std::string mime_type;
    Bytes bytes;
};

struct CatalogueClearResult {
    size_t removed_items{};
    std::vector<std::string> media_ids;
};

// What unbinding a media id did: whether the item was there and held it, the
// item as it now is (none when it was removed), and every item removed.
struct CatalogueUnbindResult {
    bool found{};
    bool bound{};
    std::optional<CatalogueItem> item;
    std::vector<std::string> removed_ids;
};

struct ResolvedMediaProfile {
    MediaProbeResult probe;
    bool generated{};
    bool coalesced{};
};

Bytes encode_catalogue(const CatalogueSnapshot&);
CatalogueSnapshot decode_catalogue(std::span<const uint8_t>);
std::optional<CatalogueSnapshot> merge_catalogue_snapshots(const CatalogueSnapshot& base,
                                                           const CatalogueSnapshot& left,
                                                           const CatalogueSnapshot& right);
std::string catalogue_kind_name(CatalogueKind);
std::optional<CatalogueKind> parse_catalogue_kind(std::string_view);
std::vector<CatalogueArtwork> effective_catalogue_artwork(const CatalogueView&,
                                                          const CatalogueItem&);
// What a decoded catalogue holds in memory, estimated from its containers.
uint64_t catalogue_resident_bytes(const CatalogueSnapshot&);
uint64_t catalogue_resident_bytes(const CatalogueView&);

class CatalogueConflict : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// The cluster cannot currently meet the control/DATA durability contract; the
// content is not at fault. Scanner work defers without spending an attempt.
class CatalogueUnavailable : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// A write's copy of the installed catalogue: reads fall through to the view,
// and a shard is copied only when the write first changes it. Defined in
// catalogue.cpp; only the manager makes one.
class CatalogueDraft;

// Staged artwork's write tickets, made durable together by one barrier.
using ArtworkTickets = std::vector<dagda::Ticket>;

class CatalogueManager {
    NodeRuntime& node_;
    MetadataServer& metadata_server_;
    // The store: the catalogue's manifest and shards are CONTROL objects, its
    // artwork and media indexes DATA.
    dagda::Context& store_;
    MetadataView& metadata_;
    // Held across control-store reads, and across a CONTROL removal the
    // store's collector runs within the root epoch.
    mutable IoMutex mutex_;
    // One install at a time; guards nothing. Held across the head read and
    // the control store reads that load a new root.
    mutable IoMutex install_mutex_;
    // Serialises read-modify-commit; guards nothing. Held across metadata
    // commits and DATA/CONTROL store writes.
    mutable IoMutex mutation_mutex_;
    std::shared_ptr<const CatalogueView> cached_ MACHA_GUARDED_BY(mutex_);
    // The indexes of the snapshot they were built from.
    std::shared_ptr<const CatalogueView> indexed_ MACHA_GUARDED_BY(mutex_);
    std::shared_ptr<const CatalogueIndexes> indexes_ MACHA_GUARDED_BY(mutex_);
    std::optional<ObjectId> cached_root_ MACHA_GUARDED_BY(mutex_);
    // The generation of the head the view was installed from.
    uint64_t cached_metadata_generation_ MACHA_GUARDED_BY(mutex_){};
    uint64_t installs_ MACHA_GUARDED_BY(mutex_){};
    uint64_t loads_ MACHA_GUARDED_BY(mutex_){};
    uint64_t last_sync_unix_ms_ MACHA_GUARDED_BY(mutex_){};
    // A successor catalogue's CONTROL objects are staged before metadata
    // references them, so an unreferenced object is reclaimable only once a
    // later catalogue root has been seen than the epoch it was first seen
    // unreferenced in. The time point catches objects re-affirmed since the
    // current root.
    Clock::time_point control_gc_root_epoch_ MACHA_GUARDED_BY(mutex_){};
    uint64_t control_gc_root_epoch_sequence_ MACHA_GUARDED_BY(mutex_){};
    bool control_gc_root_epoch_initialized_ MACHA_GUARDED_BY(mutex_){};
    bool ready_ MACHA_GUARDED_BY(mutex_){};
    std::string error_code_ MACHA_GUARDED_BY(mutex_); // converging, unavailable
    std::string error_ MACHA_GUARDED_BY(mutex_);
    struct MediaProfileFlight {
        Mutex mutex;
        std::condition_variable cv;
        bool complete MACHA_GUARDED_BY(mutex){};
        std::optional<MediaProbeResult> result MACHA_GUARDED_BY(mutex);
        std::exception_ptr error MACHA_GUARDED_BY(mutex);
    };
    mutable Mutex media_profile_mutex_;
    std::map<std::string, MediaProbeResult, std::less<>>
        resolved_media_profiles_ MACHA_GUARDED_BY(media_profile_mutex_);
    std::map<std::string, std::shared_ptr<MediaProfileFlight>, std::less<>>
        media_profile_flights_ MACHA_GUARDED_BY(media_profile_mutex_);
    std::optional<ObjectId> control_converged_root_ MACHA_GUARDED_BY(mutex_);
    std::vector<NodeId> control_converged_nodes_ MACHA_GUARDED_BY(mutex_);
    Clock::time_point control_convergence_retry_ MACHA_GUARDED_BY(mutex_){};

    // A DATA object's bytes, on the caller's thread, by `deadline` (zero:
    // none of its own); none when it could not be read, CatalogueUnavailable
    // when the deadline passed. Every store call here throws only
    // CatalogueUnavailable: a store failure never spends a hint's attempt.
    std::optional<Bytes> read_data(const ObjectId&, FrameType,
                                   std::chrono::milliseconds deadline = {});
    // A CONTROL object's bytes, held here or fetched from a peer; none when
    // neither has it.
    std::optional<Bytes> control_object(const ObjectId&);
    // Every DATA object the catalogue references: artwork and media indexes.
    static std::set<ObjectId> data_object_ids(const CatalogueSnapshot&);
    static std::set<ObjectId> data_object_ids(const CatalogueView&);
    // The catalogue at `root`, reusing each of `previous`'s shards that the
    // root's manifest still names; `decoded` counts the shards read.
    std::shared_ptr<const CatalogueView> load_view(const std::optional<ObjectId>& root,
                                                   const CatalogueView* previous,
                                                   size_t* decoded = nullptr);
    CatalogueSnapshot load_root(const std::optional<ObjectId>&);
    bool converge_control_replicas(const std::optional<ObjectId>& root);
    bool reconcile_catalogue_conflict(const MetadataSnapshotView&);
    // The one install point: the view becomes the catalogue at this node's
    // head. Reads the head itself, so a later install never sees an older
    // one. `known` is that catalogue when the caller already holds it (a
    // commit), used if `known_root` is still the head's root.
    void install_head(std::shared_ptr<const CatalogueView> known = {},
                      const std::optional<ObjectId>& known_root = {});
    // A commit in flight: any install that finds its root at the head uses
    // it rather than decoding what was just encoded.
    std::shared_ptr<const CatalogueView> staged_ MACHA_GUARDED_BY(mutex_);
    std::optional<ObjectId> staged_root_ MACHA_GUARDED_BY(mutex_);
    std::shared_ptr<const CatalogueView> current_snapshot();
    // The installed root and view, read together, and a draft over that view.
    std::pair<std::optional<ObjectId>, std::shared_ptr<const CatalogueView>> installed() const;
    // A write's successor: its shards, the slots it touched, the DATA objects
    // it newly references and those nothing in it references any more.
    struct PreparedCommit {
        CatalogueView::Shards shards;
        std::array<bool, catalogue_shard_count> touched{};
        std::set<ObjectId> added;
        std::set<ObjectId> released;
    };
    static PreparedCommit prepare(CatalogueDraft&& draft);
    PreparedCommit prepare(const std::optional<ObjectId>& expected_root,
                           const CatalogueSnapshot& next, const std::set<ObjectId>& old_artwork);
    // `frame`: the class of the work the commit is for, which its DATA reads
    // (proving new artwork exists) carry.
    void publish(const std::optional<ObjectId>& expected_root, PreparedCommit&& prepared,
                 std::optional<Hash256> expected_namespace,
                 std::optional<std::pair<std::string, MetadataConflict>> resolved_conflict,
                 FrameType frame = FrameType::speculative);
    void commit(const std::optional<ObjectId>& expected_root, CatalogueDraft&& draft,
                std::optional<Hash256> expected_namespace = std::nullopt,
                FrameType frame = FrameType::speculative);
    void commit(const std::optional<ObjectId>& expected_root, const CatalogueSnapshot& next,
                const std::set<ObjectId>& old_artwork,
                std::optional<Hash256> expected_namespace = std::nullopt,
                std::optional<std::pair<std::string, MetadataConflict>> resolved_conflict = {});

  public:
    CatalogueManager(NodeRuntime&, MetadataServer&, dagda::Context& store, MetadataView&);

    const ClusterKeys& cluster_keys() const noexcept {
        return node_.keys();
    }

    // Installs the catalogue at this node's head: what a head change asks
    // for.
    void follow_head();
    // Maintenance's pass: decides a standing catalogue root conflict, if any
    // (a commit), installs the head, and offers the installed root's control
    // objects to every node present.
    void repair_once();
    // Whether the installed root's control objects are yet to be offered to
    // the nodes present (or nothing is installed); false while a failed
    // offer waits out its retry.
    bool convergence_needed() const;
    // Views installed since start: one per root change, never one for an
    // unchanged root.
    uint64_t installs() const;
    // Of those, the ones read and decoded from the control store rather than
    // taken from the commit that wrote them.
    uint64_t loads() const;
    CatalogueStatus status() const;
    CatalogueSnapshot snapshot();
    // The current snapshot's indexes; built on the first call after the
    // catalogue changes.
    std::shared_ptr<const CatalogueIndexes> indexes();
    std::shared_ptr<const CatalogueView> snapshot_view();
    // The installed view's resident size; zero before one is installed.
    // Memory only: never loads.
    uint64_t resident_bytes();
    // Warm, waits on nothing (cached snapshot); cold, loads from metadata and
    // the control store, which the wait guard refuses to work allowing only
    // local waits.
    std::shared_ptr<const CatalogueView> snapshot_view(const WorkContext&);
    std::optional<CatalogueItem> get(std::string_view id);
    std::optional<MediaProbeResult> media_profile(std::string_view media_id);
    ResolvedMediaProfile resolve_media_profile(std::string media_id, Clock::time_point deadline,
                                               const std::function<MediaProbeResult()>& generate);
    void put_media_profile(std::string media_id, MediaProbeResult profile);
    void put_media_profiles(std::map<std::string, MediaProbeResult, std::less<>> profiles);
    size_t prune_media_profiles(const std::set<std::string>& live_media_ids);
    // The stored keyframe byte index; empty when none or unreadable.
    std::optional<Bytes> media_index(std::string_view media_id);
    void put_media_index(std::string media_id, std::span<const uint8_t> bytes);
    // A media's fingerprint and the skip segments its season found in it.
    std::optional<CatalogueSnapshot::MediaSkip> media_skip(std::string_view media_id);
    // The stored fingerprint's bytes; empty when none or unreadable.
    std::optional<Bytes> media_fingerprint(std::string_view media_id);
    // Stores the fingerprint as a DATA object and names it; its segments stand.
    void put_media_fingerprint(std::string media_id, std::span<const uint8_t> bytes);
    // A season's matching, for every media it covers, in one commit. A media with
    // no fingerprint stored is not given segments.
    void put_media_skip_segments(
        const std::map<std::string, std::vector<SkipSegment>, std::less<>>& segments);
    // `refers_to` keeps the books naming that author or series.
    std::vector<CatalogueItem> list(std::optional<CatalogueKind> kind = {},
                                    std::optional<std::string_view> parent = {},
                                    std::optional<std::string_view> refers_to = {});
    // `keep` filters before ranking, so `limit` counts only kept items.
    std::vector<CatalogueItem> search(std::string_view query, size_t limit = 50,
                                      const std::function<bool(const CatalogueItem&)>& keep = {});
    // A write's DATA work (staging artwork, proving it exists) carries
    // `frame`, the class of whoever asked: a person in the editor is a viewer,
    // the scanner is speculative.
    CatalogueItem upsert(CatalogueItem, std::optional<uint64_t> expected_revision = {},
                         FrameType frame = FrameType::speculative);
    std::vector<CatalogueItem> upsert_many(std::vector<CatalogueItem>);
    bool erase(std::string_view id, std::optional<uint64_t> expected_revision = {});
    bool definitely_absent(std::string_view id) const;
    CatalogueClearResult clear_metadata_with_media(std::string_view id,
                                                   std::optional<uint64_t> expected_revision = {});
    // Unbinds `media_id` from item `item_id`, or from every item when none is
    // named. A movie, episode or track left with no media is removed, and so
    // is each item above a removed one left with no children, whoever made
    // it. One commit.
    CatalogueUnbindResult unbind_media(std::optional<std::string_view> item_id,
                                       std::string_view media_id,
                                       std::optional<uint64_t> expected_revision = {});
    CatalogueArtwork put_artwork(std::string_view item_id, std::string role, std::string mime_type,
                                 std::span<const uint8_t> bytes,
                                 std::optional<uint64_t> expected_revision = {},
                                 FrameType frame = FrameType::speculative);
    CatalogueArtwork stage_artwork(std::string role, std::string mime_type,
                                   std::span<const uint8_t> bytes,
                                   FrameType frame = FrameType::speculative);
    CatalogueArtwork stage_artwork_deferred(std::string role, std::string mime_type,
                                            std::span<const uint8_t> bytes, ArtworkTickets& batch,
                                            FrameType frame = FrameType::speculative);
    // Every staged artwork's copy durable where it landed. False, the batch
    // kept, when any is not: the caller tries the batch again later.
    bool artwork_durability_barrier(ArtworkTickets& batch);
    // Whether this node holds the artwork object itself.
    bool artwork_held_here(const ObjectId& id) const {
        return store_.objects().has(id);
    }
    // `vanished_media`: media a complete scan found nowhere in the namespace.
    // With `prune_missing`, every leaf drops them, manual items included; a
    // manual item stays when its last file goes.
    void reconcile_scanner(
        const std::vector<CatalogueItem>& discovered, const std::set<std::string>& active_media_ids,
        bool prune_missing = true, std::optional<Hash256> expected_namespace = std::nullopt,
        const std::map<std::string, MediaProbeResult, std::less<>>& profiles = {},
        const std::set<std::string>& vanished_media = {}, FrameType frame = FrameType::speculative,
        // Items a match replaces, each with the files it
        // takes from them; an item left with none goes.
        const std::map<std::string, std::set<std::string>>& superseded = {});
    std::optional<CatalogueArtworkContent> artwork(const ObjectId&);
    // The maintenance inventory's catalogue half, called in order (spec A4):
    // the head (may read the committed record when behind), then the read of
    // the installed view against it, which only fetches missing catalogue
    // objects into the control store. Complete when the installed root is
    // the head's.
    CatalogueMaintenanceHead maintenance_head();
    CatalogueMaintenance maintenance_objects(const CatalogueMaintenanceHead&);
    CatalogueRetentionObjects retention_objects(const std::optional<ObjectId>& old_root,
                                                const std::optional<ObjectId>& new_root);
    // The CONTROL publication epoch: the catalogue root's, which a root's
    // publication advances. None until the first root is seen. Publication is
    // data before metadata, so a future root's objects are briefly
    // unreferenced; one first seen so survives the epoch it was seen in.
    std::optional<dagda::contract::ControlEpoch> control_epoch() const;
    // Runs `removal` under the lock a root's publication takes, if the epoch
    // is still `sequence`; whether it ran.
    bool within_control_epoch(uint64_t sequence, const std::function<void()>& removal);
};

} // namespace macha
