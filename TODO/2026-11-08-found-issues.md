# Issues found, 2026-11-06 to 2026-11-08

Everything found while answering the port question, taking the Pi baselines and reviewing the libraries'
work. Each item says how it was found (run, or read only), where it stands, and who owns it. Macha's code was
frozen for the port, which is now live; "after the freeze" means now, under the operator's rule that a
genuine Macha defect is fixed in Macha first and the libraries match the fix.

## Fixed

| Issue | Fix | State |
|---|---|---|
| A damaged `history.log` length word read as a torn tail, so opening a node cut every later intact frame; a length over 2 GiB sent the node to seed recovery (found by Dagda's S3 reading) | 0.93.5: a frame that does not authenticate means scanning for the next one that does (`9153011`) | develop, pushed; laptop tests only (71 of 71 `storage_metadata`); not tagged, not on the nodes |
| A failed read in that scan, or in the main loop, also cut good frames (found by Dagda mirroring the fix) | A failed read cuts nothing; unread frames are read at the next open (`98b816d`) | as above; the scan's failure has a case, the main loop's is by reading (Dagda tested it in its copy) |
| Repair slept for hours with work left (found 2026-11-10 from the observations: maintenance wakeups 0 for up to 31 h on both nodes, each sleep starting as a viewer arrived) | 0.93.6: a repair step that yielded looks again after an interval; the busy wake and the share's turn read the pass's stale start state, and a credit past an extent set no deadline, so nothing else woke it. Test `maintenance_trace/test_repair_resumes_after_yielding_to_a_viewer_that_arrived_mid_step` fails before and passes after | laptop: the case, maintenance_trace 11/11, storage_metadata 71/71; live-a gate 755 + 20 + 21; deployed 2026-11-10, live-b 20:16Z, live-a 20:18Z |
| live-a's control store full (below) | `storage.metadata.limit` 4G to 8G on both nodes, operator, 2026-11-08 | live; config backups `/etc/macha/macha.yaml.pre-8g-*` |
| Repair credit-limited to a tenth of the link (below) | `maintenance.idle_bandwidth_fraction` 0.10 to 0.5 on both nodes, operator, 2026-11-08 | live; backups `.pre-fraction-*`. 3.6 to 3.9 MB/s at 13:20Z was one burst: averaged over the next 53 h live-b gained 0.8 MB/s, because of the sleep above |

## Macha, open, after the freeze

Ordered by what they cost a user.

0. **Every seek fails in an AVI whose audio chunks split AC-3 frames** (run, 2026-12-06; found playing V S01E05).
   After a container seek the first audio packet is a partial AC-3 frame; `avcodec_send_packet` returns
   AVERROR_INVALIDDATA and `media_engine.cpp:1868` makes that fatal, so the seek's pipeline fails before its first
   fragment and the old position keeps playing ("async update failed"). ffmpeg drops the one packet and resyncs.
   Not the file: the 339 pieces covering S01E05, read back through the mount, match the torrent's SHA-1s
   (info hash 542d1c22..., VirtualDubMod mux); a whole-file decode has no errors. **Released in 0.97.2** (`fix/split-ac3-seek`
   `04d68853`, on the live nodes 2026-12-07): the packet is dropped with one WARN per stream; libav's parser already
   runs (nothing disables it), so only the first packet after a seek is refused. The case
   `test_a_seek_into_split_ac3_frames_still_plays` (a byte-timed AVI, 700-byte chunks, seek 60 s) failed red on the
   old engine with the field's error and passes; suite 598/598 and runtime 32/32 on build-3. Confirm on a live
   node by seeking in V S01E05.
1. **Heap corruption on live-a** (run). **Likely explained, 2026-11-23, fixed in 0.95.5:** reclaiming a FUSE inode
   after a removal unlocked the inode's mutex after erasing its last owner (a write to freed memory), found by TSan
   and reproduced as the burst-rmdir crash under load; three of the four crashes below came seconds after a
   recursive delete through the mount. Confirm by its absence on the live nodes once 0.95.5 runs there. Four crashes from 17:18Z to 18:11Z on 2026-11-06, all
   inside `malloc`: two SIGSEGV at one libc instruction, two SIGABRT with `corrupted double-linked list (not
   small)`. Three of four came seconds after a recursive delete through the FUSE mount; three of four stacks
   were building the large ingest-job or catalogue-hint JSON, which only live-a holds. live-b ran the same
   workload without a crash. live-a had about nine times live-b's undervoltage events. The cores were deleted
   on the operator's word, 2026-11-08; their stacks had been read; capture stays on. **Operator: left until after the port**, and
   attributed to undervoltage or to the FUSE crashes. The reproducer to try then: 200 small files written and
   deleted through live-a's mount, repeated, under an ASan build.
   **2026-11-13: reproduced on live-b under 0.94.2** (the first optimised build): SIGSEGV inside `malloc` at
   21:01:17Z (core `/mnt/diskB/crash/core.macha-media-inf.12251.1794603677`; victim the media-information prune,
   `FileSystem::media_ids`, `filesystem.cpp:2094`), during the baseline's fifth round of 200 files of 64 KiB, each
   fsynced, then removed through the mount: the workload of live-a's 11-06 crashes. Operator: chase it now, on
   dev-node, ASan, single node, that workload (`build/heap/`).
   Single node under ASan (0.94.2 tag, live-b's config single-node, fresh key): 53 rounds clean over two runs
   (26, then a power loss on the Pi at 23:17Z; then 27), no ASan or UBSan report. Not reproduced without a peer: next,
   an ASan pair over the real network (build-3 with the mount, build-2 the replica, 2 replicas), so writes replicate
   and repair runs as on live-b.
2. **`rm` in the FUSE mount with a filter can crash macha** (operator's report, 2026-11-06). Likely item 1,
   fixed in 0.95.5.
3. **A full control store is silent and costly** (run). **2026-11-22, 0.95.4:** Status shows each node's
   `control_storage` and a condition within 5% of the limit (the silent half). The retry half is unproven on the
   ported code: a catalogue hint whose commit the store refuses defers a fixed `provider_batch_delay` (30 s) and
   never backs off further; the several-a-second loop below was on Macha's own store. The likely loop today, read
   not run: `CatalogueInstaller::loop` (`catalogue_installer.cpp:30-56`) retries a failed `follow_head` on every
   membership or storage event, and Dagda raises a storage event for every object a node newly holds
   (`distributed_store.cpp:1126`), so under repair or an import a refused install retries once per object landed.
   **Proven and fixed in 0.95.4:** the case `test_a_failed_install_is_not_retried_for_every_object_stored` failed
   on the old loop (more than 3 installs for a burst of 50 storage changes) and passes on the new one: a storage
   change waits out 1 s doubling to 5 min, a new head or membership change still retries at once. The hints'
   fixed 30 s deferral stays: bounded, not a spin. live-a's `metadata-objects` reached its 4G limit at
   about 21:16Z on 2026-11-06. Every control put was refused (`LocalStore::physical_space_available_locked`),
   namespace writes on live-a failed (`namespace node could not be written locally`), and two catalogue
   shards were retried several times a second with no backoff: 73,842 warnings, about 18% of a core, which also
   halved repair's credit through `cpu_scale`. Status said `healthy` with no condition throughout. live-b was
   at 94%. What filled the store was not measured; the TV import's tree and extent nodes held for CONTROL GC's
   30-day grace is the guess. Fix: a condition in Status when a store refuses puts; back off work that cannot
   complete; measure what the store holds.
4. **Fixed in 0.95.3** (`3f28e08`: the job's end no longer resubmits every hint). **Cancelling an ingest job did not stop its worker** (run). `enqueue_catalogue_hints` (`ingest.cpp:1270`)
   checks neither cancel nor stop; the TV job kept rewriting a 5 MB `hints.json` after `cancel` until macha was
   restarted (2026-11-06 15:51Z). Hints not yet submitted were lost, so some imported files may not be catalogued.
   The rewrite per submission is the import-end defect already in `BACKLOG.md`.
5. **Claims on peers are best effort, and nothing restores a lost one** (read, Dagda's trace, citations checked).
   **Closed in Macha by 0.95.0**: claims are Dagda's (`retain_on` and `distributed_store.cpp` are gone); whether Dagda
   restores a lost claim is Dagda's question.
   `MetadataManager::replication_loop` drops claims at stop (`metadata_manager.cpp:131`), on a failed call
   (`:136`) and over the byte cap (`:101`); `retain_on` swallows failures (`distributed_store.cpp:840-843`),
   discarded at `node_services.cpp:549`; `ClaimWalk::step` reads only claims a node already has. The data is
   protected by the peer's own head and two 30-day gates. **Window W1**, not run: a peer's unclaimed object past
   its grace, re-referenced by the sender with no touch, is swept before the peer learns the generation; cost one
   replica until repair. Recommended left until after the port; the operator's call.
6. **A corrupt `author.meta` stops every write with no recovery** (read, Dagda): it throws out of
   `reserve_mutation_dot`. Against the self-heal rule.
7. **Replay compares exception text** (read, Dagda): `metadata.cpp:2302`, `:2627`. Against "never match English
   text". (0.93.5 removed the one in `load_history`.)
8. **`accept_loop` spins on a persistent accept error** such as EMFILE (read): `net.cpp:4168-4176`, on its own
   thread. **Closed by 0.94.0**: `net.cpp` is gone; the acceptor is Dannan's, whose accept-fault pause was reviewed
   for 0.5.1.
9. **The TV import filed real episodes under `/Movies`** (read from the job's plan): about 430 episodes probe as
   films (`Clinic MD Season 6 Episode 06`, `S01 - E15`, Star Voyage TNG); 1,286 such files are already in `/Movies`.
   Movie folder names such as `Glass Harbour ( (1982)` (`media_catalogue.cpp:587`).
10. **`macha-metadata-dump`**: aborts on a state with no `heads.meta` (a seed-recovered node); its `tombstones=`
    counts the inline `garbage`, not `tombstone_batches`, so it reads 0 on heads with batches.
11. **Smaller, read only:** `reanchor_history` erases without subtracting bytes (`metadata.cpp:3523`), no way found
    to reach it; a policy commit may hold the mutation lock through a peer's stall window; the swap at
    `metadata_manager.cpp:1213-1215` cannot fire; a fold may rotate to a new author it did not need (R13, Dagda);
    `set-aside.meta` is unsealed; nothing writes `journal.log` frames now, so its reader and `compact()` act only on
    old files.
12. **Stale comments and docs** (read): `metadata_manager.hpp:201-202`, `:242-243` and `claim_walk.hpp:32` describe
    restoration and a cursor that do not exist; `metadata_manager.cpp:1151-1153`, `:1449-1450`,
    `maintenance.cpp:158-159`, `metadata.hpp:78-79`, `docs/metadata.md:71`.
13. **Tests:** `test_metadata_seed_sibling_replays_after_restart` was retired and the preferred-head rule has no
    named Macha case (Dagda writes one); `test_rpc_cluster:2999` seeks a placement `discover_or_form` no longer
    reads; rpc:3212 can flake to a third run; two weak cases in `test_namespace_tree.cpp` (lines 218, 746).
    `storage_v18/test_retain_data_batches_a_large_publication_within_bounded_time` exceeds its 120 s bound with
    its temporary directory on live-a's USB disk.
14. **Lost wakeups** (read: every notify site in `src/` audited 2026-11-08; the `net.cpp` entries below are closed by
    0.94.0, which removed that file, after Dannan's `7b8b35f` found one in
    its `Node`; each notifier and waiter below read by this session unless marked *agent*). The defect: a waiter
    tests its predicate under mutex M and blocks; the notifier changes what the predicate reads without M and does
    not take M between the change and the notify, so a change landing between test and block is missed. The fix
    everywhere is one rule: change the state under M, or take and release M before notifying (Dannan's
    `wake_loops`); wait for a stop through the `stop_token` overload; a predicate must read what its notifier
    changes; a time-based predicate needs a timed wait.
    The `distributed_store.cpp`, `net.cpp` and `durability_domain.cpp` sites below are closed by 0.94.0 and 0.95.0,
    which removed those files; the FUSE, torrent, hydration, media-information and cluster sites stand.
    - **Stop can hang until systemd's kill** (plain wait whose predicate reads the jthread stop token; `request_stop`
      and notify outside M): `~DistributedStore` local writer (`distributed_store.cpp:1185-1187` vs `:3159`);
      `RpcServer::stop`'s four worker pools (`net.cpp:4140-4148` vs `:4498`, `:4518`, `:4539`, `:4628`);
      `~DurabilityDomain` (`durability_domain.cpp:75` vs `:218`); the FUSE durability worker
      (`fuse_frontend.cpp:5310` vs `:2355`); FUSE spool admission (`stopping` set at `:5279`, notify `:5283`, vs the
      untimed wait `:1272`; a broker write parked there holds `stop()` at the broker join, `interrupt_waits` does not
      reach it); the RPC session reaper on a double miss (`net.cpp:4401`, `:4695` vs `:3455`), narrow.
    - **Work stalls until an unrelated wake:** torrent alerts (`torrent_manager.cpp:159-161` vs `:1274`; libtorrent
      fires its notify only on an empty queue turning non-empty, so a miss is not repeated); the torrent resume
      listener (`:155`, called from `ingest.cpp:937`; the predicate's ingest read *agent*); FUSE deferred-retry due
      times (`fuse_frontend.cpp:2910` vs `:3923`); an fsync on a parked inode the operator abandons (`:3467` vs
      `:2262`; at stop `waits_interrupted` rescues it), and `backend_error` set with no notify at all (`:2316`,
      `:2992`, *agent*); hydrator wakes (`hydration.cpp:720-722` vs `:842`); prompt-replication retries, a
      time-based predicate on an untimed wait (`distributed_store.cpp:1237`); a `PeerConnection` writer after its
      reader fails lingers until `close()` (`net.cpp:1714` vs `:1539`); an extent submitter misses cancellation
      until the next pop (`filesystem.hpp:615` vs `filesystem.cpp:1472`, *agent*).
    - **The notify can never satisfy the predicate** (not a race, every time): media-information requests on an
      idle service (`media_information.cpp:177`, `:193` vs `:508`; the predicate never reads the hint queue, so a
      request waits for the next metadata generation, `maintenance.cpp:1401`, which masks it on a busy cluster);
      `TorrentCoordinator` API wakes (`torrent_coordinator.cpp:180`, predicate constant false: every request waits
      for the 2 s pass); hydration fetch completion (`hydration.cpp:611`, noticed at `config_.interval`, *agent*).
    - **Bounded:** telemetry demand, one `telemetry_interval` (`cluster.cpp:958` vs `:999-1002`); a dial request,
      one heartbeat, during which the requester's reverse dial may time out (`net.cpp:2733-2735` vs `:2830`); FUSE
      write and metadata admission against stop and a new durable prefix, 200 ms (`fuse_frontend.cpp:5284`,
      `:5285`, `:2347`, *agent*); startup readiness, at most 1 s (`service.cpp:542-553` vs `:471`).
    - **Unsettled:** the plain `namespace_cv` wait in `replay_data_quantum` (`fuse_frontend.cpp:3514-3523`) against
      stop, if `namespace_loop` can exit without its final notify; the DATA arbiter seeing `local_copy_cancelled_`
      with no notify (`data_work.hpp`, bounded by the no-progress window if non-zero); cancels into
      `retained_memory.hpp:263`; `finish_loader_admission`/`wait_for_loader_admission`, possibly dead code.
    - Clean: about 150 sites. The connectivity loop is clean. These may bear on past slow stops; not shown.
15. **Closed in Macha by 0.95.0** (`local_store.cpp`, `storage_pool.cpp` and the old sweep are gone; the store is
    Dagda's, which fixed the first in its own tree). **Found by Dagda in Macha's code, 2026-11-08 and 09** (Dagda's reading and tests, cited lines not re-read here;
    the operator ruled fixed in Dagda now, in Macha after the freeze):
    - **A pack compaction can lose an object** (Dagda pinned it with a test that failed first). A packed put's record is in the
      active pack but not yet indexed; compaction counts it dead, can take the active pack as its victim and unlink it,
      and the object is gone while the held ledger says held. On a remove, the same gap brings a deleted object back.
      Macha `local_store.cpp:821-867`, `:1694`, `:1700-1714`, `:1842`. Dagda's fix: compaction waits, under the pack lock,
      for every written record to be indexed.
    - **`StoragePool::get` stops at the first backend's empty answer** (`storage_pool.cpp:591-610`), so a copy on a
      second backend is not read. Open in Dagda too.
    - **A sweep pass forgets deferrals from its earlier slices**: `gc_step` reports `deferred` for its own slice only
      (`storage_pool.cpp:1030-1083`), and the loop reads it from the slice that completes the pass
      (`maintenance.cpp:1079-1087`), so the pass ends "complete; waiting for an event" with immature garbage still on
      disk until the next event. Garbage is late, never wrongly deleted.
16. **`namespace_service/test_a_stale_tombstone_in_a_batch_is_erased_once` ran past its 30 s wait once**, in a full
    laptop run of the port branch at load 5 (2026-11-11, `build-port`); alone it passed in 7.3 s, and it passed in two
    earlier full runs of the same code and in live-a's 0.93.6 gate. A laptop under load gives no timing verdict;
    reopen as P0 if it fails again, above all on live-a.
17. **Seen, not looked into:** `ls /mnt/machamedia` timed out twice shortly after a restart, then answered in ms;
    remux `playback_pipeline_start_failed` ("timed out waiting for first fragmented-MP4 segment") 3 of 13 attempts
    on live-b, 1 of 13 on live-a, during the baselines.

18. **The async playback start leaks its candidate session** (run: the CI gate's ASan stage, 2026-11-12). A
    `shared_ptr` cycle between the start and its candidate, `playback.cpp` `create`, since `63642c8` (2026-09-28):
    one session and all it holds per async transcode start. **Fixed in 0.94.1**
    (`archive/2026-11-12-playback-start-leak.md`).

19. **A SIGHUP reload leaves maintenance keys unchanged, silently** (run, 2026-11-22): `NodeRuntime::reconfigure_local`
    copies storage backends, cache, hydration and read-ahead only, and the reload's INFO line lists what it reloaded
    without saying a changed maintenance key (`collect_garbage` here) waits for a restart. Fix: apply them, or refuse
    or WARN as `reload_config` does for other restart-only keys.

20. **Nothing wakes a retained-memory waiter on cancel** (read, 2026-11-23): `RetainedMemoryLedger::acquire`'s
    contract says a waiter returns when `cancelled` is set "and the ledger woken", but Macha's `wake` wrapper had no
    caller and is removed; a cancelled waiter returns only on a release or its deadline. Check whether any waiter
    passes `cancelled` and needs it prompt.

21. **From the coverage tests, 2026-11-23.** Fixed in 0.95.8: the dead references, infohash-only items, the
    unreadable key file, and (found later the same day) the remux boundary before every stream started and the two
    torrent coordinator intent defects. Still open:
    - `provider_errors` maps provider names to English messages with no snake_case code.
    - Numeric character references (`&#39;`, `&#x27;`) in indexer answers are not decoded.
    - The catalogue's media routes answer errors as `{"error": code, "message", "reason"}`, not the common
      `{"status": code, "error": {code, message, reason}}`; the maintainer ruled (2026-11-23) they move to the
      common envelope, announced to the clients first (`CLIENT-CONTRACTS.md`).
    - `docs/catalogue.md` says `422 keyframes_failed` carries a profile failure's axes; the code sends only
      `reason`. `docs/operations.md` gives the connectivity check one line: its answer and codes
      (`node_not_found`, `bad_node_id`) are undocumented.
    - An existing job with no file at the index answers 404 with the message "job not found".
22. **`hosts_extents: auto` makes a node with disks cache-only when it is not inbound-capable** (run, 2026-11-24,
    live-c). `resolve_hosts_extents` (`dannan_bridge.cpp:225`) returns `!storage_backends.empty() && inbound_capable`,
    so a node whose advertised name did not resolve at join held 0 bytes until `hosts_extents: true` was set by hand.
    Against the design: Dannan carries data both ways over a node's outbound links, so such a node still stores,
    serves its extents and is a repair source (live-c filled over its outbound sessions before it was reachable).
    Proposed: `auto` stores when there are storage backends; `false` stays the explicit edge role; the validator's
    "reachable from inbound-capable peers only" warning reworded. **The maintainer, 2026-11-24: revisit later.**
23. **The FUSE frontend holds every file's extent list twice, for the life of the process** (run: heaptrack on live-c,
    2026-11-25, 181 MB of a 793 MB peak; output on build-3, `/home/maintainer/heap/peaks.txt`). At mount, every
    namespace entry becomes an inode whose `base` and `visible` are full `FsEntry` copies, extents included
    (`fuse_frontend.cpp:4769-4787`); about 1.6 million extents, twice. **The maintainer: load a file's extents on open
    and drop them at the last close**; after the match fixes. **Fixed on `feature/fuse-extents-on-open`
    (2026-11-29, local):** an idle inode keeps attributes and a fingerprint of its extents; `visible` never carries
    extents; open, read and the journal descriptor load or fetch the list from the namespace view; it is dropped
    when the inode goes idle (closed, nothing dirty, publishing or unconfirmed). A base only the journal holds is
    never dropped. `extent_lists_loaded` / `extent_lists_released` in Status. Suites 585 / 28 / 21; the heap
    saving is to be measured on the first node that runs it. The profile's other large users went to their
    sessions with the mechanism: Dagda (`LocalStore::list()` from the availability survey, 184 MB; repair's
    concatenated lack lists, about 120 MB) and Dannan (the assembler joining very large messages, 103 MB).
24. **Copied video on a transcode session drifts from its playlist without bound** (run: a viewer's stutters and
    slips on live-b, 2026-11-28; reproduced there 2026-11-29). With audio transcoded and video copied the session's
    mode is `transcode`, and `reseek_hls_vod` (`media_engine_common.cpp:59`) gives every seek and every later
    session for the same media the encoder's fixed 4 s grid, while `FragmentCuts` cuts the copied video on the
    source's keyframes. Once a GOP longer than 4 s puts the cut time behind, every keyframe is a cut: the media was
    340 s ahead of the playlist by fragment 190, and the playlist promises fragments never produced. Delivery was not
    involved (segments answered in 0 to 2 ms, the fetch cadence exact). The same path opens a generation mid-GOP.
    And on every path, remux included, each fragment after the first opened with the previous GOP's last packet,
    left in the muxer's interleaving queue at the cut. The fix: `2026-11-29-copied-video-plan-fix-plan.md`.

25. **A node that is still starting is reported as too old for a pinned ingest job.**
    `rpc_cluster/test_ingest_job_pinned_to_a_node_runs_there` failed on 2026-11-29 (build-2, full suite) and on 2026-12-11
    (build-3, the hosted CI's ASan and UBSan build at `1ec7d6c5`, 09:10Z). The second run printed the answer:
    `409 placement_failed`, `node_not_ingest_capable`, "runs a version that cannot take a pinned ingest job", before
    either node had logged "local services ready". Mechanism (read, not yet shown by a test that forces it): a node is an
    active member before its services exist; `NodeServices` binds `submit_ingest_job` only when it is constructed, after
    the store's recovery (`service.cpp:578`, `node_services.cpp:144`). Until then `MessageRoutes::dispatch` answers
    `501 not_implemented` (`message_routes.hpp:51`), which `ClusterJobView::submit_ingest` takes for an older version
    (`cluster_jobs.cpp:529`). So a client is told "will not change" where the answer is "try later", for as long as
    recovery takes. No job is lost: the submit is refused. Every type bound that late gets the same 501; the other
    place that reads it is the torrent job list (`cluster_jobs.cpp:142`), whose effect is not checked.
    **Proposed, not started:** until its services are constructed a node answers an unbound type with `503
    node_starting`, as a stopping one answers `503 node_stopping`; the API then answers its documented `503
    node_unreachable`. Red test first: hold node 1 in recovery with the existing stage hook, submit through node 2,
    expect 503, release it, expect 202. The existing case then waits for node 1's services before it submits.

26. **Three process globals in the FUSE layer break the IoC rule** (read, 2026-12-06, found mapping for Ath; each
    line checked): the mount driver factory is a function-static (`fuse_subsystem.cpp:19-39`), set by a static
    initialiser in the libfuse adapter (`fuse_adapter.cpp:748-753`); the mountpoint preparation is a file global,
    `g_mountpoint_preparation` (`fuse_mountpoint.cpp:90-185`). No IoC check was found under `scripts/` or `tests/` by file name; not searched further. Also from the same
    read, unverified: `namespace_batch_compatible_legacy` and a data-record decode without checksums are dead legacy
    paths; `wait_for_idle` polls every 10 ms and the stale-mount re-probe every 25 ms. Not fixed: whether to fix in
    Macha or leave to Ath's rewrite is the maintainer's word.
27. **A satisfiable multi-range request gets 416** (read, 2026-12-06, raised by Dannan): `parse_range` returns no
    range for any comma (`src/http/http.cpp:41`) and `ranged_response` answers that with 416 (`:78-81`). RFC 9110
    allows 200 with the whole representation, or the satisfiable ranges, and keeps 416 for a range set with nothing
    satisfiable. The same path answers 416 to a Range in another unit or with bad syntax, where RFC 9110 has the
    header ignored (200). Proposed fix: ignore a multi-range or unparsable header (200, whole body); keep 416 for a
    valid single range past the end. **Released in 0.97.2** (`fix/http-multirange` `5e493f24`, on the live nodes
    2026-12-07; the maintainer: "Serve the ranges"): several ranges are `206 multipart/byteranges` (ascending, merged, at most 64);
    an unreadable header is ignored (200); 416 only when nothing is satisfiable. `tests/test_http_ranges.cpp`'s
    response cases failed red on `main` and pass; suite 605/605, runtime 31/31.
28. **Crossed directory moves across a split duplicate both directories** (read, 2026-12-07, from Ath's review of
    its merged engine; not run): side A moves `x` under `y`, side B moves `y` under `x`. The path-keyed merge
    (`merge_metadata_heads_over`, `src/metadata/metadata_merge.cpp`) counts each old top path as removed, keeps
    both moved subtrees and `ensure_directory` restores the parents: `/x/y/...` and `/y/x/...`, each directory
    twice with one file id, no conflict recorded. No cycle check, no test. Proposed: a merge case first; then one
    move wins by M.7's order and the other is a conflict. Left to Ath (the maintainer, 2026-12-07); Macha adds
    only a merge test of today's result: `test_crossed_directory_moves_keep_both_subtrees`, run 2026-12-07,
    confirms it (`test/crossed-moves`).
29. **`fsync` does not wait for a create or rename to publish** (corrected 2026-12-07: they are journalled durably before they return) (read, 2026-12-07, not run): with no data writes on the
    handle the publication target is 0 and `fsync` returns at once (`wait_for_inode_publication`,
    `src/fuse/fuse_frontend.cpp`); datasync is ignored. A write is acknowledged from the spool's page cache, before
    its fsync and journal record (the durability worker batches about 25 ms), so a crash in that window loses an
    acknowledged write; The maintainer (2026-12-07): fix `fsync` for
    creates and renames on `fix/fsync-metadata`; the acknowledgement batching stays. Fixed there (`775cf661`):
    `fsync` on any handle and `fsyncdir` wait for namespace publication and fail with a terminal block's error.
30. **A failed writer leaves puts running** (run, 2026-12-11; the mend goes into 0.98.0): `~WriteHandle` drained its
    background puts through a loop that stops at the first failure, so the puts behind it outlived the handle and could
    write into a store that was stopping (segfault, 1 in 13 runs of `test_publication_writer_failure_stays_invisible`
    alone). The destructor now cancels its own puts and waits for every one that runs. Reached in the product by a FUSE
    publication that fails, then is dropped or replayed.
31. **A second head at the same generation does not outdate the collector's inventory** (read, 2026-12-11; nothing run, not
    seen on a node). Dagda 0.8.5 asks an owner that `generation()` and `known_generation()` of its `ReachabilityProvider` move
    whenever the set of accepted heads does, "a second head at the same generation included", and asks the second before each
    delete. Macha's (`macha_reachability.cpp` 107-113) answer the served head's generation and the replica's, so a sibling
    moves neither; `FileSystem::maintenance_objects_cached` keeps its index by generation alone too. Two ways in: a sibling
    accepted while a sweep is running (the gate asked for a sole head before the sweep), and a sibling that replaces the head
    at the same generation, whose inventory would be the old head's. Lost is an object only the sibling names, unreferenced
    here for longer than `maintenance.garbage_grace` (30 days unless set), whose claim has not arrived, and for good only if
    no other node holds a copy. Only where `maintenance.collect_garbage` is on (off by default). Not new: 0.97.2 on Dagda 0.5.0
    has it, and more widely, as nothing is asked before a delete there. A mend needs no stored change: the replica has
    `heads_revision()`, but it moves on every call to `accept_commit`, changed or not, so used as it is it would rebuild
    the inventory for nothing; the number must move only with the set, and the inventory must carry the one read before
    its walk. On Dagda 0.8.2 a mend closes the gate only between steps; its full effect needs 0.8.5.
    **Mend written for 0.98.0** (2026-12-11, `719f2595`, green): the number moves once per change of the set; the inventory and
    the index carry the one read before the walk; a node that is behind answers one more than its own as known.
    **Not covered, and not new** (read, 2026-12-11, nothing run): with one usable head the collector and the claims' release go on
    while another head is set aside or not readable, and claims do not protect all that head names.
    - *Covered:* file DATA, as each write, append and rename claims all the file's extents under its own dot; a claim is released
      only when the sole usable head lacks the object and its clock covers the dot, and a sweep that sees a claim starts the
      object's grace again.
    - *Case 1, CONTROL a head inherits* (tree nodes; catalogue shards by the code): a commit claims only the nodes it changed. A
      node that the usable head has rewritten at t0 and the other head still names keeps its old dot, which the usable head covers:
      released, and deleted at t0 + the grace, less than one grace after the other head's acceptance if that came after t0. That
      head can then no longer be merged from here, and is lost if no other node holds the node (not checked whether its author
      always does). The missed notice (32) has the same hole.
    - *Case 2, a claim not delivered:* the peers' claims are owed in memory only (`MetadataManager::owe`), lost if the author stops. A
      peer may delete its old copy; at least one claimed copy stands.
    - *Case 3, the author's record is one commit late on disk:* `author_.accepted` is written at the next reservation, so a node
      restarted after W:n whose newest head cannot be read passes the check in `reserve_mutation_dot` with n-1, writes W:n+1 on a head
      without W:n, and the unreadable head is dropped as covered: an acknowledged commit lost without a word. To be cured with
      the restore fault.
    Set-aside heads are dropped after the grace (`expire_set_aside`); for an unreadable one nothing ends the wait but a repair from a
    peer or a later head that covers it.
32. **A missed notice of a second head at the same generation is not put right by maintenance alone** (read, 2026-12-11;
    nothing run). A node announces a generation, not a head, and a peer that already stands at that number sees nothing new.
    The same when the peer cannot be read in the one run the notice caused. The next converging read, membership change or
    commit puts it right. No loss by itself: the other head's objects stand on their claims and the grace meanwhile. For the
    release after 0.98.0, unless the coordinator decides otherwise.

## The live cluster

- **Replication is slow by policy, not stalled.** Repair's credit is `bandwidth x idle_bandwidth_fraction x
  cpu_scale` (`maintenance.cpp:437`): measured 0.43 MB/s from live-a and 0.64 MB/s from live-b against a
  link estimated at 8 to 9 MB/s, with live-a's `cpu_scale` about halved by item 3's retry loop. live-b held
  1.68 TB to live-a's 6.3 TB on 2026-11-08. Raised to 0.5 that day: 3.6 to 3.9 MB/s measured at 13:20Z,
  nearly every pass gated by credit. A viewer on either node still paces repair to its 5% share.
- **live-a's NVMe** reports SMART `FAILED` on critical warning 0x02 (temperature) at 0 C, with no media errors
  and 3% used. Read as a broken sensor; not acted on.
- **Undervoltage** on both Pis (`throttled=0x50000`), live-a about nine times live-b. The operator has ruled
  it is not a gate for the port and is not to be raised again.
- **The laptop's `~/.ssh/known_hosts` disappeared** before 2026-11-08; the operator re-added both nodes
  (live-a ed25519 `SHA256:UGl8FRfNakQF6Eqygn2RTJ5H2b9ArJtQVau9EeN7wqc`, live-b
  `SHA256:MP0wFfZjstDq9w6BxpD16YIWzdO+Bq+xpwmGjRWNrlk`). live-a is reached at 192.0.2.50.

## Dannan, found in review (0.5.0, `df839fe`)

1. **The acceptor could stop for good** (read): a throw in `admit` skipped the re-arm and `end_operation`
   (`server.cpp:135-139`); under a supervised `run()` the node would take no new connections and `stop()` would
   hang. **Being fixed by Dannan**, on `feature/accept-faults` (`8dd73d2`, 2026-11-06), with a timer pause after
   accept errors.
2. **A roster fsync could run on the shared io threads** (read): `Node::observe_direct` reaches
   `SequencedFile::write`. **Being fixed**: the write moves to a worker, an identity reset still durable before
   it answers. Both need a 0.5.1 tag, at the operator's word, not yet given.
3. **The handshake timeout is open** (run): 2 of about 11 full macOS TSan runs, "timed out at the handshake":
   TCP connected, no answer, neither end closed. Not explained by 1 or 2.
4. **Relay bulk transfers fail under Debian TSan**, not on Macha's path. Fixed toward 0.5.1: numbered chunks
   with pipelining (`7e35338`); a close that waited for ever on a chunk lost with a session (found in review),
   bounded (`0463790`, `8b1c46e`, `34e8080`, each bound's test asserting its own counter); a lost wakeup in
   `Node` that held a forced connectivity refresh for a heartbeat (`7b8b35f`); the `shut()` handler fault
   (found in review, `35e9ed7`). All read and passed by this session. Tag waits on macOS and Debian TSan once
   each on a quiet host (the last run was at load 46 on 12 cores) and the operator's go.
5. **Exposures to carry into the port:** logging blocks on whichever thread logs, io threads included; the io
   thread count must be set deliberately, unmeasured; `free_port` can collide across processes in tests.

## Dagda, found in review

Dagda reproduces Macha's behaviour for every Macha item above, as the freeze requires. Its own: it found and
mirrors 0.93.5 and `98b816d`; its two differences to close are a CONTROL claim race and claims refused by
admission; it has run nothing on arm64 and nothing under GCC since S2.
