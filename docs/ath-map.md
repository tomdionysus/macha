# Macha's filesystem, mapped for Ath

This maps every file, behaviour, stored format and test of Macha's filesystem (`src/fuse/`, `src/filesystem/`,
and the namespace and the metadata it is stored in) to where it lands in Ath, as Ath's design
(`ath/TODO/2026-12-06-design.md`, sections 4.4, 4.9 to 4.12 and 5) places it:

- **(a)** Ath's merged engine: Macha's merge-histories namespace model, moved into Ath (design 4.11).
- **(b)** Ath's shared layers: data (pieces and extents), the journal and spool, the mount lifecycle and the FUSE
  frontend generic to any engine (design 4.9, 4.12).
- **(c)** stays in Macha behind a libath hook: hydration hints, the catalogue root, playback and viewer weights,
  anything that names Macha's catalogue, media, torrents or HTTP API.

It was read from Macha 0.97.1 (`main`, `f4cd2c71`). Line numbers are of that tree. The migration is one-time:
nothing stays byte-identical, and Ath keeps no reader of Macha's old formats (Ath decision 11). Each stored format
below says whether the cutover converts it or a drain empties it first.

Every claim was read from code; "unverified" marks an inference. Test "covers" columns come from case names and the
APIs they call, not from reading every case body.

## Findings that bear on Ath's design

- **Where the design and Macha differ (design 4.12):** Macha runs FUSE traffic as loader class, not foreground
  (`fuse_frontend.hpp:544-552`); a full spool makes the writer wait, not EAGAIN; a cold read fetches from replicas
  inside the kernel request (`FuseFrontend::read_impl`, `fuse_frontend.cpp:6275`). Ath's design rules each of these
  differently, so the moved code changes there, not only moves.
- **The head record mixes three owners:** `MetadataSnapshot` and its stored formats carry the namespace (a), Macha's
  catalogue root and torrent requests (c), and cluster policy and telemetry, which fit none of the three. Who owns
  the last is open.
- **`FileSystem` spans all three landings:** the playback session, the media index, catalogue liveness in
  `maintenance_objects_from` and the catalogue exclusion in `namespace_signature` stay in Macha behind hooks.
- **Cutover recipe:** compact each node's history to one full record and settle to one head before migrating; then
  no old delta format needs a reader. Tree nodes, the head record, the heads file and tombstone batches migrate once;
  the checkpoint, seed and set-aside files are dropped and rebuilt; the FUSE journal and spool drain. The FUSE
  namespace batch identity ("macha-fuse-nsop1" plus node id) is converted, not drained.
- **`journal.log` (metadata) has no writer:** checked: `journal_p_` is only read (`load_journal`), recovered,
  quarantined and emptied (`metadata.cpp:2048`, `:2430`, `:4124`, `:4155`). It drains; Macha should drop its reader
  (no legacy before public release).
- **Macha defects found on the way (Macha's found-issues item 26):** three process globals in the FUSE layer (the
  mount driver factory and its static registration, `fuse_subsystem.cpp:19-39`, `fuse_adapter.cpp:748-753`; the
  mountpoint preparation, `fuse_mountpoint.cpp:90-185`), checked. Unverified: two dead legacy paths
  (`namespace_batch_compatible_legacy`, a data-record decode without checksums) and two timer polls (`wait_for_idle`
  10 ms, the stale-mount re-probe 25 ms). Ath should not carry any of them.
- **`torrent_extent_journal`** is torrent-only and stays in Macha. **Extent cutting** (`dht.extent_size`) is also
  asked of Dagda's G1 (large objects) by Aonbharr; whether it lands there or in Ath's data layer is for Ath and Dagda.

## Open questions for Ath

1. Stable inode numbers: does the merged engine use `provenance.file_id`? Macha has no stable inodes and no hard
   links, and sets atime to mtime.
2. Does Ath own the generic hydrator (the scheduler, `CacheHydrator`, the provider interface), with Macha supplying
   hints through a hook?
3. The hooks' shapes: a read observer, a tree-diff feed, a catalogue-liveness contribution, the catalogue root.
4. Who owns the cluster policy and telemetry fields of the head record?
5. Do acceptance certificates migrate, or does one node re-certify the migrated head?
6. Can the migration stamp provenance on entries that lack it, so the legacy clock goes away?
7. Are Dagda data object ids kept across the cutover (so file data is not rewritten)?
8. Does Ath keep macOS canonical-name matching (`macos_unicode`)?
9. How are the frame type and work class exposed to Macha's hooks?
10. Must readdir still carry extents?
11. Does macFUSE's low-level API cover everything Macha uses (not checked)?

## Ath's answers (2026-12-06), and what Macha found for them

Ath keeps design 4.12, and the moved code changes: FUSE requests are foreground; a cold read waits, with a deadline,
on a fetch run as loader work (not on the kernel's thread); a full spool makes a write wait with a deadline, and
EAGAIN is only for a saturated dispatch pool. To the questions: (1) stable inode numbers from a cluster-unique,
never-reused file id; hard links are with the maintainer (Ath proposes none at first). (2) Ath owns the hydrator;
Macha gives hints through a hook. (3) Hooks: a read observer (file id, range, demand or read-ahead), a tree-diff
feed per committed head, a liveness contributor, and an opaque, versioned, bounded application root in each commit;
Ath sends the interface before building it. (4) Cluster policy and telemetry: with the maintainer (Ath proposes they
leave the namespace head). (5) Proposed: certificates do not migrate; one node re-certifies. (6) The migration stamps
provenance; the legacy clock goes. (7) Proposed: Dagda data object ids kept. (8) macOS name matching kept, a
per-filesystem setting fixed at creation. (9) Hooks get the Dannan work class and run as loader or speculative
work. (10) Proposed: readdir does not carry extents; they load on open. (11) Ath checks macFUSE in its step 3.

Macha's answers to Ath's three questions back, read from code:

- **Data object ids (7):** a data object's id is the plain SHA-256 of the extent's bytes (`object_id`,
  `crypto.cpp:61`, called at `filesystem.cpp:1124`); extents are cut at the fixed `dht.extent_size`, holes carry no
  object. Ath can name an existing object as a piece only if its piece id is that same hash over the same bytes; a
  domain-separated or different hash renames every object, rewrites all file data, and changes every media id
  (below). How Dagda seals objects at rest is Dagda's and was not checked here.
- **Frame type (9):** `FrameType` (control, foreground, read_ahead, loader, speculative; priorities 1 to 5,
  `cluster/message.cpp:162`) is Macha's per-frame and per-`WorkContext` class (`contract/work.hpp:38`), mapped onto
  Dannan's work class by `work_class()`. In the filesystem it picks the class of a read and feeds per-class byte
  accounting (`c_.activity().note`, `filesystem.cpp:194-197`: foreground, read_ahead and loader bytes), which the
  pacer reads. Ath's Dannan work class plus the read observer's demand or read-ahead flag covers it.
- **Extents in readdir (10): Macha depends on them.** `file_media_id` (`filesystem.cpp:2057-2073`) is
  "macha:" + SHA-256 over "MFILE001", the file's size and its extent list (offset, length, hole, object id), and
  the manage API, catalogue, hydration and availability service compute it over listing entries
  (`filesystem.cpp:1620-1622` says why readdir carries extents). Media ids are in the client API. So: readdir need
  not carry extents if Ath gives Macha, through a hook or a stat field, a per-file content identity that is the
  same for the same bytes and changes when they change; Macha then derives media ids from it once, at the cutover,
  and every client's stored media ids change once (no legacy before public release). If Ath keeps the object ids
  and exposes the extent list on demand, the media ids can be kept unchanged instead.

### Settled (2026-12-06)

By the maintainer, as recorded by Ath: media ids are kept; every Ath filesystem names a piece by the plain SHA-256 of
its bytes, so Macha's pieces keep their names and no data is rewritten; libath gives a file's extent list
(offset, length, hole, piece name) on demand, with the Dagda object id kept separately and opaque (Dagda's layout
v20 makes every object id SHA-384, so a piece name is not a Dagda object id) and readdir does not carry extents; the merged engine is
built first, with stable inodes and no hard links at first; Macha's cluster policy and telemetry stay in Macha's own
Dagda state, and Ath's head carries the namespace and one opaque application root only.

Extent size: `dht.extent_size` is a maximum, 1M to 64M, default 16M, fixed once a namespace exists; the live cluster
uses 4M. Ath's extent map takes pieces of any length at any offset, so Macha's pieces carry over as they are and Ath
inherits no fixed extent size.

## FUSE layer

Source: the macha-athmap worktree (feature/stack-config). All paths are relative to it. Landing codes:
(a) Ath's merged engine (design 4.11), (b) Ath's shared layers (data, journal and spool, mount lifecycle, generic FUSE frontend; design 4.9, 4.12), (c) stays in Macha behind a libath hook. "Split" means the file or group divides, and how is said in the Notes.

### Files

| File | What it does | Lands | Notes |
|---|---|---|---|
| src/fuse/fuse_adapter.hpp (18), fuse_adapter.cpp (757) | libfuse 3 high-level (path) API binding, FUSE_USE_VERSION 31. 19 operations in operations() at fuse_adapter.cpp:453. FsError to -errno in fail/guarded (136-154), anything else EIO. fill_stat at 170 (nlink 2 for dirs, 1 for files; blksize 128 KiB; atime = ctime = mtime). rename accepts only RENAME_NOREPLACE. utimens sets mtime only. read works without a handle via inode_for_path. statfs: 4096-byte blocks, synthetic inode counts, namemax 255. readdir names through macos_fuse_decomposed_name. Slow-op latency log (100 ms, 250 ms for write). | (b), rewritten | Ath uses the low-level API (4.12), so this is rewritten, not moved. Keep: errno mapping, RENAME_NOREPLACE, macOS name decomposition, statfs shape, direct_io=0 and keep_cache=0, kernel_cache 0, entry/attr/negative timeouts from config. "fsname=macha" and the "macha" mount source become Ath's. |
| fuse_adapter.cpp:477 CoveredMountpointGuard, :533 LibfuseMountDriver | Fail-closed guard (chmod a-w or immutable flag), allow_other refusal from /etc/fuse.conf, options "default_permissions[,allow_other],fsname=macha", immutable lift and relock around non-root fusermount3, fuse_mount, mount watchdog thread (probe every watchdog_interval; 3 consecutive real misses lead to request_io_cancellation and fuse_session_exit; probe errors not counted), fuse_loop_mt, outcome classification. | (b) mount lifecycle | Written once in Ath (4.12). request_io_cancellation is a FileSystem call; Ath needs its own equivalent on its data layer. |
| fuse_adapter.cpp:748 g_libfuse_driver_registered | Static-initialiser registration of the driver factory into fuse_subsystem's process-global holder. | Neither: removed | IoC violation (static mutable state, registration by side effect). In Ath the composition root constructs the driver and hands it in. |
| src/fuse/fuse_conf.hpp (41) | allow_other_refusal: parses /etc/fuse.conf for user_allow_other. | (b) mount lifecycle | Reads a file directly; in Ath behind the files port. |
| src/fuse/fuse_mountpoint.hpp (52), fuse_mountpoint.cpp (232) | probe_macha_mountpoint at 28 (Linux /proc/self/mountinfo, source "macha" or type fuse.macha / fuse3.macha; macOS getmntinfo, "macha" or "macha@"). guard_covered_mountpoint at 100 (covered mode, stray-entry count and log, FS_IMMUTABLE_FL on Linux). set_mountpoint_immutable at 151. prepare_fuse_mountpoint at 174. recover_stale_mount at 190 (refuses another filesystem, needs unmount_if_mounted, umount2 MNT_DETACH or macOS unmount MNT_FORCE, re-probe 20 x 25 ms). | (b) mount lifecycle | g_mountpoint_preparation at :90 is a process global read through fuse_mountpoint_preparation() at :96: IoC violation, becomes state of the mount lifecycle object. The 25 ms re-probe loop is a sleep-poll; Ath rule is a predicate wait with a deadline. Filesystem name match "macha" becomes Ath's name. |
| src/fuse/fuse_journal.hpp (34), fuse_journal.cpp (72) | fuse_journal_frame at :23 (u32 BE length, payload, sha256(payload)); scan_fuse_journal_frames at :33 (bad final frame = torn append, stop; earlier bad frame returns corrupt_frame_offset for quarantine). fuse_journal_max_record 16 MiB (hpp:13). | (b) journal | Moves as is in behaviour; rewritten in the stack dialect. |
| src/fuse/fuse_plugin.cpp (21) | libmacha-fuse plugin entry macha_subsystem_entry returning SubsystemPluginEntry{kBuildIdentity, make_fuse_subsystem}. | (c) | The plugin boundary is Macha's subsystem ABI. With libath, Macha's plugin (if kept) wraps libath's mount instead of libfuse. |
| src/fuse/fuse_subsystem.hpp (107), fuse_subsystem.cpp (170) | FuseMountContext, FuseMountOutcome, FuseMountDriver interface (run, request_exit). FuseSubsystem: prepare mountpoint, build FuseFrontend with ViewerWeightedAdmission and filesystem_ as PublicationTarget (:53-56), registry_.publish_fuse and hydration_.add_provider (:60-61), supervised mount thread, unclean outcome to FaultSink (:103), stop in order withdraw, remove hint provider, interrupt_waits, request_exit and join, frontend stop (:118-140). make_fuse_subsystem at :142 (null without mount_path or factory). | Split | FuseMountDriver interface and outcome: (b). FuseSubsystem as a Macha Subsystem (registry, HydrationManager, FaultSink, SubsystemContext): (c), becomes Macha's thin owner of a libath mount. mount_driver_factory_storage at :19 is a function-static global: IoC violation, removed. |
| src/fuse/fuse_frontend.hpp (746) | Types and FuseFrontend class. SpoolRetirementRateEstimator :30. WeightedLoaderService :73 (viewer 95, loader 5, 25 ms slice). LoaderAdmission interface :199. ViewerWeightedAdmission :252. FuseOperationClass :274 (lookup, namespace_mutation, read, write, sync, lifecycle). Status and diagnostics structs :307, :401. FuseDirtyRange :511, BlockedNamespaceOperation :520, ParkedPublication :533. FuseFrontend :553 is a HydrationHintProvider; dispatch template :574. | Split | LoaderAdmission, FuseOperationClass, status, dirty-range, blocked and parked types, dispatch: (b). SpoolRetirementRateEstimator: (b). WeightedLoaderService and ViewerWeightedAdmission: (c) (viewer weighting is Macha playback). HydrationHintProvider base: (c) hook. Comment :544-552 says FUSE traffic is loader class (FrameType::loader) and only HTTP playback drives foreground: conflicts with Ath 4.12 "FUSE requests are foreground work"; see open questions. |
| src/fuse/fuse_frontend.cpp (7160) | The FUSE engine. Broken down below. | Split | See the groups. |

fuse_frontend.cpp by behaviour group:

| Group | Functions (lines) | Lands | Notes |
|---|---|---|---|
| Helpers | canonical_path 33 (macos_fuse_composed_name + normalize_path), check_deadline 44, pread_exact/pwrite_exact/write_exact/fsync_fd/sync_directory 49-110, retryable_backend_error 196, PairLock 226, ScopedFd 288 | (b) | Composed-name canonicalisation is part of the generic frontend. Direct POSIX file calls go behind Ath's files port. |
| FsEntry codec | encode_fuse_entry 112, decode_fuse_entry 132 | (b), format changes | Encodes type, mode, uid, gid, size, ctime, mtime, version, extents (offset, length, 32-byte id, hole flag); only dir and file types. In Ath the extent list is over Dagda pieces (4.9). |
| Dirty ranges | merge_range, clip_ranges 168-194; dirty_ranges 6734 | (b) | |
| Viewer-weighted admission | ViewerWeightedAdmission methods 239-276 (fs_.idle_for(WorkClass::foreground), publication_quiet) | (c) hook | Ath supplies a LoaderAdmission port; Macha supplies the viewer-weighted one. |
| Inode and overlay state | State 318; DataOp 321, DataSnapshot 342, DataOverlayRange 353, DataPublication 363; Inode 378-470; overlay maintenance 472-559 | (b) | Spool checksum chunk 256 KiB. Inode numbers from next_inode=2, per process (no stable inode numbers). |
| Namespace ops | NamespaceOp 561 (mkdir, create, rmdir, unlink, rename, chmod, chown, utimens) | (a) | The namespace model is the merged engine's. |
| Journal record model | JournalRecord 585 (1 inode, 2 namespace_op, 3 data_op, 4 namespace_published, 5 namespace_done, 6 data_published, 7 data_done, 8 data_abandoned, 9 namespace_batch); JournalInode 600, JournalRecovery 610 | (b) journal, with (a) for namespace records | Records 2, 4, 5, 9 carry merged-engine namespace semantics; records 1, 3, 6, 7, 8 are data-layer. |
| Members and construction | members 656-910; State ctor 912 (spool dir default state_path/"fuse-spool", journal default spool_dir/"operations.log"; derives fuse_namespace_origin) | (b) | |
| Accounting and admission | 957-1360: operation_metadata_charge, reserve_operation_metadata, reserve_process_memory (RetainedMemoryLedger), write request bytes, reserve_spool_bytes, throttle, release | (b) | Backpressure, never ENOSPC for data: half capacity, then paced to the publish rate, then sleep at the hard bound. Ath's bounded pools answer EAGAIN (4.12): a behaviour difference to decide. |
| Orphan spool budget | make_orphan_room 1360-1409 | (b) | Deletes *.orphan.* oldest first within max_orphan_bytes. |
| Journal write path | journal_magic "MACHFUS1" 1411; encode_namespace_op 1413; namespace_batch_compatible 1442; namespace_batch_compatible_legacy 1454 ([[maybe_unused]], dead); filesystem_namespace_mutation 1483; decode_namespace_op 1523; encode_data_op 1564; decode_data_op 1581; install_empty_journal_locked 1616; append_journal_records_locked 1652; reset_journal_locked 1718; record writers 1739-1907 | (b), namespace encodings (a) | Legacy batch predicate is dead code: do not carry. decode_data_op accepts records without checksums (old format): no legacy before public release, drop. |
| Journal read path | parse_journal_record 1937, load_journal 2090 | (b) | |
| Durability | throw_if_durability_poisoned, wait_for_inode_durability, wait_for_inode_publication, enqueue_durability, batch fail/finish 2242-2380; durability_loop 2383 | (b) | Group commit of spool plus journal: "journal record and operation share one barrier" (4.12). |
| Namespace index and inode lifecycle | class_index, resolve_locked, for_each_child_locked, for_each_under_locked, resolve_inode, snapshot_entry, namespace_effect_confirmed, extents_fingerprint, set_base_locked, release_base_extents_if_idle_locked, hold_base_extents_locked, reclaim_inode_if_quiescent 2770, namespace references, snapshot_path_shadowed, transformed_path, namespace capacity, enqueue_namespace 2462-2920 | (b) | Extent list loaded on open and dropped when idle (4.12 rule). |
| Spool files | ensure_spool_locked 2921, retire_spool_locked 2949 | (b) spool | New spool file is fsynced and its directory synced before any journal record names it. |
| Publication scheduling and parking | 2982-3150: publication requests, spool pressure, deferral, readmit_parked_on_change (reachability_epoch), admit_deferred | (a) | "Publication with parking" moves (section 5). reachability_epoch is a Macha PublicationTarget fact: Ath needs a membership or storage-change event. |
| Namespace publication | mark_backend_error 3150; apply_namespace_backend 3162 (fs.apply_namespace_batch, identity, atomic flag); derive_fuse_namespace_origin 3177 (sha256 "macha-fuse-nsop1" + node id); fuse_namespace_clock 3188; namespace_success 3193; namespace_loop 3242-3560 | (a) | Batch identity in Macha metadata (mutation_sequences keyed by origin). The "macha-fuse-nsop1" domain string is a stored identity: changing it breaks idempotent replay across the migration. |
| Data publication | refresh_namespace_off_request 3560; snapshot_data; loader admission waits 3590-3632; abandon_data 3633; replay_data_quantum 3705 (publication_target.open_publication 3795, fs.write_progress, fs.own_latest_mutation 3971); scheduling (RetirementScore) 3991-4107; data_loop 4107 | Split | Spool replay and quanta: (b). The commit into the namespace (own_latest_mutation, committed entry): (a). open_publication with FrameType::loader and write_through_cache is Macha's FileSystem write path; in Ath it is the data layer writing Dagda pieces. |
| Request broker | broker_loop 4434; submit_task 5706 | (b) | 6 broker queues; class preference {2,3,2,3,2,0,2,3,0,1,4,5} at start() 5566. Ath: bounded pools by class. |
| Recovery | RecoveryPaths, namespace_committed_by_identity, reconcile_recovery 4520, apply_pending_namespace_metadata, apply_pending_data_metadata, quarantine_spool_tail 4618, recover_spool 4672, preserve_unreferenced_spool 4719, validate_recovery_spools 4740, wait_for_initial_namespace 4807, initialise_namespace 4832-5130 (retained_memory.restore 4996), resume_recovered_data 5131 | Split | Spool and journal recovery: (b). Namespace reconciliation by identity: (a). wait_for_initial_namespace uses fs.local_snapshot_view and MetadataNotReady: Macha metadata, Ath equivalent is the merged engine's local view. |
| View adoption | confirm_namespace_from_snapshot, confirm_data_from_snapshot 5158-5260; refresh_namespace_if_stale 5269-5565 (available_snapshot_view, clock_covers, metadata_fold_pending, deferred adoptions, tree diff or full walk) | (a) | Merge of other nodes' views into the mount. |
| Lifecycle | start 5566 (load_journal, initialise_namespace, durability worker, broker workers, namespace worker, commit_workers data workers, all run_supervised_loop); interrupt_waits 5620; stop 5628 (reverse order, durability last); ctor 5668 | (b) | Matches "instantiator owns lifecycle". run_supervised_loop is Macha's; Ath needs its own supervision or the Dannan one. |
| Kernel operations | getattr 5733, readdir 5754, mkdir 5785, rmdir 5840, unlink 5888, rename 5925, chmod 6016, chown 6053, utimens 6098, open 6135, create 6210, read_impl 6275 (read 6447, 6451), write 6458, truncate 6604 and 6651, flush 6658, fsync 6670, release 6686, logical_capacity 6715, path_for_inode 6719, inode_for_path 6725 | (b) generic frontend over (a) | read_impl calls fs.open_read(FrameType::loader) inside the request (replica I/O, against 4.12). Its hint_states update 6415-6441 is (c). |
| Status and operator controls | status 6754, diagnostics 6877 (fs.extent_executor_diagnostics), blocked op get/skip 6991, 7009; parked list/retry/abandon 7019, 7047, 7070 | (b) for the facts, (c) for the HTTP routes | The management API routes stay in Macha. |
| Waiting | wait_for_idle 6971 | (b), rewritten | Sleep-polls every 10 ms: against "waits under a predicate with a deadline". |
| Hydration hints | hints 7102 (HydrationHint, run_id "fuse:<inode>", reason "fuse-demand", FrameType::loader, read_ahead_extents); set_wake_callback 7135 | (c) hook | Ath exposes read-demand events; Macha turns them into hints. |
| Test stage hooks | set_refresh_view_taken 7140, set_publication_committed 7145 | (b) | Test seams; keep as constructor-injected observers, not setters (unverified whether setters are allowed under the IoC check). |

### Behaviours

- Path API with 19 operations, no links, xattrs, locks, special files or fallocate (fuse_adapter.cpp:453): (b), rewritten to the low-level API.
- Error mapping FsError to -errno, others EIO (fuse_adapter.cpp:136-154): (b).
- macOS Unicode: composed names inside (fuse_frontend.cpp:33), decomposed on readdir (fuse_adapter.cpp): (b).
- RENAME_NOREPLACE only, other rename flags EINVAL (fuse_adapter.cpp): (b).
- Attributes: nlink 1 or 2, atime = mtime, utimens sets mtime only (fuse_adapter.cpp:170): (b); atime is a gap to decide.
- statfs from logical_capacity with synthetic inode counts (fuse_adapter.cpp, fuse_frontend.cpp:6715): (b).
- Request dispatch with per-class deadline, min of class and absolute timeout; lookup and read abandonable, others complete once started (fuse_frontend.hpp:574): (b).
- Request broker with 6 class queues and bounded pending requests, refusing beyond max_pending_requests (fuse_frontend.cpp:4434, 5706): (b).
- Reads land in a private buffer copied at the end (fuse_frontend.cpp:6444): (b).
- Reads overlay spool bytes on the base extents (fuse_frontend.cpp:472-559, 6275): (b).
- Base reads go to replicas inside the request via fs.open_read (fuse_frontend.cpp:6275): (b), must change (4.12: no replica I/O in a kernel request).
- Extent list held only while the inode is open or written, reloaded on demand (fuse_frontend.cpp:2462-2920): (b).
- Write: per-256 KiB SHA-256 of the payload, spool append, durability ticket, overlay applied at once, size and mtime visible at once, publication clamped to the durable prefix (fuse_frontend.cpp:6458-6601): (b).
- Truncate: journaled data op, durable immediately (fuse_frontend.cpp:6604-6649): (b).
- flush requests publication and returns; fsync (any handle) waits for local durability, then for the file's namespace change and that data prefix to be published, and fsyncdir for every namespace change so far; release of a writable handle waits for local durability (fuse_frontend.cpp:6658-6713): (b) frontend, (a) for "published" meaning committed in the namespace.
- Group commit of spool and journal, poisoning on a failed sync (fuse_frontend.cpp:2242-2460): (b).
- Journal framing with torn-tail tolerance and corrupt-frame quarantine (fuse_journal.cpp:33): (b).
- Journal ENOSPC admission against max_operation_journal_bytes, ftruncate rollback or poison on failed append (fuse_frontend.cpp:1652): (b).
- Journal compaction when idle (reset_journal_locked, 1718; temp file, fsync, rename, directory sync at 1616): (b).
- Spool admission backpressure, never ENOSPC for data (fuse_frontend.cpp:957-1360): (b); Ath's EAGAIN rule differs.
- Process-memory and operation-metadata admission through RetainedMemoryLedger (fuse_frontend.cpp:957-1360, 6481): (b), with Ath's memory port.
- Orphan spool preservation and quarantine within a byte budget (fuse_frontend.cpp:1360-1409, 4618, 4719): (b).
- Optimistic local namespace mutations, batched and applied with an identity for idempotent replay (fuse_frontend.cpp:3162-3560): (a).
- Blocked namespace operation reported, operator skip (fuse_frontend.cpp:6991, 7009): (a) for the state, (c) for the HTTP route.
- Data publication in fair byte-bounded quanta, closed files and nearest retirement first, yielding to loader admission (fuse_frontend.cpp:3705-4107): (b) for scheduling; the admission policy is (c).
- Publication failure back-off, parking until reachability or storage changes, operator retry or abandon (fuse_frontend.cpp:2982-3150, 7019-7070): (a).
- Adoption of other nodes' views by tree diff, deferred while local publication is in flight, never a view behind the adopted clock unless no fold is pending (fuse_frontend.cpp:5269-5565): (a).
- Recovery: replay unpublished namespace and data, reconcile by identity, resume publications unprompted (fuse_frontend.cpp:4454-5260): (b) and (a).
- Inode identity kept across rename and unlink while open; inode reclaimed when quiescent (fuse_frontend.cpp:2770): (b). Inode numbers are per process (unverified beyond next_inode=2).
- Hydration hints from read demand, read-ahead extents (fuse_frontend.cpp:6415-6441, 7102): (c).
- Viewer-weighted loader admission, 95/5 (fuse_frontend.hpp:73, 252; fuse_frontend.cpp:239-276): (c).
- FUSE traffic classed as loader, not foreground (fuse_frontend.hpp:544-552): conflicts with Ath 4.12; decision needed.
- Mount lifecycle: stale-mount recovery, covered-directory guard, immutable flag, allow_other check, watchdog, supervised remount on loss (fuse_mountpoint.cpp, fuse_adapter.cpp:477-745, fuse_subsystem.cpp:73-116): (b).
- Subsystem publication into Macha's registry and hydration manager, fault reporting (fuse_subsystem.cpp:41-140): (c).
- Status counters and diagnostics (fuse_frontend.cpp:6754, 6877): (b) facts, (c) routes.

### Stored formats

| Format | Writer (file:line) | Migration |
|---|---|---|
| Journal file operations.log: magic "MACHFUS1" then frames (u32 BE length, payload, sha256) | install_empty_journal_locked fuse_frontend.cpp:1616; append_journal_records_locked :1652; fuse_journal_frame fuse_journal.cpp:23 | Drain empties it: reset_journal_locked (:1718) compacts once nothing is pending. Recommend drain over conversion (simpler, and the record set is Macha-specific). Conversion needed only for a node that cannot drain (unverified that every node can). |
| Record 1 inode (JournalInode, FsEntry encoding) | journal_inode_locked :1739; encode_fuse_entry :112 | Drained with the journal. |
| Record 2 namespace_op | journal_namespace_operation :1793; journal_rename :1763; encode_namespace_op :1413 | Drained. |
| Record 3 data_op (with per-256 KiB spool hashes) | journal_data_operation :1803; journal_data_batch :1812; encode_data_op :1564 | Drained. |
| Record 4 namespace_published | journal_namespace_published :1845 | Drained. |
| Record 5 namespace_done | journal_namespace_done :1858 | Drained. |
| Record 6 data_published | journal_data_published :1880 | Drained. |
| Record 7 data_done | journal_data_done :1890 | Drained. |
| Record 8 data_abandoned | journal_data_abandoned :1907 | Drained. |
| Record 9 namespace_batch | journal_namespace_batch :1836 | Drained. |
| Temporary journal operations.log.tmp.<pid>.<ms> | install_empty_journal_locked :1616 | Transient; removed by compaction or left as debris (unverified whether recovery removes a stale one). |
| Spool files inode-<id>.spool (raw bytes at spool_offset) | ensure_spool_locked :2921; write :6546 | Drained: retire_spool_locked :2949 removes each once its data is published. |
| Orphan spool files <spool>.orphan.<ms> | quarantine_spool_tail :4618 | Not drained by publication; bounded by make_orphan_room :1360. Migration: keep in place for the operator or delete; no conversion. |
| Orphan spool files <spool>.orphan.<ms>.<pid> | preserve_unreferenced_spool :4719 | As above. |
| Namespace batch identity in Macha metadata (mutation_sequences keyed by fuse_namespace_origin, domain "macha-fuse-nsop1" + node id) | derive_fuse_namespace_origin :3177; apply_namespace_backend :3162 | Moves with the namespace into the merged engine and must be converted, not drained: it is what makes a replayed batch idempotent. After a full drain its only use is the per-node clock (unverified whether anything reads it after the journal is empty). |
| xattrs | none (no xattr operations) | Nothing to migrate. |

### Tests

Groups: filesystem_fuse (tests/test_filesystem_fuse.cpp) and fuse_subsystem (tests/test_fuse_subsystem.cpp). Fixtures: FilesystemNode (one TestNode and its FileSystem, no Service, :22), HeldFrontend / HeldLoaderAdmission (:87), InterposedTarget over the real PublicationTarget (:115), TestService, TestCluster, TestMountDriver (test_fuse_subsystem.cpp:51). Six FUSE cases in tests/test_foundations.cpp are listed after.

| Case | Group | Covers | Lands | Runs against libath unchanged? |
|---|---|---|---|---|
| test_fuse_signal_exit_is_a_clean_service_shutdown (:247) | filesystem_fuse | fuse_loop_result_is_error: 0, SIGTERM, SIGINT clean; -EIO error | (b) | With a fixture swap: the function is in the libfuse adapter, rewritten for the low-level loop. |
| test_a_node_clears_only_its_own_abandoned_write_files (:254) | filesystem_fuse | FileSystem::remove_abandoned_write_files, not FUSE | Not FUSE: Macha FileSystem (or Ath data layer if write temp files move) | No: tests a FileSystem static; belongs to the data-layer part of the map. |
| test_fuse_journal_frame_scanner_exhaustive_tail_model (:283) | filesystem_fuse | Every crash cut in a frame keeps the durable prefix; corruption offsets | (b) | Yes, if the frame API keeps its shape (pure function). |
| test_publication_writers_stage_and_commit_generations (:366) | filesystem_fuse | FileSystem WriteHandle: generation staging, overlay, extent pipeline, no-progress budget, size projection, commit guard | Not FUSE: data layer (b) | No: tests Macha's WriteHandle, replaced by Ath's piece writer. |
| test_publication_writer_failure_stays_invisible (:786) | filesystem_fuse | A failed staged put leaves no partial file | (b) data layer | No: same reason. |
| test_lagging_view_keeps_a_writing_inode (:813) | filesystem_fuse | Peer's longer branch leaves view lagging; open file keeps its path; all bytes published | (a) | With a fixture swap: FilesystemNode to an Ath engine node with a peer. |
| test_a_stale_refresh_keeps_a_writing_inode (:909) | filesystem_fuse | Refresh adopts an older view; writing inode keeps name and bytes | (a) | With a fixture swap: FilesystemNode; uses set_refresh_view_taken seam. |
| test_a_refresh_ahead_of_a_publication_keeps_its_inode (:981) | filesystem_fuse | Refresh adopts a view holding G2 before the inode takes it | (a) | With a fixture swap: FilesystemNode and stage hooks. |
| test_a_change_during_a_publication_is_adopted_after_it (:1054) | filesystem_fuse | Deferred adoption of a replacement or unlink after publication | (a) | With a fixture swap: FilesystemNode. |
| test_a_deferred_adoption_runs_when_the_namespace_queue_drains (:1154) | filesystem_fuse | Queue drain runs a deferred adoption | (a) | With a fixture swap: FilesystemNode. |
| test_a_set_aside_head_leaves_the_view (:1227) | filesystem_fuse | Unmergeable peer head set aside; view stays on own head | (a), Macha metadata | No: tests MetadataManager head selection; the merged engine has its own merge rules. |
| test_local_snapshot_view_is_local_before_cluster_forms (:1292) | filesystem_fuse | local_snapshot_view before the write floor, no MetadataNotReady | (a) | No: Macha metadata internals (TestNode). Equivalent case needed for the merged engine. |
| test_fuse_frontend_local_semantics (:1314) | filesystem_fuse | Overlay, reads, truncate, hydration hints, write order and merge, inode identity across rename and unlink, ownership, close and fsync durability, demand refresh, mtime | (b) with a (c) part | With a fixture swap: FilesystemNode to libath node; hint assertions (around :1489) move to a Macha-side test of the hook. |
| test_an_idle_file_holds_its_extent_list_only_while_in_use (:1829) | filesystem_fuse | Extent list loaded on open or read, dropped on close or confirmation | (b) | With a fixture swap: FilesystemNode; diagnostics counters must keep their names. |
| test_fuse_publication_scheduling (:1893) | filesystem_fuse | Notification coalescing, closed-file and nearest-retirement priority, fair quanta, worker concurrency, loader yield, retry cursors, progress, interrupted fsync | (b) | With a fixture swap: FilesystemNode and HeldLoaderAdmission. |
| test_fuse_admission_backpressure (:2320) | filesystem_fuse | Spool capacity, soft threshold, journal, payload and metadata bounds; backpressure, never ENOSPC, never polls | (b) | Only if Ath keeps backpressure; if Ath answers EAGAIN (4.12), no: the expected outcome changes. |
| test_fuse_publication_failures_back_off_and_park (:2577) | filesystem_fuse | Failure reporting, parking until reachability or storage change, operator retry and abandon, recovered write with a vanished path | (a) | With a fixture swap: InterposedTarget over Ath's publication target; reachability_epoch needs an Ath equivalent. |
| test_fuse_publication_backlog_wider_than_ledger_completes (:2709) | filesystem_fuse | Open-writer bound makes publication depth-first so a wide backlog completes | (b) | With a fixture swap: FilesystemNode and RetainedMemoryLedger to Ath's memory port. |
| test_a_recovered_file_reads_its_size_before_it_publishes (:2891) | filesystem_fuse | Recovered file reads at its written size before publication | (b) | With a fixture swap: FilesystemNode. |
| test_a_recovered_unpublished_create_is_not_dropped (:2922) | filesystem_fuse | First adoption waits for a recovered create instead of treating absence as unlink | (a) | With a fixture swap: FilesystemNode. |
| test_a_failed_refresh_off_a_request_retries (:2953) | filesystem_fuse | Background refresh failure logged with code, retried | (a) | With a fixture swap: FilesystemNode. |
| test_fuse_namespace_journal_recovery (:3074) | filesystem_fuse | Namespace journal recovery: batching and bounds, idempotence, partial markers, superseded effects, batch identity across a crash, operator skip across restart, live admission during recovery | (a) and (b) | No as is: helpers write persisted JournalRecord values directly (:2787). Needs a fixture swap and the new record encoding. |
| test_fuse_data_journal_recovery (:3651) | filesystem_fuse | Data journal and spool recovery: torn, corrupt, unbacked, orphaned state trimmed, skipped or quarantined; recovered publications start; every single-frame mutation still starts | (b) | No as is: byte-level journal mutations depend on the "MACHFUS1" format. Needs the new format or a format-neutral mutation helper. |
| test_management_api_reports_and_acts_on_fuse_state (:4143) | filesystem_fuse | Status, blocked op and parked publication reported and acted on over HTTP | (c) | With a fixture swap: TestService stays, frontend becomes libath's; tests Macha's routes over libath facts. |
| test_removing_empty_directories_in_a_burst_keeps_the_node_up (:4481, heavy) | filesystem_fuse | rmdir burst with concurrent getattr and readdir; Service maintenance and media-information pruning | Split: (b) frontend, (c) media service | With a fixture swap: frontend to libath; the media-information load is Macha's. |
| test_fuse_path_truncate_chown_and_statfs (:4576) | filesystem_fuse | Path truncate grow and shrink, chown partial, logical_capacity | (b) | With a fixture swap: TestService to an Ath node. |
| test_disconnected_maintenance_sleeps_until_peer_event (:4627) | filesystem_fuse | Service maintenance pass parks until a peer joins | Not FUSE: Macha maintenance | No: no frontend in it (no make_fuse_frontend after :4584); misplaced in this file. |
| test_coalesced_delete_burst_wakes_at_exact_garbage_grace (:4721) | filesystem_fuse | Convergence and garbage grace in the maintenance pass | Not FUSE: Macha maintenance or Ath data GC | No: no frontend; misplaced in this file. |
| test_fuse_subsystem_mounts_and_publishes_its_frontend (test_fuse_subsystem.cpp:137) | fuse_subsystem | Subsystem mounts via driver, publishes frontend in registry | (c) with (b) driver | With a fixture swap: TestMountDriver installed via set_fuse_mount_driver_factory (global) becomes a constructor argument. |
| test_fuse_subsystem_clean_stop_is_not_a_fault (:170) | fuse_subsystem | Clean stop reports no fault | (c) | With a fixture swap: as above. |
| test_fuse_subsystem_rebuilds_the_mount_after_losing_it (:199) | fuse_subsystem | Mount loss is a fault, supervisor rebuilds | (c) supervision, (b) outcome | With a fixture swap: as above. |
| test_fuse_subsystem_construction_fault_leaves_the_rest_of_the_node_serving (:252) | fuse_subsystem | Construction fault isolated; node keeps serving | (c) | With a fixture swap: as above. |
| test_fuse_subsystem_without_a_mount_path_is_unavailable (:317) | fuse_subsystem | No mount_path: subsystem absent | (c) | With a fixture swap: as above. |
| test_fuse_subsystem_without_a_mount_driver_is_unavailable (:344) | fuse_subsystem | No driver factory: subsystem absent | (c) | No: tests the global factory, which is removed; replace with "root wires no driver". |
| test_fuse_plugin_loads_over_the_real_dlopen_path (:370, MACHA_TEST_FUSE_PLUGIN only) | fuse_subsystem | Real dlopen of libmacha-fuse, entry symbol | (c) | No: depends on Macha's plugin ABI and the static registration. |

FUSE cases in tests/test_foundations.cpp (group foundations):

| Case | Covers | Lands | Unchanged? |
|---|---|---|---|
| test_spool_retirement_rate_is_aggregate (:102) | SpoolRetirementRateEstimator | (b) | Yes (pure). |
| test_weighted_loader_service_is_work_conserving_and_non_starving (:134) | WeightedLoaderService 95/5 | (c) | Stays in Macha. |
| test_fuse_mountpoint_preflight_counts_stray_entries (:1100) | guard_covered_mountpoint | (b) | Yes, if the function keeps its signature. |
| test_fuse_mountpoint_immutable_flag_sets_and_clears (:1114) | set_mountpoint_immutable | (b) | Yes, same condition. |
| test_fuse_mountpoint_preflight_refuses_unrelated_filesystem (:1144) | recover_stale_mount refusal | (b) | Yes, same condition. |
| test_allow_other_is_refused_without_user_allow_other (:1370) | allow_other_refusal | (b) | With a fixture swap: fuse.conf read through the files port. |

Counts: 35 cases in the two FUSE files (28 filesystem_fuse, 7 fuse_subsystem), plus 6 in foundations. Of the 35, 5 do not exercise the FUSE layer and belong to other sections of the map: :366 and :786 test FileSystem's publication writers (data layer); :254 tests a FileSystem static; :4627 and :4721 test the Service maintenance pass.

### Leans on

| Component | Used for | Lands / Ath equivalent |
|---|---|---|
| FileSystem (src/filesystem/filesystem.hpp): config, extent_size, node_id | Sizing and identity | Ath node config and node id. |
| FileSystem: available_snapshot_view, local_snapshot_view, namespace_nodes, available_namespace_revision, metadata_fold_pending | Namespace views for adoption and recovery | (a) merged engine's view API. |
| FileSystem: apply_namespace_batch, own_latest_mutation | Namespace publication with identity | (a). |
| FileSystem: open_read, write_progress, logical_capacity, extent_executor_diagnostics | Base reads, publication progress, statfs, diagnostics | (b) data layer over Dagda pieces. |
| FileSystem: idle_for(WorkClass), request_io_cancellation, reset_io_cancellation | Viewer idleness; watchdog cancellation | idle_for: (c) hook. Cancellation: (b). |
| FileSystem::remove_abandoned_write_files | Tested here, not used by src/fuse (unverified) | Data layer. |
| PublicationTarget / PublicationWriter: open_publication, reachability_epoch, drain_staging, commit, committed_entry, diagnostics | Data publication | (b) data layer writer plus (a) commit; reachability epoch from membership. |
| RetainedMemoryLedger: acquire, restore, MemoryOwner | Process-memory admission | Ath memory budget port (Dannan classes). |
| Metadata types: MetadataSnapshot, MetadataSnapshotView, MetadataDot, MetadataMutationIdentity, FilesystemNamespaceMutation, MetadataNotReady, clock_covers | Namespace state, identity, clocks | (a). |
| HydrationHintProvider, HydrationHint, HydrationManager (src/filesystem/hydration.hpp) | Read-demand hints | (c). |
| FsEntry, EntryType, ExtentRef, ObjectId, Hash256, NodeId | Entries and extent lists | (b), ExtentRef over Dagda piece ids. |
| codec (Writer, Reader, DecodeError), crypto (sha256) | Journal and entry encoding, checksums | Dannan codec and crypto (unverified names). |
| filesystem/macos_unicode | Composed and decomposed names | (b). |
| log, observation, errno_text, startup_progress | Logging, counters, startup reporting | Injected logger (Dannan). |
| retry_policy (RetryState) | Back-off for publication and refresh | (b) or Dannan. |
| supervised (run_supervised_loop, run_supervised_once) | Worker threads | Ath supervision (unverified whether Dannan has one). |
| contract/thread_safety (IoMutex, Mutex, MACHA_GUARDED_BY) | Lock annotations | Stack equivalent. |
| config (FuseConfig) | All tunables | Ath config section. |
| subsystem (Subsystem, SubsystemContext, SubsystemRegistry, subsystem_abi, FaultSink) | Plugin, registry, faults | (c). |
| WorkClass, FrameType | Class of reads and publication | Dannan work classes. |
| macha_version (kBuildIdentity) | Plugin ABI check | (c). |
| libfuse 3 (high-level API), /proc/self/mountinfo, getmntinfo, FS_IOC_SETFLAGS, umount2/unmount | Mount | (b) mount lifecycle, low-level API. |

### Open questions from this part

1. FUSE requests: Macha classes them as loader (fuse_frontend.hpp:544-552, FrameType::loader at 6275 and 7102); Ath 4.12 says foreground. Which wins, and does viewer weighting (c) then apply to FUSE at all?
2. Admission at the bound: Macha sleeps (backpressure, never ENOSPC); Ath 4.12 says EAGAIN. test_fuse_admission_backpressure changes with the answer.
3. Base reads do replica I/O inside the request (fs.open_read, 6275). How does Ath serve a cold read without it?
4. Stable inode numbers and hard links: Macha has neither (per-process inode ids from 2; nlink fixed).
5. atime equals mtime; utimens sets mtime only. Keep?
6. Does macFUSE's low-level API cover the 19 operations and RENAME_NOREPLACE (unverified)?
7. The namespace batch identity domain "macha-fuse-nsop1" and the per-node origin clock: kept verbatim, or converted at migration?
8. wait_for_idle (10 ms sleep-poll) and the stale-mount re-probe (25 ms) need predicate waits.
9. Two process globals (driver factory, mountpoint preparation) and one static registration go; the root wires the driver.

## Filesystem service and hydration

Source: worktree `macha-athmap` (Macha main, 0.97.1). Line numbers are the worktree's.
Landing places: (a) Ath's merged engine (design 4.11); (b) Ath's shared layers: data, journal and spool, mount lifecycle, generic FUSE (4.9, 4.12); (c) stays in Macha behind a libath hook.

### Files

| File | What it does | Lands | Notes |
|---|---|---|---|
| src/filesystem/filesystem.hpp:30-52 | Error types FsError, FsStaleBasis (EAGAIN), FsStorageUnavailable (EIO) | (b) | Ath's errno surface for the shared layers; the merged engine throws the same three. |
| src/filesystem/filesystem.hpp:58-85 | NamespaceReferences, NamespaceListing, MaintenanceObjects (referenced extents and nodes, conflict_live, tombstones, tombstone batches, RetentionClock) | (a), split | The struct is the merged engine's census output; the catalogue part of liveness is added by Macha (see filesystem.cpp:2524-2561). |
| src/filesystem/filesystem.hpp:87-122 | WriteHandleDiagnostics, ExtentExecutorDiagnostics | (b) | Diagnostics of the shared write path. |
| src/filesystem/filesystem.hpp:124-144 | FilesystemNamespaceMutation (mkdir, create, rmdir, unlink, rename, chmod, chown, utimens) and batch result | (a) | The merged engine's mutation vocabulary. |
| src/filesystem/filesystem.hpp:146-174 | ReadHandle, WriteDurability (immediate, publication_generation) | (b) | |
| src/filesystem/filesystem.hpp:180-250 | PublicationWriter, PublicationTarget: where the FUSE frontend publishes spooled file data | (b) | This is the spool's publication port in 4.12; the FUSE frontend is its caller. |
| src/filesystem/filesystem.hpp:252-406 | WriteHandle class | (b) | |
| src/filesystem/filesystem.hpp:407-699 | FileSystem class: ctor deps (Config, NodeId, Membership, LocalState, MetadataServer, dagda::Context, ReferenceCounts, MetadataView, RetainedMemoryLedger, PlaybackTracker*), group-commit queue (427-444), extent executor (459-483), media index members (495-509), census members (510-529), snapshot cache (530-538) | split (a)/(b)/(c) | One class today spans all three landings; Ath splits it. The PlaybackTracker* and the media index members are (c). namespace_signature excludes catalogue metadata: that exclusion is (c). |
| src/filesystem/filesystem.hpp:703 | file_media_id declaration | (c) | |
| filesystem.cpp:24-82 | Helpers: fail, under, pwa/pra (pwrite/pread loops), all_zero, edge_hex, fd_size | (b) | |
| filesystem.cpp:83-202 | Reads: ReadHandle ctor/dtor (83-106) open and close a PlaybackTracker session; extent (108-162) reads through Dagda objects().read with frame, stripe, deadline, cancel, maps ReadEnd to ECANCELED/ETIMEDOUT/EIO, caches one extent; read (164-202) notes activity by frame and reports playback progress on sequential reads | (b), hook (c) | The read itself is the data layer. The playback session and progress calls become a libath read-observer hook that Macha implements. |
| filesystem.cpp:204-296 | WriteHandle ctor (204-244, append-tail seeding); ensure_buffer_memory (246-296): RetainedMemoryLedger admission, no-progress budget in 500 ms slices, EAGAIN on exhaustion | (b) | Memory admission belongs to Ath's write delegation buffer (4.9). |
| filesystem.cpp:353-410, 435-539 | WriteHandle::flush (353-410) pipelined deferred puts or immediate put, cache_local; await_durability (435-467) waits on tickets(), BarrierLoss or a forgotten ticket is lost, else unmet; launch_pending_extent, drain_one_extent, drain_staging (481-539) | (b) | The extent pipeline of the data layer. |
| filesystem.cpp:412-433, 469-479 | FileSystem::put_extent (ack_level persisted, deferred, frame, cancel, no-progress budget; holders()==0 gives FsStorageUnavailable; "one copy on disk" floor) and get_extent | (b) | |
| filesystem.cpp:540-770 | prepare_append_tail (540-573), canonical_base (575-587), changed ranges (589-609), stage_temp via WriteBehind (611-614), begin_sparse_overlay (616-647, mkstemp at state_path/tmp/write.<node>.XXXXXX), materialize_step/materialize (649-770), budgeted | (b) | Staging and sparse overlay of the write buffer. |
| filesystem.cpp:772-1018 | prepare_write, write (782-964), truncate (966-1018) | (b) | |
| filesystem.cpp:1020-1212 | rebuild_step/rebuild (1020-1194): reuses extents by id unless the range changed; prepare_commit (1196-1212) | (b) | Builds the new extent map. |
| filesystem.cpp:1213-1384 | WriteHandle::commit (1213-1344): durability barrier, re-put lost extents from a readable copy else ESTALE (replay from the WAL), commit_write, re-arm append tail; diagnostics, current_path, cleanup | split (b)/(a) | The barrier and re-put are (b); the call into commit_write is the merged engine's commit (a). |
| filesystem.cpp:1385-1418 | remove_abandoned_write_files (1385-1402) at start; FileSystem ctor (1404-1418): workers = config.fuse.commit_workers, queue 2 per worker | (b) | |
| filesystem.cpp:1420-1489 | Extent executor: extent_worker, submit_extent_task, extent_executor_diagnostics | (b) | Matches 4.12's bounded worker pool rule. |
| filesystem.cpp:1494-1587 | Path resolution: ascii_only, resolve_in (1500-1551) matches macOS canonical-equivalent names per component, ambiguous gives EEXIST; resolve_existing_path, resolve_new_path (1559-1578) composes the leaf; require_parent | (a) with (b) helper | Resolution over the merged namespace is (a); the normalisation helper is the FUSE layer's (b). Whether Ath keeps name folding is an open question. |
| filesystem.cpp:1588-1628 | getattr, readdir; readdir children carry extents because the manage API computes file_media_id | (a), split | The extents-in-readdir need is Macha's (c); Ath's readdir need not carry them if Macha reads extents through a hook. |
| filesystem.cpp:1629-1811 | mkdir; apply_namespace_mutation (1636-1786): unlink and rename-over retire extents into tombstones via retire_objects, rename re-keys the subtree, missing provenance.file_id takes legacy_file_id(path), chmod/chown/utimens bump version and ctime; apply_namespace_batch_to (1790-1811): largest valid prefix unless atomic | (a) | Core of the merged engine's namespace. |
| filesystem.cpp:1813-1938 | apply_namespace_batch: with an identity one journalled unit through m_.mutate_delta(..., 8, identity); otherwise group commit (queue, one mutate_delta, a failing batch rolled back alone); re-points open write handles after rename | (a) | Group commit and the journal unit. |
| filesystem.cpp:1940-2056 | rmdir, create_file, unlink, rename, chmod, chown, utimens (1940-2016); truncate_file (2017-2056) rewrites the partial extent or appends a hole, then commit_file | (a) | |
| filesystem.cpp:2057-2221 | file_media_id (2057-2073, magic "MFILE001", size, count, extents, giving "macha:"+object_id); refresh_media_index (2078-2126, incremental via diff_namespace_trees); media_ids, media_files, media_paths, media_stat (2128-2182); find_media (2184-2221) | (c) | Media. Macha builds its index from a libath tree-diff hook. |
| filesystem.cpp:2223-2315 | open_read (2223-2240): speculative variant and tracked-playback variant with FrameType foreground; reachability_epoch (2241); open_publication (2245); open_write (2253-2288, trunc via truncate_file, open_writes_ registry); active_write_size (2290-2315) | (b), hook (c) | The tracked-playback variant needs the read-observer hook. |
| filesystem.cpp:2317-2394 | commit_write (2317-2330), commit_file (2331-2394): version check ignores metadata-only bumps; stale basis gives ESTALE (replayable) or FsStaleBasis; keeps explicit mtime; retires dropped extents; record_entry_change; s.entries only if not tree-backed | (a) | The merged engine's file commit. |
| filesystem.cpp:2396-2441 | local_snapshot_view (2396-2416, from local_.replica() materialized or decode_snapshot), available_snapshot_view, logical_capacity, namespace_signature, available_namespace_signature | (a), split | The signature's catalogue exclusion is (c). |
| filesystem.cpp:2443-2617 | Census: census_walk (2443-2465), census_follow (2467-2497) drive references_.reset/change with tree diffs and namespace_entry_spine_nodes; census_count (2499-2522); maintenance_objects_from (2524-2561): conflict alternatives are roots, tombstones_of with batches, retired_at_ns, "combines filesystem and catalogue liveness"; maintenance_objects_cached, namespace_references, walk_namespace_references (2563-2617) | (a), split | Ath is the Dagda domain's reachability provider (4.10). The catalogue liveness combination becomes a libath liveness hook that Macha fills. |
| src/filesystem/hydration.hpp:32-52, hydration.cpp:176-232 | PlaybackTracker: open, progress, close, set_change_callback, active | (c) | Viewer activity. Fed by the read-observer hook. |
| hydration.hpp:54-94, hydration.cpp:234-335 | HydrationHint, HydrationRequest, HydrationHintProvider interface; HydrationScheduler reset/next: weighted fair virtual time over ordered runs, never skips an unavailable object | (b), unverified | Generic; nothing in it names the catalogue. Whether Ath wants a hydrator at all is open. |
| hydration.cpp:20-35 | playback_run, extent_objects helpers | (c) / (b) | extent_objects is generic; playback_run serves the providers. |
| hydration.cpp:37-174 | find_current_catalogue_item, next_episode, next_movie, next_catalogue_item | (c) | Catalogue. |
| hydration.cpp:337-462 | ReadAheadHintProvider (priority 1000, window, FrameType read_ahead), CurrentFileHintProvider (700), CatalogueSequenceHintProvider (300/(distance+1), speculative; uses CatalogueManager::snapshot_view and FileSystem::find_media) | (c) | Playback and viewer weights, per the design. |
| hydration.hpp:164-216, hydration.cpp:464-879 | CacheHydrator: fetch via objects().hydrate (608-614), fetch_loop and submit with a queue bounded at the worker count (616-668), collect_hints (670-688), run_once (690-733: hydration_available, locally_available, 2 s failed_until_ backoff), status, wake, loop (753-879: max_inflight, wake revision, predicate waits) | (b), unverified | Generic over Dagda; Macha would register its providers through it. |
| hydration.hpp:218-242, hydration.cpp:881-918 | HydrationManager: wires the three providers to a CacheHydrator | (c) | Macha's composition of hints. |
| src/filesystem/macos_unicode.hpp, macos_unicode.cpp:53-67 | macos_fuse_decomposed_name / macos_fuse_composed_name: CoreFoundation NFD/NFC on Apple, identity elsewhere | (b) | Generic FUSE layer. |

### Behaviours

- Consistency: namespace changes go through one journalled mutate_delta per batch, either as a single identity-keyed unit or a group commit in which a failing batch is rolled back alone (filesystem.cpp:1813-1938); non-atomic batches apply the largest valid prefix (1790-1811). File commits check the basis version, ignoring metadata-only bumps, and refuse a stale basis as ESTALE (replayable from the WAL) or FsStaleBasis (2331-2394). A write commits only after its extents meet the durability barrier; lost extents are re-put from a readable copy or the commit fails ESTALE (1213-1344, 435-467). Lands (a) for the namespace and commit; (b) for the barrier.
- Degraded operation: no holder for an extent gives FsStorageUnavailable (EIO) rather than a hang (filesystem.cpp:412-433); reads map ReadEnd to ECANCELED, ETIMEDOUT or EIO (108-162); the hydrator backs off a failed object for 2 s and never skips an unavailable object in an ordered run (hydration.cpp:690-733, 234-335). Lands (b).
- Absent nodes: durability waits on Dagda tickets, and a BarrierLoss or forgotten ticket counts as lost, which triggers a re-put rather than a wait on the absent node (filesystem.cpp:435-467, 1213-1344). put_extent's floor is one copy on disk (412-433). Lands (b); it relies on Dagda's claims and repair (design section 3).
- Memory limits: write buffers are admitted against the RetainedMemoryLedger with a no-progress budget in 500 ms slices and answer EAGAIN when it runs out (filesystem.cpp:246-296); materialize and rebuild are budgeted steps (649-770, 1020-1194). Lands (b), the write delegation buffer of 4.9.
- Pacing classes: reads carry a Dagda FrameType (speculative by default, foreground for tracked playback, filesystem.cpp:2223-2240); hints carry read_ahead or speculative frames (hydration.cpp:337-462); FileSystem notes interactive and foreground activity for idle detection (filesystem.hpp inline accessors). The FrameType port lands (b); which frame a playback read gets is Macha's choice (c) passed through the hook.
- Bounded work: the extent executor has commit_workers threads and a queue of 2 per worker (filesystem.cpp:1404-1489); the hydrator's fetch queue is bounded at its worker count (hydration.cpp:616-668). Lands (b), per 4.12's bounded-pool rule. Whether a full extent queue answers EAGAIN or blocks is unverified.

### Stored formats

| Format | Written by | Migration |
|---|---|---|
| Staging temp files state_path/tmp/write.<node>.XXXXXX | begin_sparse_overlay, filesystem.cpp:616-647; stage_temp via WriteBehind, 611-614 | Drain: removed at start by remove_abandoned_write_files (1385-1402). Nothing to convert. |
| Namespace tree nodes and metadata deltas | apply_namespace_batch through m_.mutate_delta, filesystem.cpp:1813-1938; commit_file, 2331-2394 (encoding owned by metadata/, not read here) | Must convert: the Merkle tree and heads move in the one-time migration (design section 5). |
| FsEntry provenance.file_id (legacy_file_id(path) when absent) | apply_namespace_mutation, filesystem.cpp:1636-1786 | Must convert; it is the nearest thing to an inode id Ath gets (open question). |
| Tombstones and tombstone batches (retired_at_ns) | retire_objects from apply_namespace_mutation and commit_file, filesystem.cpp:1636-1786, 2331-2394 | Must convert, or the migration must finish collection first. Unverified which is cheaper. |
| Conflict records (alternatives as extent roots) | Written in metadata/, read at filesystem.cpp:2524-2561 | Must convert (design section 5 names conflict records). |
| Extent objects | put_extent, filesystem.cpp:412-433 | Unchanged: content-addressed Dagda objects. |
| ReferenceCounts ledger | census_walk/census_follow, filesystem.cpp:2443-2497 | Rebuild: a census walk derives it from the tree. |
| Media id "MFILE001" digest | file_media_id, filesystem.cpp:2057-2073 | Not stored by the filesystem, but the catalogue stores the ids. (c): the digest over size and extents must stay stable through the migration, or the catalogue rebinds. |
| Hydration state (failed_until_, scheduler virtual time) | hydration.cpp:234-335, 690-733 | In memory only. Nothing to migrate. |

### Tests

tests/test_hydration_catalogue.cpp, 74 cases. F = MACHA_FAST_TEST, H = MACHA_HEAVY_TEST, otherwise MACHA_TEST. Only two cases test this section's code directly; three ingest cases use the filesystem's behaviour on the way.

| Case | Group | What it covers | Lands | Runs against libath unchanged? |
|---|---|---|---|---|
| 193 test_hydration_scheduler_orders_runs_and_follows_playback (F) | hydration | Scheduler merge, weighted interleave, blocked prefix; ReadAhead and CurrentFile providers from PlaybackTracker; file_media_id ignores mode/owner/mtime | split (b)/(c) | With a split: the scheduler half runs unchanged against Ath's scheduler if (b); the tracker, provider and media id halves stay Macha tests. |
| 331 test_cache_hydrator_fetches_to_persistent_cache (T) | hydration | CacheHydrator over two BareNodes: ordered fetch into cache not data, max_inflight bound, wake callback, stop racing a provider | (b) | With a fixture swap: BareNode for an Ath test node exposing a Dagda context. |
| 5230 test_ingest_rebases_when_its_partial_is_rolled_back (T) | ingest | Ingest copy hits a stale basis after a rollback and re-bases | (c), uses (a) | With a fixture swap: CatalogueNode on libath; depends on Ath keeping the stale-basis answer. |
| 5296 test_ingest_blocks_while_storage_is_unavailable (T) | ingest | Ingest blocks as storage_unavailable and resumes | (c), uses (b) | With a fixture swap: CatalogueNode on libath; depends on FsStorageUnavailable surviving. |
| 5357 test_ingest_copies_when_published_extents_are_missing (T) | ingest | Claims barrier refuses a manifest of missing objects; ingest copies | (c), uses (b) | With a fixture swap: TestService on libath. |
| 279 test_catalogue_three_way_merge (F) | catalogue | | (c) | not filesystem: out of the move |
| 545 test_media_probe_and_metadata_providers (F) | media | | (c) | not filesystem: out of the move |
| 1525 test_musicbrainz_release_tracks (F) | catalogue | | (c) | not filesystem: out of the move |
| 1599 test_catalogue_scanner_matches_binds_and_reconciles_a_library | catalogue | | (c) | not filesystem: out of the move |
| 1925 test_catalogue_scanner_admits_only_what_is_ready_to_catalogue | catalogue | | (c) | not filesystem: out of the move |
| 2116 test_catalogue_non_coordinator_idle_does_not_spin | catalogue | | (c) | not filesystem: out of the move |
| 2183 test_catalogue_hint_queue_follows_machadfs_rename_and_delete (F) | catalogue | Hint queue follows namespace renames | (c) | not filesystem: out of the move; needs Ath's rename notification hook |
| 2222 test_catalogue_hint_queue_persistence_coalescing_and_priority (F) | catalogue | | (c) | not filesystem: out of the move |
| 2436 test_an_ingest_and_its_torrent_read_one_catalogue_state (F) | torrent | | (c) | not filesystem: out of the move |
| 2473 test_a_torrent_jobs_publication_travels_the_wire_and_reaches_the_api (F) | torrent | | (c) | not filesystem: out of the move |
| 2607 test_torrent_requests_belong_to_the_cluster_and_are_driven_by_their_owner | torrent | | (c) | not filesystem: out of the move |
| 2938 test_a_clear_asks_before_an_owned_source_goes_with_failed_files | ingest | | (c) | not filesystem: out of the move |
| 3181 test_an_owner_applies_an_intent_while_metadata_is_unwritable_and_journals_it | torrent | | (c) | not filesystem: out of the move |
| 3310 test_an_intent_for_another_nodes_job_goes_to_its_owner_and_a_peer_resolves_a_torrent | torrent | | (c) | not filesystem: out of the move |
| 3486 test_a_torrent_job_is_saved_only_when_its_record_changes (F) | torrent | | (c) | not filesystem: out of the move |
| 3601 test_the_torrent_plugin_restores_its_jobs_and_runs_them_through_the_engine | torrent | | (c) | not filesystem: out of the move |
| 3991 test_ingest_plans_destinations_and_imports_files | ingest | | (c) | not filesystem: out of the move |
| 4130 test_a_pause_or_cancel_accepted_during_the_final_rename_stands | ingest | | (c) | not filesystem: out of the move |
| 4182 test_a_pause_or_cancel_accepted_while_the_worker_fails_stands | ingest | | (c) | not filesystem: out of the move |
| 4232 test_ingest_files_are_paused_resumed_and_cancelled_one_by_one | ingest | | (c) | not filesystem: out of the move |
| 4324 test_the_file_routes_of_an_ingest_job_answer_each_action_and_each_refusal | ingest | | (c) | not filesystem: out of the move |
| 4496 test_a_cataloguing_job_whose_hints_were_lost_submits_them_again_in_one_write | ingest | | (c) | not filesystem: out of the move |
| 4634 test_an_error_of_one_file_fails_that_file_and_the_job_carries_on | ingest | | (c) | not filesystem: out of the move |
| 4779 test_a_failed_file_refuses_pause_and_resume_and_can_be_cancelled | ingest | | (c) | not filesystem: out of the move |
| 4846 test_a_files_actions_work_on_a_failed_job | ingest | | (c) | not filesystem: out of the move |
| 4906 test_ingest_files_a_series_extras_under_the_series | ingest | | (c) | not filesystem: out of the move |
| 5016 test_music_release_names_lose_their_decorations (F) | catalogue | | (c) | not filesystem: out of the move |
| 5045 test_musicbrainz_finds_a_release_its_tags_decorate | catalogue | | (c) | not filesystem: out of the move |
| 5074 test_an_imports_unknown_album_folder_names_no_album (F) | ingest | | (c) | not filesystem: out of the move |
| 5095 test_a_stop_ends_the_inventory_walk | catalogue | Walks the namespace, then follows the tree | (c) | not filesystem: out of the move; needs the tree-diff hook |
| 5119 test_ingest_job_control_acts_on_workers_held_mid_copy | ingest | | (c) | not filesystem: out of the move |
| 5395 test_catalogue_warm_read_defers_remote_refresh | catalogue | | (c) | not filesystem: out of the move |
| 5531 test_metadata_decoded_cache_ttl_recovers_missed_notice | metadata | Metadata decoded cache, not filesystem code | (c), unverified | not filesystem: out of the move (belongs to the metadata section) |
| 5611 test_catalogue_effective_music_artwork_resolution (F) | catalogue | | (c) | not filesystem: out of the move |
| 5730 test_media_indexes_round_trip_and_older_shards_still_read (F) | media | | (c) | not filesystem: out of the move |
| 5791 test_catalogue_on_one_node_predicts_caches_and_protects_its_control_objects | catalogue | | (c) | not filesystem: out of the move |
| 6050 test_a_catalogue_write_touches_its_own_shards_and_leaves_a_whole_catalogue | catalogue | | (c) | not filesystem: out of the move |
| 6093 test_a_page_resumes_after_its_cursor_and_never_repeats (F) | catalogue API | | (c) | not filesystem: out of the move |
| 6147 test_catalogue_lists_page_in_key_order | catalogue API | | (c) | not filesystem: out of the move |
| 6214 test_the_media_routes_say_why_the_engine_could_not_answer | media | | (c) | not filesystem: out of the move |
| 6326 test_chapter_titles_name_skip_segments (F) | media | | (c) | not filesystem: out of the move |
| 6380 test_the_segments_route_serves_a_medias_chapter_segments | media | | (c) | not filesystem: out of the move |
| 6427 test_catalogue_api_edits_searches_and_signs_artwork | catalogue API | | (c) | not filesystem: out of the move |
| 6731 test_catalogue_sync_search_and_artwork_gc (H) | catalogue | Artwork GC; touches catalogue liveness | (c) | not filesystem: out of the move; exercises the liveness hook |
| 6974 test_catalogue_uses_final_state_after_coalesced_metadata_burst | catalogue | | (c) | not filesystem: out of the move |
| 7306 test_a_failed_hint_outlives_the_job_that_raised_it (F) | ingest | | (c) | not filesystem: out of the move |
| 7331 test_staging_is_available_only_while_its_directory_exists (F) | ingest | Ingest staging directory, not the write staging files | (c) | not filesystem: out of the move |
| 7349 test_an_ingest_waits_out_a_missing_staging_directory | ingest | | (c) | not filesystem: out of the move |
| 7385 test_a_discarded_payload_leaves_at_once_and_is_deleted_later (F) | ingest | | (c) | not filesystem: out of the move |
| 7411 test_books_are_catalogued_from_their_files_and_served_as_content | books | | (c) | not filesystem: out of the move |
| 7663 test_open_library_enriches_a_book_and_the_probe_alone_catalogues_it (F) | books | | (c) | not filesystem: out of the move |
| 7787 test_mobi_books_in_title_author_folders_are_read_and_old_matches_replaced | books | | (c) | not filesystem: out of the move |
| 7926 test_books_are_converted_through_the_catalogue_api | books | | (c) | not filesystem: out of the move |
| 8034 test_ingest_files_a_book_under_its_first_author | books | | (c) | not filesystem: out of the move |
| 8229 test_a_torznab_answer_lists_its_items_in_provider_order (F) | search | | (c) | not filesystem: out of the move |
| 8262 test_torznab_entities_and_cdata_in_a_title_are_decoded (F) | search | | (c) | not filesystem: out of the move |
| 8286 test_an_escaped_entity_in_a_torznab_title_is_decoded_once (F) | search | | (c) | not filesystem: out of the move |
| 8307 test_torznab_attributes_give_size_seeders_and_peers (F) | search | | (c) | not filesystem: out of the move |
| 8350 test_a_torznab_download_link_is_kept_only_on_the_providers_own_origin (F) | search | | (c) | not filesystem: out of the move |
| 8398 test_a_torznab_request_carries_the_query_the_limit_and_the_key_from_its_file (F) | search | | (c) | not filesystem: out of the move |
| 8439 test_a_torznab_item_naming_only_its_info_hash_gets_a_magnet (F) | search | | (c) | not filesystem: out of the move |
| 8467 test_a_torznab_key_file_that_cannot_be_read_refuses_the_provider (F) | search | | (c) | not filesystem: out of the move |
| 8496 test_a_torznab_failure_status_or_html_page_is_the_providers_error (F) | search | | (c) | not filesystem: out of the move |
| 8519 test_a_torznab_error_document_is_the_providers_error (F) | search | | (c) | not filesystem: out of the move |
| 8534 test_a_truncated_or_foreign_torznab_answer_keeps_whole_items_and_never_crashes (F) | search | | (c) | not filesystem: out of the move |
| 8561 test_a_search_asks_every_enabled_provider_and_keeps_their_order_and_failures | search | | (c) | not filesystem: out of the move |
| 8621 test_a_provider_that_refuses_the_connection_or_sends_nothing_is_a_provider_error | search | | (c) | not filesystem: out of the move |
| 8656 test_search_references_are_bounded_and_unknown_ones_resolve_to_nothing | search | | (c) | not filesystem: out of the move |
| 8693 test_the_search_route_hides_download_links_and_an_add_takes_a_result_by_reference | search | | (c) | not filesystem: out of the move |

Counts: 2 hydration (direct), 3 ingest cases that depend on filesystem answers, 69 not filesystem. Every (c) case that builds a CatalogueNode, TestCluster or TestService needs that fixture rebuilt on libath before it can serve as the gate (design section 5); the cases themselves need not change. That fixture swap is inferred, not checked case by case.

### Leans on

| Component | Used for | Lands / Ath equivalent |
|---|---|---|
| dagda::Context: objects().read, objects().hydrate, tickets().wait, locally_available, hydration_available | Extent reads and writes, durability, hydration (filesystem.cpp:108-162, 412-467; hydration.cpp:608-733) | Dagda, beneath Ath's data layer (b). |
| dagda::ledger::ReferenceCounts | Census of live extents and nodes (filesystem.cpp:2443-2522) | Dagda; Ath as reachability provider (4.10). |
| dagda::ledger::object_trie (include, filesystem.hpp) | Unverified use | Dagda. |
| metadata/metadata_manager, metadata_server, namespace_control_store: mutate_delta, diff_namespace_trees, retire_objects, tombstones_of, record_entry_change, metadata_conflict_extent_roots, namespace_entry_spine_nodes, legacy_file_id | The namespace tree, journal unit, tombstones, conflicts (filesystem.cpp:1636-1938, 2078-2126, 2331-2394, 2443-2561) | (a), the merged engine's tree and journal; covered by the metadata section. |
| LocalState: replica(), state_path | Local snapshot (2396-2416); staging path (616-647) | (a) snapshot; (b) state directory. |
| MetadataView, MetadataServer | Reading published namespace state | (a). |
| cluster/membership | Constructor dependency; use in the code read unverified | Dannan membership via Ath. |
| cluster/data_work (DataWorkContext), FrameType | Work class and pacing of reads and puts | (b): Ath's pacing port; the frame choice stays with the caller. |
| RetainedMemoryLedger | Write buffer admission (filesystem.cpp:246-296) | (b), the delegation buffer's memory port. |
| write_behind.hpp (WriteBehind) | Staging temp writes (611-614) | (b), spool. |
| contract/retention_class, RetentionClock | Tombstone retention (filesystem.hpp:69-85) | (a)/(b) collection; unverified which. |
| contract/thread_safety | Lock annotations | Ath's own equivalent. |
| Config (fuse.commit_workers), HydrationConfig | Pool sizes, hydration knobs | Ath config for (b); HydrationConfig's provider knobs stay (c). |
| CatalogueManager (snapshot_view) | Next-item hints (hydration.cpp:395-462) | (c). |
| PlaybackTracker | Read sessions and progress (filesystem.cpp:83-202, 2223-2240) | (c) behind a libath read-observer hook. |
| supervised.hpp, diagnostics.hpp (ThreadCpuReporter) | Hydrator thread supervision and CPU reporting | Ath's own thread supervision; unverified. |
| CoreFoundation | NFD/NFC names on macOS (macos_unicode.cpp:14-48) | (b) FUSE layer on macOS. |

Open questions for Ath:
1. Inode numbers and hard links: Macha is path-keyed with provenance.file_id and a path-derived legacy_file_id fallback (filesystem.cpp:1636-1786). Does the merged engine take file_id as its stable inode?
2. Does Ath own a hydrator (HydrationScheduler, CacheHydrator, the provider interface) in (b), or does that stay in Macha over Dagda directly?
3. The shape of the hooks: read observer (playback), tree-diff feed (media index, hint queue), and liveness contribution to collection (catalogue roots).
4. macOS name folding: does Ath keep canonical-equivalent matching with EEXIST on ambiguity (filesystem.cpp:1500-1551)?
5. How the FrameType/work-class port is exposed to libath callers.
6. Must readdir carry extents, or does Macha read them through a hook?

## Namespace and metadata

Read from the worktree this branch (`docs/ath-map`, off `main`). Line numbers are that tree's. Landing places: (a) Ath's merged engine (design 4.11); (b) Ath's shared layers: data (pieces and extents), journal and spool, mount lifecycle (4.9, 4.12); (c) stays in Macha behind a libath hook. "Split" means one file or one type holds parts that land in different places.

The central finding: `MetadataSnapshot` (src/metadata/metadata.hpp:156-208) and its codecs (SM14..SM19, DLT5..DLT11) carry three concerns in one record: the namespace (a), Macha's catalogue and torrent state (c), and cluster policy and telemetry (fits none of a, b, c). Ath's head record must carry only the first, plus an opaque hook slot for the catalogue root (4.11 names the catalogue root as carried in the commit).

### Files

| File | What it does | Lands | Notes |
|---|---|---|---|
| src/metadata/namespace_tree.hpp (382) | `NamespaceTreeLimits` (:38), `NamespaceNodeStore` interface (:55: put, get, written), tree API declarations | (a) | `NamespaceNodeStore` is already a port; Ath keeps the shape, backed by the Dagda domain's object store. |
| namespace_tree.cpp :18-23 | Node magics MNL1, MNB1, MNX1, MNY1; `ExtentForm` none/inlined/external | (a) node format; extent forms (b) | Format replaced at cutover (see Stored formats). |
| namespace_tree.cpp :27-46 `boundary_hash`, `is_boundary` | Content-defined chunk boundaries: SHA-256 over a domain string ("macha/namespace-tree/branch/v1", "extent-branch/v1", "extent/v1", "entry/v1"), level, key | (a) | Domain strings name Macha; Ath picks its own, so roots change at migration. Hash through dannan::crypto (4.13). |
| namespace_tree.cpp :49-60 `encode_extent`, `decode_extent` | 49-byte extent: offset, length, hole flag, 32-byte object id | (b) data layer | The extent is the data layer's type; the leaf embeds it. |
| namespace_tree.cpp :84-226 `put_spine_node`, `build_spine_level`, `next_spine_level`, `build_spine`, `build_extent_sequence`, `read_extent_sequence` | Generic spine (B-tree-like branch levels) and the per-file extent sequence (MNX1/MNY1) | split: spine (a), extent sequence (b) | The extent spine is a file's piece map; in Ath it belongs to the data layer, referenced from the leaf by root id. |
| namespace_tree.cpp :230-330 `skip_leaf_entry_stat`, `encode_leaf_entry`, `decode_leaf_entry_when`, `decode_leaf_entry` | Leaf entry codec: path, type (0x80 provenance flag), mode, uid, gid, size, ctime, mtime, version, provenance, extent form | (a) | POSIX stat fields plus Macha's provenance; no media fields. |
| namespace_tree.cpp :336-357 `MemoryNamespaceNodeStore` | In-memory node store | (a) test fake | Becomes the fake behind the node-store port. |
| namespace_tree.cpp :362-446 `ends_a_leaf`, `chunk_leaves`, `empty_leaf`, `build_namespace_tree` | Full build from an entry map | (a) | |
| namespace_tree.cpp :449-672, :1077-1340 walks and reads (`walk_subtree*`, `namespace_entries` paged with Cursor and Budget, `namespace_entry`, `namespace_contains`, `namespace_differs`, `for_each_namespace_*`, `scan_namespace`, `first_namespace_path_under`, `namespace_tree_lookup`) | Lookups, listings, prefix scans, paged reads | (a) | `namespace_entries` takes Macha's `Cursor`/`Budget` (work-context pacing); Ath needs its own pacing type (unverified which). |
| namespace_tree.cpp :675-1075 `read_spine_node`, `expand_spine_item`, `read_leaf_records`, `chunk_records`, `expand_spine_to`, `splice_spine_level`, `update_namespace_tree`, `apply_delta_to_namespace_tree`, `namespace_tree_children` | Incremental update: rewrite only the path to the root | (a) | `apply_delta_to_namespace_tree` reads `MetadataDelta`, so it inherits the delta split. |
| namespace_tree.cpp :1341-1425, :2016 `walk_stats`, `walk_extent_stats`, `namespace_tree_stats` | Size and shape statistics | (a) | |
| namespace_tree.cpp :1426-1546 `NamespaceWorkingSet`, `detach_namespace`, `attach_namespace` | Mutable view over tree plus pending delta for one mutation | (a) | |
| namespace_tree.cpp :1548-1711 `read_shape`, `collect_extent_spine`, `collect_all`, `collect_changed`, `collect_namespace_tree_nodes`, `collect_namespace_tree_changes` | Node sets for replication claims and GC reachability | (a) feeding 4.10 reachability provider | |
| namespace_tree.cpp :1713-1932 `DiffStream`, `decode_leaf_record`, `diff_namespace_trees`, `AddressOnlyNodeStore`, `namespace_entry_spine_nodes`, `diff_namespace_tree_nodes` | Two-tree diff reading only differing leaves | (a) | |
| namespace_tree.cpp :1934-2014 `merge_tree_backed_heads`, `tree_merge_delta` | Tree merge: diff the two trees, materialise only differing paths, standing conflict keys and their parents, call `merge_metadata_heads_over`, emit changes against the lower-hash (primary) head | (a) | Core of 4.11 deterministic merge. |
| src/metadata/metadata.hpp (780) | All metadata types | split | `EntryType`, `FsEntry`, `ExtentRef`, `MetadataDot`, `EntryProvenance`, `MetadataConflict` (namespace kind), `GarbageRef`, `TombstoneBatch`, `MetadataRecord`, `MetadataAcceptance`, `MetadataHistoryEntry`, `MetadataReplica` (:520-775): (a). `ExtentRef`: (b). `MetadataConflictKind::catalogue_root`, `catalogue_root`, `catalogue_dot`, `torrent_requests`, `metadata_catalogue_root_set`: (c). `PersistedNodeStatus`, `node_status`, `identity_resets`, `metadata_voters`, `metadata_participants`, `metadata_write_replicas_required`, `metadata_branch_floor`, `data_replication`, `retention_baseline_complete`: fit none (cluster membership and policy; Dannan or Macha config). `extent_size`: (b) per-filesystem parameter. |
| metadata.cpp :24-40 | Magics and journal kinds (see Stored formats) | (a) | |
| metadata.cpp :48-150 `legacy_file_id`, provenance codec, `encode_clock`/`decode_clock`, `apply_entry_append`, `stamp_entry_provenance` | Dots, clocks, provenance stamping | (a) | `legacy_file_id` and the legacy clock serve pre-provenance entries; the migration can stamp them once and drop the legacy path (Ath has no permanent reader of old data). |
| metadata.cpp :152-450 snapshot sizing, entry, conflict, node_status, identity_reset codecs, `metadata_delta_version` | Sub-codecs of the head record | split | entry and conflict (a); node_status and identity_reset: none (cluster). |
| metadata.cpp :459-530 `writefile`, `truncate_durable`, `quarantine_journal_tail`, `sync_directory`, `quarantine_metadata_file` | Durable file helpers and quarantine | (b) journal and spool | Over `durable_replace_file`. |
| metadata.cpp :533-725 `record_entry_change`, tombstone batch codec, `retire_objects`, `tombstones_of`, `tombstone_count`, garbage canonical helpers, `same_content`, `conflict_installed_*`, `later_entry`, `prune_superseded_conflicts` | Garbage and tombstones; conflict supersession | split: tombstones to the 4.10 reachability provider; conflict helpers (a) | |
| metadata.cpp :728-750 torrent_requests codec | Torrent requests carried in the head | (c) | Media concern inside the namespace record. |
| metadata.cpp :751-1000 `encode_snapshot_v14`, `decode_snapshot_v14`, `decode_snapshot` | Head record codec SM14/16/17/19, genesis | split | Ath writes a new head codec with only (a) fields plus a hook slot. |
| metadata.cpp :1001-1735 `encode_metadata_delta`, `decode_metadata_delta`, `metadata_delta`, `apply_metadata_delta_in_place`, `apply_metadata_delta` | DLT5..DLT11 deltas | split | Same split as the snapshot (catalogue, torrent and node_status fields go). |
| metadata.cpp :1735-1945 `metadata_hash`, record, acceptance and history codecs, `genesis_metadata`, `valid_metadata_record`, `metadata_record_parents`, `metadata_conflict_id` | Commit identity and certificate | (a) | Acceptance lists 16-byte replica ids; becomes Dannan NodeId. Hash through dannan::crypto. |
| metadata.cpp :1949-4200 `MetadataReplica` | Local replica: author chain, history log, heads, set aside, materialization cache, ancestry, reanchor, import, store and accept commits, compaction, checkpoint | (a), storage over (b) | Files are AES-GCM sealed with a 32-byte key; Ath seals through dannan::crypto ports (4.13). |
| metadata.cpp :4236-4300 `metadata_conflict_extent_roots`, `metadata_catalogue_root_set`, `metadata_namespace_signature` | GC roots of conflicts; catalogue root set | split: extent roots (a) to reachability; catalogue (c) | |
| metadata.cpp :4302-4345 `normalize_path`, `parent_path`, `base_name`, `wall_time_ns` | Path helpers, wall clock | (a); clock to a port | `wall_time_ns` is a direct clock read; Ath injects a clock. |
| src/metadata/metadata_merge.cpp (374) `merge_metadata_heads_over` :69-360, `merge_metadata_heads` :362 | Pure two-head merge | split | :74-256 entries, renames, parents: (a). :90-116 cluster values (max, union): none. :258-303 catalogue root by dot with `catalogue_root` conflict: (c) behind a hook ("merge this opaque value by its dot"). :311-332 garbage and tombstone union: (a) for 4.10. :334-352 node_status and identity_resets: none. :354 torrent_requests: (c). |
| src/metadata/metadata_manager.cpp (2013) / .hpp (365) | Commit path and convergence | split | `mutate_delta` :1623-1881 (a): local commit, dot, provenance stamping, tree update, tombstone batches, conflict pruning, publication claims, `accept_locally`. `read_group` :1042-1306 (a): import accepted heads, fold two at a time via `merge_tree_backed_heads`, set aside a head that cannot merge. `owe`/`replication_loop` :88-164 (a) over Dannan transport. `publish_commit`, `store_commit_on`, `accept_commit_on`, `discover_accepted_heads`, `replicate_accepted_head`, `import_history_from_peer`, `push_history_to_peer`, `repair_unreconstructable_heads` :387-953 (a) over Dannan RPC. `repair_once` :1941 (a). `resolve_conflict` :1883 (a) for namespace kind, (c) for catalogue kind; it is reached from the HTTP API (c). `cache_record` :278-342 in-memory decoded cache and namespace revision witness (a); it also applies identity resets (:282, cluster). `maybe_reconfigure`, `discover_or_form`, `recover_from_committed_checkpoints` :1308-1457: policy and genesis, fit none (Ath genesis is per filesystem). `common_ancestor_catalogue_root` :1931 (c). `metadata_availability_name`, `cluster_status`, `publish_replica_state` :175-258: telemetry, (c) or athd status. |
| src/metadata/metadata_seed.cpp (81) / .hpp (37) | `MetadataSeed`: last committed record sealed in `metadata.seed` | (a) | Recovery hint, not authority (test at storage_metadata :1619). AAD binds `dagda::domain::domain_v1`. |
| src/metadata/metadata_server.cpp (195) / .hpp (62) | RPC routes: get_metadata, get_committed_metadata, get_metadata_identity, get/has/put history entry, get history record, get heads, put commit, accept commit (`bind_routes` :108-193); `accept_commit` :83 | (a) over Dannan RPC | Message types and frames are Macha's protocol; Ath defines its own over dannan::listen. |
| src/metadata/namespace_control_store.cpp (57) / .hpp (86) | `ControlNamespaceNodeStore` (read, commit, replay modes) over `dagda::Context::control()`; `LocalNamespaceNodeStore` over `dagda::store::LocalStore` | (a) adapter | The real adapter of the node-store port; in Ath it targets the per-filesystem Dagda domain. Commit mode writes locally only, peers fetch through `ensure_local` (:39). |
| src/write_behind.cpp (38) / .hpp (37) | `WriteBehind`: start writeback every 8 MiB window, wait for the previous one, so bulk writers do not stall a small metadata fsync; `start_writeback` | (b) spool | Not metadata; it protects metadata commits from bulk-write fsync stalls. Users: filesystem.hpp:311, media_segments.cpp:39 (the latter stays in Macha). |
| src/durable_file.cpp (113) / .hpp (31) | `durable_replace_file` (temp, fsync, rename, fsync dir), `durable_create_directories`, `durable_sync_directory` | (b) journal and spool | Dannan already has `dannan::identity::durable_replace_file` (used by metadata_seed.cpp:48); Ath should use one, not both. |
| src/torrent/torrent_extent_journal.cpp (138) / .hpp (62) | `.macha-extents` text journal of extents published by the torrent backend; ingest adopts them as a file's manifest instead of copying (ingest.cpp:2432-2445) | (c) torrent-only | Not filesystem code: written by torrent_disk_io.cpp, read by acquisition/ingest.cpp. It produces `ExtentRef` lists, so it is a client of (b), nothing more. |

### Behaviours

- Commit on the committing node alone: `mutate_delta` (metadata_manager.cpp:1623) extends the local head (or the head carrying this node's own last mutation when several are held, :1656), writes tree nodes locally (`ControlNamespaceNodeStore::for_commit`, namespace_control_store.cpp:28-33), accepts locally (`accept_locally` :166) and owes the peers (`owe` :88). Lands (a), with the write acknowledged from local spool and journal per 4.11.
- Merge semantics: deterministic and pure; the lower head hash is the primary parent (metadata_manager.cpp:1207, metadata_merge.cpp:81); a merge reads the two heads only and no common ancestor; it mints no dots, but claims what it introduces with a reserved dot (metadata_manager.cpp:1247-1264); clocks join by max (metadata_merge.cpp:104-116); an entry seen by the other head yields to it, else a concurrent change (`settle` :146); renames are matched by `file_id` identity (:194-226); a directory removed while a child was added comes back (:228-256). Lands (a).
- Conflict handling: concurrent different content installs `later_entry` and records a `namespace_entry` conflict keeping the other alternative (:120-137, :159-161); a file that clashes with a directory having children gives way and is kept as the alternative (:247-248); conflict ids are independent of heads so one pair is one conflict (:126-131); conflicts are superseded when their subject is rewritten (`prune_superseded_conflicts`, metadata.cpp:691; manager :1783-1792); decided through `resolve_conflict` (manager :1883), which bumps version and ctime so a head that has not seen the decision does not bring the conflict back (:1903-1909). Lands (a); the catalogue-root conflict kind (merge :258-303) lands (c) as a hook; the HTTP route stays in Macha (c).
- Case sensitivity: case-sensitive, final. Paths compare as bytes: `normalize_path` (metadata.cpp:4302) and the tree key order use the raw string; no folding found in namespace_tree.cpp or metadata_merge.cpp. Lands (a) unchanged. Import-destination folding is ingest's, (c).
- Absent-node behaviour: a commit asks no peer (namespace_control_store.cpp:24-27); peers are offered the newest head when present (`replication_loop` :106-164), a node known only through gossip does not hold convergence back (`repair_once` :1975-1985); a head that cannot be merged now (missing tree node or history) is set aside, not waited on (manager :1175-1178, :1299-1304); set-aside heads expire after `maintenance.garbage_grace_ms` (`expire_set_aside`, metadata.cpp:3053); an unacceptable head is retried after a 30 s cool-down (manager :1101-1105). Lands (a).
- History truncation: `compact_history_if_safe` at 256 records or 64 MiB (metadata.hpp), `compact` at 128 records or 8 MiB (metadata.cpp:4134), not while two heads are held (rpc_cluster test :3552). Lands (a).
- GC: tombstones are written as immutable content-addressed batches beside the tree nodes and named by the head (manager :1757-1777; codec metadata.cpp:565); merged by set union (merge :326-332); garbage refs unioned with the later retirement (merge :311-325); conflict alternatives are GC roots (`metadata_conflict_extent_roots`, metadata.cpp:4236); tree node sets for claims come from `collect_namespace_tree_changes` (namespace_tree.cpp:1702). Lands (a) as the reachability provider of the filesystem's Dagda domain (4.10); the retention claims (`publication_retention_`) become `Context::Claims::retain`.
- Cluster values in the head: data_replication, extent_size, write floor take the greater; participants union (merge :90-103); a mutation may not change them (manager :1697-1702). Fits none: per-filesystem parameters (extent_size) go to (b); membership and write floors belong to Dannan or athd configuration. Open question below.
- Node status and identity resets ride the namespace record and are joined monotonically (merge :334-352; applied in `cache_record` :282). Fits none: cluster telemetry and management tombstones; Dannan membership or Macha.
- Torrent requests ride the head and join without conflict (merge :354). Lands (c): Macha keeps them in its own catalogue state.
- Change witness: `namespace_differs` (namespace_tree.cpp:624) drives `decoded_namespace_revision_` (manager :307-315) that FUSE and the catalogue wake on. Lands (a) as an event; the catalogue's subscription is (c).

### Stored formats

All integers are written through Macha's codec `Writer` (little-endian per codec.hpp, unverified here). "Migrate" means the cutover rewrites it once into Ath's format; "drain" means the old node empties it before stopping so nothing needs reading; "drop" means it can be discarded and rebuilt.

| Format | Where written | Magic / version | Cutover |
|---|---|---|---|
| Namespace leaf node | `chunk_leaves`, namespace_tree.cpp:372 (entries by `encode_leaf_entry` :243) | "MNL1" (:18) | Migrate: walk each head's tree once, re-emit in Ath's leaf format (new boundary domains change every node id). |
| Namespace branch node | `put_spine_node` :84 via `build_spine_level` :105 | "MNB1" (:19) | Migrate (rebuilt from the leaves). |
| Extent leaf (external extent sequence) | `build_extent_sequence` :167 | "MNX1" (:20) | Migrate into the data layer's piece map; the 49-byte extent (`encode_extent` :49) carries object ids that stay valid if Dagda data objects are kept (unverified that Ath keeps object ids). |
| Extent branch | `put_spine_node` with extent levels | "MNY1" (:21) | Migrate (rebuilt). |
| Head record payload (snapshot) | `encode_snapshot_v14`, metadata.cpp:751-838 | "DHTMETB4" SM14, "DHTMETB6" SM16 (torrent requests), "DHTMETB7" SM17 (legacy clock), "DHTMETB9" SM19 (tombstone batches); genesis "DHTMGEN1" | Migrate once per accepted head: split into Ath head (namespace root, clocks, conflicts, tombstone batches, merge parents) and Macha's own store (catalogue root and dot, torrent requests); node_status and identity_resets go to wherever the open question settles. Prefer to settle to one head first (a merge) so one head migrates. |
| Head record envelope | `encode_metadata_record`, metadata.cpp:1743 | none (u64 generation, 32-byte previous, 32-byte hash, bytes payload); hash = SHA-256 over generation, previous, payload (:1735) | Migrate: hashes change with the payload, so the migrated head is a new genesis-like root that names the old head hash once, for audit only (suggestion). |
| Delta | `encode_metadata_delta`, metadata.cpp:1001 | "DHTMDLT" + version byte; DLT10 'A', DLT11 'B' (:410); DLT5..DLT9 earlier | Do not migrate deltas: compact the history to one full root first (`compact_history_if_safe`), then migrate that root. No reader of DLT survives. |
| History log `history.log` | `encode_history_frame` :2438, `append_history_frame`/`write_history_frame` :2456-2503 | file magic "DHTMHST1"; frame u32 len, 12-byte nonce, 16-byte tag, AES-GCM ciphertext with the magic as AAD; plaintext entry codec :1860 (u8 body full=1/delta=2, gen, previous, hash, previous_known, up to 64 merge parents, payload) | Drain to one full record by compaction, then migrate that record. |
| Heads `heads.meta` | `persist_heads_locked`, metadata.cpp:2822 | "DHTMACC1" + nonce + tag + sealed acceptance set (each: gen, hash, u32 required, 16-byte replica ids) | Migrate: the accepted head set and certificates (4.11 "heads"). Certificates name Macha node ids; migrate only if Ath keeps node ids, else re-certify on the migrating node (open question). |
| Author `author.meta` | `persist_author` :2179 (rotate :2196) | "DHTMAUT1" as AAD, AES-GCM sealed: 16-byte author id, u64 reserved, u64 accepted, u32 count + past ids (up to 64) | Migrate: sequences must never regress (test :1829). Alternatively start a fresh author per node at cutover (a new author is always safe, test :1889). Drop then start fresh is simplest. |
| `author-chain-broken` marker | MetadataReplica (metadata.hpp file list) | empty marker | Drop (fresh author at cutover). |
| Checkpoint `checkpoint.meta` | `persist_checkpoint` :4203 | "DHTMDB01" + nonce + tag + sealed record | Drop: rebuilt from the migrated head. |
| Journal `journal.log` | No frame writer found; read by `load_journal` :2255-2436 (MJ "DHTMJNL1" AAD, kinds PREPARE_FULL 1, PREPARE_DELTA 2, SEED_FULL 3, COMMIT 4); emptied by `reset_checkpoint_journal_locked` :4124 and `compact` :4155 | "DHTMJNL1" | Drain: appears to be read-only legacy (unverified that nothing else appends). Compact before cutover leaves it empty. |
| Set aside `set-aside.meta` | `persist_set_aside` :3025 | none, unsealed: u32 count (up to 4096), then 32-byte hash + u64 since_ms each | Drop: a lost time only restarts the wait (:3019). Better: merge or expire every set-aside head before cutover. |
| `recovery.required` marker | `recover_from_seed` :2043 | empty marker | Drain: must be absent at cutover (recover first). |
| Quarantined tails `*.corrupt.<ns>` | `quarantine_journal_tail` :485, `quarantine_metadata_file` :511 | copies of damaged bytes | Drop (forensics only). |
| Seed `metadata.seed` | `MetadataSeed::remember`, metadata_seed.cpp:35-54 | "MACHSED1" + nonce + tag + sealed record; AAD = magic + `dagda::domain::domain_v1` | Drop: a recovery hint, not authority; Ath writes its own after the first commit. |
| Tombstone batch object | `encode_tombstone_batch`, metadata.cpp:565 (written by `mutate_delta` :1765) | "MTOMB001": i64 retired_at_ns, u32 count, sorted 32-byte ids | Migrate: retirements still pending must survive, or the drain runs the collector to completion first (then drop). |
| Garbage refs (inline in the head) | `encode_snapshot_v14` garbage field | part of SM14..SM19 | Migrate with the head, or drain by collecting first. |
| Torrent extent journal `.macha-extents` | `TorrentExtentJournal::append`, torrent_extent_journal.cpp:112-136 | text line "v1\t<id hex>\t<offset>\t<length>\t<file size>\t<path>\n" | Not Ath's: stays in Macha (c). A torrent's journal is final once its ingest is submitted (ingest.cpp:2428-2430). |
| Control objects in Dagda | `ControlNamespaceNodeStore::put`, namespace_control_store.cpp:13-34 | object id = `object_id(node)` | The container of the MN* nodes and tombstone batches; the Dagda store format itself is not this map's scope. |

Keys: every sealed file uses the replica's 32-byte key (`MetadataReplica` ctor :1949). Ath must read them once at migration with that key; no permanent reader.

### Tests

Covers: for the three namespace files and test_metadata_merge.cpp, from the case name and the API the file calls (basemind grep); for the rest, from the case name only (unverified, bodies not read case by case). "Fixture swap" names what replaces Macha's fixture; no case compiles unchanged against libath, since Ath is a rewrite in the stack dialect, so "yes" means the assertion carries over with only renamed calls.

| Case | Group | Covers | Lands | Runs against libath unchanged? |
|---|---|---|---|---|
| test_pages_visit_what_the_callback_walk_visits_on_every_shape | namespace_entries | paged walk equals callback walk | (a) | yes (renamed calls) |
| test_a_resumed_page_reads_only_its_own_path | namespace_entries | cursor resume cost | (a) | yes |
| test_a_cursor_between_paths_resumes_after_it | namespace_entries | cursor semantics | (a) | yes |
| test_cancellation_stops_before_an_entry | namespace_entries | budget cancellation | (a) | with a fixture swap (Macha Budget to Ath pacing type) |
| test_a_missing_node_or_store_throws | namespace_entries | missing node refused | (a) | yes |
| test_the_metadata_view_pages_a_live_namespace | namespace_entries | paging through MetadataManager view | (a) | with a fixture swap (service harness, ControlNamespaceNodeStore to Ath domain store) |
| test_a_node_that_is_not_a_tree_node_throws | namespace_entries | node magic check | (a) | yes |
| test_a_manager_without_a_store_pages_a_map_backed_view | namespace_entries | map-backed snapshot | (a) | no: map-backed snapshots are a pre-tree form Ath does not keep |
| test_every_write_records_where_it_came_from | namespace_service | provenance on every write | (a) | with a fixture swap (Macha service to athd harness) |
| test_the_inventory_and_the_media_index_follow_the_tree | namespace_service | inventory and media index follow commits | (c) | no: media index is Macha's; keep in Macha against the libath change event |
| test_tombstones_live_in_batches_in_a_tree_backed_head | namespace_service | tombstone batches | (a) | with a fixture swap (service harness) |
| test_a_stale_tombstone_in_a_batch_is_erased_once | namespace_service | batch GC | (a) | with a fixture swap (service harness, collector) |
| test_operations_waiting_on_a_commit_share_the_next_one | namespace_service | commit coalescing | (a) | with a fixture swap (service harness) |
| test_reconciling_two_tree_backed_branches_keeps_the_namespace | namespace_service | tree merge end to end | (a) | with a fixture swap (two-node harness) |
| test_a_namespace_tree_is_a_function_of_its_entries | namespace_service | deterministic root | (a) | yes |
| test_a_namespace_change_is_visible_as_a_change | namespace_service | change witness | (a) | with a fixture swap (service harness) |
| test_a_tree_backed_delta_reconstructs_its_record | namespace_service | delta replay | (a) | no: pins DLT deltas; rewrite for Ath's delta |
| test_a_catalogue_change_on_a_tree_leaves_the_tree_alone | namespace_service | catalogue root change does not touch the tree | (c) | no: moves to Macha as a hook test |
| test_the_control_collector_keeps_an_unclaimed_namespace (HEAVY) | namespace_service | control GC keeps live tree | (a) with 4.10 | with a fixture swap (Dagda collector and reachability provider) |
| test_a_merge_claims_what_it_introduces | namespace_service | merge retention claims | (a) | with a fixture swap (Context::Claims::retain) |
| test_the_tree_round_trips_every_namespace_it_is_given | namespace_tree | build and read round trip | (a) | yes |
| test_the_tree_carries_each_entrys_provenance | namespace_tree | provenance in leaves | (a) | yes |
| test_the_root_is_a_function_of_the_entry_set_and_nothing_else | namespace_tree | determinism | (a) | yes |
| test_changing_one_file_rewrites_a_path_to_the_root_and_not_the_library | namespace_tree | incremental cost | (a) | yes |
| test_appending_an_extent_does_not_rewrite_the_extent_list | namespace_tree | extent spine append | (b) | yes (data layer extent map) |
| test_a_lookup_reads_a_path_to_the_root_rather_than_the_namespace | namespace_tree | lookup cost | (a) | yes |
| test_a_leaf_stays_small_however_many_extents_a_file_has | namespace_tree | external extent form | split (a)/(b) | yes |
| test_a_corrupt_node_is_refused_rather_than_trusted | namespace_tree | corruption refused | (a) | no: corrupts MN* bytes at fixed offsets; rewrite for Ath's node format |
| test_a_stat_only_lookup_fetches_no_extent_nodes | namespace_tree | stat cost | (a) | yes |
| test_an_sm14_record_points_at_the_namespace_instead_of_carrying_it | namespace_tree | SM14 record shape | (a) | no: pins SM14; becomes a migration-reader test |
| test_the_record_stops_growing_with_the_library | namespace_tree | head size bounded | (a) | yes (assertion carries over) |
| test_a_snapshot_never_carries_its_namespace_in_two_places | namespace_tree | map versus root exclusivity | (a) | no: map form gone in Ath |
| test_a_stat_against_a_decoded_record_never_materialises_the_namespace | namespace_tree | lazy decode | (a) | yes |
| test_a_damaged_record_is_refused_rather_than_trusted | namespace_tree | record corruption | (a) | no: pins SM bytes |
| test_a_snapshot_handed_to_a_reader_names_its_namespace_once | namespace_tree | reader contract | (a) | no: map form gone |
| test_a_reader_sees_the_same_namespace_in_either_form | namespace_tree | map and tree equivalence | (a) | no: map form gone; keep as migration test |
| test_a_detached_namespace_without_a_store_refuses_rather_than_reporting_empty | namespace_tree | detach safety | (a) | yes |
| test_an_incremental_update_produces_the_tree_a_rebuild_would | namespace_tree | update equals build | (a) | yes |
| test_a_write_rewrites_a_path_rather_than_the_library | namespace_tree | write cost | (a) | yes |
| test_a_delta_applied_to_the_tree_lands_where_the_map_lands | namespace_tree | delta to tree equals map | (a) | no: map form gone |
| test_history_replay_applies_a_delta_to_the_tree_not_the_map | namespace_tree | replay path | (a) | with a fixture swap (Ath delta type) |
| test_a_stat_only_read_costs_no_extents_in_either_form | namespace_tree | stat cost both forms | (a) | no: map form gone; tree half carries over |
| test_a_prefix_scan_descends_rather_than_walking_the_library | namespace_tree | prefix scan cost | (a) | yes |
| test_a_listing_reads_the_directory_not_its_descendants | namespace_tree | readdir cost | (a) | yes |
| test_a_scan_seeks_and_stops_where_it_is_told | namespace_tree | scan bounds | (a) | yes |
| test_an_update_reaches_the_root_a_full_build_reaches | namespace_tree | update equals build | (a) | yes |
| test_an_update_reads_the_path_it_changes_not_the_tree | namespace_tree | update read cost | (a) | yes |
| test_every_tree_node_is_reachable_for_the_collector | namespace_tree | node sets for GC | (a) with 4.10 | yes |
| test_a_commit_claims_the_nodes_it_introduced_and_prunes_the_rest | namespace_tree | changed node sets | (a) with 4.10 | with a fixture swap (Claims::retain) |
| test_a_diff_is_the_paths_that_differ_and_reads_only_their_leaves | namespace_tree | diff | (a) | yes |
| test_distant_changes_read_no_leaf_between_them | namespace_tree | diff cost | (a) | yes |
| test_a_tree_merge_is_the_merge_of_the_materialised_heads | namespace_tree | tree merge equals map merge | (a) | with a fixture swap (Ath head type; reference merge over entry maps stays as the oracle) |
| test_baseline_reconcile_materialised_against_tree (HEAVY) | baseline | merge baseline at scale | (a) | with a fixture swap (same as above) |
| test_a_file_one_head_never_saw_is_kept | metadata_merge | add on one side | (a) | yes |
| test_a_file_one_head_removed_stays_removed | metadata_merge | removal | (a) | yes |
| test_an_edit_survives_a_concurrent_removal | metadata_merge | edit versus remove | (a) | yes |
| test_the_newer_of_two_values_wins_without_a_conflict | metadata_merge | causal order | (a) | yes |
| test_concurrent_edits_install_the_later_and_keep_both | metadata_merge | conflict record | (a) | yes |
| test_the_same_content_written_twice_is_no_conflict | metadata_merge | same content | (a) | yes |
| test_a_rename_meets_a_concurrent_edit_of_the_same_file | metadata_merge | rename by identity | (a) | yes |
| test_a_rename_onto_an_existing_file_replaces_it | metadata_merge | rename replace | (a) | yes |
| test_deciding_for_the_other_file_is_kept | metadata_merge | decision persists | (a) | yes |
| test_two_renames_of_one_file_keep_one_name | metadata_merge | double rename | (a) | yes |
| test_the_same_rename_on_both_heads_is_one_file_and_no_conflict | metadata_merge | same rename | (a) | yes |
| test_a_removed_directory_returns_for_a_file_added_under_it | metadata_merge | parent restore | (a) | yes |
| test_a_directory_with_entries_wins_a_clash_with_a_file | metadata_merge | type clash | (a) | yes |
| test_entries_from_before_provenance_merge_by_the_legacy_clock | metadata_merge | legacy clock | (a) | no: Ath has no pre-provenance entries if migration stamps them; becomes a migration test |
| test_a_returning_node_from_before_provenance_loses_nothing | metadata_merge | legacy returning node | (a) | no: same reason |
| test_a_decision_is_kept_against_a_head_that_has_not_seen_it | metadata_merge | decision versus stale head | (a) | yes |
| test_cluster_values_take_the_greater_and_both_heads_conflicts_stand | metadata_merge | cluster values and conflicts union | split | no for the cluster half (fits none); conflict half yes |
| test_three_heads_merge_to_the_same_namespace_in_any_order | metadata_merge | order independence | (a) | yes |
| test_the_catalogue_root_follows_its_dot | metadata_merge | catalogue root merge | (c) | no: becomes a hook test in Macha |
| test_metadata_record_payload_copy_is_shared | storage_metadata | record payload sharing | (a) | yes |
| test_metadata_hash_streaming_matches_canonical_encoding | storage_metadata | commit hash | (a) | with a fixture swap (dannan::crypto hash) |
| test_metadata_delta_in_place_preserves_namespace_storage | storage_metadata | in-place delta | (a) | no: pins DLT |
| test_metadata_branch_merge_history_roundtrip | storage_metadata | merge parents in history | (a) | with a fixture swap (Ath history codec) |
| test_metadata_commit_store_acceptance_heads_roundtrip | storage_metadata | store, accept, heads | (a) | with a fixture swap (replica on Ath journal) |
| test_accept_commit_refreshes_checkpoint_on_both_repair_and_ordinary_paths | storage_metadata | checkpoint refresh | (a) | with a fixture swap |
| test_merge_delta_primary_may_precede_merge_generation | storage_metadata | merge delta base | (a) | with a fixture swap |
| test_merge_delta_with_generation_gap_reconstructs_after_cache_eviction_and_reopen | storage_metadata | reconstruction | (a) | with a fixture swap |
| test_unreconstructable_accepted_head_is_kept_at_startup_and_reanchored_live | storage_metadata | reanchor | (a) | with a fixture swap |
| test_full_fallback_boundary_heals_when_parent_arrives | storage_metadata | history heal | (a) | with a fixture swap |
| test_compacted_direct_predecessor_cannot_resurface_as_head | storage_metadata | compaction safety | (a) | with a fixture swap |
| test_unreconstructable_accepted_head_is_rate_limited_not_hammered | storage_metadata | repair pacing | (a) | with a fixture swap (injected clock) |
| test_history_transfer_follows_only_materialization_dependencies | storage_metadata | history transfer | (a) | with a fixture swap |
| test_pristine_joiner_adopts_compacted_cluster_head | storage_metadata | joiner adoption | (a) | with a fixture swap |
| test_a_head_with_no_clock_is_nobodys_ancestor | storage_metadata | ancestry by clock | (a) | yes |
| test_a_head_from_before_truncation_is_recognised_by_its_clock | storage_metadata | ancestry after truncation | (a) | yes |
| test_returning_replica_adopts_a_head_whose_ancestry_a_peer_truncated | storage_metadata | returning node | (a) | with a fixture swap |
| test_a_checkpoint_write_holds_no_reader_of_the_replica | storage_metadata | lock scope | (a) | with a fixture swap |
| test_a_journal_compaction_holds_no_reader_of_the_replica | storage_metadata | lock scope | (a) | with a fixture swap |
| test_a_head_set_aside_for_the_horizon_is_dropped | storage_metadata | set-aside expiry | (a) | with a fixture swap (injected clock) |
| test_the_set_aside_time_of_a_head_no_longer_held_is_forgotten | storage_metadata | set-aside cleanup | (a) | with a fixture swap |
| test_metadata_recovery_cache_seed_is_not_accepted_authority | storage_metadata | seed not authority | (a) | with a fixture swap |
| test_metadata_journal_mid_frame_corruption_truncates_not_reseeds | storage_metadata | journal.log recovery | (a) | no: journal.log is drained, no Ath reader |
| test_metadata_conflict_alternatives_are_gc_roots | storage_metadata | conflict GC roots | (a) with 4.10 | yes |
| test_protocol20_checkpoint_without_acceptance_never_self_promotes | storage_metadata | checkpoint authority | (a) | with a fixture swap |
| test_an_author_sequence_never_regresses | storage_metadata | author sequence | (a) | with a fixture swap (Ath author file) |
| test_a_broken_author_chain_starts_a_new_author | storage_metadata | author chain | (a) | with a fixture swap |
| test_a_lost_author_record_starts_a_new_author | storage_metadata | author loss | (a) | with a fixture swap |
| test_protocol20_delta_preserves_governance_snapshot_encoding | storage_metadata | governance fields in deltas | none (cluster policy) | no: fields leave the head |
| test_metadata_delta_chain_reuses_bounded_materialized_head | storage_metadata | materialization cache | (a) | with a fixture swap |
| test_accepting_a_held_head_again_rebuilds_nothing | storage_metadata | idempotent accept | (a) | with a fixture swap |
| test_a_new_namespace_is_a_tree_from_its_first_commit | storage_metadata | genesis is a tree | (a) | yes |
| test_metadata_history_payloads_are_disk_backed_and_byte_bounded | storage_metadata | history memory bound | (a) | with a fixture swap |
| test_a_damaged_history_frame_loses_only_that_frame | storage_metadata | history.log damage | (a) | with a fixture swap (Ath history frame) |
| test_a_torn_history_tail_is_still_cut | storage_metadata | torn tail | (a) | with a fixture swap |
| test_a_failed_read_in_the_history_scan_is_not_nothing_later | storage_metadata | read error handling | (a) | with a fixture swap (file port fake) |
| test_cold_accepted_head_validation_caches_only_owned_results | storage_metadata | validation cache | (a) | with a fixture swap |
| test_metadata_materialization_cache_never_validates_corrupt_delta | storage_metadata | corrupt delta | (a) | no: pins DLT bytes |
| test_metadata_dlt7_presence_flags_round_trip | storage_metadata | DLT7 codec | (a) | no: pins DLT7 |
| test_metadata_dlt8_append_extents_delta | storage_metadata | DLT8 append | (a)/(b) | no: pins DLT8; append semantics carry over |
| test_metadata_merge_over_append_ordered_tombstones_is_a_delta | storage_metadata | merge over tombstones | (a) | with a fixture swap |
| test_metadata_superseded_conflicts_leave_the_snapshot | storage_metadata | conflict supersession | (a) | yes |
| test_metadata_merge_delta_preserves_standing_conflicts | storage_metadata | conflicts in merge delta | (a) | with a fixture swap |
| test_metadata_delta_child_of_merge_commit_reconstructs | storage_metadata | delta after merge | (a) | with a fixture swap |
| test_metadata_delta_tombstone_edits_are_linear | storage_metadata | tombstone delta cost | (a) | with a fixture swap |
| test_an_entrys_provenance_survives_snapshot_and_delta | storage_metadata | provenance codec | (a) | with a fixture swap (Ath codec) |
| test_a_written_entry_is_stamped_against_what_was_there | storage_metadata | provenance stamping | (a) | yes |
| test_the_legacy_clock_survives_snapshot_and_delta | storage_metadata | legacy clock codec | (a) | no: legacy clock retired by migration |
| test_the_metadata_seed_keeps_the_last_head_sealed | storage_metadata | seed file | (a) | with a fixture swap (dannan::crypto seal) |
| test_metadata_codec_and_replica (HEAVY) | storage_metadata | codec and replica broad | (a) | no: pins SM/DLT magics; split into Ath codec tests and a migration-reader test |
| test_metadata_identity_rpc | storage_metadata | identity RPC | (a) | with a fixture swap (Dannan RPC) |
| test_genesis_root_configuration | storage_metadata | genesis root mode | (a) | yes |
| test_metadata_delta_rejects_unrepresentable_garbage_reordering | storage_metadata | garbage order | (a) | with a fixture swap |
| test_local_metadata_store_falls_back_from_invalid_delta | storage_metadata | invalid delta fallback | (a) | with a fixture swap |
| test_decoded_extent_vectors_carry_no_allocator_slack | storage_metadata | memory | (b) | yes |
| test_torrent_requests_join_without_conflicts | storage_metadata | torrent requests merge | (c) | no: stays in Macha |
| test_tombstone_batches_ride_the_head_and_its_deltas | storage_metadata | tombstone batches codec | (a) | with a fixture swap |
| test_torrent_requests_ride_the_snapshot_and_its_deltas | storage_metadata | torrent requests codec | (c) | no: stays in Macha |
| test_a_delta_refuses_a_torrent_request_with_no_id | storage_metadata | torrent request validation | (c) | no: stays in Macha |
| test_metadata_delta_state_model | models | delta state model | (a) | with a fixture swap (Ath delta) |
| test_durable_replace_file_matrix | foundations | durable replace | (b) | with a fixture swap (file port fake) |
| test_durable_replace_file_syncs_each_directory_it_made_into_its_parent | foundations | directory sync | (b) | with a fixture swap |
| test_catalogue_control_objects_recover_on_metadata_replica | storage_v18 | catalogue control objects | (c) | no: stays in Macha |
| test_joiner_cannot_form_genesis | rpc_cluster | genesis fencing | none (cluster formation) | no: Ath genesis is per filesystem |
| test_bootstrap_joiner_requires_complete_checkpoint_survey | rpc_cluster | bootstrap survey | none | no: same |
| test_nodes_seeking_different_copy_counts_share_one_namespace | rpc_cluster | policy join | (a) | with a fixture swap (athd cluster harness) |
| test_two_node_mutual_bootstrap_metadata_write_floor | rpc_cluster | write floor | none | no: write floor leaves the head |
| test_service_metadata_repair_coalesces_real_generation_burst | rpc_cluster | repair coalescing | (a) | with a fixture swap (athd cluster harness) |
| test_failed_convergence_retries_once_per_burst_of_events | rpc_cluster | convergence retry | (a) | with a fixture swap |
| test_service_same_generation_sibling_notice_triggers_reconciliation | rpc_cluster | sibling heads | (a) | with a fixture swap |
| test_a_head_from_an_unknown_history_is_merged | rpc_cluster | foreign history merge | (a) | with a fixture swap |
| test_a_head_that_cannot_be_merged_is_set_aside | rpc_cluster | set aside | (a) | with a fixture swap |
| test_concurrent_reads_during_divergence_produce_one_reconciliation | rpc_cluster | one merge commit | (a) | with a fixture swap |
| test_lagging_third_replica_catches_up_linear_burst_in_bounded_runs | rpc_cluster | catch-up | (a) | with a fixture swap |
| test_a_file_touch_commits_while_a_holder_is_away (HEAVY) | rpc_cluster | absent node | (a) | with a fixture swap |
| test_commit_replicas_ordered_local_then_nearest | rpc_cluster | replica order | (a) | with a fixture swap (Dannan membership fake) |
| test_a_delete_is_reclaimed_while_a_node_is_away | rpc_cluster | GC with absent node | (a) with 4.10 | with a fixture swap |
| test_disjoint_metadata_pairs_branch_and_reconcile (HEAVY) | rpc_cluster | partition and merge | (a) | with a fixture swap |
| test_replication_policy_change_on_restart | rpc_cluster | policy change | none | no: policy leaves the head |
| test_replacement_node_recovers_namespace_and_replication (HEAVY) | rpc_cluster | replacement node | (a) | with a fixture swap |
| test_a_durable_trio_founds_commits_and_reads_through_every_node (HEAVY) | rpc_cluster | three-node basics | (a) | with a fixture swap |
| test_metadata_commits_with_whichever_nodes_remain (HEAVY) | rpc_cluster | degraded commit | (a) | with a fixture swap |
| test_rename_of_a_file_onto_a_directory_is_eisdir | rpc_cluster | POSIX rename rule | (a) | with a fixture swap |
| test_metadata_repair_stalled_on_a_silent_peer_does_not_block_local_writes | rpc_cluster | local always fast | (a) | with a fixture swap |
| test_a_catalogue_conflict_decided_for_the_root_in_place_is_removed | rpc_cluster | catalogue conflict decision | (c) | no: stays in Macha |
| test_a_peer_that_stalls_on_a_commit_is_not_waited_for_again | rpc_cluster | stalled peer | (a) | with a fixture swap |
| test_a_node_truncates_its_history_with_its_peer_away_and_the_peer_converges | rpc_cluster | truncation with absent peer | (a) | with a fixture swap |
| test_history_is_not_truncated_while_two_heads_are_held | rpc_cluster | truncation guard | (a) | with a fixture swap |
| test_unreconstructable_accepted_head_is_repaired_live_from_a_peer | rpc_cluster | live repair | (a) | with a fixture swap |
| test_standing_conflicts_are_listed_and_resolved_over_http | service_root | conflict HTTP API | (c) | no: HTTP stays in Macha over libath |
| test_conflict_routes_say_when_metadata_is_unavailable | service_root | conflict HTTP API | (c) | no: same |
| test_extents_publish_once_their_pieces_verify_and_journal_the_manifest | torrent_disk_io | torrent extent journal | (c) | no: torrent-only |
| test_a_restarted_backend_does_not_republish_journalled_extents | torrent_disk_io | torrent extent journal | (c) | no: torrent-only |

Not listed, touch the area only through a call: test_catalogue_maintenance.cpp:89 and test_hydration_catalogue.cpp:3112 call `resolve_conflict` from catalogue cases (c); test_hydration_catalogue.cpp:5531 and :6974 exercise the decoded cache TTL from the catalogue side (c).

### Leans on

| Component | Used for | Lands / Ath equivalent |
|---|---|---|
| `dagda::Context::control()` (put, has, get, ensure_local) | Tree nodes and tombstone batches as content-addressed control objects (namespace_control_store.cpp:13-42) | The per-filesystem Dagda domain's object store; `ensure_local` fetch from peers. |
| `dagda::store::LocalStore` | `LocalNamespaceNodeStore` (namespace_control_store.cpp:44-55) | Same, local-only adapter. |
| `dagda::domain::domain_v1` | Seed AAD (metadata_seed.cpp:23-27) | The filesystem's own domain id. |
| `publication_retention_` (local, peers) | Claims before publish (manager :1247-1264, :1823-1828, :124-136) | `Context::Claims::retain` plus the reachability provider (4.10). |
| `ObjectId`, `Hash256`, `NodeId` (Macha types) | Ids throughout | Dannan types. Replica ids in acceptance certificates are 16-byte Macha NodeIds. |
| `node_.membership()` (active, directly_reachable), `node_info`, `replica_nodes` | Who to offer heads, convergence (manager :141, :1949-1985) | Dannan membership. |
| `MessageRoutes`, `RpcMessage`, `MessageType`, `FrameType`, `commit_call` | Metadata RPC (metadata_server.cpp:108-193, manager :738) | dannan::listen with Ath's own messages; ML-DSA-65 at Dannan 0.15.0. |
| `advertise_metadata_generation`, `announce_metadata_generation`, `remote_metadata_epoch` | Gossip of new heads (metadata_server.cpp:89, :99; manager :302) | Dannan gossip or an Ath notice. |
| `aes_gcm_seal`, `aes_gcm_open`, `sha256`, `object_id` (crypto.hpp) | Sealing replica files; commit hash; content addresses; boundary hash | dannan::crypto ports (4.13). |
| `Clock::now()` (direct) and `TimeSource` (injected), `wall_time_ns`, `unix_ms` | Stage timings, retry cool-down (manager :1073, :1104), ctime stamps (:1908), set-aside times, durable temp names (durable_file.cpp:89) | An injected clock port everywhere; the direct `Clock::now()` and `wall_time_ns` calls are IoC defects to fix in the rewrite. |
| `node_.config()` (extent_size, metadata_cache) | Extent size check, cache TTL (manager :1144, :301) | athd configuration, handed in. |
| `node_.apply_identity_reset` | Applied from the head (manager :282) | Fits none: Dannan membership or Macha. |
| `Log`, `observations()` | Logging and metrics | Injected logger and metrics port. |
| `Writer`, `Reader`, `DecodeError` (codec.hpp) | Every codec | The stack's codec (unverified which Dannan provides). |
| `durable_replace_file` (Macha) and `dannan::identity::durable_replace_file` | Durable writes | One file port in (b). |
| `Cursor`, `Budget`, `WorkContext`, `Page` | Paged reads (namespace_tree.cpp:569, manager :2005) | Ath pacing type (unverified). |
| `std::this_thread::sleep_for` | Retry backoff (manager :1876) | Timer port. |

### Open questions from this part

1. Cluster policy and telemetry in the head (`metadata_voters`, `metadata_participants`, write floor, `metadata_branch_floor`, `data_replication`, `retention_baseline_complete`, `node_status`, `identity_resets`): which owner, Dannan, athd configuration or Macha? Today they merge by max or union inside the namespace merge.
2. The catalogue root hook: one opaque value with a dot, merged by causality with a conflict kind, or a general "hook values carried in the commit" slot?
3. Do acceptance certificates migrate (they name Macha node ids) or does the migrating node re-certify one head?
4. Pre-provenance entries and the legacy clock: may the migration stamp every entry once, so Ath never carries `legacy_file_id` or the legacy clock?
5. Does anything still append to `journal.log`? None found (unverified); if none, it drains.
6. Are Dagda data object ids kept across the cutover, so extents migrate without rewriting data?

