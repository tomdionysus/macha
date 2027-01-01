# Completed and tested

Last updated: 2027-01-01. Documents named below without a path are in `archive/`.

## 2027-01-01 -- 0.98.0: channels and the stall fix committed; the 12-29 audit's fixes

- Channels, find a channel: list, guide, groups and changes (`bcdaa05d`). Combo: macha-tests 803/803, runtime 53/53;
  33 new cases (live_channels_api 17, live_channel_order 7, live_channels 6, live_http_source 1, live_protocol 1,
  live_xmltv 1).
- HTTP: a response body waits for its reader for the stall limit (`30257890`), the live dropouts. Red with no break:
  http_server :463 and :468, runtime :315; one hand break each for the cut, read, shape, numbers, quiet, default and
  max checks. Green: http_server 19/19, runtime_dependencies 18/18. Combo 804/804, runtime 54/54. Pushed.
- The Opus 5.6 audit's live fixes (12-29), each reported to LDC with before and after: the haproxy.cfg line 9
  comment on live-c and node-e (reloaded); live-a's 11-05 state copy and the `*.pre-migration.*` files on live-a and
  live-b deleted; every `/root/pre-*` kit made root-only (700/600) on live-a, live-b and live-c.

## 2026-12-30 -- 0.98.0: step 1, the small rule and four live layers committed

Each proved red then green from its frozen tree (`build/scratch/*-tree`), then committed from it in order on
`feature/stack-config` and pushed; each commit's index was checked file by file against its tree.

- Step 1, a head set aside is never dropped by age (`72ec78da`; `f354abcb` on `feature/cluster-model`). Red:
  test_a_set_aside_head_leaves_the_view, test_history_compacts_around_a_head_set_aside fail. Green (build-6):
  storage_metadata, set_aside, two_heads, truncated, maintenance_trace.
- The small rule, "held unless exactly one head is accepted and readable" (`44c5f2ae`; `5357635c`). Its two tests were
  rewritten from the rule's text (a joiner is held; a founder holding genesis alone is not; a sibling head holds claims
  and objects). Red fails on the rule's checks (test_maintenance_trace.cpp:711-714, 728; test_storage_metadata.cpp:1587,
  1600-1608). Green (build-2): storage_metadata 60, set_aside 5, two_heads 1, truncated 5, maintenance_trace 12.
- The live window charged to the memory ledger (`01e33d57`). Reds fail (12-25); the mended test_what_it_holds_is_charged_to_the_node fails red
  on its own check (test_live_window.cpp:181, 187, 189; build-1, 12-30); green live_window 13, live_session 9.
- One live session per watched channel (`c01b475d`). Six reds fail; green live_sessions 6, live_session 16, live_window 13.
- Live sources in the configuration (`3d3e2c58`). Red fails; green runtime_dependencies 17, live_channels 7, live_plugin
  22, live_plugin_process 6, live_plugin_socket 2.
- The node's live inputs in the root (`6dc95116`). Three reds fail; green live_inputs 3, live_plugin 22, live_sessions 7,
  node_services 9, service_root 14, lifecycle_record 2.
- MPEG-TS beside fMP4 from one connection (`22a80a42`). Four one-mutation reds fail by full name (tables cut: 236 in
  three tests; flag swapped: full cut and sound alone; rethrow: 289, 292; keyframe wait: 266, 273-276). Green
  libav_ingest 16 of 16. The flag is needed (libav mpegtsenc.c 7.1.6:1502, 1511-1515).
- The head `6dc95116` whole, release build on build-1: macha-tests 749 of 749, macha-tests-runtime 48 of 48.
- The dump tool takes the store locks (`fix/metadata-dump-locks`, `2e214c4c`, `964563b2`; 731 of 731): held for 0.98.0.

## 2026-12-29 -- Read-only checks of the live nodes, live-node tidying, and the plans rationalised

**The live check, 2026-12-28** (the maintainer, relayed by LDC: "Macha checks live, read only"). Released Dagda drops a CONTROL
object it cannot fetch from a claim and still answers "held here"; the check asked whether any current head names a CONTROL
object no live node holds. Done by `build/scratch/ctl_check.py` (untracked), sent over ssh on stdin, opening files read-only.
**Result: nothing missing.** All four nodes (live-a, live-b, live-c, node-e) answered, on Macha 0.97.3, Dagda 0.5.0 and Dannan
0.12.4, and accept one head, generation 205983. It names 17,930 CONTROL objects (509 namespace nodes, 17,355 extent nodes,
1 catalogue manifest, 64 shards, 1 tombstone batch; no conflicts); each node holds every one, and each was opened and its
hash checked. No damaged pack region on any node; the head did not move during the walk. Not checked: DATA (1,655,112
objects named) and older generations in the history logs. Found by reading on the way: `macha-metadata-dump --objects` is
not safe on a running node (rule in `ACTIVE.md`); live Dagda 0.5.0 has the CONTROL fault too (Dagda, by reading).

**A second read-only check, 2026-12-29**, reported to LDC; details in `build/2026-12-29-old-store-copies.md` (untracked).

**Live-node tidying, 2026-12-29** (the maintainer, through LDC: "Resume, fixes first"), each reported to LDC with before and
after: the haproxy.cfg line 9 comment on live-c and node-e (reloaded); live-a's 2026-11-05 state copy and the
`*.pre-migration.*` files on live-a and live-b deleted; every `/root/pre-*` kit made root-only, 700/600, on live-a, live-b
and live-c.

**The forge, 2026-12-26 to 28.** GitHub held every branch and tag on 2026-12-26; the redundant branches
`feature/book-converter` (`910e21ba`) and `feature/catalogue-envelope` (`a2a6cb10`) were removed on the maintainer's word, kept in
`build/2026-12-26-removed-branches.bundle` (this Mac only); the four other older branches were scanned and pushed. LDC
decommissioned the forge on 2026-12-28.

**The plans rationalised.** `ACTIVE.md` brought to the current state. The 2026-12-11 plan for 0.98.0 on `feature/stack-0.14`
(items 0.1 to 0.11 and its open items) moved whole to `2026-12-11-stack-0.14-plan.md`, held. Archived as finished:
`2026-11-29-copied-video-plan-fix-plan.md` (released in 0.97.0) and `2026-11-06-pi-baselines.md` (the port's baselines; the
port is live). From `BACKLOG.md`: the Dannan and Dagda versions in Status (sent since 0.95.3: `dannan_version` and
`dagda_version` in `status_api.cpp`) and the duplicate `fixed_vod_durations` (one planner, `media_vod::fixed_durations`,
2026-12-25). From `2026-11-08-found-issues.md`, the items fixed or closed, as they stood there:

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
8. **`accept_loop` spins on a persistent accept error** such as EMFILE (read): `net.cpp:4168-4176`, on its own
   thread. **Closed by 0.94.0**: `net.cpp` is gone; the acceptor is Dannan's, whose accept-fault pause was reviewed
   for 0.5.1.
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
18. **The async playback start leaks its candidate session** (run: the CI gate's ASan stage, 2026-11-12). A
    `shared_ptr` cycle between the start and its candidate, `playback.cpp` `create`, since `63642c8` (2026-09-28):
    one session and all it holds per async transcode start. **Fixed in 0.94.1**
    (`archive/2026-11-12-playback-start-leak.md`).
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
27. **A satisfiable multi-range request gets 416** (read, 2026-12-06, raised by Dannan): `parse_range` returns no
    range for any comma (`src/http/http.cpp:41`) and `ranged_response` answers that with 416 (`:78-81`). RFC 9110
    allows 200 with the whole representation, or the satisfiable ranges, and keeps 416 for a range set with nothing
    satisfiable. The same path answers 416 to a Range in another unit or with bad syntax, where RFC 9110 has the
    header ignored (200). Proposed fix: ignore a multi-range or unparsable header (200, whole body); keep 416 for a
    valid single range past the end. **Released in 0.97.2** (`fix/http-multirange` `5e493f24`, on the live nodes
    2026-12-07; the maintainer: "Serve the ranges"): several ranges are `206 multipart/byteranges` (ascending, merged, at most 64);
    an unreadable header is ignored (200); 416 only when nothing is satisfiable. `tests/test_http_ranges.cpp`'s
    response cases failed red on `main` and pass; suite 605/605, runtime 31/31.

And its "Fixed" table:

| Issue | Fix | State |
|---|---|---|
| A damaged `history.log` length word read as a torn tail, so opening a node cut every later intact frame; a length over 2 GiB sent the node to seed recovery (found by Dagda's S3 reading) | 0.93.5: a frame that does not authenticate means scanning for the next one that does (`9153011`) | develop, pushed; laptop tests only (71 of 71 `storage_metadata`); not tagged, not on the nodes |
| A failed read in that scan, or in the main loop, also cut good frames (found by Dagda mirroring the fix) | A failed read cuts nothing; unread frames are read at the next open (`98b816d`) | as above; the scan's failure has a case, the main loop's is by reading (Dagda tested it in its copy) |
| Repair slept for hours with work left (found 2026-11-10 from the observations: maintenance wakeups 0 for up to 31 h on both nodes, each sleep starting as a viewer arrived) | 0.93.6: a repair step that yielded looks again after an interval; the busy wake and the share's turn read the pass's stale start state, and a credit past an extent set no deadline, so nothing else woke it. Test `maintenance_trace/test_repair_resumes_after_yielding_to_a_viewer_that_arrived_mid_step` fails before and passes after | laptop: the case, maintenance_trace 11/11, storage_metadata 71/71; live-a gate 755 + 20 + 21; deployed 2026-11-10, live-b 20:16Z, live-a 20:18Z |
| live-a's control store full (below) | `storage.metadata.limit` 4G to 8G on both nodes, operator, 2026-11-08 | live; config backups `/etc/macha/macha.yaml.pre-8g-*` |
| Repair credit-limited to a tenth of the link (below) | `maintenance.idle_bandwidth_fraction` 0.10 to 0.5 on both nodes, operator, 2026-11-08 | live; backups `.pre-fraction-*`. 3.6 to 3.9 MB/s at 13:20Z was one burst: averaged over the next 53 h live-b gained 0.8 MB/s, because of the sleep above |

## 2026-12-25 -- A film's copied AAC, and its last segment

On `feature/stack-config`, both ruled into 0.98.0. AAC from MPEG-TS is given its MP4 header when it is copied into fragments
(`aac_filter`, shared with the live ingest). One planner, `media_vod::fixed_durations`, replaces two copies: it cuts only where
more than 0.5 s of picture follows, and the last segment runs to the end of the sound, so every listed segment is made. The
picture's end is the stream's length, or Matroska's `DURATION` tag; one more than 90 s short of the media's is not believed.

Release build on build-1. Against the old planner the three new cases failed: 6 fragments for 7 planned, 3 for 4, and 5 checks of
the arithmetic. With the new one: `libav_ingest` 13 of 13, `media_engine` 8 of 8, `transcode_timeline` 8 of 8, `media_playback`
21 of 21. The sources were synthesized: no real film and no player has been tried. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- Live inputs: the ingest through libav; a renamed item's sort title

On `feature/stack-config`. `4d31f495`: `LibavIngest` reads a channel's stream, copies it into fragmented MP4 and cuts at
keyframes. Release build on build-6: `libav_ingest` 13 of 13, and the remux case that shares its test source 1 of 1. Every
fault put in was caught, the last two (a stop ignored, a cut off the keyframe) on 2026-12-25. Not tested: TLS verification, a real stream, a player.

`03e1f170`: a `PATCH` of `title` alone moves `sort_title` with it, unless someone chose one. Its case failed against the old
handler (3 checks) and passes with the new, on build-6. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- Live inputs: the channel session

On `feature/stack-config`: `LiveSession` holds one connection to a channel's source for all its viewers, connects again when
the stream is lost, and ends 30 s after a viewer last asked for something. `LiveIngest` is its port to what reads the stream;
only a fake implements it so far, so no real stream has been read. Release build on build-2: `live_` 93 of 93, 9 of them new.
Eleven faults failed 8 of the 9. The ninth, an answer that comes after the session is gone, can only fail under the address
sanitizer, at the gate. Nothing in the node uses the session yet.

## 2026-12-24 -- Live inputs: the shared window and the live playlist

On `feature/stack-config`: `LiveWindow` holds a channel's newest segments once for every viewer and gives the HLS live playlist
over them. Release build on build-2: `live_` 84 of 84, 10 of them new. Thirteen faults failed all 10. No player has read the
playlist yet, and nothing in the node uses the window. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- Live inputs: the plugin for HTTP sources, and its install

On `feature/stack-config`: `LiveHttpSource`, the program `macha-live-http`, and the install of it, `macha-live-runner` and the
filled-in units (CMake and `debian/macha.install`; the socket stays disabled). Release build on build-2: `live_` 74 of 74, 11 of
them new. Thirteen faults failed all 11 new cases; the first check of the program's last words had passed with its fault in, and
was tightened. A staged `cmake --install` put the four files in place and the program found `libmacha_core` beside it. Not run:
the installed units under systemd, the Debian package. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- The update blacklist covers all of our packages

With the maintainer's direct yes (twice: Tir and our repository's packages, then seven more projects), on the four live nodes in
turn: `Package-Blacklist` in `52unattended-upgrades-macha` matches every one of the 84 package names in our repository, and the
names of Tir, Anghammarad, Louhi, Hearth, Epona, Heimdall, Fintan and Ath packages, installed or to come. It matches no other
package apt knows on any node: the short names are bounded, so Debian's `libtirpc`, `lirc`, `athena-jot` and `heimdall-flash`
keep their updates. The files differ only in the reboot time. Each node's dry run was the same after as before; nothing was
restarted.

## 2026-12-24 -- Live inputs: the XMLTV guide and the streaming fetch

On `feature/stack-config`: `XmltvReader` (libxml2, in pieces, only the wanted channels and window), `CurlHttpFetcher` (streams,
ETag and Last-Modified) and `GunzipStream`, in the library `macha_live_http`. Release build on build-2: `live_` 62 of 62, and
one case added after it, passing. Ten faults failed all 11 new cases. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- node-e applies system updates itself

With the maintainer's direct yes: `20auto-upgrades` and `52unattended-upgrades-macha` as on live-c, the reboot slot at 04:30, and
`unattended-upgrades` 2.12. The dry run would upgrade one Debian package, haproxy, and refused `dannan-tools` as not an allowed
origin. All four live nodes now have it. Not yet seen: its first real run, due 2026-12-25 about 06:15 GMT.

## 2026-12-24 -- Live inputs: a configured hello and the M3U channel list

On `feature/stack-config`: Macha's `hello` carries the source's configuration; `parse_m3u_channels`; the protocol's own checks
offered to plugins (`live_stream_url`, `live_image_url`, `live_fitting_text`). Release build on build-2: `live_` 52 of 52. Seven
faults, one of them in the runner, failed the eight cases meant for them. The suite and the sanitizers wait for the gate.

## 2026-12-24 -- Live inputs: a plugin's sandbox

On `feature/stack-config`: `SocketPluginProcess` and the shared `PluginSocket`, `macha-live-runner`, the systemd templates and
`tests/live_sandbox_check.sh`. Release build on build-2: `live_plugin` 22 of 22; two faults put into the socket adapter failed
exactly its two cases. The sandbox check in the real units: 10 of 10, and 0 of 10 with the sandbox taken out. The whole suite and the sanitizers wait for the gate.

## 2026-12-24 -- Live inputs: the source that runs a plugin

On `feature/stack-config`: the `LiveSource` and `PluginProcess` ports, `LivePluginSource` (restarts, requests, protocol; 12
cases with a fake process and stepped time) and `PosixPluginProcess` (the child process; 6 cases with real children). Release
build on build-2, no warnings, 18 of 18. Five deliberate faults (the bound on an unended line, the rest after the restart
budget, the once-a-run log, inherited descriptors, ending the whole group) each failed only the case that covers it. Not
wired into the node. The whole suite was not run on it, and no sanitizer.

## 2026-12-24 -- Live inputs, first parts; the JSON nesting limit; a limit beside ids

On `feature/stack-config`, pushed to both remotes. `773462c9`: the live plugin protocol (12 cases) and the channel directory
(7 cases). `8d775f06`: `Json::parse` refuses a text nested more than 64 deep (`json_max_depth`); it goes out with 0.98.0 only
(the maintainer, 2026-12-24). `d8ac6573`: `items?ids=` takes a `limit` no less than the number of ids, asked for by Core.
Release build on build-2, no warnings: `live_` 24 of 24 (those 19 and 5 others the filter matches), `test_json` 3 of 3,
`test_the_items_route` 2 of 2. Five deliberate faults (depth check, URL schemes, header names, the directory's byte count,
`limit` beside `ids`) each failed only the case that covers it. The whole suite was not run on it, and no sanitizer.

## 2026-12-24 -- Catalogue lists sorted, paged and searched by the server

`8b7e6098` (ordering), `21830f17` (articles, `items`, `shards`, the articles setting, search, docs), `091a7cb9` (a playback
test's race) and the large-library case, on `feature/stack-config`. The contract is `docs/api.md`; the upgrade note is in the
CHANGELOG. Release build on build-2, no warnings: `catalogue` 130 of 130, `invariants` 23 of 23, `media_playback` 20 of 20,
then `catalogue_order` 22 of 22 with the window at 99,900 of 100,000. Each part was broken once and failed only the cases that
cover it. The whole suite was not run on it, and no sanitizer. In-title filtering is Core's, over its shard cache (the
maintainer, 2026-12-22). Measured on live-a that day: 12,456 items, the whole list 16.9 MB of JSON, 3.4 MB gzipped.

## 2026-12-24 -- The operator sets root's first password (CodeQL #2)

`c3f7a8f7` and `21d7a84b` on `feature/stack-config`, pushed to both remotes. `macha-users <state_path> <key_file> init`
asks for it and stores only its hash; a founding node with an empty account table refuses to start and names that command.
Release build and tests on build-2 with Dannan 0.13.1 and Dagda 0.6.1: red with the refusal taken out, green with it; suite
606 of 608, 31 of 32, 21 of 21. The three failures were test setup, mended; those groups then passed (`session` 16 of 16,
`lifecycle_record` 2 of 2). The whole suite was not run again, and no sanitizer has run on it yet.

## 2026-12-23 -- 0.97.3: unforeseeable multipart boundaries; the unit starts after the clock is set

The multipart/byteranges boundary comes from 16 bytes of the injected entropy source (a short draw fails the response);
0.97.2's boundary hashed the size and ranges, so content could contain it (RFC 2046). The unit orders
`After=time-sync.target`. Red on build-1: `http_ranges` 7 of 8 (`test_the_multipart_boundary_cannot_be_foreseen`); green on
build-2: 9 of 9, then the suite once, 607 + 32 + 21. arm64 deb built on build-6 in a trixie container, lintian clean, version
0.97.3, unit ordering checked in the package. Tag `0.97.3` on `main` (`d88ac844`, LLMS.yaml passes its checker). CI's format check needed a whitespace-only
commit (`10c3d34b`); then CI and CodeQL green on `develop` and `main`. Deployed to live-a, live-b, live-c on 2026-12-23
(each status ok at 0.97.3); GitHub release made.

After the deploy the apt repository answered 404: the apt web server's mount namespace held the dead FUSE connection. Fixed by
restarts and the coordinator's `PartOf=`/`After=macha.service` drop-in on all three nodes; the packaging note is on
`feature/stack-config`. Dependency update closed by the coordinator: Macha bundles no third-party code; actions bumped
(checkout v7, codecov v7, codeql v4) on `develop` `2c61d165`, CI 51415475168 and CodeQL 51415475096 green, no new alerts.
In the apt repository since the index of 2026-12-23 21:48:51Z: signature good, `Packages` matches it, and the served arm64 deb
has the staged SHA-256 (`978de89e...`).
node-e, left out of the first deploy by oversight, was upgraded from that repository at 22:06Z on the maintainer's yes: all
four nodes online at 0.97.3, status ok.

## 0.98.0's last mends (2026-12-11, `719f2595`)

Suites once on build-5, Dannan 0.14.1 and Dagda 0.8.2, 0 warnings: `macha-tests` 621 of 623, `macha-tests-runtime` 32 of 32,
`macha-tests-torrent` 21 of 21. The two that failed were faults of two new collector tests; corrected, both pass, run alone.
- **Starting node** (found-issues 25): 503 `node_unreachable`, reason `node_starting`, `Retry-After: 5`; a node that cannot
  ingest keeps its 409. `node_unreachable`, because the published core charges any other 503 to the healthy relaying node.
  Forced by a `TestGate` at the recovery's `metadata` stage.
- **Writer** (found-issues 30): the handle's destructor cancels its own puts and waits for them. Both cases forced and red
  once each: on the former destructor (`puts.active == 0`), and with the cancel and the wait reaching every put
  (`active == 1`, then "write cancelled").
- **Sibling head and collector** (found-issues 31): the inventory is dated by the head set's number (S), moved once per real change
  under the set's lock and read before the walk; `known_generation()` is S, or S + 1 while a peer's higher generation is not
  accepted here. Red on the old source: the same-generation and revision cases. 40 steady commits make 40 moves and 40
  inventories. The trace fixtures moved by one in that number alone.
- The two corrected tests: one now counts `conflict_live` as protected, as the collector does; the other sets a long
  `dead_after`, since `NodeRuntime::settle_remote_generation` drops a generation that no node present backs.
- **Control collector case**: its setup waits until no CONTROL claim is owed, up to 60 s (the store retries every 30 s).
- **Generation announcement**, read: found-issues 32, for the next release.
- **Signed `char` in Dannan 0.9.0 to 0.14.2**: none of our names is in its agreement; the hold on our amd64 packages is lifted.

## 2026-12-11 -- The GitHub workflows rehearsed on the build machines, in part

The workflow files' own commands at `1ec7d6c5`, in fresh `debian:trixie` containers on build-1, two cores. Passed: install,
checkout, format, SPDX, release build and tests (605 + 32 + 21); clang-tidy (64 minutes, 07:22Z); coverage (42 minutes, 08:05Z;
605 + 32 + 21, 85.6% of lines, 95.6% of functions); CodeQL's build (14 minutes, 08:19Z; `init` and `analyze` cannot run
there). Two runs were stopped by my watcher, not by a fault: the first when its claim ran out, the first sanitizer run
to yield build-2. The `deb` workflow's steps at the 0.97.2 tag: build, tests
(605 + 32 + 21), version check and lintian (45 minutes, build-1, 09:49Z; the upload step left out). The sanitizer part
(build-3, 09:14Z): 604 of 605, 32 and 21 passed, no sanitizer report; its one failure is found-issues 25, open in ACTIVE.md.

## 2026-12-11 -- The author-change fix (a file being written lost its tail)

`fix/author-change` at `06b22b8d`. A merge of two peers' heads that both lack this node's last commit gives the node a
new author id; around a commit that erased the accepted number, the mount took an older view for a removal, and
the later writes were dropped although `close` had answered success. A commit now hands its own number to the mount
(`MetadataDelta::mutation`, never encoded) and the replica keeps the last accepted number in memory across a change of
author. `author.meta` and the FUSE journal are unchanged. Build-2, release build, Dagda 0.8.2: 613 + 32 + 21 cases
passed (06:27Z), eight of them new. With both parts out, the real three-head merge and both author cases failed (the author
cases: 2097152 bytes found of 4194304 written); with either part alone the mount cases pass; only a unit test fails
without the second part, and none fails without the first alone. The restored-node cases (first act a merge, with and
without the marker) pass with and without the fix: they guard, they do not prove. No sanitizer, lint or tidy run yet.

## 2026-12-11 -- 0.98.0: the refused-store test, on Dagda 0.8.2

Passed on build-2, 03:59Z to 04:06Z, one core (`tools/refusal-test.py` at `7be197e8`; the same deb as the upgrade test,
sha256 `3e7c6c29...`; `logs/refusal-run3.log`, node logs in `refusal-7be197e8/`). One node of three refused by 0.98.0, both
peers on 0.97.2, in three cases: unknown layout; unreadable last frame in the claims journal; the same, killed 80 ms after
the start with DATA not recovered. After each, every complete object and the claims journal were the same, only the
planted 60-byte torn tail was cut, and 0.97.2 served again under its own id with every file right (187 at the end, read on
each node alone). Standing conflicts on every node: 0 after each case. Accounts made on the refused node in the first
two cases, and on a peer in all three, signed in on both peers. Errors in the logs: only the refusals, two lines each. The
first two runs ended on the script's filter and on a yield; the second showed two conflicts the script had made by
changing one file through two nodes without a wait.

## 2026-12-11 -- 0.98.0: the upgrade and rollback test, on Dagda 0.8.2

Passed on build-3, 03:22Z to 03:46Z, one core: 0.97.2 to `0.98.0+git.gafe8a93` (deb sha256 `3e7c6c29...`) and back, three
nodes in containers. Up one at a time; one back with two on 0.98.0; all three back; every file right after each stage and
on each node alone (165 at the end). No start cut its claims journal or changed its custody file. With a node absent,
0.98.0 left debts; 0.97.2 opened that store, served it and left the record unchanged, and 0.98.0 then still named 28
objects and 83 CONTROL debts. Not shown: that the collector finishes by itself (it was woken at each look), whether
dannan-tools 0.14.1 reads 0.12.4's custody (asked while macha ran), and writes during a node's way back. The five runs
before it ended on faults of the script or the gate. Committed as `bff727ed`, with the CHANGELOG's downgrade item put right.

## 2026-12-11 -- 0.98.0 gate: package, on Dagda 0.8.2

Passed at `afe8a930` in a clean `debian:trixie` container on build-3, 03:19Z: `0.98.0+git.gafe8a93` arm64, sha256
`3e7c6c294531f648ff2451096101b0445772de39d1d535089fb74a908c49b82a`, lintian clean, every ffmpeg dependency at Debian's
epoch 7. The step itself ended with 1 on a last `chmod` of files the container does not own, since corrected; the package
was complete before it. The earlier package, of `42364814`, took Raspberry Pi's ffmpeg (epoch 8) and could not be
installed on Debian. Not the staged file: that is built on Dagda 0.8.5.

## 2026-12-11 -- 0.98.0 gate: fuzz

Six targets of 600 s each at `6c29da6c` on build-2 (Dagda 0.8.2, one core), no findings: auth_records 1,457,821 runs,
catalogue_snapshot 3,901,853, epub 2,349,341, http 8,394,840, json 1,827,806, mobi 4,993,392. The run was stopped after
the fourth target to yield the core; json was begun again and ran its whole time. No file in `src/` has changed since.

## 2026-12-11 -- 0.98.0 gate: clang-tidy and coverage; LLMS.yaml on the default branches

- clang-tidy 19 at `6c29da6c` on build-5: 109 of 109 files, no findings.
- Coverage at `42364814` on build-5: 605 of 605, runtime 32 of 32, torrent 21 of 21; lines 85.6% (43664 of 50995),
  functions 95.6% (3802 of 3976). It was 82.8% of lines at 0.95.5.
- `LLMS.yaml` published on the default branches with the maintainer's approval, one commit each, both servers: macha
  `main` `55f3f673` (describes 0.97.2), dannan-libtorrent `develop` `386f5a5`, whose CI passed. Both pass the format's checker.

## 2026-12-10 -- 0.98.0 gate: ASan+UBSan

- In full at `6c29da6c` on build-2: 604 of 605, runtime 32 of 32, torrent 21 of 21; no report about Macha.
- The failure, `test_ingest_torrent_jobs_visible_and_actionable_from_non_owning_node`, is a race in GCC 14.2's libasan:
  a starting thread's record and a `dlopen`ed library's list of globals come from one unlocked allocator. Repeated alone
  it failed on run 7, and the core shows the plugin's list written over the thread's record; with
  `report_globals=0` it passed 80 of 80. The first crash, in the full run, left no core and is taken as the same.
- The evidence that it is libasan's. The stopped thread is in `asan_thread_start`, `AsanThread::ThreadStart`,
  `ThreadRegistry::StartThread` (`sanitizer_thread_registry.cpp:316`, status not `Created`). Its `AsanThreadContext`
  holds `ListOfGlobals` nodes whose globals are `torrent_disk_io.cpp`'s; only libasan writes either. In GCC 14.2's
  source, `GetAsanThreadContext` and `RegisterGlobal` both use `GetGlobalLowLevelAllocator()`, which has no lock, under
  `mu_for_thread_context` and `mu_for_globals`. The core does not catch the other thread in the act: the registration
  had already returned.
- The rate before: 1 failure in 7 runs alone, and 1 in the one full run. That is too few for a rate, so the passes
  alone prove little; what removes the fault is that a plugin no longer registers any globals.
- A workaround, not a fix of the race, accepted as that by the coordinator: no build checks plugin globals now
  (`tests/TESTING.md`). It goes when Debian's GCC carries a fix.
- Worked around at `56c36dfc`: plugins are compiled with `--param=asan-globals=0` (GCC, address only). With the default options
  the case passes 80 of 80, and the groups that load plugins pass: hydration_catalogue 74, rpc_cluster 43,
  service_root 14, fuse_subsystem 7, subsystem_supervisor 4.

## 2026-12-10 -- 0.98.0 gate: lint

- Format and SPDX checks green at `6c29da6c` on build-2. The first run, at `e1790057`, found one comment over the
  column limit in `src/cluster/dannan_bridge.cpp`; only that comment changed, so TSan's result stands.

## 2026-12-10 -- dannan-libtorrent on GitHub; 2.0.11-1 for amd64

- Public on the maintainer's word, after its files and history were checked; CI on develop and main only.
- Run 48636942787 at `328f91d`, green on amd64 and arm64: libtorrent's tests 106 of 106, lintian clean, the installed
  packages used by the consumer. The run before it failed 16 tests for want of Python in the container, now a build
  dependency. The three amd64 debs match the build's `.changes` and are staged for apt.

## 2026-12-10 -- GitHub and the forge compared; squash-merged branches removed

- Every branch (9) and tag (183) on GitHub was on the forge at the same commit. No branch was an ancestor of develop.
- Deleted from both servers and locally on the maintainer's word, all squash-merged by `f4aaa422` (0.97.0):
  `feature/integration` `d3b7e57c` (the squash's tree is this tip plus three files already on main); its ancestors
  `port/dannan-dagda` `64980b54`, `feature/copied-video-plan` `f5b34011`, `feature/fuse-extents-on-open` `c1a8a832`,
  `feature/match-fixes` `9b2a0a8f`, `feature/skip-segments` `683118b8`; and, every changed line traced into develop,
  `feature/allocator-gauges` `2b4a6530` and `feature/classifier` `0bb8b208`. The tips are in
  `build/squash-merged-branches-2026-12-10.bundle`, never to be pushed after the history rewrite.

## 2026-12-10 -- 0.98.0 gate: TSan

- The full TSan suite is green at `e1790057`: 605 + 32 + 21 cases, no report, on build-1, with Dannan 0.14.1 and Dagda
  0.8.2 built under TSan too.
- The one report of the first run, in `media_playback/test_playback_probes_once_and_replays_idempotent_creates`, was
  false: libstdc++'s reference counts are invisible to TSan. Probes without Macha code (`build/gate-098/eptr_probe.cpp`,
  `probe2.sh`, 400 rounds a mode) show a copied exception still reports on its shared message and one rebuilt from its
  values does not; ASan is clean in every mode. `32a7f582` rebuilds each request's failure from its values.

## 2026-12-06 to 12-07 -- Release 0.97.2 (`main` `30cfa293`, tag `0.97.2`)

- Carries the split AC-3 seek fix (found-issues 0), the RFC 9110 range fix (27) and the Ath map; a patch on the
  maintainer's word. Gate: release build clean, suite 605/605, runtime 32/32 on build-5; sanitizers on CI, run
  47725516141 on `develop` `1edc4fd7` green (format, tidy, release tests, ASan, UBSan). Two layout-only CI fixes
  after the tag (clang-format 19 `b2fd870d`, clang-tidy `1edc4fd7`) are on `develop` for the next release.
- arm64 deb built in a trixie container on build-5, lintian clean; signed and published by the maintainer.
- Deployed 2026-12-07 with `apt install macha`, one node at a time: live-a (health ok in ~65 s), live-c (~20 s),
  live-b (~30 s); FUSE mounted, no warnings. `develop` merged into `feature/stack-config` (`f2e80813`).

## 2026-12-06 -- the AC-3 and range fixes, the Ath map, the scrub, dannan-libtorrent, the forge mirror

- Split AC-3 seek (found-issues 0): invalid-data packets after a seek are dropped with one WARN per stream, as ffmpeg
  does (`fix/split-ac3-seek`); the runtime case was red on `main`, green on the branch.
- Byte ranges follow RFC 9110 (found-issues 27, the maintainer: "Serve the ranges"): several ranges served as `206
  multipart/byteranges`, unusable headers ignored (200), 416 only for a valid set with nothing satisfiable, 64 specs
  at most, merged and sorted, a deterministic boundary (`fix/http-multirange`); 7 new tests, red 3 on `main`;
  suite 605/605, runtime 31/31 on build-5.
- The Ath map (now `TODO/2026-12-06-ath-map.md`): Macha's storage, metadata and media-id model for Ath's cutover; Ath answered its
  eleven questions; the settled decisions are in ACTIVE.md.
- Identifying data scrubbed (the maintainer: rewrite and force-push): the session's commits on
  `feature/stack-config`, `fix/split-ac3-seek` and `docs/ath-map` rewritten with filter-repo, tip trees unchanged;
  rules and old tips in `build/scrub-2026-12-06/`.
- dannan-libtorrent 2.0.11-1 (its own `TODO/COMPLETED.md`): published by the maintainer; signature and all 13
  debs' hashes checked, with Dannan 0.14.1 (arm64, amd64).
- The forge mirror (2026-12-07): macha (every branch and tag) and dannan-libtorrent (created private)
  pushed, no refusals.

## 2026-11-24 to 11-29 -- 0.96.2, the heap profile, the history purge, a playback diagnosis (`port/dannan-dagda`)

- 0.96.2 (`9e14c4a4`): glibc's own account of the heap in the observation log (`allocator_*` gauges); live on all
  three nodes from 2026-11-24 19:35Z. It showed 630 to 990 MiB of live heap no gauge counted, not fragmentation.
- The heap profile (heaptrack on live-c, 2026-11-25): the FUSE frontend's doubled extent lists, 181 MB of a 793 MB
  peak (found-issue 23, fix chosen); the other large users sent to Dagda and Dannan with the mechanism.
- The history purge (2026-11-25, the maintainer: no copyrightable material): all 1,148 commits and 180 tags
  rewritten with invented titles, names and metadata, binary fixtures rebuilt (`lanterns.epub`,
  `cup-full-of-ink.mobi`); the rewritten tree built and passed 586 / 28 / 21 on a Pi; a scan of every blob and
  message found no real name left (a public-domain play excepted); force-pushed. Backup bundle and old-to-new maps
  with the maintainer.
- The stutters and slips a viewer reported on live-b (2026-11-28) traced to copied video planned as a transcode
  (found-issue 24), with delivery, the uplink and live-b's undervoltage ruled out by its logs; plan written.

## 2026-11-22 to 11-24 -- 0.95.2 to 0.96.1, the diskA clean-up, a third live node (`port/dannan-dagda`)

- Post-cutover: the cutover check on live-a (1,624,424 extents all held by a reachable node), then
  `maintenance.collect_garbage: true` on both nodes; samplers stopped and the cutover kits cleared.
- 0.95.3 to 0.95.6: the import submits each hint once; the genesis password file durable; Status shows each node's
  control storage and the nearly-full condition; a failed catalogue install backs off; two unlocks of freed memory
  fixed (FUSE inode reclaim, playback idempotency), the heap corruption under load gone; Torznab and ingest fixes.
- 0.95.8 and 0.95.9: remuxed segments match their playlist; torrent intents and search fixed. 0.95.7's catalogue
  envelope was taken out again (held for Core, `CLIENT-CONTRACTS.md`).
- 0.96.0: repinned onto Dannan 0.11.1 and Dagda 0.4.0 (repair's transfer buffers from Dannan's pool, bounded at a
  third of the retained-memory budget).
- 0.96.1 (`e3462962`, from `feature/classifier`): `Season N Episode NN` and `S01 - E02` are episodes; running numbers
  before a series dropped; bundle folder names cleaned; a span of years dated by its first; an extras folder never
  names a series. Suite 584/584.
- The diskA audit and import on live-a: 13,791 media files audited; the missing imported; samples, trailers and
  extras removed (875); TV reorganised to `/TV/<Show>/Season NN/` (621 moves, 91 duplicates, 1,066 empty folders);
  603 + 2 episodes and 185 music tracks matched by script (`build/diska-audit/`); the Callrigger and Facerigger
  DVD images copied in and verified; the disk then reformatted on the maintainer's word and reused for live-c.
- live-c joined (2026-11-24): its own site (site-c), own DNS updater and TLS proxy; the cluster at 28 TiB, three
  sites, two copies each.
- Coverage measured once (0.95.5): 82.8% of lines, 92.9% of functions; 31 dead functions removed.

## 2026-11-20 to 11-22 -- the cutover, and the repair OOM fixed (`port/dannan-dagda`)

- 0.95.1 (`906aeba`): the short file fixed in Macha and Dagda; a stopping node closes its routes before it stops what
  they reach (a use-after-free the sanitizer gate found). Suite 554/554; the sanitizer gate run once, on the
  maintainer's word.
- The store cutover, 2026-11-20 to 21 (`2026-11-18-cutover-runbook.md`, "Done"): both live nodes migrated to layout
  v19 and serve 0.95.1 on Dagda 0.3.2 and Dannan 0.9.2; read samples of 149 GiB and 99 GiB, no failures.
- The OOM on live-a, 2026-11-21 22:21Z and 2026-11-22 01:08Z: repair's burst followed a network estimate misread to
  15 to 20 GiB/s and read every planned object before sending. Stopgap `max_bandwidth: 16M` on both nodes. Fixed by
  Dagda 0.3.3 (the estimate's sampling, a bounded push window) and Macha 0.95.2 (`ffee93e`: the window is an eighth of
  the retained-memory budget; 556/556). Deployed 2026-11-22, live-a 12:23Z, live-b 14:28Z; the stopgaps removed.
  live-a held 0.97 to 1.20 GB through 76 GB of repair.

## 2026-11-19 -- Macha on Dagda 0.3.1, and the cutover rehearsed (`port/dannan-dagda`)

- `b4f864d`: `find_package(dagda 0.3.1)`; install guides, `docs/configuration.md` (`idle_bandwidth_fraction` applies
  only while a higher class is present), CHANGELOG. The yield test's peer held off by `max_bandwidth`, since an idle
  node no longer heeds its fraction. 545/545 on build-3. Deploy tarball rebuilt (sha256 `5673bfc4...0002`).
- Rehearsals R1 to R4 on build-3 and build-4 with the tarball and the cutover scripts unedited, every file checked by
  sha256: one node end to end; kills of each pass and of the migration, finished by rerunning; rollback by
  `--reverse` after the install; two nodes in the maintainer's new order (live-b serving while live-a migrates). All pass.
  Results in the runbook. They found the short file (`archive/2026-11-19-short-file.md`), a FUSE defect older than the port.

## 2026-11-17 to 11-18 -- the port's steps 1 to 4 and the suite down to four (`port/dannan-dagda`)

- Released by the maintainer 2026-11-17. `c5fbbb4`: Macha's `LocalStore` and all that stood on it deleted, with the contract
  twins, `ActivityClocks`, `DataResourceArbiter` and the device monitor; `macha-metadata-dump` on Dagda's
  `LocalStore`; one startup progress (Dannan's, handed to the store node); the store's message types registered by
  Dagda's node alone. `8b40c4a`: an API request during startup no longer crashes the HTTP reactor on the store
  node's activity clock. `b26fb55`: Status's repair section shows `offer_bytes` and `in_flight`. `71e69e1`: test
  nodes keep key custody. `592caf5`: the reachability provider always registered, `collect_garbage` gating only the
  sweeps (the maintainer's ruling); a failed plane read from the node's readiness. `f096f3c`: `BareNode` ends its recovery
  before it stops the store node. `7b259bd`: Dannan 0.9.2; the decision trace handed to the store node (the six
  trace fixtures pass unchanged); the server's refresh at the heartbeat; memory owners clear of Dagda's; the
  stand-in peer registering the store's types. `b93e4bf`: two test waits.
- The suite on a Pi: 177 failed on the first run, 4 on the last valid one (540 passed), by fixes on both sides.
  Dagda's, each with a case seen failing first: the state layout beside its host's files (`8b544d6`), a failed
  plane marked as it fails (`97a5bed`), a stop during an open (`fbdd50a`), claims on `write_copies` holders
  (`8398ec4`), `Node::local_due()` (`e6418ce`), the arbiter's pressure wait (`053ee6e`). The first triage is
  `archive/2026-11-17-port-suite-triage.md`.
- 173 cases retired against named library cases (`2026-11-16-test-retirement.md`).
- Both live `macha.yaml` files load under the port's loader with no unknown key (`build/cutover/config_check.cpp`);
  the cutover runbook written (`2026-11-18-cutover-runbook.md`).

## 2026-11-14 to 11-17 -- the store port on `port/dannan-dagda` (compiles; no full suite yet)

- R1 to R6 and most of R7: Macha's root over `dagda::Node`; reads, writes, publication, hydration, metadata, the
  claims barrier, the reachability provider, catalogue, torrent and ingest through `dagda::Context`; Status, adverts
  and telemetry from Dagda's figures. Macha's distributed store, storage server, pool, cache, survey, claim walk and
  retention ledger deleted (`deceac1`); 171 cases retired against named library cases
  (`2026-11-16-test-retirement.md`). Every commit compiled on build-3, GCC, warnings as errors.
- `46c61ba` (2026-11-17, on the maintainer's ruling): each directory a durable write makes is synced into its parent
  (`durable_create_directories`); the hint queue and metadata replica make theirs the same way. Found by Dannan in
  its copy. Its case and the existing durable-file case pass on build-3.
- Reviews for Dagda's repair redesign (2026-11-16 and 11-17): the benchmark design and driver, Macha's side of the
  baseline (the holder pushes while the joiner pulls the same objects; small objects bound by the 16-call budget),
  the inventory timing in Macha's pass, stages 3 and 4 against the port. Detail in
  `archive/2026-11-17-ACTIVE-before-rationalisation.md`.

## 2026-11-12 -- 0.94.0: the cluster transport is Dannan's

- The first of the port's two cutovers. `NodeRuntime` is a facade over `dannan::Node` (0.5.3); Macha's `RpcClient`,
  `RpcServer`, `SecureChannel`, `MessageAssembler`, `PublicConnectivity`, the roster file and the TEL3 codec are
  gone; every call names its deadline; one retained-memory ledger, the node's; `dannan-import-macha` converts the
  state files and keeps `*.macha` for rollback. 56 tests retired, each against named Dannan 0.5.3 cases
  (`2026-11-08-port.md`, the retirement table).
- live-a gate at `28ef6db`: 713 + 20 (GCC, arm64, warnings as errors). Deployed 2026-11-12, live-b 10:59Z,
  live-a 11:00Z; met over Dannan's control lane at 11:00:35, `replicas=2/2` writable, repair into live-b 6.0 MB/s
  with no viewer (0.93.6: 3.3 to 3.9), zero WARN or ERROR in the first minutes.
- Then (same branch): the CI kit (`ba173f3`), the whole tree under clang-format 19 (`08d7aa4`), clang-tidy clean
  (`ffc908c`, `0fefebe`); its ASan stage found the playback start leak (ACTIVE).

## 2026-11-10 -- 0.93.5 and 0.93.6, on develop before the port

- 0.93.5: a damaged `history.log` frame loses only itself (`9153011`); a failed read cuts nothing (`98b816d`).
- 0.93.6: a repair step that yielded to a viewer wakes the loop again (it had slept up to 31 h). live-a gate
  755 + 20 + 21; live on both nodes from 2026-11-10 20:18Z until 0.94.0.

## 2026-11-05 -- 0.91.1 to 0.93.4, the two-node cluster

- The second node (live-b, site-b) joined 2026-11-03; ebooks (0.92.2), the trace P0 (0.92.4), the removal of
  the inline-namespace migration code (0.93.4, tagged). Each in `CHANGELOG.md`; the handovers of the time are in
  `archive/2026-11-05-ACTIVE-before-rationalisation.md` and `archive/2026-11-08-ACTIVE-before-rationalisation.md`.

## 2026-10-14 -- 0.91.0: a single node, complete

- Operator: development pauses until a second node is back; Macha works
  as a single-node system. 0.91.0 is 0.90.96's code, named: `develop`
  merged to `main`, tagged `0.91.0`, installed on node-f. The handover is
  at the top of ACTIVE.

## 2026-10-14 -- 0.90.96: the availability survey is by trie diff only

- Replication-by-diff stage 5, survey half: the roll-up, tree survey, memo,
  `tree_holdings` (now 501) and `outside_namespace` are gone. What this node
  lacks is the inventory's referenced set joined against its held union; a
  peer that fails its diff is `unknown` and the last `unavailable` stands.
- The node-f gate caught the survey running before the inventory stage it now
  reads (a maintenance trace grew a repair step); it runs after it, before
  repair. Gate 659 + 19 + 21 (14 tree tests retired, 1 added).
- Installed on node-f (18:43Z): `referenced=1011452 local=353662
  unavailable=657790 method=diff`, nine seconds after writable.
- `availability/test_two_nodes_survey_what_neither_holds` missed its 20 s
  wait once on the laptop (1 of 4 runs; passed alone and 3 of 3 repeated).

## 2026-10-14 -- 0.90.95: a node with several disks is surveyed by trie diff

- Operator 2026-10-13: Macha is multi-backend by design, so stage 5 may not
  drop nodes with several DATA disks. A node's held trie is now the union
  of its disks' tries (`TrieUnion`), with the summaries one trie over the
  same ids would have; its root is the holdings identity. Nothing stored or
  journalled; only subtrees several disks hold differently are worked out,
  and each union reuses the last one's where the disks are unchanged.
- The wire's 501 `several_held_tries` is gone; no client API change.
- Gate on node-f 672 + 19 + 21. Installed on node-f only (17:54Z): writable,
  `peers=0 method=diff local=377868 unavailable=657787`. node-f has one DATA
  disk and no peer, so the several-disk union is proven by the laptop
  tests only.
- node-f crashed mid-build at 15:39Z and left three empty test objects; the
  first gate ran 644 tests and passed. After a crash, check the count.

## 2026-10-13 -- 0.90.94: what only an unreachable node holds is unavailable

- node-c dropped out at 11:28Z (compromised); node-f kept its 11:01Z survey
  (0.90.51's rule) and showed node-c-only titles as playable. A node with
  no host in reach now surveys alone (operator: an unreachable node's
  extents are unreachable). On node-f after the install: `peers=0
  method=diff unavailable=659602`; the API root reads 697,998 of 1,072,291
  extents unavailable, the rest local.
- One definition of unavailable: the survey waits for the first inventory
  instead of falling back to the tree (which left out 442 catalogue
  objects); a survey a peer could not finish keeps the last unavailable set.
- Announced to Core first; Core found no conflict and holds three client
  notes (web queue drops unavailable titles for good, phone download
  records keep availability, TV detail screen never re-reads it).
- Gate on node-f: 670 + 19 + 21 passed. Installed on node-f only.

## 2026-10-12 -- 0.90.88 to 0.90.93: three answers, and repair's fairness

- **A refusal says whether asking again may help** (0.90.88; operator:
  three answers, HTTP numbers below as above): every RPC refusal carries an
  HTTP status and a snake_case code; a fetch is `ok`, `not_found` (every
  online peer that might hold it says no) or `try_later`; repair counts
  only `not_found` and backs off 1 s to 10 min on `try_later`, at once on a
  membership or disk change; nothing is pulled while no disk is online.
  node-f's 352 + 1 + 55 unsourceable after the power cut were all survey gaps
  and shutdown refusals; the power cut lost nothing (201,372 unavailable
  before and after).
- **A push waits for a peer that cannot say** (0.90.89), and **a busy peer
  still says what it does not hold** (0.90.91): absence is an index lookup,
  final with every disk online; only "held" needs the validating read.
  0.90.89 alone stopped node-c's push to a busy node-f (17:40Z to 18:58Z).
- **The torrent loopback-only WARN judged after the sockets settle, and the
  FUSE durability counters counted before the wake** (0.90.90; the latter a
  gate failure, 1 in a full run, 0 in 20 alone).
- **The pull has its own share of a repair step** (0.90.92): after an
  unclean stop node-f's push had examined 57,082 objects and its pull none in
  29 minutes; node-c's pull had not run in any reading that day.
- **The torrent backend re-checks whether staging shares a DATA disk**
  every 30 s (0.90.93); node-f decided "another device" before its USB disk
  mounted.
- node-f lost power mid-gate and recovered by itself (USB disk absent at
  start, online 55 s later); two deliberate unclean stops also recovered by
  themselves. The 13:52Z abandoned speculative waits were not reproduced
  on a 7.3 min cold rescan.

## 2026-10-12 -- 0.90.87: the unmatched list is cluster-wide; the audit's API changes

- **Every node lists every node's unmatched files** (0.90.87): both nodes
  list the same 611 after the deploy (674 and 614 of 748 before; files
  bound on either node dropped); any node acts on any id.
- **The acquisition audit's three API changes** (0.90.87): one
  `catalogue.state` rule for an ingest and its torrent; a remote job's
  `GET` asks its owner (`catalogue.items` null when it cannot); torrent
  search in provider order.
- **Announced to Core** with the unannounced 0.90.64 `try_later` on the
  account routes. Core checked core and all three clients, found no
  conflict, and made the password-setting user writes retry on `try_later`
  (core 76ac705, next core release).
- Gate on node-f: 665, 19 and 21 passed. node-f lost power mid-gate and came
  back by itself: the USB DATA disk was absent at start and online 55 s
  later, metadata writable throughout.

## 2026-10-09 to 2026-10-12 -- 0.90.70 to 0.90.86 (summary; the CHANGELOG has each)

- The memory limit shrinks, never refuses (0.90.70).
- Replication by diff, stages 0 to 4 in part: one holdings identity
  (0.90.71); the survey diffs held tries (0.90.72 to 0.90.74); repair's
  push measured (0.90.75: the path, about 1.3 MB/s, is the limit) and fed
  by what peers lack (0.90.76); catalogue objects nobody holds are
  unavailable (0.90.77).
- A missing local replica is not ready, not a failure (0.90.78).
- Ingest: re-bases when a merge rolls its partial back (0.90.79); nothing
  staged without its staging directory, announced (0.90.80/81); resumes
  after a stop mid-put and a merge names its conflicts (0.90.83); a pause
  or cancel stands over a failing ingest (0.90.84).
- A failed convergence run retries once things settle (0.90.82).
- A reverse dial logs without holding the client (0.90.85); a release's
  cover listing is fetched once (0.90.86).

## 2026-10-09 -- 0.90.68 and 0.90.69: lock audit finished, one memory budget

- **A dial in flight is waited for no longer than a dial** (0.90.68), the
  lock audit's last two holders traced.
- **One memory budget, every part reported** (0.90.69). First readings a
  few minutes after start: node-f RSS 517 MiB, node-c 471 MiB; in flight 0 to
  8 MiB of 768; metadata cache 0 of 512 (empty after a start); ledger
  caches 64 (their share); catalogue 16.

## 2026-10-09 -- 0.90.67: tombstones out of the head record

- **Tombstone batches** (0.90.67): node-f's maintenance moved the 46,092
  inline tombstones into 64 batches at 14:09:07Z; node-c's head record went
  from 2,665,933 to 87,546 bytes; both nodes on head 76537, no errors.

## 2026-10-09 -- 0.90.64 to 0.90.66: control must never wait

- **One limit for every password hash** (0.90.64): sign-ins and
  password-setting account changes share `PasswordWork`; `429 try_later`
  on the account routes (recorded in CLIENT-CONTRACTS, to announce).
- **A commit's metadata mutations go first** (0.90.65): control-class
  mutations ahead of background history imports; a quarter of the queue
  kept for control.
- **Job traffic and head repair are not control** (0.90.66): job polling
  and the torrent coordinator as loader work, a user's ingest action as
  viewer work, head repair as speculative. Only the deploy's transition
  window refused the new classes (10:35:26 to 10:35:31Z), none after.

## 2026-10-08/09 -- 0.90.57 to 0.90.63: ledger stage 2 follow-ups, a control fix, stage 4

- **The held ledger checked against the disk** (0.90.57, paced by time in
  0.90.58, resuming after a restart in 0.90.60): a directory at a time, a
  pass a day; no corrections in the partial passes so far.
- **A first-start seed holds no write up** (0.90.59).
- **Metadata journal compaction holds no reader** (0.90.61, ACTIVE 2 item 6).
- **Thawed trie views** (0.90.62) and **horizons as views of on-disk
  reference counts** (0.90.63): the five in-memory copies of the referenced
  set are gone; a restart of node-c used the saved counts and walked
  nothing.

## 2026-10-08 -- 0.90.55 and 0.90.56: the object ledger, stage 3

- **Retention claims in the ledger** (0.90.55): one `ObjectTrie` a class
  under `retention/ledger-{data,control}`, `claims.log` their journal,
  prunes journaled, trie values byte strings (format-1 held ledgers
  rewritten at open, not reseeded). Migrated at the first start: node-c
  651,024 DATA and 159,897 control records, node-f 42,441 and 96,048.
- **A start replays little of the log** (0.90.56): checkpoint at 4 MiB of
  log and after a start's replay. 0.90.55 had replayed node-c's 8.8 MB log
  on every start (7 s from cache scan to metadata ready, against 2 s on
  0.90.54); on 0.90.56 the first start replayed it once and removed the
  shard files, and the next start took under 1 s for that span.
  Not measured: resident memory against 0.90.54.

## 2026-10-08 -- 0.90.53 and 0.90.54: the object ledger, stages 1 and 2

- **The trie and its journal** (0.90.53): `SealedJournal`, the one
  crash-safe journal the retention store (moved onto it unchanged; both
  nodes' real journals replayed cleanly) and the ledger share, and
  `ObjectTrie`. Measured on node-f with 2,024,000 records: open with a
  near-full journal 262 ms, cold lookup 7 us, cache 33 MB, 86 MB on disk.
- **A restarted store knows what it holds** (0.90.54): each store's held
  ledger, seeded from the first start's walk (node-c 840,507 objects in
  2.8 s, node-f 235,400 in 0.4 s), then read at every start. A node-c
  restart at 14:08:07Z walked nothing; node-f's survey failed once while
  node-c's service started (14:08:11) and was whole from 14:09:15. Before:
  17 to 20 minutes of failed surveys after each restart (0.90.51), nine of
  partial answers with the kept roll-up (0.90.52).

## 2026-10-07/08 -- 0.90.44 to 0.90.52

- **Control's commits timed in the observation windows** (0.90.44):
  `metadata.*_sync_us`, `fuse.journal_sync_us`,
  `durability.barrier_us.<dir>`. Under 20+ torrents the control store's
  barrier was mean 0.6 ms (max 3.3 ms) on node-c and 1.5 ms (max 70 ms) on
  node-f.
- **The lock audit of control's paths, six hazards fixed** (0.90.45 to
  0.90.49), each with a test that holds the slow part (an fsync held by the
  test binary's interposer, or a probe against a full accept queue) and
  reads meanwhile; the checkpoint test was shown to fail with the old
  locking. The metadata checkpoint is written after the replica's lock is
  released on every runtime path; account changes hash and write off the
  table lock and a replicated set is written once; the connectivity probe,
  the roster and the inbound resolution are written off the locks `/status`
  reads; `/api/v1/health` is answered by the HTTP reactor itself, the
  control lane has four workers and password checks are capped below them;
  messages of 64 KiB or less keep a reserve of a peer session's queue.
- **Repair never deletes a copy it has nowhere to send** (0.90.50, data
  loss). A node hosting no extents and knowing no host had zero owners for
  an object, so "enough owners hold it" held vacuously and repair deleted
  its copy. The condition was as old as repair. The drain test that failed
  on node-f about 1 run in 25 was this: 5 of 120 on 0.90.46's code, 120 of
  120 passing after. Exposure: node-f did not host from 2026-09-15 to 09-24;
  since then a hosting node is its own owner and the target is never zero.
- **A survey that could ask no host calls nothing unavailable** (0.90.51).
  At 20:55Z on 2026-10-07 node-f published 686,296 unavailable extents
  against about 204,000 true, from a survey that asked no peer while node-c
  dropped out of its active set; a node that knows other hosts but can
  reach none now keeps its last survey and retries. The test fails without
  the fix.
- **A restarted node answers its peers at once** (0.90.52). Peers were
  refused ("holdings are not rolled up yet") for 17 to 20 minutes after
  each node-c restart, while its presence index warmed (1,180 s, 807,076
  objects), and node-f's reads of extents no node holds waited 6 to 16 s for
  their refusal. The roll-up of a stored tree is kept at
  `availability/holdings.bin` and answered from until the node rolls up
  again; dropped on any loss. Confirmation across a node-c restart is ACTIVE
  section 0. A survey's failed peer is logged with the peer's reason.

## 2026-10-07 -- 0.90.39 to 0.90.43

- **Bulk writes keep no backlog for a control commit** (0.90.43). Write
  staging starts writeback every 8 MB and waits for the previous window; a
  cache object or spilled fragment starts its writeback once written.
  Measured on node-f's root filesystem, a small fsync every 0.25 s beside an
  8 GB writer: plain, p50 4.5 ms, 7 over 50 ms, max 3.4 s, peak dirty
  1,880 MB; with write-behind, max 53 ms, peak dirty 16 MB, the writer as
  fast (20 s against 19). The median rose to 37 ms while the writer ran
  flat out: each fsync waits for the window in flight. A smaller window
  would lower it.
- **Abandoned write files cleared at startup** (0.90.42). node-c removed
  23 files left by the crashes of 7 and 9 September on its first start
  (70.8 GB logical, sparse; the root filesystem went from 59 to 34 GB
  used). node-f had none.
- **A response still draining is viewer work** (0.90.40, 0.90.41). The
  HTTP reactor notes a served request's class with every send, and each
  socket holds at most one unsent chunk, so presence follows the client's
  link. A direct-play movie from node-c at node-f's site, 16:08Z: both nodes
  saw the viewer throughout (`viewer_idle` under 4 s at every window end),
  repair dropped from about 50 MB/min to 8 to 25, Macha's unsent bytes
  stayed at 230 to 327 KB; the operator: fast and trouble-free. Before, a
  viewer was present for 2 s per chunk read and repair took the link back
  in every pause.
- **BBR on peer sockets** (0.90.39): control's round trip on node-c from
  295 to 451 ms to 85 to 122 ms under repair (floor 77 ms).

## 2026-10-06/07 -- 0.90.35 to 0.90.38

- **One definition of work class** (0.90.35 to 0.90.38,
  [design](archive/2026-10-06-one-work-class.md)): one `WorkClass` and one mapping
  from the frame, read by DATA admission, the activity clocks, the memory
  ledger, the pacing and status; every API route but the four control
  routes is viewer work and marks a viewer present; allowed waits are said
  apart from class; a request's class is carried down its DATA work.
  Measured on node-c against a web client polling once a minute: repair
  steps ending with a viewer present are cut short (2.4 s, 3.0 MB against
  3.7 s, 4.6 MB), and repair holds 3.3 GB/h against the 1.8 to 3.2 GB/h
  baseline. Continuous browsing is not yet measured.

## 2026-10-06 -- 0.90.26 to 0.90.29

- **The catalogue view never steps backwards** (P0): a background refresh
  that read its view before a commit and cached it after put the older
  catalogue back (`expected 6, now 5`, node-f, 2 of 30 runs), so the next write
  was refused with 409. Guarded in 0.90.26; fixed in 0.90.27 by one install
  point that reads the head itself, driven by head changes. The burst test's
  second failure (a repair count against an invented ratio, 5 of 30 on node-f)
  went with it: 0 of 30 on node-f, 20 of 20 on the laptop, suites green.
  Stage 1 of [the catalogue plan](2026-10-06-catalogue-materialised-view.md).
- **Maintenance's catalogue stage: 20 to 30 s to 0.1 s** (0.90.28 measured,
  0.90.29 fixed). Control convergence sent the manifest and all 64 shards,
  5.4 MB, to every node without asking what it held, at every start,
  catalogue commit and membership change, blocking the maintenance thread.
  It now asks once and sends what is missing: node-f 21.8 s to 103 ms, node-c
  30.6 s to 82 ms, 0 bytes, on the same root.

## 2026-09-29 to 2026-10-06 -- 0.74.0 to 0.90.25

All deployed on node-c and node-f, merged to `develop` and `main` (`0c5492f`).
Detail in `CHANGELOG.md` under each version; the plans and evidence are in
`archive/`.

- **The object ledger experiment** (0.74.0 to 0.87.1): observation (T0); one
  ledger answering what maintenance asks of an object (T1 to T3); components
  with declared waits and thread safety, a hand-written composition root
  (T4, T5); every `*_for_tests` hook retired. Closed by the operator on
  2026-10-06 and merged. Spec and plan:
  `archive/2026-09-29-object-ledger-and-components-spec.md`,
  `archive/2026-09-29-object-ledger-implementation-plan.md`; evidence:
  `archive/object-ledger-evidence/`.
- **Absent nodes never block** (0.88.0 to 0.89.1): writes on the nodes
  present, deletion on the node's own clock, membership that forgets, entry
  provenance and the two-head merge (protocol 23), group commit of namespace
  batches. Design: `archive/2026-10-05-absent-node-tolerance-design.md`.
- **One local-first path for every read and write** (0.90.0 to 0.90.13): the
  commit is local and a replicator delivers it; lookups, the mount, the media
  index, the maintenance census and the availability roll-up follow the tree
  diff; catalogue writes are local and touch only their shards; no global
  management lock. Twelve deletes went from 39-45 s to 0.2 s each, a commit
  from 2-3 s to about 100 ms, the unmatched list from 1.9-5.6 s to 0.06 s.
  Plan and measurements: `archive/2026-10-05-local-first-filesystem-plan.md`;
  audit: `archive/2026-10-05-whole-library-work-audit.md`.
- **Matching** (0.90.10 to 0.90.16): a match waits for no other node,
  downloads its artwork in parallel, reuses a cover already stored from the
  same URL, and takes the provider set that has the record cached; artwork
  options are kept ten minutes; a provider failure is reported as "Provider
  unavailable".
- **A title's files** (0.90.15): unmatch, delete by path and delete by
  content, each one call, with empty titles and parents removed
  (`2026-10-05-title-files-and-paging.md`).
- **Clear Metadata sends files to Unmatched** (0.90.25): no automatic
  rematch, which had matched "300" straight back to the wrong film.
- **The backlog verified** (2026-10-06): every section written 2026-09-05..22
  checked against the code at 0.90.24. Done or superseded: inbound RPC before
  it can be answered (fixed); the node-e/node-f metadata RPC stalls and the
  rejoin materialisation cache (both overtaken by the tree format, local
  commits and absent-node work); the open-writer bound (0.75.0); the catalogue
  reacting to an unlink; the crash re-publish; readdir and `source_for`
  scaling; node names; mixed-version sessions (protocol 23); vestigial worker
  knobs and test hooks; representation negotiation (0.58.0). What remains is
  in `BACKLOG.md`; the old file is
  `archive/2026-10-06-BACKLOG-before-verification.md`.
- **Repair** (0.90.21 to 0.90.24): the pull walk passes settled objects
  without spending its budget; rebalance reads nothing with one backend;
  repair's own CPU no longer slows it; pull works from the extents this node
  lacks and push from what each peer lacks, both from the holdings roll-up,
  with no per-object presence probes. node-f went from nothing to about
  2.3 GB/h, node-c to about 1.8-3.2 GB/h, through the day.
- **Torrent swarm and ingest node** (0.90.20, 0.90.22): `swarm` and
  `ingest_node_id` on torrent jobs.
- **MusicBrainz backoff** (0.90.19): the gate waits out Retry-After (else
  2 s doubling to 60 s); editor requests wait out up to 5 s and retry once;
  `provider_unavailable` carries `retry_after_ms`. One rate-limit answer had
  refused every MusicBrainz call on the node for 60 s.
- **Paging on every list call** (0.90.18): `limit`, `cursor`, `next_cursor`;
  lists in key order (`docs/api.md`). A page of 50 catalogue items is 89 KB
  in 0.06 s against 9.6 MB in 0.21 s for the whole list.
- **Configuration without dead settings** (0.90.17): two FUSE keys that did
  nothing and an old alias removed; the example's comments rewritten.
- **Operator housekeeping, 2026-10-05**: 103 empty directories under
  `/Movies`, `/Music` and `/TV` on node-c removed; node-f's old backend copy
  `/var/lib/macha/data.moved-20260929` deleted; repair weight 20 against 80
  set in both nodes' config.

## 2026-09-28/29 -- 0.65.0 to 0.73.2

All deployed on node-c and node-f. Tagged and pushed to 0.71.0 (`b454c53`);
0.72.0 to 0.73.2 committed on `develop` as `efa9c21`, not pushed or tagged.
Detail in `CHANGELOG.md` under each version.

- **0.65.0:** unknown configuration keys refused; playback custom headers
  moved into the body. **0.65.1/0.66.0:** the intermittent tests found
  2026-09-27 resolved by proving each cause (a simultaneous connect left a
  call with no route; ingest `clear()` deleted an active worker's partials; a
  reopened store reported a zero-byte object present; three test-only
  timing assumptions); catalogue ignore terms; torrent jobs saved on change.
- **0.67.0:** per-account transcode bound; the metadata editor API (G, F, D,
  C, A, E and the multi-file fixes); direct-play Content-Type from the media
  info. **0.68.0:** keyframe byte index for Direct Play. **0.69.0:**
  `start=async`, the startup-timeout contract replaced by reported progress
  (plan `archive/2026-09-27-playback-start-progress-plan.md`). **0.70.0:** transcode
  rate facts; node names. **0.71.0:** torrents added paused; publication
  progress on finished torrents.
- **node-f became a storage and acquisition node** (2026-09-29): 10 TB drive,
  8T backend, scanner, ingest and torrent enabled. The old "node-f's 10G
  backend is full" condition is gone.
- **Repair, 0.72.0 to 0.73.1** (ACTIVE item 1 of 2026-09-28, "repair's credit
  gates stock-taking"): a step runs whenever the share allows and credit pays
  for transfers only (0.72.0); held retention claims no longer spend credit,
  the claim walk keeps repair out of quiescence, and a step does not rebuild
  the inventory ahead of metadata convergence (0.72.1); pushes charged their
  real size, the bandwidth estimate measures extent-sized transfers only,
  presence probed in validated batches (`have_valid_objects`), and a peer's
  viewers pace repair like local ones (0.73.0); pushes pipelined, eight in
  flight, and the pass keeps its place across generations and restarts
  (0.73.1). Measured on the way: node-f went from zero bytes pulled to ~1.1 MB/s
  on an idle cluster (16:48Z).
- **Per-class cluster traffic** in telemetry (field 44) and Status
  `nodes[].traffic` (0.73.0); announced to Core and every client; Core typed
  it at `1217429`; the web client is putting it on its Status cards.
- **0.73.2:** the torrent listing reads the in-memory snapshot and no longer
  surveys peers inside the request (0.6-1.7 s to ~1 ms on node-f).
- **node-f's drive incident** (13:57-14:08Z): USB link CRC errors, drive
  offlined, filesystem read-only. Reseated, checked, remounted; the backend
  re-adopted without a restart; nothing had been written under the empty
  mountpoint.

## 2026-09-27 -- 0.63.0 to 0.64.1: the torrent worker incident, and torrents belong to the cluster

All deployed on node-c and node-f, tagged, `main` at `3c3e11a` (0.64.1).
0.64.2 built and tested, not committed (see ACTIVE item 0).

- **Incident (2026-09-26 09:33Z to 2026-09-27 08:15Z):** node-c's torrent
  worker thread died on `invalid torrent handle used [libtorrent:20]` and
  every torrent sat unchanged for a day while Status said `running`. Cause:
  a torrent added twice became two jobs on one libtorrent torrent (a second
  add returns the first handle); cancelling one removed the torrent and
  deleted the other's payload; the other's stale handle threw in the
  held-pieces walk; `run_supervised` logged and let the thread end.
- **0.63.0** -- `run_supervised` replaced by `run_supervised_loop` (restart
  with backoff), `_once` (tasks) and `_escalating` (plugin threads), chosen
  at all 42 thread sites; a `threads` block in Status. Torrents: one job per
  info hash (`409 torrent_already_added`), one retire path, handles touched
  only under the lock, per-job fault isolation (`torrent_fault`), the worker
  escalates through the plugin fault sink. Mutation-tested: the incident
  test reproduced the production error with the fix removed.
- **0.64.0** -- torrents belong to the cluster (plan:
  `archive/2026-09-27-cluster-torrent-queue-plan.md`): requests in metadata
  (SM15/SM16, DLT9, protocol 22) merged as a join; a scheduler per capable
  node claims, drives and reports; leases of 10 min; owner-applied intent
  during metadata outages (`torrent_intent`); `/torrents/nodes`, PATCH,
  removal after completion (off by default, 0-24 h),
  `torrent.accept_new_jobs`. Job lists answer from an in-memory view polled
  every 5 s, on every node. Also: a clear moves its payload to staging's
  trash (the 14-34 s clears: stacks showed `__wait_on_buffer` under
  `unlinkat` on a saturated DATA disk); a catalogue hint newer than its
  batch snapshot is deferred (`path_not_yet_visible`; Outpost S02E13); a
  cleared job keeps its failed hints. Spec reviewed by Core, web, TV and
  mobile before building; no blockers.
- **0.64.1** -- prompt replication skips an owner with no gossiped room and
  gives up after five refusals; `diagnostics.prompt_replication`.

Wrong turns worth not repeating:
- **node-f's latency is not Macha's.** I attributed 300+ ms round trips to
  prompt replication's refused puts; after the stream stopped, node-f carried
  5 KiB/s and the round trips were unchanged. Measure the node's own traffic
  before blaming it for its link.
- **"Outpost S02E13 will never be retried" was wrong:** namespace-mutation
  discovery re-queues uncatalogued files; it matched at 10:07Z.
- A range-for over `body_json(...).find("jobs")->asArray()` read freed memory
  (pre-C++23 temporaries); a read-your-writes overlay was built on that
  misdiagnosis and then removed. Store the parsed JSON in a variable.
- GCC's `-Wdangling-reference` (not in clang) failed the node-f build once;
  always build on node-f before shipping.

## 2026-09-25 -- 0.58.3 to 0.62.3: eight releases in one day

All deployed on node-c and node-f, tagged, `main` at `f3bf8d7` (0.62.3).

- **0.58.3** -- two files of one ingest job never share a destination. Ostia's
  ingest `b0f01a83` resumed and its duplicates re-planned with `(2)`.
- **0.59.0** -- repair is paced by weight (95:5 against viewer, mount and
  loader), never stopped; turns end between operations; in-flight pulls are
  kept. Measured cause: `busy_bandwidth_fraction 0.0` plus a yield on any
  loader byte had switched repair off whenever node-c was ingesting.
- **0.60.0** -- `POST /api/v1/playback/sessions/{id}/stream/{token}/close`
  (page-exit close by signed URL, no bearer); a PATCH out of transcode frees
  the slot. Web client verified both; the reload leak was its own bfcache bug.
- **0.61.0** -- torrent resume data kept (a restart no longer re-hashes every
  staged byte: node-c had spent an hour at 90 MB/s after each restart);
  paused means paused (a plain `pause()` of an auto-managed torrent is
  undone by libtorrent's queue: measured on node-f); `verify_queued` state and
  a check ETA. Announced; Core `bde9393`, web `8c09aa3`.
- **0.62.0** -- repair decides "already held" by index lookup, not a full read
  and hash of every extent; a failed torrent job follows its resumed ingest
  and releases staging (Ostia).
- **0.62.1** -- repair skips a peer with no advertised room (node-f, 81 bytes
  free); staging-blocked jobs not held at start.
- **0.62.2** -- restore sets hold flags from the job (resume data restored the
  held flags: Smallbridge); `diagnostics.repair` progress counters.
- **0.62.3** -- `diagnostics.repair.pass_gates` and `last_credit_bytes`, which
  showed the credit gate (ACTIVE item 1).

Tests fixed the same day: `http_server/...closes_mid_body...` (read a
per-pass gauge without waiting; 200/200 after) and
`rpc_cluster/...ingest_torrent_jobs_visible...` (two races: a resume reply
re-read after the worker moved on, and node 2's torrent plugin still
starting, caught by the status print it gained that day; 60/60 on node-f).

Wrong turns worth not repeating: the node-f put traffic under 0.62.0 was mostly
an import's own writes, not repair; a first-64-KiB read called The Lunarian
readable when an extent further in was lost.

## 2026-09-25 -- `http_server/test_a_client_that_closes_mid_body_releases_the_body_source_promptly` fixed

A test race, not a server leak. `connections_open` is a gauge the reactor
publishes at the end of each pass (`src/http.cpp:1406`), while the body source
is destroyed mid-pass by `close_connection`; the case checked the gauge the
instant it saw the source destroyed, so it could read the previous pass's 1.
Measured 1/40 in isolation on macOS (<= 1/20 on node-e earlier), always line
372. The check now waits for the gauge as every other gauge check in the file
does: 200/200 at `--jobs 8`.

## 2026-09-24/25 -- 0.57.0 to 0.58.2, the laws standardised, the docs audited

All deployed to node-c and node-f (node-e is offline), built and suite-tested on
node-f, tagged, `main` advanced. Full detail in `CHANGELOG.md`.

- **0.57.0 -- a torrent is imported once it is published; a metadata outage
  no longer kills an ingest.** Deployed 2026-09-24 18:57Z. **Stage 2 proven
  in production:** The Frostman, Fern Hollow and Thawed (419 extents, 1.76 GB)
  waited for publication and were adopted, not copied (21:12-21:28Z).
  `ensure_control_local` takes no DATA credit (it caused the 17:49Z and
  17:51Z "CONTROL retention floor unavailable" ingest failures: a 120 s DATA
  credit wait abandoned in the same second); `MetadataNotReady` blocks and
  retries an ingest; DATA pressure transitions are logged.
- **0.58.0 -- the server plays what it is told and chooses nothing**
  (first built as "0.57.1", renumbered because it breaks clients). Playback
  is by `media_id` only (`item_id_not_accepted`, `media_id_required`); open
  stream, language and container choices are refused with `choice_required` /
  `choice_not_available` and the candidates; per-stream `copy_into` on the
  facts route; each file its own probe deadline; a namespace node below the
  write floor is `MetadataNotReady`. Core and every client told; core
  `develop` speaks it.
- **0.58.1 -- the torrent disk backend's use-after-free.** Its publisher
  read libtorrent's `file_storage` without holding the torrent owner. Proven
  by three node-c cores (two aborts at stop, one SEGV 16 s after a torrent's
  removal); it caused the day's repeated crashes of node-c and, through each
  restart, metadata read-only windows. Owner held, planned path read,
  removed torrents' jobs dropped, publication exceptions caught.
- **0.58.2 -- torrent `info_hash` set** (was always null; all 21 jobs on
  node-c backfilled) and **search results backed by a `.torrent` URL can be
  started** (they always failed 409 `add_failed`).
- **Committed, unreleased (`06c387d`): two files of one ingest job never
  share a destination** (Ostia). See ACTIVE item 1.
- **The four laws standardised on core's numbering** (`c85ba51`): control 1,
  viewer 2, loader 3, law 4 unchanged; 136 citations renumbered by meaning,
  CHANGELOG included, and every citation checked against the canonical text.
  The server's statement is `docs/principles-and-laws.md`; each repo keeps
  its own text with the same numbers (operator ruling via core).
- **Documentation audit** (`7c44643`): every doc checked against the code;
  new `docs/acquisition.md` for the ingest and torrent API; streaming,
  catalogue and management API docs corrected (illegal examples, missing
  codes); configuration docs gained about 30 undocumented keys and a renamed
  and obsolete keys section; install docs gained zlib, the Boost rule, the
  plugin path and first-run steps; 37 finished backlog items moved here from
  ACTIVE.
- **node-f became the build node** (dev packages installed, `/root/macha`,
  configured with `-DCMAKE_INSTALL_PREFIX=/usr`) and gained a 10G DATA
  backend; node-c gained core-dump capture.

## 2026-09-24 -- backlog reconciliation: items found already done

Every item in `ACTIVE.md` below the day's queue was checked against
`CHANGELOG.md` and the code at 0.57.0. These were found done; partly done
items were rewritten in place there to state only what remains.

**Namespace Merkle work (item 0 and the namespace P-1)**
- **Stage B: Merkle namespace as SM14, readable alongside SM13.** SM14 record
  shape and `decode_snapshot` dispatch (0.49.0); stat-only read proven to fetch
  no extent nodes and a corrupt-node fuzz case
  (`tests/test_namespace_tree.cpp`); `macha-metadata-dump --objects` over a
  tree-backed head (0.50.0, replay added 0.51.0).
- **Stage C: commit path carries the change set instead of rediscovering it.**
  0.49.1 (delta applied to the tree, incremental root byte-identical to a
  rebuild, history replay on the tree); 0.50.0 (all nine mutations through a
  working set, every reader/writer converted, prefix scan descends); 0.52.0
  moved the last non-exact `mutate()` caller.
- **Stage E: the migration and its interlock.** `macha-namespace-migrate`
  with `--witness`/`--expect-hash` (0.50.0); live cluster re-rooted 12:41Z
  2026-09-22, 22.79 MiB record to 3.97 KiB (0.50.1).

**Playback session as a resource (P0, 0.48.0)**
- **`POST` to the collection creates a member every time; the logical viewer
  stops being keyed on the bearer.** 0.48.0.
- **`GET` on the collection, under `items`** (the piece that unblocks
  handover). 0.48.0.
- **The stream moves under the session; the token stays in the path.** 0.48.0.
- **The per-account cap ships in the same change**, sharing the transcode
  entitlement key. 0.48.0 (`streaming.max_sessions_per_account`, 429
  `account_session_limit`).
- **Supersession becomes an explicit refusal against that cap.** 0.48.0: a
  second `POST` is a second session; over the cap is `account_session_limit`.
- **Deploy: current web bundle first, build once and cut all three over
  together, `max_sessions` raised to 64/32.** Done 2026-09-21, recorded in
  that section's own deploy note and the 0.48.0 cutover entries below; the
  compiled `max_sessions` default moved to 64 in 0.48.1.

**Seamless handover (P0)**
- **Piece 1, speed factor** -- shipped in 0.47.0 as `stream.production`; Core
  briefed and confirmed.
- **Piece 2, session key in the route** -- superseded by and shipped as the
  server-minted session id in the path (0.48.0).
- **Piece 3, direct-session exemption plus per-account caps** -- the cap
  shipped in 0.48.0; supersession no longer exists to be exempted from.
- **"HELD, not forgotten: `410 generation_superseded`"** -- released in 0.48.0
  with `scope: request`, `node_healthy: true`, `alternative_may_succeed: true`.

**Block cache observability (P1)**
- **Falsified 2026-09-21** -- the cache serves reads at 88x the cold path; why
  the item is P1 and not P0.
- **Counters on `PersistentBlockCache` -- hits, misses, evictions, entries.**
  `stats()`, 0.48.2.
- **Surface them on `GET /api/v1/status`, per node, not rolled up
  cluster-wide.** 0.48.2 (per-node `cache` block).
- **A test that pins a block-cache read-back.** `tests/test_invariants.cpp`
  (a `get` hit on a resident block, counted in `stats().hits`).

**Metadata-stall P0**
- **Root-cause the read-only blink** -- a hung health probe was given the whole
  liveness budget (2026-09-21, per-attempt budget `dead_after / 3`).
- **Regression test for the probe budget** --
  `rpc_cluster/test_a_hung_health_probe_is_retried_inside_the_liveness_budget`.
- **Stop the forever-dial loop at the offline node** -- nothing to do: ordinary
  bootstrap of a node that was down.
- **Make an ingest survive a transient read-only window.** 0.57.0: the
  durability-floor errors are `MetadataNotReady`
  (`src/metadata_manager.cpp:786`), and the ingest now blocks with
  `metadata_unavailable` and retries (`src/ingest.cpp:1246`).

**Loader-I/O P0**
- **Harness built (`run-io-pressure.py`)**: three vantages, `CD--` counting,
  node vitals on one clock; idle and loaded baselines recorded.
- **Stage 4: service-time and paced-admission counters, transition-only
  logging, docs.** `device_service_us`/`device_worst_us`/
  `device_pressure_onsets` (0.51.0), `device_slowdown_percent` (0.52.0),
  `pressure_refusals` (0.53.0) on the per-node data-resource block of
  `/api/v1/status` rather than in diagnostics; onset/release logged once per
  transition (0.57.0); `io_pressure_*` in `docs/configuration.md`.

**Cluster P0**
- **node-e has no persistent journal -- no longer true**, verified 2026-09-20
  (`/var/log/journal` exists, two boots listed).

**Verified correctness defects (P0)**
- **Unbounded startup wait with no escape** (`wait_for_initial_namespace()`).
  0.41.0: takes the supervisor's stop token and
  `fuse.initial_namespace_timeout_ms` (default 10 minutes).
- **A hard failure in one subsystem takes down the entire macha process** --
  closed by 0.41.0 ("FUSE cannot take the node down any more"): FUSE is a
  supervised `libmacha-fuse` subsystem; a lost mount remounts.
- **`rpc_cluster/test_concurrent_reads_during_divergence_produce_one_reconciliation`**
  -- fixed 2026-09-15 (0.43.0), a test defect.
- **`hydration_catalogue/test_ingest_pause_resume_and_cancel_still_work_under_a_worker_pool`**
  -- fixed 2026-09-15 (0.43.0), a product defect (concurrent imports racing to
  create the shared scanner root).

**Cluster connectivity, status and operations (P1)**
- **`GET /api/v1/status` took 10 seconds once** -- retired 2026-09-20: the
  0.43.0 reactor removed worker starvation and it had not recurred.
- **`test_storage_data_credit_reserves_viewer_headroom_and_control` hangs on
  aarch64** -- no longer reproduces: full suite green on node-e at 0.45.0,
  0.46.1 and 0.46.2. Which change fixed it was never recorded.

**Client asks from the placement API round (item -1)**
- **`node_id` on `/api/v1/torrents/jobs/{id}/{pause,resume,retry,cancel}`
  responses (Core).** The torrent route already emits it
  (`src/acquisition_api.cpp:267`, present at 0.48.0), so the item's premise
  that it did not was wrong.

**Code health (P2)**
- **Node-wide `max_sessions` is not on the wire, while
  `max_sessions_per_account` is.** 0.48.1 added `max_sessions` (and
  `transcode_entitlement_idle_ms`) to the per-node `playback` block.
- **The node-scoped session refusal carries no failure axes.** 0.48.1:
  `resource_limit` carries axes -- `scope: node` on create, `scope: request` on
  update, both `node_healthy: true`, `alternative_may_succeed: true`.

**Documentation hygiene (P2)**
- **`docs/streaming.md`, `README.md`, `VALIDATION.md` and `ROADMAP.md`
  contradicted shipped code** -- done in 0.46.3 (2026-09-19/20); `ROADMAP.md`'s
  "stale voters" corrected 2026-09-20.

## 2026-09-24 -- 0.54.0 to 0.57.0

All deployed and verified except 0.56.0 (committed and pushed, `60ce47a`;
deploy blocked by node-e/node-f being unreachable). Full detail in `CHANGELOG.md`.

- **0.54.0 -- the torrent's disk I/O is macha's** (stage 1 of the torrent
  disk backend). libtorrent's I/O goes through macha's `disk_interface`,
  admitted at loader class and timed into the disk monitor; the rate clamp
  (`pressure_download_rate`) is gone; `torrent.disk_threads` added. Verified
  overnight on node-c and node-e: zero `CONTROL retention floor` failures and
  zero DATA credit abandons, against seven ingest deaths the evening before.
- **0.54.1 -- artwork is downloaded once, not once a day.** 30-day capability
  and max-age (URLs roll monthly), ETag = artwork id with a 304 before any
  read, `Timing-Allow-Origin`. Verified by the web client on every node over
  http and https.
- **0.55.0 -- extents publish as they verify** (stage 2): file-relative
  extents published on verification and journalled; the ingest commits a
  complete manifest instead of copying; sequential download. Adoption and
  the missing-extent fallback both proven in tests.
- **0.55.1 -- publication does not depend on piece alerts**: verified pieces
  come from the torrent's own bitfield on check, on finish and every 10 s;
  dropped alerts are a WARN. Pretty Stranger confirmed publication no longer
  stalls (it still was copied: the ingest starts before publication
  finishes -- open in `ACTIVE.md`).
- **0.56.0 -- every response has a status code; codes are primary.** A
  top-level snake_case `status` stamped centrally on every JSON object
  response; `error_code` beside every text error (ingest, torrent,
  placement reason, hints, status diagnostics); hint `result` is a code.
  Core, web, Android TV and mobile clients notified before deploy.
- **0.57.0 -- a torrent is imported once it is published; a metadata outage
  no longer kills an ingest** (committed, not deployed). The torrent manager
  holds a finished torrent in `downloaded` until every extent is published
  (10-minute no-progress fallback); the ingest logs why it copies despite a
  journal; `ensure_control_local` takes no DATA credit and logs failure;
  `MetadataNotReady` blocks and retries an ingest; DATA pressure onset and
  release are logged. Laptop suite 533/533; torrent suite 13/14 (the swarm
  test cannot run on the laptop). Each fix has a test that fails without it.
- **README version line** under the header, enforced at configure time.
- **Also fixed, test-only:** the durability-barrier restart tests ask again
  until the answer is definitive; the data-credit test's bare client gets an
  `RpcServer` to answer the node's ping.

### Items moved from ACTIVE.md (as they stood)

-5. **`rpc_cluster/test_service_metadata_repair_coalesces_real_generation_burst`
   was a product race, not load noise -- FIXED in the tree 2026-09-23, not yet
   released.** `tests/test_rpc_cluster.cpp:2616`:
   `CHECK failed: s2.node().metadata_announcements() == announcements_before + burst + 1`.

   It passes 20/20 serial and 40/40 parallel on a quiet node-e, and fails
   **12/120** on the laptop at `--jobs 12` -- contention exposes it, it does not
   cause it. Instrumented: the failing run announces generation 16 **twice**
   (34 against 33). `NodeRuntime::accept_metadata_commit` decided whether the
   accepted-head set changed by copying it before and after
   `MetadataReplica::accept_commit`, outside the replica lock. A repeated,
   no-op gen-16 certificate whose two copies straddled the install of gen 17
   saw the heads differ and announced a change it did not make. Only
   duplicates, never a missed change; each duplicate is a spurious
   `metadata_notice` broadcast and epoch bump, i.e. peer cache invalidation for
   nothing -- against the "repeated evidence is intentionally a no-op" contract
   at `src/metadata_manager.cpp` `accept_commit_on`.

   Fix: `accept_commit` reports the `changed` it already computes under the
   lock (optional `bool* heads_changed`), and `NodeRuntime` announces on that.
   After: **0/120** at `--jobs 12`. The existing case is the regression test.
   - [ ] Confirm on node-e with the next build (`--repeat 20`, parallel).

-4a. **`media_playback/test_abandoned_transcode_pipeline_is_reclaimed_before_session`
   fails 9/20 on the laptop at `--jobs 12` at HEAD `eea4795` (2026-09-23), NOT
   DIAGNOSED.** `tests/test_media_playback.cpp:2054`:
   `CHECK failed: playback.handle(current).status == 200`. Found in a full
   laptop suite run; unrelated to the -5 fix (fails with it stashed). Not
   previously recorded anywhere. Measure on node-e before diagnosing.

   **Two more, from the laptop full suite of 2026-09-23 with the -5/-4 fixes
   in the tree, neither caused by them, NOT DIAGNOSED:**
   - `rpc_cluster/test_ingest_torrent_jobs_visible_and_actionable_from_non_owning_node`,
     `tests/test_rpc_cluster.cpp:4753`: `CHECK failed: state->asString() == "queued"`.
     1/20 at HEAD `eea4795` in isolation at `--jobs 12`, 0/20 with the fixes.
   - `storage_v18/test_has_is_a_cheap_presence_check_not_a_decrypt`,
     `tests/test_storage_v18.cpp:605`: `CHECK failed: !reopened.has(truncated_id)`.
     20/20 in isolation both with and without the fixes; failed only inside
     the full suite. A presence check that says a truncated object is present
     is worth a look on its own, whatever the timing.

   **`rpc_cluster/test_storage_data_credit_reserves_viewer_headroom_and_control`
   -- FIXED in the tree 2026-09-23 (test only).** Not the barrier's backoff
   after all, though it throws the same message. The node records the test's
   bare `RpcClient` as a peer from the handshake and pings it back over the
   same connection; the client has no inbound handler, `dispatch_inbound`
   throws, and the reader loop closes the connection and fails every pending
   call on it -- hence three different "uncaught" messages and the early
   `blocked_loader` completion. Proven with a temporary log at the throw
   (`type=ping` in every failing run). 10-15/20 before, **40/40** after giving
   the client an `RpcServer` that answers, the pattern the telemetry test at
   the top of the file already uses. The product is untouched on purpose
   (operator, 2026-09-23: don't change the product just to test it);
   `NodeRuntime` installs its handler in its constructor, before any dial.

-4. **P0: both durability-barrier-after-peer-restart tests fail most of the
   time, and neither is a flake or caused by 0.53.0 (measured 2026-09-23;
   FIXED in the tree 2026-09-23, not yet released -- see the ticked boxes).**

   Measured on the laptop, in isolation, `--repeat 8`, with the 0.53.0 changes
   and again with them stashed at `5c5d008`:

   | case | with 0.53.0 | at `5c5d008` |
   |---|---|---|
   | `..._reports_objects_a_restarted_peer_lost` | 5/8 fail | 5/8 fail |
   | `..._rederives_placement_after_peer_restart` | 6/8 fail | 4/8 fail |

   **So they predate this work**, and the spread between 4/8 and 6/8 is noise
   over eight runs, not a change. They pass together often enough that a single
   full-suite run reports zero, one or both - which is how this went on being
   called a flake. It is not one: it reproduces on demand.

   The "reports" case always fails at the same assertion,
   `tests/test_storage_v18.cpp:1385`:

   ```
   REQUIRE failed: unsatisfiable.size() == 1
   ```

   The line above it passes, so the barrier does correctly fail - it just does
   not say **which** object the restarted peer lost. `unsatisfiable` comes back
   empty. That contradicts the contract `DistributedStore::durability_barrier`
   states where it is declared: "ids a peer no longer holds are appended to
   `unsatisfiable` (if given) and the caller must re-put them." With an empty
   vector the caller has nothing to re-put and the publication simply fails.

   **Why, measured 2026-09-23 with `MACHA_TEST_LOG_LEVEL=debug`.** Every
   failing run logs the same thing, and it is not the re-derivation path at
   all:

   ```
   object durability quorum unavailable id=f360... required=2 durable=1 transient=yes
     replica=628c404edda8 epoch=0b1681ce gen=2 outcome="remote-not-sent"
     replica=bef45e617144 epoch=fc979619 gen=2 outcome="local-durable"
   ```

   `remote-not-sent` with the peer present in membership can only come from one
   place: the launch loop in `DistributedStore::durability_barrier` wraps
   `n_.call_async(...)` in `try { ... } catch (...) {}` and **swallows the
   exception entirely**. (The other route to that string requires the peer to
   be absent from membership, which produces `peer-unknown` instead.) So right
   after `b.restart()` the RPC cannot be sent, nobody records why, and the
   requirement is scored `transient=yes` - which returns false early and
   deliberately leaves `unsatisfiable` empty.

   That makes this **two findings**:

   - [x] **Fixed 2026-09-23:** the launch failure is recorded as
     `remote-launch-failed: <reason>` and still scored transient. With it, the
     failing runs say what the swallowed exception was, 5/5:
     **`remote-launch-failed: peer in retry backoff`**. a's dial to b failed
     while b was down, `RpcClient::observe_result` put the endpoint in backoff
     (250 ms doubling to 4 s), and `RpcClient::connection` refuses a new dial
     until it expires -- even though membership already shows b active.
     Original finding: **The `catch (...) {}` is a real defect on its own**, whatever the
     test does. The `outcome` map exists precisely so a failure says which
     peer and whether it was the epoch, the barrier or the transport that said
     no - its own comment records a bare "required=1 durable=0" spinning
     node-c for half an hour on 2026-09-06. Swallowing the launch exception
     reintroduces that blindness one layer down: "could not send" and "did not
     try" become the same string. Record the reason and let it be scored.
   - [x] **Fixed 2026-09-23:** both cases now ask again until the answer is
     definitive (durable, or an id named unsatisfiable), within 30 s -- the
     pattern `..._treats_an_unreachable_peer_as_transient` already used.
     Laptop `--jobs 12 --repeat 20` over every durability-barrier case:
     **100/100**, each restart case now ~2.6 s against ~0.6 s (the backoff).
   - [ ] **Open, a product question, not changed:** an inbound session from a
     peer (proof it is up) does not clear the backoff on that peer's endpoint
     for other lanes, so after a peer restart a node refuses to dial it for up
     to 4 s. Everything that hits it is transient and retried, so it costs
     latency, not correctness. `rpc_cluster/test_storage_data_credit_reserves_viewer_headroom_and_control`
     dies on the same exception (`peer in retry backoff`, 6-8/20 on the
     laptop at `--jobs 12`) and is probably the same test shape; check before
     assuming.
     Original finding: **The tests are racing the transport, not testing the contract.**
     They wait for membership to show both nodes active after the restart,
     which is liveness, not an open data connection. The first barrier
     routinely cannot send at all, so the definitive answer the assertion wants
     (`epoch changed; object absent on peer after probe`) is never reached.
     Either wait for a reachable peer before asserting, or assert across a
     retry - the contract is "ask again", and a single call is not entitled to
     the final answer.

   **Why this was nearly missed, which is the part worth keeping.** Small samples
   lied in both directions. The case passed 6/6 at HEAD and failed 1/3 with an
   unrelated change in the tree, which reads as "the change broke it". Twenty runs
   said the opposite: 10/20 at HEAD, 1/10 with the change. At a true rate near
   50%, three runs are worth nothing and six are worth little. **Use `--repeat 20`
   before attributing an intermittent failure to a change**, and never attribute
   one on a single run.

   - [x] **Confirmed on node-e, 2026-09-23 (0.53.2 build, quiet node): both
     cases pass 20/20 serial and 20/20 at 4 parallel slots.** The platform
     split recorded on 2026-09-17 holds after all; the laptop's ~50% is not
     reproduced on the node. The `catch (...) {}` defect stands regardless.
     Original note: Everything above is macOS/clang, and
     `..._rederives_placement_after_peer_restart` was recorded in 2026-09-17 as
     failing 12/12 on macOS and passing 3/3 on node-e. That it now fails only
     4-6 times in 8 on the same machine means the earlier reading no longer
     describes it either, so re-measure both on node-e rather than inheriting a
     platform split.



The 2026-09-08 entries below were ledgered by a pruning pass over
`ACTIVE.md`, and cover only the items that pass removed from that file.
0.24.1–0.35.0 is not otherwise ledgered here yet - see the documentation
hygiene item in `ACTIVE.md`.

## The disk resource manager, audited: 0.53.0, verified on the cluster 2026-09-23

Opened 2026-09-22 as a gate after the mechanism had been wrong twice in one
afternoon; closed by `3d40d34` and deployed the same night. The audit found it
wrong in five more places, all fixed:

1. **Every DATA read was measured with `bytes = 0`.** `StoragePool::get()`
   started its timer before the read and `DiskServiceTimer::note_bytes()` --
   the accessor that exists for exactly that -- was never called anywhere in
   the tree. Every read was judged against the flat 25 ms overhead: the
   founding bug, surviving inside its own fix. node-e had entered and left
   pressure twelve times in the thirty-four minutes it ran 0.52.0.
2. **The torrent clamp never had law 3's second clause** -- it clamped on
   `pressured()` alone. Now clamps only when a viewer is present.
3. **Maintenance was invisible to the signal.** Pool rebalance/scrub/GC read
   backends directly, bypassing the timer. Now timed.
4. **"Viewer present" was byte credit held at that instant.** Now spans
   `maintenance.foreground_quiet`, like the rest of the system.
5. **`io_pressure_outlier_ms` (2 s) -> `io_pressure_outlier_percent` (1000)**:
   the last hardware guess, and an unequal one (396% of expectation for a
   4 MiB write, 8,000% for a 4 KiB read).

Plus `pressure_refusals` on `/api/v1/status` (the counter had existed as a
private member, incremented nowhere) and dead `records_activity()` removed.
Laws 1, 2 and 4 were confirmed rather than assumed, with the device each store
sits on measured per node (control on `nvme0n1p2`, DATA on `sdb1`, on all
three). The parts recorded rather than fixed are item -2 in `ACTIVE.md`.

**Verified in production:** zero torrent clamps on node-e in the first 16
minutes on 0.53.0 while its `sdb` was busier by read count than during the
flapping; zero on any node since. Both regression tests fail without their
fix (checked by reverting each).

Original entry, unchanged:

-3. **The disk resource manager was audited on 2026-09-22 (0.53.0). It was
   wrong in five more places than the two already recorded; all five are
   fixed. The gate is lifted.**

   The audit was called for after the mechanism had been wrong twice on the
   day it shipped -- a threshold invented rather than derived, and law 3
   flattened so the loader yielded to a slow device with no viewer present --
   and it found that neither correction had reached the read path at all.

   **What it found, worst first.**

   1. **Every DATA read was measured with `bytes = 0`, so the founding bug was
      still live.** `StoragePool::get()` started its timer with zero bytes
      because a read's size is only known once it succeeds, and the
      `DiskServiceTimer::note_bytes()` call that exists for exactly that
      purpose was never written, anywhere in the tree. So every read was judged
      against the fixed 25 ms per-operation overhead alone, with no per-size
      allowance -- the same flat threshold the whole ratio model was built to
      replace. Measured on node-e during the audit: `sdb` serving 53.7 reads/s at
      240 KB average and 30.9 ms average service, a healthy spinner, and the
      node entered and left pressure **twelve times in the thirty-four minutes**
      since it started 0.52.0, clamping an operator's torrent each time with
      nobody watching anything.

   2. **The torrent rate clamp never had law 3's second clause.**
      `TorrentManager::follow_device_pressure()` clamped on `pressured()`
      alone. An acquisition is durable work the user asked for, so it is
      loader-class and yields to a slow device only when a viewer would
      otherwise wait. The arbiter was corrected for this in 0.52.0; this path
      was not, and it is what produced those twelve log lines.

   3. **The signal could not see the largest consumer of the device.** Pool
      maintenance reads its backends directly rather than through
      `StoragePool::get()`, where the timer lived, so the 51.6 MB/s of
      `macha-maint` reads that saturated `sdb` on 2026-09-22 never fed the
      monitor at all. The mechanism was blind to maintenance in both
      directions: it could not bound it and could not see it. (Object-level
      repair in `DistributedStore::repair_step` does enter the arbiter, as
      speculative. It was pool-level rebalance/scrub/GC that did neither.)

   4. **"Viewer present" was narrower in the arbiter than everywhere else in
      the system** -- byte credit held at this instant, which playback does not
      hold between extents. Every gap in a stream readmitted the loader at full
      concurrency, and the viewer's next read queued behind the extent write
      the gap had just let in.

   5. **The only counter that answers "throttled or unwell" did not exist.**
      `pressure_refusals_` was a private member from the day the gate shipped,
      incremented nowhere and reported nowhere.

   **What it confirmed rather than assumed.**

   - **Law 2.** Admission-wise, there is no path by which this mechanism delays
     a viewer read. `available()` returns true for `foreground` and
     `read_ahead` before pressure is consulted, on both `acquire()` and
     `try_acquire()`, and a viewer arriving while pressure is engaged takes the
     same path; the viewer reserve is subtracted from lower-class capacity so
     background work can never occupy it. One physical path remains and is
     deliberate: `min_background` (floor 1) means one background operation may
     be on the spindle ahead of a viewer's read. That is law 3's trickle bought
     at law 2's expense, and it is now stated rather than implied.
   - **Law 1.** The control store is a separate `LocalStore` at
     `metadata_store.path`, constructed outside `StoragePool`, with no timer
     anywhere on its path, and `acquire()` throws on `FrameType::control`.
     Measured on the hardware: control sits on `nvme0n1p2` (ROTA=0) on all
     three nodes, DATA on `sdb1` (9.1 T, ROTA=1) on node-c and node-e, and node-f
     holds no extents at all. **Law 1 holds by configuration, not by
     construction** -- nothing stops an operator pointing `metadata_store.path`
     at a DATA spindle, and the FUSE spool (`/mnt/diskB/spool`) and ingest
     staging (`/mnt/diskB/ingest`) already sit on the DATA spindle, as plain
     file I/O the monitor never sees and the arbiter never bounds.
   - **Law 4.** Background work always drains: the refusal is
     `lower_active_ >= min_background`, floored at 1, so with nothing active a
     lease is always admitted, operations keep completing, and the signal can
     never starve itself of input. The hysteresis band is a latch, though:
     pressure engages above 300% and releases below 150%, so a device that
     settles anywhere between stays pressured, and the average does not decay
     without traffic. Neither wedges the node -- the trickle drains -- but
     "pressure always releases on a device that recovers" is only true if it
     recovers past 150%.

   **Still open, recorded rather than papered over:**

   - [ ] **One monitor covers a whole `StoragePool`, not one device.** A pool
     may hold several backends on several devices and this cannot tell them
     apart, so one slow backend makes the pool pressured for work bound
     anywhere in it. Harmless today -- node-c and node-e configure exactly one
     DATA backend each -- and it bites the moment a second is configured.
     Per-device pressure also needs the arbiter to know an operation's
     destination device, which it cannot: admission happens before placement
     picks a backend. The false claim in the header comment is corrected.
   - [ ] **Local disk maintenance is budgeted from a network measurement.**
     `estimated_network_bps()` feeds `local_credit` as well as
     `network_credit`, which is how a GC/repair pass helped itself to
     51.6 MB/s of one spindle. See the third bullet of the item below; no
     number is proposed here, because inventing one is what started all this.

## Maintenance outranked the ingest: the loader clock, 0.53.0, verified 2026-09-23

Opened 2026-09-22 22:00Z, closed by `3d40d34`. The maintenance busy decision
was `playback_busy || interactive_busy`, fed by clocks only `foreground` and
`read_ahead` writes touch; an ingest fed neither, so a node importing 36 GB
called itself idle and handed maintenance its idle share of the spindle the
import was waiting on, with `busy_bandwidth_fraction: 0.0` already set and
unable to help. A loader activity clock now sits beside the two viewer ones,
fed from the loader read and write paths, and is consulted by the busy
predicate, all four slice-yield predicates and the busy-pass wake-up. It is
deliberately not folded into the viewer clocks;
`test_a_loader_write_is_visible_to_maintenance_as_its_own_class` asserts both
halves.

**Verified in production, 2026-09-23 12:53Z on node-c:** three concurrent
imports at **13 MB/s aggregate** (810 MB in 60 s) with `macha-maint` reading
0 MB and using 0% CPU over the window, `sdb` at 34-49% utilisation. The day
before: ~2 MB/s, `macha-maint` at 51.6 MB/s, `sdb` at 91%. The "measure the
import rate again" box is ticked with that number. The `max_bandwidth: 0B`
question and the network-budgets-local-disk finding moved to `ACTIVE.md`
item -2; the restart-mid-put failure moved into item -3 there.

Original entry, unchanged:

-2. **Maintenance outranked the ingest because the mechanism to stop it was
   deaf to the loader (found 2026-09-22 22:00Z, FIXED in 0.53.0; the rate is
   NOT yet re-measured on the cluster).**

   An operator's 36 GB import ran at ~2 MB/s on node-c while, measured on the
   node:

   | | |
   |---|---|
   | `sdb` utilisation | **91.2%**, aqu-sz 3.23 |
   | reads | **37 MB/s**, 151/s |
   | writes | **2.8 MB/s**, 14/s |
   | `macha-maint` thread read rate | **51.6 MB/s** |
   | torrent download | complete, directory static at 63,255 MB |

   So the disk was saturated by maintenance reads while the ingest's writes got
   2.8 MB/s. The torrent was not downloading; two rounds of fixes aimed at the
   DATA pressure gate and at namespace-node replication changed nothing,
   because neither touches maintenance.

   **Why the existing knobs did not help.** node-c has
   `maintenance.busy_bandwidth_fraction: 0.0` -- maintenance is meant to get
   *nothing* while the node is busy -- and `max_bandwidth: 0B`, which is "no
   configured cap". The busy decision is `playback_busy || interactive_busy`
   (`src/service.cpp:1174-1184`), fed by `foreground_idle_for()` and
   `interactive_idle_for()`. Those clocks are written only for
   `FrameType::foreground` and `FrameType::read_ahead`
   (`src/filesystem.cpp:248-252`, `:996-998`). **An ingest is loader-class and
   feeds neither**, so during an import the node reports itself idle and
   maintenance takes its idle share of a disk somebody is waiting on.

   That is law 3 in a third place: the loader must outrank background work, and
   here background work cannot even see it.

   - [x] A loader activity clock on `DistributedStore` beside the foreground
     and interactive ones, fed from the loader read and write paths, and
     included in the maintenance busy predicate and in all four slice-yield
     predicates and the busy-pass wake-up. It is **not** folded into the viewer
     clocks, and `test_a_loader_write_is_visible_to_maintenance_as_its_own_class`
     asserts both halves: the loader clock moves, the two viewer clocks do not,
     and `viewer_recently_active()` stays false -- because viewer reserves, the
     pressure gate and the torrent clamp all key off the viewer clocks, and
     conflating them would make an import look like a viewer and gate other
     loader work behind it.
   - [ ] **Then measure the import rate again.** Nothing here is verified on
     the cluster yet; 0.53.0 is built and green on the laptop only. Everything
     claimed about throughput on 2026-09-22 was wrong at least once, so the
     only numbers worth trusting are the per-thread `/proc/<pid>/task/*/io`
     deltas and `iostat`. Take a before reading with maintenance running
     against an idle node, start an import, and confirm `macha-maint` drops to
     nothing while it runs.
   - [ ] Consider whether `max_bandwidth: 0B` should mean "no cap" at all on a
     node whose DATA backend is one spindle. The observed-bandwidth fallback
     let a GC/repair pass take 51 MB/s -- and note what the audit found behind
     that: `estimated_network_bps()` budgets `local_credit` as well as
     `network_credit`, so **local disk maintenance is rationed by a network
     measurement**. The loader clock stops maintenance during an import, which
     is the case that hurt, but it does not make the budget mean anything on a
     node with one spindle. No number is proposed here on purpose.

## A commit publishes what changed, not what exists: 0.53.1, verified 2026-09-23

Found and fixed on 2026-09-23 (`344fc28`); it was never an `ACTIVE.md` item
because the symptom arrived as `ingest failed: CONTROL retention floor
unavailable before metadata publication` on node-c and then node-e, killing
torrent ingests outright, and was diagnosed live.

`retain_control` collected a commit's referenced control objects and
`put_graph_on` uploaded every one of them to every candidate peer, with no
presence check anywhere on the path. Tolerable while a graph was 65 catalogue
shards; once the namespace was tree-backed a commit referenced its whole
spine. Measured on node-c: **three minutes of importing, 25 commits, 5,469
control objects pushed to peers, control store grew by zero.** Over two hours
8,924 against a store of 4,162. The same defect 0.51.0 fixed on the
replication path, never applied here.

The failure it produced: 840 concurrent puts overran the connection's outbound
queue (`max_peer_outbound = 256`, shared with all callers), every candidate
peer was skipped, `retained=1` against `required=2`. The size correlation was
exact -- every commit of <=65 objects succeeded, every commit of >=828 failed,
353/354 did both -- and the failures returned *faster* than successes because
nothing was ever sent. Three `catch` blocks on the RPC path had discarded the
reason, so `peer outbound queue full` had never once been logged on any node
and the symptom read as a dead network link. The first hypothesis (the
pending-reply cap, 512) was wrong; instrumenting the swallowed exception is
what named the real one.

A commit now asks each peer which referenced objects it is missing over a new
CONTROL-plane `have_control_objects` message (`have_objects` reads
`local_store()` and cannot answer for control objects; the new handler takes
no DATA admission, per law 1) and sends only those. Bytes are read lazily. The
publication is also bounded to a quarter of the smaller of the connection's
two budgets. The test asserts via per-message-type RPC counters: 1024 sent on
the first commit, **zero on the second**, exactly 10 on the third after
deleting 10 from the peer. Rolled peers-first so the sender's probe had
someone to answer it.

**Verified in production:** every commit on node-c since logs
`CONTROL graph peer=... referenced=225..316 missing=0`, `control_ms` 240-430,
`outcome=ok`; zero retention-floor failures on any node since. Note the
referenced set is still 225-316 ids per commit and growing -- cheap now, not
small; that is the batching question in `ACTIVE.md` item -3.

## The torrent alert stream has its own log level: 0.53.2, deployed 2026-09-23

`894a211`. With the process at `DEBUG`, libtorrent's DHT and tracker alerts
were 99,088 of the 99,187 lines in node-c's journal and had evicted the
previous night's diagnostic record within nine hours. `torrent.log_level` is
an independent threshold like `ffmpeg_log_level`: `INFO` (default) keeps
listen, DHT-bootstrap, port-mapping and warning lines; `DEBUG` bridges every
subscribed alert; `ALL` also subscribes libtorrent's internal log categories.
Emits past the process filter; applies live on reconfigure including the
session's alert mask. node-c's journal went from ~1,420 lines a minute to 1
with the useful lines intact. Written explicitly as `INFO` into every node's
config.

## A telemetry set cannot carry an optional field safely: fixed in 0.48.0 as TEL3, not yet deployed

Opened 2026-09-18, closed 2026-09-21 by `b821808`. Every field is now tagged
and length-delimited inside a length-delimited record, so a record's optional
fields are bounded by the record rather than by the payload, and an unknown
field is skipped by its own length. Both open items are answered: the
length-delimiting itself, and the compatibility story, which is a new magic
(`TEL3`) rather than a version byte - a node speaking the old positional
format refuses the set outright instead of misreading it, and every node moves
at once. The third item, "treat adding a telemetry field as requiring both
nodes to be upgraded together", survives as the standing deployment rule and
is no longer a workaround for this defect: TEL3 makes a straggler's set
*refused* rather than *misparsed*, which is the outcome that item wanted.

One claim in the original entry was corrected when the fix was built: the
format was **not** broken between peers of the same version. A sender writes
every field, so a same-version reader consumed exactly one record. Reverting
the framing and re-running the test said so. The real case - a set whose first
record carries a field this build has never heard of, where the record after it
must still decode - is now pinned by a test.

The worry the entry ended on ("the set that does not drop") is retired by
construction: a known field at the wrong width is now corruption rather than a
version difference, and is refused.

Original entry, unchanged:

## P1: A telemetry set cannot carry an optional field safely (opened 2026-09-18)

`encode_telemetry_set` writes a magic, a count, and then the records
back-to-back with **no per-record length**. `decode` reads its optional
trailing fields by asking `reader.remaining()`, which in a multi-record set is
non-zero because the *next record* follows. So a decoder that knows about a
field the sender did not write consumes the next record's bytes as that field,
and the whole set fails to decode.

Gossip sends up to 64 records per set (`src/cluster.cpp:1146`), so this fires
during any rolling upgrade that adds a telemetry field, in both directions,
until every node matches. It has been true of every telemetry field added so
far -- `phase`, `api_endpoint`, `cpu_cores`, `memory_total_bytes` -- and the
comments on those fields claim a rolling-upgrade safety the format does not
provide for sets. It is only genuinely safe for a single-record set.

Found on 2026-09-18 by adding the playback budgets in 0.46.2, which produced
`persisted telemetry ignored: blob too large` on each node's first start (the
persisted cache is the reliably multi-record case). That is self-healing -- the
cache is rewritten in the new format -- and both nodes were upgraded together
to close the wire window, so nothing is currently degraded.

**The worry is not the dropped set, it is the set that does not drop.** A
misparse usually throws, because a length prefix read from the wrong offset is
absurd. It is not guaranteed to: a record could decode into plausible-looking
garbage and be believed. Nobody has looked for that case.

- [ ] Length-delimit each record inside a telemetry set, so a record's optional
  fields are bounded by the record rather than by the payload.
- [ ] Decide the compatibility story for the format change itself, which has
  the same one-upgrade cost it is fixing. A version byte in the set header is
  the obvious shape.
- [ ] Until then, treat "add a telemetry field" as requiring both nodes to be
  upgraded together, and say so wherever that pattern is documented.


## "AC-3 copied into fMP4 stalls the node": NOT A SERVER DEFECT, closed 2026-09-21 the day it was opened

**Three client sessions independently concluded the server could not copy
(E-)AC-3 into fragmented MP4. They were wrong, and so was every mechanism I
proposed for it.** Closed by a controlled reproduction on node-f with libav
raised to VERBOSE, coordinated with the web client, against the real title on
the real node.

**The measurement that settled it.** Session `ed9b9eb7...`, trace `160e80a0`,
a true copy plan (`mode=remux rank=1`, the negotiator did not decline it):

```
18:45:44 pipeline start mode=remux
18:45:44 first fragment ready elapsed_ms=48 segments=1
18:45:44 pipeline startup complete elapsed_ms=48
```

**48 milliseconds** against a 15,000 ms budget - faster than the AAC control's
89 ms. Zero errors on the node. And then **no stream request ever arrived** for
that session.

**The actual cause, from the client's browser:**

```
MediaSource.isTypeSupported('audio/mp4; codecs="ac-3"')     -> false
MediaSource.isTypeSupported('audio/mp4; codecs="ec-3"')     -> false
MediaSource.isTypeSupported('audio/mp4; codecs="mp4a.40.2"') -> true
```

hls.js parsed the manifest, MSE rejected the audio codec, and it never asked
for media. The element sat at `readyState` 0 while the player's own status line
correctly showed the plan the server had built. The "six non-fatal then two
fatal errors" arrived ~39 s later, long after the pipeline was ready: hls.js
failing on the manifest, not a fetch that failed. The client had asked the
server to copy audio its browser cannot decode.

**Four hypotheses died here, all mine, none of which reached the code:**

1. **`delay_moov` / AC-3 cannot fill `dac3` on a copy.** Killed by experiment
   on node-e before any client run: ffmpeg with macha's exact movflags copies
   AC-3 into fMP4 happily, and refuses with *"Cannot write moov atom before AC3
   packets"* **only when `delay_moov` is removed**. The flag is the fix and it
   works. Core independently killed it from the source with the better
   argument: the mechanism contradicted the comments it cited, because if a
   copy never produced a parsed packet then the 2026-09-07 fix could not have
   worked, as it works by waiting for that packet.
2. **AC-3 vs AAC in fMP4 generally.** A probe replicating macha's exact muxer
   configuration - `delay_moov` **and** `frag_custom` **and** a custom
   `AVIOContext` - produced a first fragment for both codecs, from the real
   failing title through macha's own mount, in 0.73 s.
3. **A supersession/PATCH defect with WAN contention.** Built on 8-of-8
   timeouts being on `PATCH` and none on create. Real split, but a sampling
   artefact: every create the clients made that day happened to transcode
   audio and every PATCH happened to copy it. Killed when the phone saw the
   same failure at *create* on a node that owns its extents.
4. **The first cut consumed by the delayed moov.** A comment at
   `media_engine.cpp:1435` says a flush writing the moov produces no moof, so
   the first published fragment would need a second keyframe-aligned cut.
   Measured: both codecs publish on cut 1.

**Why it is worth this much space.** The symptom was reproduced by three
independent clients on three codebases and the correlation with the audio codec
was perfect. It was still not a server defect. Every mechanism that fitted the
symptom was wrong, and the only thing that settled it was instrumenting the
running node and reading what it actually did.

The standing rule that came out of it, from the web client and worth borrowing:
**do not treat a direct-play stall as a node fault without first checking what
the element is actually pointed at.**
## P0: Copying (E-)AC-3 into fragmented MP4 never produces a first fragment (opened 2026-09-21)

**Supersedes the supersession theory below, which was wrong.** A controlled
experiment from the web client, relayed by core, split it cleanly: on one node,
minutes apart, both created in `direct` and switched by `PATCH`:

- **H.264 + AAC stereo → remux with audio COPIED: works.** Plays, `FMP4`,
  `generation-update-ready`.
- **H.264 + AC-3 stereo → remux with audio COPIED: never plays.**
  `readyState` 0, position 0, six non-fatal hls errors over ~35 s, two fatal
  at ~59 s.

So remux is not broken and the `PATCH` path is not broken. **Copying (E-)AC-3
into fMP4 is what does not complete.** The phone sees the same family at
*create* - `503 playback_pipeline_start_failed`, "timed out waiting for first
fragmented-MP4 segment", four attempts across **two different nodes**, every
one AC-3 or E-AC-3 (2010 AC3 5.1, Skyborn EAC3 5.1). Two nodes matters: it
retires the WAN-contention hypothesis, since one of them owns its extents.

**RETRACTED 2026-09-21, by experiment, before any code was changed. The
`delay_moov` mechanism below is WRONG and is kept only so nobody re-derives
it.** Two controlled experiments on node-e, against the same libavformat 61 the
server links:

1. **ffmpeg CLI, macha's exact movflags.** AAC copy into fMP4 with
   `delay_moov`: works. **AC-3 copy into fMP4 with `delay_moov`: works**,
   2.3 MB of output. AC-3 copy *without* `delay_moov`: fails with
   `"Cannot write moov atom before AC3 packets. Set the delay_moov flag to fix
   this."` - which confirms the comment is correct and the flag is doing its
   job.
2. **A probe replicating macha's muxer configuration exactly** - `delay_moov`
   **and** `frag_custom` and a custom `AVIOContext`, which is the part the CLI
   cannot reproduce. Both AAC and AC-3 wrote zero bytes at
   `avformat_write_header` (identical, so the deferred moov is not
   codec-specific) and both produced a first fragment on the first explicit
   flush: AAC 3,797 bytes, AC-3 1,296 bytes.

**So AC-3 muxes into fragmented MP4 correctly in macha's own configuration,
and the mux path is not where this fails.** Core independently reached the
same conclusion from the source, pointing out that the mechanism contradicted
the very comments it cited: if an AC-3 copy never produced a parsed packet,
the 2026-09-07 fix could not have worked, because it works by waiting for
exactly that packet.

**What the experiments do NOT rule out**, stated so the next attempt starts in
the right place: both read a file from local disk rather than through macha's
own source IO, and both used a substitute AC-3 title rather than the two that
actually failed (2010, AC3 5.1; Skyborn: Ember and Ash, EAC3 5.1), which are not
on the node tested. A 5.1 layout, or the DHT-backed read path, remain
untested.

**The symptom is solid; only the explanation was not.** Three clients
reproduced AAC-copy-works against AC-3-copy-stalls on one node within minutes,
and the television measured `elapsedMs 15051.5` against that node's advertised
15,000 ms budget - `wait_for_initial_fragment` timing out exactly.

The superseded reasoning follows.

**The mechanism is in a comment this repository already carries.**
`src/media_containers.cpp:93-96` states it: *"(E-)AC-3 needs the muxer to parse
a packet before it can write the dac3/dec3 sample-entry box, which is what
`delay_moov` does. Measured on this libavformat: without it the header write
fails 'Invalid argument' (the 503s of 2026-09-07)."* And
`src/media_engine.cpp:1358-1366` sets `delay_moov` on **every** fMP4 output,
not only for those codecs.

So for an AC-3 **copy** there is no decoder and no parse step of our own, the
muxer defers `moov` until it can fill `dac3`/`dec3` from a parsed packet, and
if that never happens the init segment is never written - no init, no first
fragment, and `wait_ready(startup_timeout)` returns false. That matches the
throw site exactly: `src/playback.cpp:1578` is reached only when the wait
failed **and** `state.error` is empty **and** the pipeline is still running.
Not a mux rejection, which would have said "libav pipeline failed before first
fragment"; not an exit, which would have said "ended before first fragment".
Alive, no error, no fragment.

**THERE IS A SECOND, UNRELATED CAUSE OF THE IDENTICAL MESSAGE, and it is a
confound for the evidence above** (Android TV, 2026-09-21). That session
force-stopped its app mid-playback, leaving an orphaned session on
`198.51.100.50` for `tmdb:movie:583`. Relaunching and playing **the same title on
the same node** then failed with the same error - `POST` this time,
`elapsedMs 15026.8`, `503`, "timed out waiting for first fragmented-MP4
segment" - on a plan of **video copy + audio transcode**. No AC-3, no remux, no
audio copy anywhere in it. Deleting the orphan and replaying the same title on
the same node succeeded immediately.

n=1 each way and that session claims no mechanism. Neither do I, but one
candidate is ruled out already: **it is not the probe coalescing path**, which
throws its own distinct "timed out waiting for concurrent media inspection"
(`src/playback.cpp:1225`) rather than this message. What an orphaned session
holds that a *second session for the same media* then waits on is the open
question - retained memory held by a pipeline that was not yet reclaimed is a
candidate worth eliminating first, since it would stall without recording an
error, which is what the throw site requires.

**Consequences for the AC-3 investigation, which matter more than the second
bug itself:**
- The phone's four AC-3 failures are not clean evidence until it is known
  whether they left orphans behind - that is exactly how the television
  produced this one. Ask before treating four attempts as four data points.
- "Timed out waiting for first fragmented-MP4 segment" is now known to have at
  least two causes. Do not attribute an instance to `delay_moov` without
  checking the node for a live session on the same media.
- It is the same family as the entitlement work above: an orphan holding
  resources for one media, rather than an orphan holding the node's only
  transcode slot.

- [ ] Establish what a second session for one media waits on when an earlier
  session for that media is still live. Retained memory first.

- [x] ~~Find out whether `moov` is ever written.~~ Done by experiment: it is,
  for both codecs, in macha's exact configuration. Not the question.
- [ ] Reproduce with the **actual failing media** - a 5.1 (E-)AC-3 title -
  and through **macha's own source IO** rather than a local file. Both were
  substituted in the experiments above and both are untested.
- [ ] Then instrument the pipeline rather than the muxer: if libav writes a
  fragment when driven directly, the question is what macha's cut logic or
  first-fragment wait does differently on these sources.
- [ ] If the muxer needs a parsed frame we are not giving it, attach a parser
  or a bitstream filter on the AC-3 copy path.
- [ ] **Second, separable defect: plan selection is not deterministic.** The
  same Remux request produced `VIDEO COPY` + `AUDIO TRANSCODE · AC3 → AAC`
  once and a true `REMUX · ENG · AC3` copy minutes later on the same node -
  and **the one that played is the one that declined to copy**. If declining
  is correct, the bug may be that it sometimes does not decline.
  `max_audio_transcodes` is 4 on these nodes and the entitlement is per logical
  viewer, so slot availability differs between two attempts seconds apart and
  is a candidate for what selects between the plans.
- [ ] Until then, `carriage_facts` claims `ac3`/`eac3` are fMP4-copyable
  (`src/media_containers.cpp:115-116`) and `docs/streaming.md` repeats it. If
  the copy cannot be made to work, that claim is what is wrong and MPEG-TS is
  the documented route for those codecs.

**Ruled out and worth not re-chasing:** the web client's two remux *seek*
failures carrying the same message were `VIDEO COPY` + `AUDIO TRANSCODE` on
HEVC + E-AC-3 - audio not copied - so they are a poor match and probably a
separate fault.

## P0: The first-fragment timeout on PATCH: LARGELY SUPERSEDED, see the AC-3 item above (opened 2026-09-21)

**Eight first-fragment timeouts on node-f on the day of the 0.48.0 cutover.
All eight on `PATCH`. None on create**, on a node that served 18 successful
creates in one 30-minute window. Reported independently by all four client
sessions as a seek failure, which it is - a large seek is a `PATCH` - and none
of them could see that creation never fails the same way.

The replacement path marks the outgoing generation superseded but does not stop
it before starting the replacement (`src/playback.cpp:2734-2744`), and the
comment there says so deliberately: the old generation must keep serving until
the new one can. So both pipelines are alive during the handover. On a node
that owns its extents the second one reads from local disk and wins easily. On
node-f, which owns none, **both pull 4 MiB stripes across the WAN at 772-3431 ms
each** against a 15 s startup budget.

Viewer-visible: a control freezes for a quarter of a minute and then errors.
Clients recover, sometimes unaided, so it is survivable - but the viewer is
waiting behind a generation they have already abandoned, which is governing
law 2.

- [ ] **First: run a PATCH seek on node-e or node-c**, which own their extents.
  If the timeout does not reproduce there, it is WAN contention during the
  handover window and not supersession being too expensive. **Change nothing
  before this experiment** - the mechanism above is inferred from code and
  timings, not instrumented.
- [ ] Then decide whether the outgoing pipeline should still be drawing WAN
  bandwidth once its replacement is committed.
- [ ] Do **not** just raise `startup_timeout_ms` on node-f. It makes the viewer
  wait longer to be told the same thing.

Collated evidence from all four clients:
[what the clients report](archive/2026-09-21-what-the-clients-report-against-0.48.0.md).

## One abandoned session held a node's only transcode slot for 30 minutes: fixed in 0.48.1, deployed 2026-09-21

Opened and closed the same day. A transcode entitlement was held until the
session was erased, so it outlived its own pipeline by `session_idle_ms`:
thirty minutes against sixty seconds. With `max_video_transcodes` at 1, one
client that crashed, was force-stopped or was reaped in the background closed
that node to transcoding for everybody for half an hour.

Measured on node-f the day 0.48.0 shipped: 57 session creates, zero deletes, and
three separate client sessions refused a transcode by a node nobody was
competing for.

**The fix, on the operator's decision, taking core's threshold over the one
originally proposed here.** The entitlement is released after
`streaming.transcode_entitlement_idle` - five minutes by default - of no
*stream* activity, and reacquired on resume where it may be refused. Releasing
it at pipeline reclamation instead, which was the first implementation, was
kinder to the node and crueller to the viewer: a sixty-one second pause could
lose the slot wherever anything else wanted it, and at one transcode per node
that is any second viewer at all.

Keyed on stream activity rather than control traffic, on the operator's
wording, which makes the client contract one sentence: ask for a stream object
inside the window - a playlist fetch is enough - or reacquire on resume and
risk a 429. Polling the session keeps the session alive and is deliberately not
evidence that anyone still wants media.

The release is per session: it clears only what that logical viewer holds and
is skipped entirely while any sibling session shares it.
`transcode_entitlement_idle_ms` rides telemetry to the per-node status block so
a client can time its keep-alive against the node it is actually on.

**What it does not fix, and why the client-side work still matters:** it bounds
the damage from thirty minutes to five. The session still occupies
`max_sessions` and the per-account cap until `session_idle`, and an orphan is
still the precondition for the unreproduced stale-session 503. The cause of the
orphans themselves turned out to be one bug in core - `stop()` returning
silently when an in-process map entry was missing, discarding every client's
cleanup - fixed at core `61e4d74` the same evening.

## P0: One abandoned session holds a node's only transcode slot for 30 minutes (opened 2026-09-21)

node-f, day of the cutover: **57 session creates, 0 DELETEs**, 18 creates in the
last 30 minutes alone. No client deletes its sessions - not one, all day,
across four client sessions. With `session_idle_ms` at 30 minutes the node
carries roughly 18 live sessions nobody wants.

**The server is not leaking.** Expiry works and returns the slot. The defect is
the interval: with `max_video_transcodes: 1`, one abandoned session that once
transcoded denies transcoding to the whole node for up to half an hour. That is
mobile's seven `resource_limit` refusals, TV's wall, and the web client's
mode switch refusing itself.

**The part that is ours.** A pipeline is reclaimed after 60 s *because no
stream request arrived* - the server has already concluded nobody is watching.
That same evidence may not release the transcode entitlement, which outlives it
thirtyfold. The contract in `docs/streaming.md` is deliberate and the reasoning
is sound (an entitlement evaporating on reclamation would break
resume-after-pause against a busy node), but on a node admitting **one**
transcode the cost of that guarantee is the entire node.

- [ ] Decide: should reclamation release the entitlement when the node is at
  its transcode limit, reacquiring on resume and accepting a refusal then? That
  trades a certain 30-minute outage for a possible refusal at resume.
- [ ] Separately, every client needs to `DELETE`. Client-side, and not a fix
  for this.

## The HTTP server without a thread per connection: 0.43.0, cluster UAT passed 2026-09-20

Plan: [the HTTP server without a thread per connection](archive/2026-09-15-http-server-reactor-plan.md).

**The API was served by sixteen worker threads, and a worker was spent on every
kind of waiting the server does** - a kept-alive connection idling up to 15 s, a
held segment request waiting on the encoder, a slow viewer draining a segment
over the WAN, a direct-play read fetching from a remote replica. Only running a
handler is work. When the pool was gone the node stopped answering health and
status, which is a governing-law-1 violation, and `max_concurrent_holds` was 8
purely to ration that pool.

Shipped in 0.43.0 (2026-09-15): one reactor thread owns every socket and never
waits; a bounded compute pool in two lanes, control for
health/status/session/users and data for everything else; the two routes that
wait on the media pipeline return a deferred result and are woken by the segment
store instead of parking a thread. `max_concurrent_holds` became 64, a fairness
bound rather than a thread ration.

**Cluster UAT passed 2026-09-20 on the condition the plan set itself.** Deployed
to node-e and node-f on 2026-09-15. Over the five days since, node-e's journal carries
**zero** `reactor stall` lines and 192 slow-request lines from the log this plan
built. It held through the 2026-09-19 loader-I/O incident, which saturated the
disk at 86% iowait and made handlers slow without the reactor ever sleeping. A
deliberate 8 GB reproduction on 2026-09-20 measured control-plane service time at
**p99 1.2 ms on-box and 2.0 ms at haproxy, with zero client aborts**, under 2,048
durable extent puts and a 4.8 s durability barrier.

The "Status took 10 s" item in `ACTIVE.md` was retired with it: the plan named
worker starvation as the remaining hypothesis and said the reactor would settle
it, and it has not recurred in five days.

**What this did not cover, found by that same incident:** the reactor never
waits, but the disk underneath it obeys no law at all. Control was protected
here; the data lane was not. That is the P0 at the top of `ACTIVE.md`.

Not in scope, as planned: `sendfile`, reactor sharding, HTTP/2, in-process TLS,
and the RPC transport, which is also thread-per-connection.

## A seek goes where it was asked to go: 0.46.0, 2026-09-18

Plan: [a seek goes where it was asked to go](archive/2026-09-18-seek-does-what-it-is-told-plan.md).
The open remainder - the seek fast path never being taken - stayed in
`ACTIVE.md` as a P1 rather than being carried along here.

**A remux seek starts after the position asked for, by up to 9.3 s, always
forward, and the content in between is in no generation at all.** No client can
recover it. Measured on node-e and node-f on 2026-09-17 across four occasions, worst
case 9,293.9 ms, confirmed independently by the browser's own media-element
duration arithmetic. The operator watched it happen. Plan:
[a seek goes where it was asked to go](archive/2026-09-18-seek-does-what-it-is-told-plan.md).

`media_vod::indexed_plan` (`src/media_vod.cpp:41-63`) discards every keyframe
earlier than the request and takes the first survivor; the transcode paths do
the same through `nearest_keyframe_at_or_after` (`:97-105`). The alignment is
deterministic, so a client bound that rejects an over-far start cannot make
progress: 147 `session-update` calls in 33.3 s with the seek never landing.

**The governing rule, stated by the operator: the server does what it is told.**
It does not change the mode a client asked for and it does not move the position
a client asked for. Where a mode cannot begin a stream at the exact position,
the response says so instead of relocating the request.

The shape, agreed with both client sessions before it was written:
`seek_ms` (the baseline, meaning unchanged), `seek_offset_ms` and
`seek_requested_ms`, with `seek_ms + seek_offset_ms == seek_requested_ms`
exactly and the offset never negative. Transcode is frame-accurate with a zero
offset; remux takes the last keyframe at or before the request and carries the
remainder as the offset; direct is the request with a zero offset. **No mode is
ever substituted** - an earlier draft had remux fall back to transcode and the
operator rejected it as the same second-guessing as moving the seek.

- [x] Backward alignment in `indexed_plan`, and both transcode paths stop
  snapping. `nearest_keyframe_at_or_after` is deleted.
- [x] The three fields through `HlsVodPlan`/`PlaybackPlan` to `session_json`,
  plus `docs/streaming.md`, `docs/configuration.md` and the client contract
  entry in `ACTIVE.md`.
- [x] Cue density logged on a successful plan as well as a rejected one:
  entries, longest gap, median gap.
- [x] The seek fast path names the precondition it declined on, and a
  non-seek-only PATCH says which part of the request made it one.

Tests: `test_a_seek_goes_where_it_was_asked_to_go` walks the invariant through
the HTTP payload for remux, transcode and direct, on both create and `PATCH`;
`test_media_vod_index_planning_rejects_partial_indexes` and
`test_reseek_hls_vod_reuses_prepared_random_access_state` pin the planner,
including the fractional-millisecond keyframe that must not attract a seek to
itself and the empty-index case that keeps the mode rather than substituting it.

## Cluster health became a capability, and Status stopped paying for diagnostics: 0.38.5 and 0.39.1, deployed 2026-09-13

Supersedes "2. Split lightweight status from expensive diagnostics" and the
operator's request for a Status role, both in `ACTIVE.md`. The API contracts
these created are listed under "What the four client sessions now depend on"
there, because clients depend on them and this ledger is not where anyone
looks first.

- [x] **`view_status` (0.38.5).** `/api/v1/status` and `/api/v1/status/*`
  carried no role, so a session the cluster had granted *nothing* - which
  0.38.4 made a legitimate state - was still shown the node roster, every
  node's capacity, and the whole diagnostics tree. The old argument for leaving
  it ungated (an importer watching an ingest needs cluster health) survives as
  an implication instead: every capability implies `view_status`, exactly as
  every capability already implied `media_viewer`. It is the weakest
  capability - implied by everything, implying nothing - so granting it alone
  makes health public without handing out media.
- [x] **Implications resolve at mint, not only at write.** `verify()` and the
  anonymous mint path expand the stored role set, so an account written before
  a role existed gains it at its next login with no migration. Without this,
  upgrading would have taken Status from every existing account until each was
  edited by hand. Verified against the live table: no stored record carries
  `view_status` and none needs to.
- [x] **`GET /api/v1/health` (0.38.5).** Unauthenticated, role-free, answers
  during recovery, and reports only whether this node is serving - no version,
  no node id, no topology, because it is reachable by anyone wherever the API
  is. It exists because things were reaching for `/api/v1/status` to answer a
  question it was never the right route for.
- [x] **The status/diagnostics split (0.39.1).** Diagnostics was 68% of the
  live payload, but the locks were the larger cost: assembling it took one in
  nearly every subsystem on the node, several held by the busy paths that make
  someone open Status. It now lives at `GET /api/v1/status/diagnostics`, and
  the light response names that route in `diagnostics_endpoint` so a client
  reading the old shape finds a pointer rather than an `undefined`.
- [x] **A latent gating bug fixed in passing.** `Service::handle_http`
  dispatched Status *before* the role gate ran, so a `required_role()` entry
  for it was unreachable. The 0.38.5 gating worked only because the dispatch
  moved with it.

## One bad pack record no longer takes a backend offline: 0.38.3, deployed 2026-09-13

Resolves the live incident this file's sibling `ACTIVE.md` opened with on
2026-09-13. Full diagnosis, the mechanism, and the two shapes recovery now
handles are in `archive/2026-09-13-torn-pack-header-recovery-plan.md`; the release
notes are in `CHANGELOG.md` under 0.38.3.

- [x] **node-c's 8 TB DATA backend was offline over 125 bytes.** A power loss
  between the pack `write()` and the durability domain's `syncfs` left the file
  extended by exactly one `pack_header_size` of zeroes. Recovery truncated two
  torn-tail shapes but threw on a third - a header present but undecodable -
  so the `LocalStore` constructor failed, the pool marked the backend offline,
  and `StoragePool::limit()` reported 0 because `token_known` was never set.
  The node then advertised `capacity=0` while reporting data storage *ready*.
- [x] **Recovery settles an undecodable header instead of refusing the pack.**
  It looks for a decodable header after the bad one (magic, then the header's
  own SHA-256, one pack, 1 MiB chunks). Nothing after it → torn tail,
  truncated. Something after it → damage inside the pack: the span is skipped
  and counted as dead bytes for compaction, the records after it are indexed,
  and the loss is logged at `error` for replica repair. Neither takes the
  backend offline.
- [x] **Verified live, not just in tests.** node-c on 0.38.3 logged
  `truncated undecodable pack tail path=…pack-00000000000000001206.pack
  offset=29841717 bytes=125 zero_header=1`, brought the backend online in
  97 ms, and reported `capacity=8796093022208 used=735796755266`. The node had
  been holding **685 GiB** of authoritative data all along - the backlog's
  "node-c holds 0 of 1618 artwork objects" was a consequence of the backend
  being offline, not of it being empty. `zero_header=1` confirmed the ext4
  zero-fill shape that was predicted from the writer's code path.
  Status carries `diagnostics.data_store.pack_recovery_truncated_tails: 1`.
- [x] **No hand repair was performed.** The operator's instruction was that
  Macha self-heals; the pack was left untouched and the deployed code fixed it
  on start-up.
- [x] **node-e returned on its own** after a reboot at ~12:41 the same day and
  now runs 0.38.3. Its cause is not recoverable - the node keeps no persistent
  journal (see the P0 follow-up in `ACTIVE.md`).

## Cluster users, passwords and roles: 0.38.0, deployed 2026-09-12

Supersedes the "No authorization tiers yet" P0 in `ACTIVE.md`. Design and the
seven places the implementation diverged from it are in
`archive/2026-09-12-cluster-users-and-roles-plan.md` (see its "What actually shipped"
section - the plan itself was not edited, so it stays usable as evidence).

- [x] **Cluster-replicated users, passwords and roles.** `UserStore`
  (`src/users.hpp`), `user_sync` RPC, `/api/v1/users`, `macha-users`.
  Passwords are scrypt with per-record parameters; the table is sealed at rest
  under an HKDF subkey, because it replicates to an offsite node. Verifying a
  password reads only the local replica - no RPC, no metadata, no catalogue -
  so a node that is alone, or whose metadata has gone read-only, still
  authenticates.
- [x] **Roles are capabilities, not a ladder.** `media_viewer`, `importer`,
  `manager`, `manage_users`; every role implies `media_viewer` and nothing else
  implies anything. Resolved at mint time, gated in one place before dispatch
  (`Service::required_role`).
- [x] **root and anonymous are ordinary accounts** created once by the founding
  node, neither renameable nor deletable. Anonymous access is the anonymous
  account's roles rather than a config key. At least one account always holds
  `manage_users`, enforced in `UserStore` rather than only the API.
- [x] **Three latent session defects found and fixed on the way.** Session
  gossip had never once run since 0.24.0 (wrong frame class on send,
  undispatched on receive); `propagate_session` blocked login for up to 30 s per
  unreachable-but-active peer; periodic gossip drew from the same memory budget
  as data work and could wedge a loader (fixed by moving session/user gossip to
  `FrameType::control`).
- [x] **Gossip re-announces every 30 s.** `broadcast_best_effort()` reports
  frames queued, not delivered, so a peer whose inbound route is not usable yet
  can be marked told having received nothing. Found during this release's own
  rollout: an upgraded node came up with an empty user table and refused every
  request until the sending node happened to restart.
- [x] **`DataResourceArbiter::acquire` no longer waits for ever.** It waits in
  no-progress windows - any release resets the window - and logs the class,
  size and used/active/waiting counts when it gives up. New
  `dht.data_credit_no_progress_deadline_ms`, 120 s.
- [x] **`test_storage_data_credit_reserves` no longer depends on the host.**
  `maintenance.background_concurrency` defaults to `hardware_concurrency() / 2`,
  so its three loader acquires deadlocked for 360 s on any machine with fewer
  than six cores - every node in this cluster - while passing on a twelve-core
  development machine. The test now states the ceiling it means to test. This is
  the "passes in isolation" class `ACTIVE.md` had already flagged; the cheap
  check (core count) was the one that found it.
- [x] **`catalogue.api.advertised_endpoint` is validated at load.** The shipped
  example had always claimed a path was "rejected at startup"; nothing checked.

Deliberately not built: **no recovery key and no recovery endpoint.** One must
be presentable without an account to be useful, which means a standing
unauthenticated path to the most privileged account in the cluster, bought with
a capability that already exists behind strictly more access - anyone who could
present one has root on a node, where `macha-users passwd root` does the same
job. The machinery (an X25519 envelope sealing the cluster key, so a key can be
verified without anything derived from it being stored) is implemented and
tested but uncalled; `test_no_recovery_route_is_exposed` stops the route being
reintroduced by accident, and `macha-recover` ships saying so.

## libtorrent port mapping stated, and an unbindable advertise refused: 0.38.2

- [x] **`torrent.upnp` and `torrent.natpmp` exposed.** libtorrent maps its own
  listen port and both default on inside libtorrent, so the session created
  router mappings regardless of configuration: a node with
  `network.upnp.enabled: false` still had 6881 mapped. Defaults unchanged
  (true), so no node's behaviour shifted - the point is that it is now
  refusable and visible.
- [x] **`torrent_listen_interfaces()` refuses an address it cannot bind.**
  0.37.2 made the session bind the node's advertised address, correct while
  that was a LAN IP. Once nodes advertised public DNS names it bound *nothing*,
  silently: `listen_interfaces` takes an IP literal or a device name, never a
  hostname. It now uses the advertised address only when it parses as an IP
  literal, and otherwise binds every interface and says so.
- [x] **Port-mapping outcomes leave DEBUG.** Success once at info, failure once
  at warn with what to do about it. node-c ran for hours with "no router found"
  and nothing above debug mentioned it, while its peer counts stayed low and it
  could not seed.

## node-e publication livelock: 0.36.8 + 0.36.9, deployed 2026-09-09

- [x] **The whole of the "node-e publication livelock starves RPC and takes the
  node out of the cluster" item from `ACTIVE.md`.** Two defects, one in each
  release, and the item's own diagnosis of *why* the parking discipline could
  not catch it turned out to be exactly right: the work never failed, so
  nothing could park it.

  **0.36.8 - reassembly starvation and an unbounded wait.** `MessageAssembler`
  could not get a retained-memory lease to reassemble an inbound frame, threw
  `process retained-memory RPC reassembly saturated` and killed the channel
  about once a second, so peer channels died 1–2 s after connecting and
  telemetry - the only consumer that never re-dials - appeared to vanish. The
  loop is closed exactly as the item described: publication holds its bytes
  until a peer confirms, the confirmation is a frame that must be reassembled
  into the same ledger, and that reassembly is refused because publication is
  waiting. Fixed with `runtime.reassembly_memory_reserve_bytes` (32 MB),
  placed below the control/viewer waiter gate and above the loader gate and
  durable-lower budget - both halves load-bearing, since above every gate it
  inverts the deadlock and above the viewer gate it breaks governing law 2.
  Separately, the publication `DataWorkContext` carried no deadline at all, so
  the wait took the unbounded `cv_.wait` branch and all eight commit workers
  sat in `ensure_buffer_memory` holding 492 MB between them.
  `fuse.publication_no_progress_deadline_ms` (30 s) makes that a bounded
  no-progress budget that enters the ordinary retry/park path.

  **0.36.9 - the hold-and-wait itself.** Every byte of `owners.publication` is
  a `WriteHandle` extent lease. A writer is retained across clean yields and
  retryable failures so a resumed publication never replays spool bytes, and
  it keeps its leases while retained; publication scheduling is otherwise
  breadth-first, so the number of writers holding partial state was simply the
  width of the backlog - 123 leases at a 4 MiB extent, the entire durable-lower
  budget. No byte budget could fix it, which is why lowering
  `publication_inflight_bytes` from 256M to 96M had changed the inflight figure
  and left `owners.publication` at 515,899,392 unchanged.
  `fuse.publication_max_open_writers` bounds how many inodes may hold a writer,
  derived from `runtime.loader_memory_reserve_bytes`.

  **Evidence.** node-e before: 317 publications started, **0** completed,
  `owners.publication` 515,899,392 byte-identical across restarts at 99.7% of
  the durable-lower budget, spool 8,589,783,970 draining at 0 B/s, 190 backend
  failures. After the deploy the spool drained to **0** with
  `data_publication_bytes_confirmed` reading exactly 8,589,783,970 - every
  byte - in about 45 minutes. Over the following 15 hours under live ingest the
  cluster published ~475 GB with `parked_publications` 0, `waits.loader` 0 on
  every node, peak ledger use 156 MB of 768 MB, and zero warnings or errors.
  A viewer request had been failing on this node with `viewer fragment memory
  admission unavailable` before the fix, so governing law 2 was being violated
  in practice, not merely at risk.

  Two defects **in the fix itself** were found the next day and remain open in
  `ACTIVE.md`: the no-progress counter misses `rebuild_step` and the
  non-pipelined `flush()` and counts the wrong thing anyway, and the
  open-writer bound is soft and can overshoot by up to `commit_workers - 1`.
  Neither has fired. Plan and post-deploy audit in
  [`archive/2026-09-09-publication-hold-and-wait-plan.md`](archive/2026-09-09-publication-hold-and-wait-plan.md);
  the handover that preceded it is
  [`archive/2026-09-09-publication-livelock-continuation.md`](archive/2026-09-09-publication-livelock-continuation.md).

## Self-healing disciplines: 0.29.0 → 0.32.0

- [x] Executed the whole of
  [the self-healing disciplines plan](archive/2026-09-06-self-healing-disciplines-plan.md),
  written after one afternoon of ordinary load surfaced six P0 defects, each
  hidden behind the previous, all instances of four habits: trusting
  bookkeeping over re-derivable truth, retries that turn "not yet" into
  "forever", recovery that refuses instead of resolving, and snapshots that
  carry retirement history.
- [x] 0.29.0 - durability is re-derived from disk, not asserted from a dead
  token. This closed the `object durability quorum unavailable before
  publication` wedge: three recovered inodes on node-c had retried
  `required=1 durable=0` on the same object ids for the life of each process
  while 14.5 GB sat in the spool and the WAN socket idled. The barrier now
  probes the restarted peer with the object ids and re-stamps the batch, so
  a requirement naming a dead `durability_epoch` no longer outlives that
  peer's restart.
- [x] 0.30.0 - "not yet" never becomes "forever": one `RetryPolicy` per work
  item with backoff and a terminal parked outcome an operator resolves
  (`parked_publications`, `manage/parked-publications`), replacing three hot
  loops including the ~40/s spin on `FUSE namespace advanced during data
  publication` during startup recovery. The 120 s `service_startup_timeout_ms`
  elapsed-time gate - which turned a slow-but-progressing 5-minute replay into
  an infinite crash loop eight times on node-c - became a no-progress gate
  (`startup_progress.hpp`, `service_startup_no_progress_ms`, absolute ceiling
  now off by default). Regression:
  `test_service_startup_gate_waits_while_recovery_progresses`.
- [x] 0.31.0 - recovery resolves rather than refusing, with a journal fuzz
  fixture (`test_fuse_journal_fuzz_every_frame_mutation_still_starts`).
- [x] 0.32.0 - DLT7: a flags byte per topology set, so a merge delta no longer
  has to resend the whole standing conflict set (~305 KB on the cluster, ~100
  merges/day × 3 replicas of pure history growth) whenever `merge_parents`
  changes. Plus canonical tombstones and conflicts compacted out of the
  snapshot.
- [x] Evidence per discipline, and the closing two-writer / rolling-restart
  run, in [`archive/2026-09-06-self-healing-uat.md`](archive/2026-09-06-self-healing-uat.md).
  Follow-ups filed there remain open and are indexed in `ACTIVE.md`.

## Retention-check batching and cheap presence: 0.26.0, 0.32.7–0.32.10

- [x] Root-caused and fixed the live incident where a bulk movies rsync to
  `node-e` froze data publication entirely and pinned the maintenance
  thread near 100% CPU for minutes: `DistributedStore::retain_data`'s serial
  per-extent `has_on` loop, each call either a full local decrypt+hash or a
  synchronous control-plane RPC, producing a hard `retention claim … control
  RPC deadline exceeded` against an unrelated peer - a direct
  governing-law-1 violation. Plan, root-cause trace and the correction the
  test suite caught mid-implementation (`rebalance_step`/`repair_step`'s
  presence checks could *not* move to the cheap path, having no downstream
  re-verification) in
  [retention-check batching and a cheap local presence check](archive/2026-09-06-retention-check-batching-and-cheap-presence-plan.md).
- [x] This subsumed the separately-filed scaling item that `LocalStore::valid()`
  was used as a cheap presence check while doing a full read + AES-GCM decrypt
  + SHA-256.
- [x] Measured on the real three-node cluster during a live bulk import
  (0.32.7 remote claims are `has()` not re-reads; 0.32.8 parallel barrier
  fan-out; 0.32.9 presence remembered rather than `stat`'ed; 0.32.10 CONTROL
  puts together to the nearest replica): node-e retention avg 5,217 ms → 121 ms,
  publish avg 556 ms, no `deadline exceeded` or `peer closed` since 0.32.7.
  Numbers in [`archive/2026-09-06-self-healing-uat.md`](archive/2026-09-06-self-healing-uat.md).
  The N² retention-journal growth that run also recorded stays open in
  `ACTIVE.md`.

## Correctness and security fixes: 0.24.1 → 0.24.4

- [x] **`NodeRuntime::accept_history_checkpoint_proposal()` accepted
  unconditionally - 0.24.1.** Confirmed as the live root cause of a real
  outage, not a theoretical gap: a lagging proposer whose own survey was
  already stale got an unconditional ack from every participant for a floor
  they had moved past, then durably committed and compacted *itself* to that
  stale floor, discarding the only shared ancestry two-parent reconciliation
  had - which is exactly what produced "divergent metadata heads have no known
  common ancestor" across all three nodes on 2026-09-05 (confirmed by
  cross-node journalctl timing). `MetadataReplica::record_checkpoint_ack()`
  now validates the proposal's `floor_hash` against this replica's own
  accepted head before acking, on both the RPC and local-owner paths.
  Regression:
  `test_history_checkpoint_ack_refuses_a_floor_this_replica_has_already_superseded`.
  This prevents recurrence; it did not retroactively restore ancestry already
  discarded.
- [x] **Data race on `LocalStore::last_mutation_generation_` - 0.24.3.**
  `scan()`'s write moved under `m_`, matching `durability_barrier()`'s read.
- [x] **Cleared ingest jobs could resurrect - 0.24.3.** Seven sites (one more
  than originally scoped) in `src/ingest.cpp` moved from unguarded
  `jobs_[job.id]` to `find()`-guarded access, matching what
  `should_pause_or_cancel()` already did. Regression:
  `test_cleared_ingest_job_does_not_resurrect_while_worker_finishes`.
- [x] **`MetadataReplica::accept_commit()` held the global replica mutex
  across `persist()` - 0.24.3.** Writing the entire snapshot payload
  (potentially hundreds of MB) on the single metadata RPC worker. The
  checkpoint write now happens after `m_` is released, serialized only against
  other durable-mutation writers, mirroring the off-lock-write /
  on-lock-bookkeeping pattern `import_history()` already used.
- [x] **Wedged namespace queue on a non-retryable error - escape hatch in
  0.24.3, fixed forward in 0.24.4.** `GET/POST
  /api/v1/manage/filesystem/blocked-namespace-operation[/skip]` lets an
  operator abandon a wedged operation by exact sequence number; never
  automatic. The 0.24.3 version of this fix had a journal-bookkeeping bug that
  crash-looped a node on restart - which is what put the subsystem crash
  isolation item on the backlog.
- [x] **Non-constant-time bearer token comparison - closed as a side effect of
  0.24.0.** `http.cpp` no longer holds or compares a raw bearer token;
  `SessionManager::validate()` hashes the presented token (SHA-256) before any
  lookup, so the untrusted byte comparison no longer exists.

## Breaking config change: `mount_path` moved to `fuse.mount_path`: 0.25.0

- [x] Top-level `mount_path` became a hard startup error ("obsolete
  configuration key: mount_path (moved to fuse.mount_path)") rather than
  silently ignored. Every node's `macha.yaml` has since moved its line under
  `fuse:` - all three cluster nodes run 0.34.0.

## node-c SSH unresponsiveness during builds: diagnosed, not a code defect

- [x] "Node 50 loses SSH responsiveness with Macha active during a build" was
  diagnosed as node-c browning out under load (power/undervolt), not a Macha
  scheduling or memory defect. It is now a standing operational rule rather
  than an open investigation: never run `cmake --build` on node-c - build on
  node-d and ship the staged `make install DESTDIR=` tree - and rate-cap its
  rsync (`--bwlimit`, `nice -n 10 ionice -c3`).

## Cluster session/auth subsystem, `/api/v1/session`: 0.24.0

- [x] Shipped `POST/GET/DELETE /api/v1/session`: anonymous-only bearer-token
  session creation, introspection and revocation. Every non-exempt API route
  now requires `Authorization: Bearer <token>` - this closes the
  previously-logged "auth optional when `token_file` unset" P0 security gap
  as a side effect of replacing the mechanism entirely.
- [x] Sessions are cluster-replicated (push-on-mutation plus periodic gossip
  backstop, modelled on `TelemetryStore`) and persisted locally, with each
  node's own in-memory replica doubling as its O(1) lookup cache - no
  separate cache layer, so a pushed mutation is the invalidation.
- [x] Retired `Macha-Viewer-Session`/`X-Macha-Viewer-Session`/
  `viewer_session_id` in favour of the authenticated session id for playback
  logical-viewer correlation, and moved playback's `Idempotency-Key` from a
  request header to an `idempotency_key` query parameter.
- [x] Built extension seams for later work, not yet used: `CredentialValidator`
  (real, non-anonymous credentials) and `session_has_role()` (per-route/action
  role gating - still not wired into any route).
- [x] Fixed during joint live testing: `create()` didn't enforce
  `max_sessions` (only the gossip `apply()` path did) - a client-side timer
  bug caused a real re-mint storm against a live dev node. `create()` now
  returns `nullopt`/`429 too_many_sessions` at capacity; regression test
  `test_session_create_enforces_max_sessions` added.
- [x] Coordinated the client-side contract with the Macha UI Work session in
  parallel; verified end-to-end against a live running node (create → gated
  route with/without token → introspect → revoke → post-revoke rejection).
- [x] Closed the separately-logged "non-constant-time bearer token comparison"
  P0 security item as a side effect of this rework: `http.cpp` no longer holds
  or compares a raw bearer token at all (the old `bearer_token_`/`read_token()`
  plain `!=` compare was removed entirely). `SessionManager::validate()`
  (`src/session.cpp`) hashes the presented token with SHA-256 before any
  lookup and does a `std::map` lookup on the digest, matching the plan's
  original design reasoning - confirmed by code audit on 2026-09-05, no fix
  needed.

Evidence: `CHANGELOG.md` 0.24.0.

2026-09-05: backfilled the eight releases (0.23.4–0.23.11) that shipped after
this ledger's previous update, found stale during a full backlog
reprioritisation pass. Full detail for each remains in `CHANGELOG.md`; entries
below are intentionally brief pointers rather than re-narrated detail.

## Snap transcode seeks to source keyframes: 0.23.11

- [x] Fixed a seek deep into a transcoded title costing ~7s to first fragment
  by snapping the transcode seek to the nearest source keyframe
  (`media_vod::nearest_keyframe_at_or_after`), without reusing remux's
  whole-file density-checked `indexed_plan`, which was observed to silently
  reject the snap on long files with any sparser GOP elsewhere.
- [x] Fixed a rounding bug (`llround` → `ceil` on the keyframe timestamp) that
  was making the container seek land one keyframe early, discarding a full
  extra GOP for nothing. Verified live: ~7s → ~4s. A residual ~1.7s gap vs.
  position-zero remains unexplained and is intentionally left open - tracked
  under playback P0 item 1 above via the `media playback pipeline seek timing`
  diagnostic added to isolate it.

Evidence: `CHANGELOG.md` 0.23.11.

## Fix seek/generation-replacement stall on stale segment requests: 0.23.10

- [x] Fixed a segment request against a superseded playback generation
  blocking for the full 15s `streaming.startup_timeout_ms` before returning
  404, via a reversible `MediaSegmentStore::mark_superseded(bool)` signal
  distinct from the irreversible `cancel()`.
- [x] Not confirmed as the cause of a separately reported ~1-2s live A/V
  offset symptom - that investigation continued into the audio-drift work
  above.

Evidence: `CHANGELOG.md` 0.23.10.

## Fix audible pitch shift from drift correction, and the drift fix itself: 0.23.8/0.23.9

- [x] 0.23.8 shipped bounded audio drift compensation for transcoded playback
  (`audio_next_pts` re-anchoring), measured live at ~0.4ms drift/second before
  the fix.
- [x] 0.23.9 replaced 0.23.8's `swr_set_compensation()` mechanism (which
  worked but caused an audible pitch shift, since nudging the resample ratio
  changes pitch) with libswresample's own `async=1` + `swr_next_pts()`
  correction, which injects/drops samples rather than changing the ratio.
  Verified: healthy audio over 8 minutes, drift within ±15ms.
- [x] Known gap carried forward: no automated regression harness yet for the
  real (non-stub) transcode audio path - tracked under playback P0 item 1
  above.

Evidence: `CHANGELOG.md` 0.23.8, 0.23.9.

## Per-node advertised API address for any-node Direct Play failover: 0.23.7

- [x] `/api/v1/status` now reports `api_host`/`api_port` per node, distinct
  from the internal RPC bind address, fixing failover guessing the wrong port.
- [x] Added optional `catalogue.api.advertised_host`/`advertised_port` for
  NAT/port-forwarding. Static config-only for now - UPnP/external-IP probing
  of this endpoint remains open under P1 above.

Evidence: `CHANGELOG.md` 0.23.7.

## Safe distributed checkpoint and metadata-history compaction: 0.23.6

- [x] `MetadataReplica::compact_history_if_safe()` - an existing, already-tested
  primitive with zero production callers - is now actually invoked, via a
  leaderless propose → durable-ack → commit → prune round gated on every
  durably-known participant acknowledging the same accepted-head hash
  (mirroring the existing `all_known_reachable()` gate used for destructive
  object GC). Unbounded `history.log` growth (the direct cause of a prior
  37MB → 20.9GB blowup) is fixed; a returning node whose floor was pruned
  elsewhere now converges automatically.
- [x] No client-visible behaviour change. Confirmed directly against
  `src/metadata.cpp` during the 2026-09-05 code audit as real and complete,
  not just a changelog claim - see the still-open byte-bounded-cache/shedding
  follow-up under the structural-safety P0 tier above.

Evidence: `CHANGELOG.md` 0.23.6.

## Cluster-wide ingest/torrent job visibility and control: 0.23.5

- [x] `GET /api/v1/ingest/jobs` and `/api/v1/torrents/jobs` now answer with
  every job in the cluster (on-demand RPC survey, not replication), each
  tagged with its owning `node_id`; an unreachable peer is skipped rather than
  failing the whole request.
- [x] `POST .../jobs/{id}/{pause,resume,retry,cancel,clear}` forwards to the
  owning node when the receiving node doesn't have the job locally, preserving
  404-vs-409 semantics cluster-wide.

Evidence: `CHANGELOG.md` 0.23.5.

## Signed artwork capability URLs: 0.23.4

- [x] Catalogue responses embed a signed, short-lived capability URL
  (`?exp=&sig=`, HMAC'd with the cluster auth key) on each artwork reference,
  letting a client use a plain `<img src>` without a bearer header. Default
  TTL 24h. Note: the URL is not yet actually cache-friendly - see the P2
  catalogue item above about `exp`/`sig` needing to be quantized so repeated
  fetches produce an identical URL.

Evidence: `CHANGELOG.md` 0.23.4.

## Remove per-request connection setup from Status and streaming: 0.23.3

- [x] `http.cpp` negotiates HTTP/1.1 keep-alive by default, with bounded
  `keep_alive_max_requests`/`keep_alive_idle_timeout`, falling back to
  `Connection: close` only on explicit request, protocol/version mismatch, or
  backlog pressure. Verified directly against current `src/http.cpp`.
- [x] Also shipped in 0.23.3: truthful per-node `phase` (fixing the rolling-
  deployment incident where recovering nodes reported fabricated-looking
  healthy zeros) and serialized foreground metadata-head reconciliation
  (fixing a live 37MB → 20.9GB metadata-history blowup in under a week). The
  *aggregation* half of Status truthfulness was later found still open - see
  the P1 item above.

Evidence: `CHANGELOG.md` 0.23.3.

## Bounded terminal FUSE recovery failure

- [x] Reproduced node-c's crash-recovery state in which durable spooled writes
  target a path absent from the accepted namespace.
- [x] Prevented a terminally poisoned inode from being re-admitted indefinitely,
  while preserving its journal/spool and leaving retryable failure semantics
  unchanged.
- [x] Passed 65/65 FUSE tests, 277/277 complete core tests and 4/4 runtime tests.
- [x] Deployed complete source as 0.23.1 to all four nodes. The three Linux
  binaries are byte-identical. The exact live inode-922 failure occurred once,
  stayed settled, and left the mount and local API responsive.

Evidence: [terminal FUSE recovery loop](archive/2026-09-03-fuse-terminal-recovery-loop.md)

## Persistent logical-viewer transcode admission

- [x] Replaced physical-running-pipeline admission accounting with one retained
  video/audio entitlement per persistent logical player/UI session.
- [x] Added `Macha-Viewer-Session` reconciliation for replacement POSTs while
  preserving PATCH, generation, idempotency and ownerless ephemeral-session
  semantics.
- [x] Serialized child-pipeline handover, retained entitlement through idle
  reclaim and Direct/Remux transitions, and released it only at DELETE/expiry.
- [x] Added separate physical-pipeline diagnostics and deterministic coverage
  for replacement POSTs, repeated seeks, every playback mode, contention,
  reclamation and exact capacity release.
- [x] Passed 24/24 playback tests, 276/276 complete core tests and 4/4 runtime
  dependency tests; deployed complete source to all four nodes with identical
  Linux binaries and a healthy, writable generation-3904 clean baseline.

Evidence: [logical viewer transcode admission](archive/2026-09-03-logical-viewer-transcode-admission.md)

## Phase 2 bounded FUSE operation metadata

- [x] Added a configurable aggregate heap admission bound for durable `DataOp`
  history, checksum-vector capacity and a concurrent publication snapshot.
- [x] Made saturation wake publication and wait on durability/retirement events;
  acknowledged work remains durable and recovery-safe.
- [x] Added current/peak/limit/wait diagnostics and hard-bound plus liveness
  regressions. The complete filesystem/FUSE suite passed 64/64.

Evidence: [Phase 2 operation-metadata bound](archive/2026-09-02-phase-2-operation-metadata-bound.md)

This is the completed-work ledger for the current session. An item belongs here only after implementation and its stated verification are complete. Detailed design notes, exact test results, and UAT measurements remain in the linked records.

## Hydration shutdown ownership and first retained-owner diagnostics

- [x] Reproduced the live late-submit race which threw `hydration executor is
  stopping` through a scheduler `std::jthread` and aborted node-c during stop.
- [x] Made late submission a normal rejected result, completed executor-owned
  queued promises before join, and added explicit cancellation/rejection
  accounting plus a deterministic blocked-provider shutdown regression.
- [x] Added O(1) current retained-owner counters for FUSE operations, checksums,
  overlay ranges, publication snapshots, durability tickets and publication
  pipeline bytes; clean completed inodes release empty operation-vector
  capacity.
- [x] Added active playback fragment resident, spill, descriptor and VOD-plan
  ownership counters.
- [x] Passed 62/62 focused FUSE tests, a clean 260/260 parallel core run, and
  3/3 runtime tests. Loaded stable-RSS acceptance remains active.

Evidence: [shutdown and retained-owner checkpoint](archive/2026-09-02-shutdown-and-retained-owner-checkpoint.md)

## Asynchronous identity reset and retired-node status: 0.22.2

- [x] Captured the deployed failure: resetting obsolete node-e identity `85ff…`
  applied its tombstone immediately but held the HTTP response for 34.7 seconds
  while synchronously publishing a 5.77 MB metadata snapshot.
- [x] Moved peer propagation and metadata auditing to a coalescing background
  worker. Reset now returns `202 Accepted` after only its small locally durable
  operational tombstone, with `audit_state: "queued"`.
- [x] Excluded retired identities from ordinary status rows, offline health,
  replica counts and capacity totals. Per-node detail preserves the durable
  record with `state: "retired"` and reset audit data.
- [x] Added a regression which holds the metadata mutation owner while reset
  admission completes in under 500 ms, plus reset propagation/unavailable-state
  and retired-status coverage. All 252 core tests and all 3 runtime tests pass.
- [x] Deployed to all four nodes. Live reset returned `202` in 2.568 ms and its
  queued metadata audit completed 312 ms later at generation 2234. Both node-c
  observers omitted obsolete identity `85ff…` from normal cluster status. After
  recovery from a separate node-e disk `EIO`, all four current identities reported
  online, healthy and writable at generation 2234.

Evidence: [identity association retirement](archive/2026-09-01-identity-association-retirement.md)

## Exact metadata reconciliation recovery: 0.22.2

- [x] Reproduced and corrected compact-delta selection for reconciliation which
  reorders an append-ordered garbage/tombstone set. Unrepresentable ordering now
  selects a full immutable record instead of emitting a byte-inexact delta.
- [x] Added one bounded local full-record fallback after compact-body rejection,
  matching remote-replica safety without retrying or loading full history.
- [x] Added regressions for both ordering rejection and local fallback; all
  250/250 core and 3/3 runtime tests passed.
- [x] Deployed complete source as 0.22.2 to all four nodes. The three identical
  Linux builds have SHA-256
  `1fc6c8473a64525da48d6fead630780615f525f22ae136dd2ff9bdf5731144d0`.
- [x] Live generation-2128 branches reconciled without reset or library loss.
  Metadata became writable/validated, ordinary queued publication advanced the
  cluster through generation 2155, and every catalogue API returned the same
  331 items and 374 artwork objects. Linux services remained active with zero
  restarts.

Evidence: [metadata reconciliation recovery](archive/2026-09-01-metadata-reconciliation-recovery.md)

## Metadata-history bounded-memory and delta-reconciliation checkpoint

- [x] Replaced retained decrypted history payloads with a compact authenticated
  on-disk frame index and on-demand reconstruction.
- [x] Added a configurable `128M` default materialisation byte budget, retained
  the secondary 64-entry guard, and exposed history/cache byte diagnostics.
- [x] Made deterministic merges store DLT6 deltas when smaller, including
  merge-parent/conflict replacement, while preserving the immutable full record
  hash and safely supplying missing parents before full fallback.
- [x] Corrected `runtime.rss_bytes` to report current RSS on Linux/macOS and
  moved stale-Macha-mount recovery before mount-path filesystem access.
- [x] Added disk-backed large-history and four-node merge-body regressions.
  The authoritative serial suite passed 246/246 and runtime dependencies passed
  3/3. Live bounded-RSS/restart UAT remains active before loaded ingest resumes.

Evidence: [P0 metadata-history remediation](archive/2026-09-01-metadata-history-memory-remediation.md)

## Bounded shutdown and clean cluster rejoin

- [x] Reproduced the deployed shutdown timeout and captured both maintenance
  owners that could remain blocked after stop: a synchronous outbound control
  RPC and pack compaction waiting for startup storage accounting.
- [x] Made shutdown close pending outbound routes before joining service
  maintenance, permanently reject new outbound calls once cancellation begins,
  and make the accounting wait stop-token-aware.
- [x] Correctly classified libfuse's positive signal return as an intentional
  shutdown rather than a frontend failure, while retaining negative errno and
  watchdog mount loss as fail-closed errors.
- [x] Added regressions for pending RPC cancellation, post-cancellation retry
  rejection, accounting-wait cancellation, and FUSE exit-result semantics.
- [x] Passed the final 245/245 core and 3/3 runtime suites. Live UAT on
  node 50 stopped Macha in 215 ms with systemd `Result=success`, then restarted
  it as the same node at generation 1643; node 51 independently reported it
  online at the same writable generation.

Evidence: [bounded shutdown and rejoin record](archive/2026-09-01-bounded-shutdown-and-rejoin.md)

## Dedicated immutable media-information engine

- [x] Added an event-driven, durably hinted profiling service used by ingest,
  cataloguing, the profile API, and playback; it performs no idle polling.
- [x] Ordered and deduplicated optional scans while keeping every background
  media read in the speculative class below loader work.
- [x] Removed the client-visible playback profiling gate. A stored immutable
  profile feeds the unchanged negotiation path with zero probe reads; a genuine
  miss continues normal viewer-priority media-engine negotiation.
- [x] Coalesced concurrent scans by immutable media ID. Viewer-required
  negotiation cancels/takes over speculative ownership, and successful results
  are asynchronously persisted regardless of which path produced them.
- [x] Pruned profiles only when their immutable media ID has no live namespace
  copy, retaining one shared profile across identical aliases/copies.
- [x] Added separated profile-lookup, fallback-inspection, selection and total
  admission timing diagnostics and corrected the streaming/catalogue docs.
- [x] Passed all 242 core tests and all 3 runtime/libav tests, then built and
  deployed the source on all four nodes. Each node reported ready, writable and
  online at metadata generation 1633.

Evidence: [media-information checkpoint](archive/2026-09-01-media-information-engine.md)

## Manual causal metadata repair and ancestry safety

- [x] Proved all three replicas held accepted generations 1552 and 1516 but no
  retained common ancestor because local history compaction had discarded the
  required bridge.
- [x] Proved generation 1552 strictly causally dominated every mutation in 1516,
  retained the same catalogue root, and contained all 622 older namespace
  entries plus 12 additions.
- [x] Added a dry-run/two-phase offline repair tool which refuses automatic,
  mergeable, concurrent, equal-clock, unstaged or under-witnessed repairs.
- [x] Backed up all three metadata replicas, staged one identical generation
  1553 two-parent record everywhere, then accepted it with nodes 50 and 51 as
  actual durable witnesses. No branch or object was discarded.
- [x] Disabled unsafe automatic history compaction until exact cluster-wide
  accepted-head identity can be proven durably.
- [x] Passed 29/29 storage/metadata tests, 234/234 core tests and 3/3 runtime
  tests. Live UAT converged all nodes, replayed queued operations, and remained
  healthy/writable overnight at generation 1569; later ordinary divergent
  branches reconciled automatically with zero conflicts.

Evidence: [manual causal repair record](archive/2026-09-01-metadata-manual-causal-repair.md)

## Phase 1D.4 partial: transient publication cursor preservation

- [x] Retained the provisional writer, WAL cursor and resumable
  materialisation/rebuild state across retryable backend failures.
- [x] Kept failed pipelined extent payloads at their exact manifest offset and
  retried them in place, preventing both whole-generation replay and manifest
  holes.
- [x] Added a deterministic one-shot failure regression proving one publication
  start, exact one-pass spool reads, atomic visibility and exact final content.
- [x] Preserved the existing pipeline-failure invisibility contract.
- [x] Passed focused tests, filesystem/FUSE 58/58, the complete suite 229/229
  and runtime dependencies 3/3.

Evidence: [transient-failure cursor checkpoint](archive/2026-08-31-fuse-publication-phase-1d-transient-failure-cursor.md)

## Phase 1D.4 partial: pressure-aware retirement selection

- [x] Ranked closed generations above the pressure threshold by releasable
  spool bytes per remaining replay work, with nearest completion as tie-break.
- [x] Preserved ordinary below-pressure FIFO, open-loader fallback, bounded
  quanta, viewer priority and event-driven scheduling.
- [x] Added `data_retirement_priority_selections`, counted only when a worker
  actually reorders closed work.
- [x] Proved a later small closed generation retires ahead of an earlier large
  generation and wakes a blocked writer in the pathological/full-spool test.
- [x] Passed the focused regression, filesystem/FUSE 57/57, runtime 3/3 and the
  final controlled complete suite 228/228.

Evidence: [retirement-selection checkpoint](archive/2026-08-31-fuse-publication-phase-1d-retirement-selection.md)

## Catalogue coalesced-final-state regression correction

- [x] Retained failure-only diagnostics and proved the timed-out cache already
  held the exact final title and artwork at reconciled generation 18 while the
  test incorrectly required equality with writer-side generation 15.
- [x] Accepted newer generations only with exact final content and captured the
  integration run bound at catalogue-repair entry, before zero-grace artwork GC
  can add unrelated metadata events.
- [x] Retained the 10-second timeout, exact final search/artwork/GC assertions,
  and the separate exact one-follow-up ConvergenceDemand state-machine test.
- [x] Passed 10/10 isolated repetitions and the controlled complete suite
  228/228.

Evidence: [retirement-selection checkpoint verification](archive/2026-08-31-fuse-publication-phase-1d-retirement-selection.md#verification)

## Phase 1D.4 partial: publication notification coalescing

- [x] Made one false-to-true spool-drain transition own the all-inode pressure
  sweep instead of rescanning for every blocked FUSE write.
- [x] Kept new durable work event-driven through durability-batch notification;
  no polling or idle owner was introduced.
- [x] Coalesced publication demand at monotonic data/namespace watermarks and
  suppressed unchanged flush/release/pressure notifications before queue work.
- [x] Added a single per-inode enqueue owner across the inode-to-queue lock
  handoff, preventing concurrent duplicate queue ownership.
- [x] Added Status counters for suppressed notifications and pressure sweeps.
- [x] Proved 1,002 notifications become two effective requests and 1,000
  suppressed duplicates; all three pressure regressions prove one sweep per
  episode.
- [x] Passed build, filesystem/FUSE 56/56, controlled complete suite 227/227 and
  runtime 3/3.

Evidence: [publication notification checkpoint](archive/2026-08-31-fuse-publication-phase-1d-notification-coalescing.md)

## Phase 1D.2 partial: sparse changed-range reconstruction

- [x] Replaced canonical whole-file materialisation with a sparse overlay of
  sorted, merged changed byte ranges.
- [x] Reused untouched immutable extents without fetching or hashing them and
  reconstructed only touched/boundary extents under resumable loader quanta.
- [x] Preserved append-then-overwrite data, truncate/re-extension zero fill,
  exact final bytes and old-generation visibility until atomic commit.
- [x] Added completed-publication cohort counters for spool/source reads,
  immutable extent reuse and extent puts.
- [x] Added an eight-extent deterministic regression proving two touched extent
  reads, six untouched reuses, two puts and no whole-file materialisation.
- [x] Passed build, filesystem/FUSE 55/55, controlled complete suite 226/226 and
  runtime 3/3. The default 12-worker complete run is accurately retained as
  225/226 due to the resource-sensitive catalogue burst test; it passed alone
  and in the complete four-worker run.

Evidence: [sparse changed-range checkpoint](archive/2026-08-31-fuse-publication-phase-1d-sparse-changed-ranges.md)

## Phase 1D.3 partial: node-wide DATA resource headroom

- [x] Added event-driven byte-bounded admission below RPC scheduling for
  blocking DATA object, local-store and cache work.
- [x] Reserved configurable non-borrowable foreground/read-ahead capacity while
  retaining work-conserving lower-class use of all non-reserved capacity.
- [x] Kept CONTROL completely outside DATA admission and ordered waiting loader
  work ahead of speculative work.
- [x] Covered incoming/outgoing transfer, direct repair placement, ordinary
  local reads and asynchronous fetched-object persistence; impossible
  oversized class work fails instead of waiting forever.
- [x] Added Status counters, configuration validation/documentation, isolated
  saturation/deadline/fairness tests and a real RPC/local-store saturation test.
- [x] Passed the clean complete default suite 225/225 and runtime dependencies
  3/3. The first eight-slot run was accurately retained as 223/225; both
  load-sensitive failures passed isolated and in the clean four-slot rerun.

Evidence: [DATA resource headroom checkpoint](archive/2026-08-31-phase-1d-data-resource-headroom.md)

Deployment/UAT evidence: [three-node loaded UAT](archive/2026-08-31-phase-1d-data-resource-headroom-uat.md)

## Aggregate spool retirement-rate estimator

- [x] Replaced the per-generation throughput EMA with cumulative physically
  retired spool bytes over one shared wall-clock epoch, so concurrent publisher
  completions contribute their aggregate capacity.
- [x] Kept provisional progress and failed reservation rollback out of the
  capacity signal and reset the internal epoch below the 50% burst threshold.
- [x] Preserved event-driven admission, hard capacity/free-space bounds,
  occupancy hysteresis and viewer priority without adding a loop or idle worker.
- [x] Exposed the rate-window numerator and elapsed milliseconds for operational
  audit and added deterministic aggregate-rate plus integrated retirement tests.
- [x] Passed filesystem/FUSE 50/50, foundations 15/15, runtime 3/3 and complete
  default 218/218 suites, including both catalogue regressions.

Evidence: [aggregate retirement-rate checkpoint](archive/2026-08-31-spool-aggregate-retirement-rate.md)

## FUSE publication Phase 4A: bounded within-file extent pipeline

- [x] Added a configurable byte-bounded provisional extent pipeline for durable
  spool publication while leaving ordinary writes synchronous.
- [x] Preserved whole-file atomic visibility and the final aggregate durability
  barrier by merging private extent durability evidence in order.
- [x] Drained admitted work before every fairness/viewer yield so the pipeline
  is the hard bound on already-running loader I/O.
- [x] Added deterministic bound, atomicity and failure-invisibility tests plus
  operational pipeline diagnostics.
- [x] Passed build, new tests 2/2, filesystem/FUSE 50/50 and runtime 3/3. The
  complete run was accurately recorded as 216/217 because the separately
  tracked concurrent catalogue final-state test failed; it passed immediately
  in isolation.
- [x] Passed three-node UAT: 19.5 MiB/s over the complete observation window,
  40.2 MiB/s in a clean loaded interval, pipeline peak exactly two, viewer read
  gating exact, a 4 MiB direct read in 0.37 seconds, protected communications,
  and zero failures/timeouts.

Evidence: [Phase 4A implementation](archive/2026-08-31-fuse-publication-phase-4a-extent-pipeline.md)
and [Phase 4A UAT](archive/2026-08-31-fuse-publication-phase-4a-uat.md)

## FUSE publication Phase 0/1: diagnostics, loader priority and fair quanta

- [x] Added useful-byte, coalescing, publication, quantum/yield, admitted-byte,
  spool-pressure and RPC class/timing diagnostics.
- [x] Separated user-requested loader traffic from crash-recovery provenance and
  placed it below viewer/read-ahead work but above speculative maintenance.
- [x] Removed the false single-publisher cap for open loaders and stopped using
  the legacy recovery-worker value as a cap on restarted user ingest.
- [x] Added extent-aligned resumable publication quanta, a global admitted-byte
  budget, one retained cursor per inode, fair tail requeueing and atomic final
  metadata visibility.
- [x] Added bounded mid-generation yield/resumption machinery and its original
  FUSE-read signalling test. The later aggregate-rate UAT established that the
  FUSE classification and exclusive gate policy were wrong; Phase 1C now
  supersedes that policy while retaining the bounded-yield mechanism.
- [x] Added deterministic coverage for loader RPC ordering, recovery provenance,
  concurrent/open/closed loaders, coalescing, byte bounds, fair small-file
  progress, exact useful bytes, mid-generation viewer pre-emption, resumption,
  crash replay and confirmation.
- [x] Passed the final local build, `filesystem_fuse` 48/48, runtime 3/3 and
  complete 215/215 suites.
- [x] Passed the Phase 0/1 bounded-quantum three-node UAT: two live loader
  generations used fair bounded quanta with no amplification; loader/control
  queue waits remained sub-millisecond; a FUSE read demonstrated the old gate
  and clean resumption; and failures/timeouts remained zero. That FUSE leg is
  not accepted as viewer UAT evidence after the Phase 1C classification decision.

Evidence: [Phase 0/1 checkpoint](archive/2026-08-31-fuse-publication-phase-0-1-checkpoint.md),
[Phase 1A loader priority](archive/2026-08-31-fuse-publication-phase-1a-loader-priority.md),
[Phase 1B fair quanta](archive/2026-08-31-fuse-publication-phase-1b-fair-quanta.md), and
[Phase 1A/1B UAT](archive/2026-08-31-fuse-publication-phase-1ab-uat.md)

## Phase 0: diagnostic foundation

- [x] Added namespace admission, recovery, attempt, publication, confirmation, journal-group, record, and durability-barrier diagnostics.
- [x] Added metadata historical-request, reconstruction, and applied-delta diagnostics.
- [x] Added namespace batch/operation and convergence event/run diagnostics without introducing polling or high-cardinality logging.
- [x] Added characterization tests for one-publication-per-recovered-operation baseline behaviour and repeated linear-chain reconstruction.
- [x] Verified the Phase 0 implementation with its focused suites and recorded the continuation boundary.

Evidence: [Phase 0 diagnostic foundation](archive/2026-08-30-phase-0-diagnostic-foundation.md)

## Phase 1: bounded shared metadata materialization

- [x] Added a bounded cache for immutable validated records and decoded snapshots, keyed by commit hash and seeded from materialized heads.
- [x] Reconstructed uncached chains from their nearest cached ancestor and retained validated intermediates.
- [x] Reused shared immutable materializations across policy validation, pruning/ancestry, committed and snapshot views, repair, catalogue, and retention consumers.
- [x] Bounded the initial cache to 64 entries while protecting current, committed, and accepted heads.
- [x] Added coverage for a 200-entry linear chain, zero replay on repeat lookup, eviction/reconstruction identity, branches, reconciliation, policy changes, and accepted-head pruning.
- [x] Ran the complete default/runtime suites for this slice, including the catalogue search/artwork/GC regression.
- [x] Performed a three-node UAT: the cluster converged, remained responsive, and returned to idle without sustained metadata work.

Evidence: [bounded record materialization](archive/2026-08-30-phase-1-bounded-record-materialization.md), [shared decoded materialization](archive/2026-08-30-phase-1-shared-decoded-materialization.md), and [Phase 1 three-node UAT](archive/2026-08-30-phase-1-three-node-uat.md)

## Phase 1: materialization follow-up closeout

- [x] Audited every remaining intermediate encode and confirmed it is required
  to validate the current full-snapshot successor hash, including exact legacy
  delta-version encodings; removing it requires the deferred identity redesign.
- [x] Added a corrupt-delta regression proving a cached parent cannot validate
  a false successor, rejection cannot poison the cache, and a corrupt duplicate
  cannot displace a valid cached target.
- [x] Completed the merge, same-generation sibling, recovery authority, policy
  transition, corruption, and eviction audit against explicit deterministic
  tests.
- [x] Passed the new regression, `storage_metadata` 28/28, and the live
  same-generation sibling reconciliation test.
- [x] Passed the expanded complete default suite 205/205 and runtime
  dependencies 3/3, including both catalogue regressions.

Evidence: [Phase 1 materialization closeout](archive/2026-08-30-phase-1-materialization-closeout.md)

## Phase 2: bounded namespace publication and durability

- [x] Replaced one-operation publication with bounded ordered, event-driven batch draining governed by configurable operation-count and encoded-byte limits.
- [x] Added ordered batch application to one mutable snapshot and metadata delta, including largest-valid-prefix failure handling and idempotent/no-op recovery.
- [x] Grouped `published` and `done` journal markers into one durability barrier per group while preserving the existing crash-compatible journal format.
- [x] Batched confirmation-safe operation families, retained unsafe mixed operations and rename as boundaries, and preserved sequence order and journal epochs.
- [x] Avoided per-operation full-snapshot work, replaced `rmdir` full-map scans with descendant lookup, and retained garbage-grace semantics.
- [x] Proved 1,000 recovered unlinks publish in four batches at a 256-operation limit rather than 1,000 generations.
- [x] Added deterministic coverage for count/byte boundaries, oversized progress, unlink-plus-parent-rmdir, idempotence, partial idempotence, semantic failure prefixes, crash prefixes, and concurrent live admission during recovery publication.
- [x] Verified partial grouped `published` and `done` crash images recover without loss, duplication, or unnecessary publication.
- [x] Ran the complete suite after durability closeout: default 194/194 and runtime-dependency 3/3, including the explicit catalogue regression.
- [x] Performed a three-node deletion UAT: 1,001 deletion operations used five publications, completed in 0.77 seconds, kept status responsive, and returned all nodes to idle.

Evidence: [Phase 2 namespace batching](archive/2026-08-30-phase-2-namespace-batching.md), [durability closeout](archive/2026-08-30-phase-2-durability-and-phase-3-scheduler-checkpoint.md), and [Phase 2 three-node deletion UAT](archive/2026-08-30-phase-2-three-node-deletion-uat.md)

## Phase 3: event-driven convergence foundation

- [x] Added `ConvergenceDemand`, using a semantic epoch, latest-generation diagnostic high-water mark, and edge-triggered scheduled state.
- [x] Coalesced event bursts so events arriving during a run schedule at most one follow-up pass over the newest state.
- [x] Kept metadata/topology signals distinct from storage-only maintenance and preserved same-generation sibling/topology events.
- [x] Deferred catalogue convergence when newer metadata arrives during repair so it does not consume an obsolete intermediate view.
- [x] Added scheduler-level burst coverage proving hundreds of notices produce two runs and process the final high-water state.
- [x] Added an integrated service-level gated burst around real metadata repair. A peer publishes exactly 33 generations while the follower's repair owner is held after claiming its run; the held burst schedules no extra runs, release produces exactly one latest-state follow-up, and the follower installs the final generation and namespace.
- [x] Corrected real same-generation sibling signaling. Explicit metadata notices at the current numeric generation now advance the semantic epoch and wake convergence because they represent an accepted-head topology change; stale lower-generation notices and unchanged membership heartbeats remain non-events.
- [x] Added a two-service gated sibling test that creates distinct accepted children of one parent at the same generation, proves the remote notice advances demand without a generation increase, and verifies automatic reconciliation preserves both namespace changes in one accepted descendant.
- [x] Added an integrated catalogue burst test. While follower metadata repair is gated, a peer publishes intermediate title and poster replacements; catalogue repair performs no intermediate run, then runs exactly once against the final metadata state, exposes only the final search result and artwork bytes, and reclaims every superseded artwork object.
- [x] Corrected event-driven garbage-grace scheduling. After evaluating an immature final tombstone set, maintenance now arms one steady-clock wake at the earliest recorded wall-clock retirement expiry instead of becoming indefinitely quiescent or introducing a polling cadence.
- [x] Added a gated coalesced-delete test proving bytes survive immediately before their 750 ms grace deadline, are reclaimed after it without an unrelated event, tombstones are removed, cleanup convergence remains bounded, and the scheduler returns to a parked state.
- [x] Removed the redundant unconditional metadata announcement at the end of local publication. `NodeRuntime::accept_metadata_commit` is now the single owner of accepted-head change detection and notification.
- [x] Added a monotonic announcement diagnostic and proved 33 real publications emit exactly 33 announcements, while re-installing identical acceptance evidence emits neither a local event nor a remote rebroadcast.
- [x] Added a persisted three-replica catch-up test. A third voter stops at a shared base, two surviving voters publish 64 linear generations at W=2, and the restarted voter imports the required history, accepts the sole newest head, exposes the final namespace, and settles in at most four service convergence runs rather than one per ancestor.
- [x] Verified disconnected maintenance sleeps until a peer event and retained the catalogue search/artwork/GC regression.
- [x] Performed a three-node idle UAT at generation 1375. All three nodes remained healthy/writable with stable RPC connections, all convergence-related workers were parked, and post-torrent-pause instantaneous process CPU was 0.0% on every node.
- [x] Isolated the local pre-pause CPU use to libtorrent peer/UTP work rather than metadata, catalogue, hydration, FUSE, HTTP, or RPC work.
- [x] Performed a three-node active-burst UAT using 81 paced creates followed by 81 paced deletes. Each half used 20 metadata publications, all three nodes agreed on both the 80-entry intermediate namespace and the final empty state, status remained responsive during active work, RPC connections did not churn, and every node returned immediately to the previously proven idle state.

Evidence: [Phase 3 scheduler checkpoint](archive/2026-08-30-phase-2-durability-and-phase-3-scheduler-checkpoint.md), [Phase 3 three-node idle UAT](archive/2026-08-30-phase-3-three-node-idle-uat.md), and [Phase 3 three-node active-burst UAT](archive/2026-08-30-phase-3-three-node-active-burst-uat.md)

Integrated burst verification: `rpc_cluster/test_service_metadata_repair_coalesces_real_generation_burst` passed six isolated executions; the complete `rpc_cluster` suite passed 28/28, `invariants` passed 36/36, `filesystem_fuse/test_disconnected_maintenance_sleeps_until_peer_event` passed, and `hydration_catalogue/test_catalogue_sync_search_and_artwork_gc` passed.

Same-generation sibling verification: `rpc_cluster/test_service_same_generation_sibling_notice_triggers_reconciliation` first reproduced the missing event, then passed eight consecutive isolated executions after the fix. The burst test passed another eight consecutive executions; the complete `rpc_cluster` suite passed 29/29, `invariants` passed 36/36, and the explicit inactivity and catalogue regressions passed.

Catalogue burst verification: `hydration_catalogue/test_catalogue_uses_final_state_after_coalesced_metadata_burst` passed six isolated executions; the complete `hydration_catalogue` suite passed 23/23, and the real repair burst, same-generation sibling, and scheduler primitive regressions all passed explicitly.

Retention/grace verification: the new test first reproduced objects remaining indefinitely after grace, then `filesystem_fuse/test_coalesced_delete_burst_wakes_at_exact_garbage_grace` passed five consecutive isolated executions after the fix. The complete `filesystem_fuse` suite passed 43/43, and both catalogue tests plus all three convergence regressions passed explicitly.

Acceptance rebroadcast verification: the strengthened real-repair burst first reproduced duplicate publication announcements, then passed eight consecutive isolated executions after the fix. The repeated-evidence sibling test passed five consecutive executions. The complete `rpc_cluster` suite passed 29/29 and `invariants` passed 36/36; the catalogue burst and exact garbage-grace tests also passed explicitly.

Lagging-replica verification: `rpc_cluster/test_lagging_third_replica_catches_up_linear_burst_in_bounded_runs` passed six isolated executions. The expanded complete `rpc_cluster` suite passed 30/30.

Phase 3 repository-wide checkpoint: `sh run-tests.sh build` passed the complete default suite 199/199 and runtime-dependency suite 3/3. The run explicitly included `hydration_catalogue/test_catalogue_sync_search_and_artwork_gc`, the real burst and sibling tests, the exact garbage-grace test, and the lagging-third catch-up test.

## Phase 4: bounded metadata RPC executor

- [x] Routed history import, commit storage, and acceptance RPCs to a dedicated executor rather than ordinary control or data workers.
- [x] Kept socket reading, frame assembly, queue admission, ping, membership, ordinary control handlers, and foreground DATA work independent of metadata execution.
- [x] Preserved asynchronous RPC completion: executor owners finish work and queue replies without occupying the session reader.
- [x] Bounded pending metadata work by both job count and payload bytes, returning an immediate in-band error on overload without closing the peer session.
- [x] Preserved per-peer FIFO across history/store/accept operations while permitting explicitly configured workers to execute different peers concurrently.
- [x] Defined and tested lifecycle boundaries: queued work is cancellable; running work owns its durability boundary and survives reply-route disconnect; shutdown completes a running owner and abandons queued work whose session has closed.
- [x] Kept metadata recovery from consuming fast-control, ordinary-control, or foreground DATA capacity.
- [x] Added deterministic gated tests for executor isolation, count/byte backpressure, session survival, per-peer order, cross-peer concurrency, cancellation, disconnect, and shutdown.
- [x] Set the production default to one metadata owner, 64 queued jobs, and 256 MiB of queued payload. This avoids multiplying idle workers while retaining bounded multi-worker support and per-peer FIFO for explicit configurations.
- [x] Replaced stop-and-wait history transfer with a dependency-first window of at most eight asynchronous uploads; sender diagnostics and the lagging-third test prove more than one and no more than eight requests are in flight.
- [x] Moved history-entry reconstruction, delta application, snapshot encoding/hash validation, encryption, and durable history append out of the global replica-state critical section. A separate durability owner preserves append order and a short state lock installs the validated immutable entry afterward.
- [x] Added single-flight off-lock materialization. Eight concurrent readers of a cold 200-delta chain now share exactly one reconstruction and install through a validated short lock step.
- [x] Prewarmed acceptance-policy materializations outside the replica lock and moved accepted-head public reconstruction onto the off-lock path.
- [x] Documented the closed fast-control allow-list (`ping` and `members` on CONTROL frames only), its handler constraints, and the proof required before extending it.
- [x] Fixed the event-driven follow-up edge exposed by the complete suite: a coalesced convergence run which leaves one follow-up pending now continues immediately without requiring an unrelated external wake, while disconnected settled maintenance remains parked.
- [x] Performed the Phase 4 three-node recovery UAT: a paused third replica missed a 65-operation workload, the surviving pair remained writable and responsive, the resumed replica converged to the identical 64-entry namespace, and all nodes returned to sleeping idle at the same generation without RPC churn.

Evidence: [Phase 4 bounded metadata RPC executor](archive/2026-08-30-phase-4-bounded-metadata-rpc-executor.md) and [Phase 4 three-node recovery UAT](archive/2026-08-30-phase-4-three-node-recovery-uat.md)

Verification: the 27-test `storage_metadata` suite passed; the strengthened cold-chain test proved one reconstruction for eight concurrent callers; and the lagging-third test proved a bounded transfer peak in `(1, 8]`. The first repository-wide run correctly exposed the lost follow-up wake in `hydration_catalogue/test_catalogue_uses_final_state_after_coalesced_metadata_burst`; after correcting that scheduler edge, the catalogue burst and disconnected-idle regressions passed explicitly. The final repository-wide run passed the default suite 203/203 plus runtime dependencies 3/3, including both catalogue burst/search/artwork/GC regressions and the lagging-third recovery test.

## Phase 5: bounded operational diagnostics

- [x] Added accepted-head persistence write, byte, and failure counters with
  success recorded only after durable replacement completes.
- [x] Added fixed-size atomic RPC execution timing summaries by message and
  frame class, including count and total/max queue and handler microseconds.
- [x] Exposed local aggregates through Status without a sampler, polling loop,
  per-request history, metadata mutation, or gossip expansion.
- [x] Added deterministic metadata, RPC isolation/backpressure, and Status API
  assertions for the new diagnostics.
- [x] Documented bounded FUSE recovery batching, shared metadata
  materialization, metadata RPC isolation, and operational interpretation of
  the new counters.
- [x] Observed and retained one initial catalogue-burst suite timeout; the
  immediate isolated run passed, and a second complete run passed 203/203.
  Runtime dependencies passed 3/3.
- [x] After formatting and rebuilding, explicitly passed the 1,000-operation
  FUSE recovery test, lagging-third multi-node RPC recovery test, and catalogue
  sync/search/artwork/GC regression.
- [x] Verified the final handler-only timing implementation with the complete
  `rpc_cluster` group, 34/34.

Evidence: [Phase 5 operational diagnostics](archive/2026-08-30-phase-5-operational-diagnostics.md)

## Phase 5: three-node operational diagnostics UAT

- [x] Paused one deployed replica, admitted 257 directory operations through
  MachaDFS, resumed the same process, verified identical 256-child views, and
  removed the exact fixture with all three nodes active.
- [x] Measured 12 publications for 514 create/delete operations, zero rejected
  metadata jobs, zero accepted-head persistence failures, and bounded RPC queue
  separation from CONTROL work.
- [x] Proved the lagging replica imported required history and persisted one
  final create head rather than every intermediate accepted head, with no new
  reconstruction or delta replay on any node.
- [x] Verified stable generation/counters/RSS, two canonical connections with
  zero churn, direct Status responsiveness, and fully sleeping processes after
  drain.
- [x] Preserved physical DATA GC and repeated-burst RSS as explicit remaining
  work rather than over-claiming them from a directory-only fixture.

Evidence: [Phase 5 operational diagnostics UAT](archive/2026-08-30-phase-5-operational-diagnostics-uat.md)

## Phase 5: journal and convergence Status diagnostics

- [x] Exposed existing namespace publication and operation-journal append/barrier
  totals through an O(1), lock-free FUSE diagnostic snapshot.
- [x] Exposed convergence event/run/epoch totals and scheduled state from the
  existing edge-triggered demand object.
- [x] Kept startup and non-mounted nodes explicit through `available`, and used
  weak frontend ownership so Status cannot extend mount lifetime.
- [x] Proved exact live-path journal semantics: inode descriptor admission,
  operation admission, publication, and completion are four durable append
  groups; recovered operations retain the existing two-group expectation.
- [x] Passed the focused production-shaped API test, `filesystem_fuse` 44/44,
  `invariants` 36/36, the complete default suite 204/204, and runtime 3/3.

Evidence: [Phase 5 journal and convergence Status diagnostics](archive/2026-08-30-phase-5-journal-convergence-status.md)

## Phase 5: journal and convergence Status UAT

- [x] Exercised 65 creates followed by 65 removals on the deployed three-node
  cluster; each half completed in three publications and under 0.3 seconds.
- [x] Accounted exactly for 520 journal records and 272 durability barriers:
  two admission barriers per operation plus grouped publication and completion
  barriers per metadata batch.
- [x] Measured 130 confirmed namespace operations in six publications, or 21.7
  operations per publication, with no retries, failures, timeouts, rejected
  metadata work, or residual queue.
- [x] Observed 23 convergence events on every node, with 8 local and 12 remote
  completed runs; all epochs drained, scheduling parked, and all nodes agreed
  at generation 1439.
- [x] Verified the fixture was absent, direct Status latency was 1-12 ms, and
  delayed process CPU returned to approximately 0.21%, 0.12%, and 0.07%.

Evidence: [Phase 5 journal and convergence Status UAT](archive/2026-08-30-phase-5-journal-convergence-uat.md)

## Phase 5: physical-object GC separation proof

- [x] Confirmed namespace deletion completion does not wait for physical DATA
  removal; metadata publication and grouped journal confirmation remain the
  foreground durability boundary.
- [x] Confirmed physical GC uses a resumable cursor capped at 64 examined
  objects per Service slice and yields immediately to foreground playback or
  mounted-filesystem activity.
- [x] Confirmed destructive reclamation remains fenced by cluster reachability,
  stable/current metadata, catalogue liveness, retention claims, and grace.
- [x] Strengthened deterministic coverage to require a multi-slice GC pass, and
  retained the exact-deadline test proving bytes survive namespace deletion
  until grace before event-driven reclamation.
- [x] Documented the operational distinction and bounded cursor semantics in
  the durability and operations guides.

Evidence: [Phase 5 physical-object GC separation proof](archive/2026-08-30-phase-5-physical-object-gc-proof.md)

## Plan-ledger reconciliation

- [x] Removed stale active entries for off-lock materialization, validated
  short-lock installation, concurrent single-flight deduplication, and its
  deterministic eight-reader proof; these were completed and verified in
  Phase 4.
- [x] Confirmed the final batching/recovery, convergence, RPC-isolation, and
  physical-GC semantics are recorded across `docs/durability.md`,
  `docs/metadata.md`, and `docs/operations.md`.

## Status disk-usage availability correction

- [x] Reproduced the alternating plausible/zero presentation from raw Status
  responses on all three live nodes and located the ambiguity in the API rather
  than the client.
- [x] Made unavailable per-node storage usage/free, cache measurements, and
  online-backend count structurally null instead of fabricated-looking zeros.
- [x] Made incomplete cluster storage/cache aggregates unavailable rather than
  summing missing observations as empty disks.
- [x] Preserved genuine measured zero usage as numeric with `available: true`.
- [x] Added deterministic regression coverage and passed the focused test,
  `invariants` 35/35, and the FUSE/convergence Status integration test.
- [x] Passed the complete default suite 204/204 and runtime dependencies 3/3,
  including the explicit catalogue search/artwork/GC regression.

Evidence: [Status disk-usage availability correction](archive/2026-08-30-status-disk-usage-availability.md)

## Combined Status and repeated-burst UAT

- [x] Verified the unavailable-versus-zero disk contract before and after work
  on every deployed Status endpoint: live self measurements remained numeric,
  while unavailable remote usage, free space, cache measurements, and online
  backend count remained null.
- [x] Completed 2,064 create/remove operations in 48 publications, advancing
  all nodes from generation 1439 to 1487 with exact journal accounting, no
  failure or timeout, and no residual queue.
- [x] Filled every materialization cache to its 64-entry bound. All 3,960 new
  requests were hits; reconstructions, misses, and applied-delta totals did not
  increase, and bounded evictions occurred on every node.
- [x] Verified all convergence epochs drained, scheduling parked, exact UAT
  fixtures were absent, and delayed CPU returned to approximately 0.260%,
  0.142%, and 0.066%.
- [x] Identified that `runtime.rss_bytes` is lifetime-peak `ru_maxrss`, not
  current RSS. The memory-ceiling claim was therefore kept active pending a
  correctly defined metric and repeated post-cap observations.

Evidence: [Combined Status availability and repeated-burst UAT](archive/2026-08-30-combined-status-rss-uat.md)

## Cluster Status telemetry aggregation correction

- [x] Found that authenticated telemetry notifications were transmitted with
  request ID zero but silently ignored by both RPC notification receive paths.
- [x] Routed telemetry notifications from both canonical connection directions
  into the existing bounded speculative executor, keeping decode/store work off
  critical socket-reader threads.
- [x] Added an edge-triggered telemetry wake on authenticated peer observation,
  so connection formation disseminates a coalesced current sample without
  waiting for the periodic local sampler.
- [x] Proved that one two-node Status request contains the connected peer's live
  numeric storage/cache/backend telemetry and a complete online aggregate; no
  client fan-out or HTTP-time network call is required.
- [x] Passed both focused regressions, `rpc_cluster` 35/35, and `invariants`
  36/36. The repository-wide run was accurately retained as 206/207 because
  the tracked catalogue-burst test timed out under suite load; it passed an
  immediate isolated rerun in 0.890 seconds, and runtime passed 3/3. A second
  complete run at four-way concurrency again finished 206/207 with the same
  test timing out at 10.415 seconds.

Evidence: [Cluster Status telemetry aggregation correction](archive/2026-08-30-cluster-status-telemetry-aggregation.md)

## Cluster Status telemetry aggregation UAT

- [x] Queried each of the three deployed Status endpoints independently and
  confirmed that every single response contained all three connected nodes.
- [x] Verified every node was live with numeric storage/cache/backend telemetry
  and that all endpoints returned identical available online/known aggregates.
- [x] Verified the cluster was healthy and writable at generation 1487, all
  convergence demand was drained, and all metadata executor queues were empty.
- [x] Confirmed deployed telemetry notifications were executing under the
  speculative RPC class in both canonical route distributions.

Evidence: [Cluster Status telemetry aggregation UAT](archive/2026-08-30-cluster-status-telemetry-aggregation-uat.md)

## Linux systemd install and uninstall targets

- [x] Added a Linux-default systemd install with binary, unit, configuration,
  example, and documentation paths derived consistently from CMake settings.
- [x] Added first-install-only creation of `/etc/macha/macha.yaml`; upgrades
  preserve operator changes and clearly print the operational config path.
- [x] Added a manifest-based `make uninstall` target which removes managed
  artifacts while deliberately preserving configuration, keys, state, cache,
  spool, mounts, and media data.
- [x] Replaced the legacy EnvironmentFile indirection with a direct generated
  `ExecStart` and documented service enable/disable/reload steps.
- [x] Verified a staged `/usr` install, both generated unit paths, complete
  uninstall, configuration preservation, and checksum-stable reinstall.
- [x] Corrected Debian multiarch systemd installation: cached
  `lib/<architecture>/systemd/system` defaults migrate to
  `lib/systemd/system`, while custom paths remain configurable; also removed
  the generated CMake CMP0012 warning.

Evidence: [Linux systemd install and uninstall targets](archive/2026-08-30-linux-systemd-install.md)

## FUSE spool rate backpressure: first checkpoint

- [x] Retained the safe 16 GiB default while documenting and testing
  `fuse.max_spool_bytes` and `fuse.spool_reserve_free` as configurable policy.
- [x] Replaced logical-capacity `ENOSPC` with event-driven blocking admission;
  only an impossible single request or the independent physical reserve can
  fail for capacity.
- [x] Start publication from spool pressure even while a writer remains open,
  and pace admission from measured end-to-end publication throughput: local
  burst below 50%, progressive slowdown, and publish-rate admission by 90%.
- [x] Added O(1) spool occupancy/rate/wait diagnostics to Status.
- [x] Added focused drain-recovery and stalled-publisher regressions. The FUSE
  group passed 45/45, the complete backend suite passed 211/211, and runtime
  dependencies passed 3/3.

Evidence: [FUSE spool rate backpressure](archive/2026-08-30-fuse-spool-rate-backpressure.md)

## Version 0.21.0

- [x] Bumped the project minor version from 0.20.0 to 0.21.0 across CMake,
  generated server metadata, the release heading, and shipped configuration and
  legacy systemd-wrapper examples.
- [x] Reconfigured and rebuilt every target successfully; generated
  `kServerVersion` is `0.21.0`, and runtime dependencies passed 3/3.

## Linux miniupnpc API 18 compatibility

- [x] Removed the compile-time dependency on `UPNP_CONNECTED_IGD` and
  `UPNP_PRIVATEIP_IGD`, which were added after miniupnpc first shipped API 18
  without changing its API-version number.
- [x] Added a version-aware compatibility classifier for the documented
  `UPNP_GetValidIGD()` ABI values, retaining private-WAN support for API 18+
  and rejecting disconnected/unknown devices.
- [x] Rebuilt successfully with UPnP enabled; the focused compatibility test
  passed and the complete `foundations` group passed 13/13.

## Weighted loader cold-setup accounting

- [x] Separated loader admission/activity tracking from the start of useful
  weighted service, so cold distributed-writer setup cannot consume the loader
  slice before producing work or manufacture a ratio-amplified cooldown.
- [x] Added a deterministic scheduler regression proving that a ten-second cold
  setup is excluded from the 25 ms service slice and 475 ms cooldown at the
  default 95:5 weighting.
- [x] Built and passed the scheduler regression on macOS and natively on both
  Linux nodes 50 and 51, together with all three spool-pressure regressions.

Evidence: [Spool progress-bootstrap admission checkpoint](archive/2026-08-31-spool-progress-bootstrap-admission.md)

## FUSE write admission shutdown race

- [x] Closed the final byte-admission race in which shutdown could release one
  blocked writer's lease and allow another waiter to acquire newly available
  capacity after `stopping` had already become true.
- [x] Preserve the bounded-memory contract by checking shutdown after the wait
  condition clears and before accounting or copying the request payload.
- [x] The focused shutdown/admission regression passes, runtime dependencies
  pass 4/4, and the complete core suite passes 262/262 at 12-way process
  isolation.

## Playback allocator bound and decoder parallelism: versions 0.22.6–0.23.0

- [x] Removed the temporary hot-path transport ownership and allocator-sampling
  instrumentation before performance validation.
- [x] Bounded glibc arenas at process start with configurable
  `runtime.glibc_arena_max` (default four) and a hard Linux multi-wave test.
- [x] Added bounded `streaming.video_decoder_threads` (default two, range
  1–16), applied it before codec open, exposed the effective configuration in
  playback Status, and made changes restart-required.
- [x] Passed runtime dependencies 4/4 and the complete core suite 262/262 at
  12-way process isolation.
- [x] Passed four-node UAT: three smooth allocator-bound lifecycles followed by
  two smooth two-thread HEVC lifecycles. Every teardown reached zero playback
  ownership, all heap reclaim attempts succeeded, and drained RSS remained on
  a stable approximately 204–223 MiB plateau without lifecycle ratcheting.

Evidence: [Transport, allocator and decoder checkpoint](archive/2026-09-02-transport-and-allocator-attribution-checkpoint.md)

## Spool progress-bootstrap admission

- [x] Removed the zero-rate dead zone above 50% spool occupancy by granting
  bounded one-for-one admission credit only after useful partial publication
  has successfully drained.
- [x] Preserved the configured hard limit, physical reserve, whole-file atomic
  visibility and event-driven wakeup contract; zero-byte or failed work grants
  no capacity.
- [x] Passed the focused regression and all spool-pressure tests on macOS and
  both Linux nodes, then deployed the identical binary to nodes 50 and 51.
- [x] Passed loaded UAT with rsync and real playback: rsync accepted roughly
  506 MB while publication replayed 441 MB in 30 seconds above the soft
  threshold, with bounded waits, no freeze, no ENOSPC, no backend failure and a
  healthy 3/3 cluster.

Evidence: [Spool progress-bootstrap admission checkpoint](archive/2026-08-31-spool-progress-bootstrap-admission.md)

## Structural remediation Phase 1: object-store concurrency and priority

- [x] Removed store-index locking from loose/packed payload I/O, AES-GCM,
  hashing, filesystem capacity inspection, loose removal, crash-accounting
  fsync and bounded pack compaction.
- [x] Preserved exact same-object single-flight and introduced logical pack
  reader leases so compaction cannot unlink a pack between index selection and
  `open(2)`.
- [x] Moved physical validation/retention/deletion off CONTROL workers and
  propagated loader/speculative/viewer classes through the shared DATA
  admission boundary, with non-blocking inner RPC admission to avoid bounded
  worker inversion.
- [x] Coalesced deferred durability ownership into exact non-dominated physical
  generation frontiers.
- [x] Passed deterministic blocked-operation, priority, recovery, corruption,
  durability and compaction regressions; final local verification is 267/267
  core plus 4/4 runtime at 12-way process isolation.

Evidence: [Object-store concurrency checkpoint](archive/2026-09-02-object-store-concurrency-checkpoint.md)

## 2026-09-13: rationalisation pass: work completed through 0.40.1

Moved out of `ACTIVE.md` in full rather than summarised, because in several
cases the reasoning is the record - a retraction, a declined option, or a
measurement that disproved the thing it was taken to support. Open remainders
that were buried inside these items were promoted to their own entries in
`ACTIVE.md` before the move, not carried here.

### From: P0: Playback correctness and poor-network resilience

- [x] **An abandoned playback session holds a node's only transcode slot for
  30 minutes - found 2026-09-10, FIXED in 0.40.0 on the operator's decision of
  2026-09-13: "shorter timeout if and only if the session has never been
  usefully accessed."** `streaming.session_unused_idle_ms` (default 120 s)
  expires a session that has never served a stream object; one playlist,
  fragment, subtitle or Direct Play body earns the full `session_idle`
  permanently, so a paused or seeking player is never evicted by it. A new
  `stream_served` flag carries that, because `stream_touched` is reset by every
  `start_pipeline()` and can only say "not recently". The reaper takes the
  lesser of the two budgets, so an unused session can never outlive a used one.
  `playback/status` reports `session_unused_idle_ms` and
  `unused_sessions_reclaimed`; gated by
  `test_a_session_never_streamed_from_does_not_hold_a_transcode_slot`.
  **Not deployed** - 0.40.0 is unreleased and the cluster runs 0.39.1.
  The second option considered and **not** taken, per the same decision:
  eviction at admission, which converts admission from a guarantee into a
  lease and is client-visible. Original analysis, kept because the mechanism
  is the record:
  The video/audio transcode entitlement lives on the *session*, not the
  pipeline: `video_transcodes_locked()` (`playback.cpp:1152`) counts sessions
  whose `logical_session->video_transcode_entitled` is set and never inspects
  whether an engine is running. Two independent clocks in the reaper
  (`playback.cpp:2601`): `pipeline_idle` (60 s) reclaims the **engine**, while
  `session_idle` (**30 minutes**) is what finally erases the session and
  releases the entitlement. So pipeline reclaim does not free the slot - it
  makes the session cheap to hold while it goes on holding it.
  With `max_video_transcodes: 1` on these nodes, one session created and not
  deleted closes that node to transcoding for half an hour while the node
  looks perfectly healthy, and `reserve_resources` refuses with
  `429 resource_limit` (`playback.cpp:2780`) - there is no eviction path.
  Because the count is per *logical* session, the viewer who caused it is the
  one person who cannot observe it; the cost falls entirely on others.
  **No client-side fix closes this.** The phone client's failover creates a
  fresh session and drops the old one; `@machafoundation/core` closes all five of its
  standby paths but uses `keepalive`, which React Native ignores and Tizen 3
  does not have, so a suspended app's closing `DELETE` may never leave; and a
  client that crashes, is force-quit or loses power can never send one.
  Explicit `DELETE` releases immediately (`playback.cpp:2349-2357`, which also
  stops the pipeline and removes the session temp directory).
  Two server-side options, neither built: a shorter idle for a session never
  fetched from - `stream_touched` (`playback.cpp:617`) is set at construction
  and advanced only by a real fragment fetch, and the reaper already computes
  both that and "has no running engine" every pass, so this is a branch in an
  existing loop needing no new state; or eviction of an entitled, engineless,
  trafficless session at admission, which is more invasive because it converts
  admission from a guarantee into a lease and is client-visible.

- [x] **Complete VOD playlist with bounded segment holds - shipped and
  deployed to all three nodes 2026-09-08.** Verified live on a real transcode
  session: `PLAYLIST-TYPE:VOD` with `ENDLIST` on first fetch, an in-plan
  segment beyond the hold window refused in 0.35 ms with
  `500 segment_not_ready`, and an index past the plan still a genuine 404.
  Two numbers changed during implementation on findings from the client
  sessions, both recorded in the plan: the refusal is **500**, not 503, because
  the status is the only thing a player can read on a fragment error and every
  intermediary emits 503 for a dead service; and the hold is **6000 ms**, not
  the planned 12000, because hls.js's `fragLoadingTimeOut` is deprecated and
  inert and the tightest real deadline is media3's 8000 ms read timeout on the
  React Native music path.
  **Still open. Asked of the phone session on 2026-09-13 (operator: "there is
  [a device], talk to Macha Mobile App React Native"), and partly answered:**
  - **iOS will not be answered by that session at all** - it has only ever run
    on Android, and there is no iOS device there. iOS's time-to-first-byte
    deadline remains unread by anyone. Nobody should plan around it arriving.
  - **HTTP status never reaches that client's JavaScript**, verified against
    the expo-video v57 source: `PlayerError` is `{message: string}` with no
    status, no code, no cause, and segment/playlist requests go from the native
    player straight to the stream URL without passing through the app's HTTP
    layer. So `segment_not_ready` and a genuinely dead stream are
    indistinguishable *on that client*. The 500-over-503 reasoning still holds
    for players that read status; it buys nothing there. Any measurement has to
    come from logcat at the media3/OkHttp level or a packet capture.
  - **Statically, the hold looks right with margin.** Read from the Gradle
    cache rather than from documentation: the video path (expo-video) uses a
    bare `OkHttpClient` - connect 10 s, read 10 s; the music path
    (react-native-track-player) uses `DefaultHttpDataSource.Factory()` defaults
    - connect 8 s, read **8 s**. So the tightest deadline on that client is
    8000 ms against a 6000 ms hold: the player should receive the 500 rather
    than abort first, with 2 s of margin. **If the hold is ever raised above
    8000 ms the music path starts aborting first.** That is an argument, not a
    measurement.
  - **Blocked on the anonymous-roles experiment**: the phone cannot create a
    playback session while anonymous holds no roles, so questions 1 and 2 wait
    on either that ending or credentials for an account with `media_viewer`.

  Design, phases and the corrections made during implementation are in
  [the plan](archive/2026-09-08-bounded-vod-playlist-and-segment-holds.md), which
  also records that the motivating bug report was retracted in full and that
  this work does not address the DTS/TrueHD cold-start latency below - which
  has itself since been retracted in full; see the item below.

- [x] **DTS/TrueHD "40-60x slower cold transcode" - RETRACTED IN FULL
  2026-09-08 by the session that raised it. There is no exotic-audio decode
  problem.** Every measurement behind this item, both the original 0.36.0
  cold-start figures and the steady-state throughput numbers added later the
  same day, was confounded by which node served the session. The client's
  endpoint registry had settled on node-d - the wireless node, whose raw read
  throughput is roughly 0.55 MB/s against node-c's 3.31 MB/s - and its
  `EndpointBandwidth` never sampled media transfers, so the node carrying
  essentially all the bytes was the one it measured least and had nothing to
  deprioritise it with.
  Re-run on node-c after the client fixed endpoint selection, same build, no
  server change: Django first frame 43.4 s -> 22.2 s -> **3.5 s**; Dust Proof
  25.6 s and 0.46x -> **2.5 s and 1.00x**; Unruly Rascals 0.14x ->
  **1.00x**; Full Metal Jacket 0.65x -> 0.95x. Headroom now builds on every
  transcode (Django 9 -> 67 s, Dust Proof 9 -> 62 s) instead of pinning at
  zero. Nothing starves.
  **The TrueHD audio anomaly is retracted with it.** Dust Proof decoding
  ~1.2 KB/s of audio against ~48 KB/s elsewhere was a symptom of a starved
  pipeline, not a codec fault: on the re-run it decodes 502 KB in 20 s
  (25 KB/s) with 479 video frames and zero drops. A pipeline delivering in
  7-second bursts starves audio and video alike, and the comparison was
  against titles that were not starving.
  **Kept as a lesson rather than deleted.** The measurements were real; the
  inferences on top of them kept landing on the server while the variable was
  on the client. Every "same node, same client, within 15 minutes" control
  cited here was assumed rather than recorded. The client now records which
  node served each measurement, which is what would have caught it hours
  earlier. Do not re-open this on the strength of the numbers above.

- [x] **2. Split lightweight status from expensive diagnostics - shipped in
  0.39.1, deployed 2026-09-13.** `/api/v1/status` is now `cluster`, `nodes`,
  `startup`, `connectivity`, `subsystems` and nothing else; the tree moved to
  `GET /api/v1/status/diagnostics` behind the same `view_status` role, and the
  light response names that route in `diagnostics_endpoint`. Diagnostics was
  68% of the payload live (10,091 of 14,914 bytes), but the locks were the
  larger cost: reaching those numbers took one in nearly every subsystem,
  several held by the busy paths that make someone open Status.
  **The question that prompted it is still open** - see "Status took 10 s" in
  P1 below. The split was deliberately also an experiment: a poll now takes
  none of those locks, so if Status is still slow the cause is not in the
  handler.
  (The other half of this item - `PlaybackManager::status()` holding the
  global session mutex while taking each session's subtitle-cache mutex -
  was confirmed and fixed in 0.24.2: `status()` no longer takes any
  per-session subtitle-cache lock while holding the global mutex, and that
  per-session lock is now `try_lock`-only so one busy session's cache can't
  block a `status()` call at all, only make its own count best-effort.
  Regression test: `test_status_does_not_block_on_a_contended_subtitle_cache`
  in `tests/test_media_playback.cpp`. Separately, the audit's claim that
  `public_stream_response` holds the global mutex across a full libav
  open/probe/seek/demux was re-checked against current code on 2026-09-05
  and is **not accurate** - all such work in both `public_stream_response`
  and `probe_source`/`resolve_session` already runs with the global mutex
  released.)

### From: P0: Verified correctness defects (found 2026-09-05, code-audit-confirmed)

- [x] **Transcoded playlists declared the plan, not the media - found and
  fixed 2026-09-08 by the new timeline harness, on its first run.**
  `playlist()` emitted `#EXTINF` from `vod_segment_durations` (what was
  planned) while `Segment::duration` (what was published) was written and
  never read anywhere. The first flush of a fragmented MP4 writes the delayed
  `moov` and no `moof`, so that boundary produces no fragment and its media
  joins the next one: fragment 0 measured **6.0s of media while declaring
  2.0s**, and since a player builds its seek map by accumulating `EXTINF`,
  every later fragment sat **four seconds early on the timeline for the whole
  title**. The remux path had been given a `carry_boundary()` call for exactly
  this on 2026-09-07; the transcode branch never got one, and the carried
  value was discarded by the playlist regardless. Fixed on both sides: the
  transcode cut now carries an unproduced boundary (`media_engine.cpp`), and
  the playlist advertises published durations (`media_segments.cpp`). Gated
  by `test_transcoded_audio_and_video_carry_the_same_timeline` - reverting
  either fix fails it. Not yet confirmed against a live client on the
  cluster; the measurement is from the published fragments, not from a player.

- [x] **Every completed transcode generation finished in an error state -
  same run, same day.** `MediaSegmentStore::mark_finished()` compared
  fragment *count* against plan entries, so a run that legitimately carried a
  boundary (25 fragments for a 26-entry plan) was recorded as
  `media pipeline produced 25 fragments for a 26 fragment VOD plan`. Not
  cosmetic: `playlist()` withholds a playlist entirely once an error is set,
  so a transcode that had in fact produced all of its media ended by serving
  an **empty playlist**, and the session reported `exit_code=1`. Now compares
  published media against planned media, which is the invariant
  `publish_duration()` actually maintains.

- [x] **FUSE-mounted reads never register as viewer demand - RESOLVED in
  0.40.0 as intended behaviour, on the operator's answer of 2026-09-13: "FUSE
  is loader, not viewer."** The dead `note_viewer_activity()` declaration and
  definition are gone, the policy is written down on the `FuseFrontend` class
  itself, and the tests that used the hook to simulate viewer pressure now
  drive `FileSystem::note_foreground_activity()` directly, which is what the
  HTTP playback path does. Original finding:
  `FuseFrontend::note_viewer_activity()` is declared, documented as "called by
  the kernel adapter before viewer-critical open/read callbacks", and defined
  - but is never called anywhere. FUSE reads open with `FrameType::loader`
  unconditionally, so the viewer/loader duty-cycle gate that governing law 2
  depends on is driven exclusively by the HTTP playback path today. If any
  client reads media via the FUSE mount directly (rather than through HTTP
  streaming), it currently gets loader priority, not viewer priority. Confirm
  whether this is intentional (FUSE is documented elsewhere as
  "loader/convenience traffic") or a real gap, and wire it up or remove the
  dead declaration.

### From: P0: Security hardening for a network-exposed cluster

- [x] **Authorization tiers - shipped in 0.38.0, deployed 2026-09-12.** See
  `COMPLETED.md`. Every route now requires a session and is gated on roles.
  Two consequences left open below.

### From: P0: Structural ingest, metadata and retained-memory safety

- [x] **`repair_once()` holds the metadata mutation mutex across per-peer
  replication RPCs, wedging every metadata mutation on the node - found live
  on node-e, 2026-09-10; FIXED 0.37.0 (lock released across the fan-out,
  re-validated on re-acquire), gated by
  `test_metadata_repair_stalled_on_a_silent_peer_does_not_block_local_writes`
  via the new `stall_peer_for_tests` fixture.** Still under the lock, and
  deliberately so: discovery and `publish_commit`, each bounded by the 30 s
  control no-progress deadline rather than unbounded. `MetadataManager::repair_once()` takes
  `std::unique_lock mutation_lock(mutation_mutex_)` (`metadata_manager.cpp:1908`)
  and then, still holding it, calls `replicate_accepted_head()` once per
  active peer in three separate loops (`:1936`, `:1963`, `:2008`). Each of
  those reaches `push_history_to_peer()`, whose `remote_has` lambda issues a
  blocking `node_.call(owner, has_metadata_history_entry, …)`
  (`metadata_manager.cpp:496`) per history hash. `mutate_impl()` - the entry
  point behind every `mutate_delta()`, and therefore behind every
  `WriteHandle::commit()` - takes the *same* mutex at `:1625`. So one slow or
  unresponsive peer converts a background maintenance pass into a total stall
  of local metadata writes.
  **Measured on node-e while wedged:** the `macha-maint` thread (LWP 650116) sat
  in `Service::loop → repair_once → replicate_accepted_head →
  push_history_to_peer → AsyncRpc::get()`, and **ten** threads were piled up
  behind it blocked in `MetadataManager::mutate_impl` on
  `pthread_mutex_lock` - the ingest worker among them, inside
  `copy_file → WriteHandle::commit → FileSystem::commit_write → commit_file`.
  Nothing had crashed: there were no `subsystem '…' thread stopped` lines in
  the journal, and `cluster.health` cheerfully reported **`healthy`** with all
  three nodes `online` throughout, which is the same
  observability gap as the "powered-off node reads as online" item in P1.
  The lock is documented as protecting "discovery, accepted-head selection, or
  reconfiguration" (`:1906`). Replication is none of those - the header of
  that very loop says "Convergence is replication, not head replacement" and a
  peer holding a different branch simply keeps it - so the peer RPCs look
  releasable, but the baseline-commit branch (`:1977`-`2019`) does mutate and
  must stay serialised. Fix by narrowing the lock to selection/commit rather
  than by putting a deadline on the RPC; a deadline only bounds how long the
  node is dead for.

- [x] **Ingest is strictly serial, so one wedged job stalls the whole queue -
  FIXED 0.37.0: `ingest.max_concurrent_jobs` (default 10), claimed-set
  ownership, dedicated catalogue poller, `concurrency` on `ingest/status`.**
  `IngestManager::loop()` (`ingest.cpp:1039`) selects a single job and calls
  `process_job()` synchronously to completion before looking at the next;
  `active_job_id_` is one `std::string` (`ingest.hpp:140`) and there is one
  worker thread (`:141`). This is what turned the metadata stall above into
  the visible symptom: **six torrent ingests on node-e, all reporting
  `queued`**, staged under `/mnt/diskB/ingest/torrents/` with staging at
  3.78 GB of a 500 GB limit - i.e. nothing resource-bound, just five jobs
  behind one that could not finish. Wanted: concurrent jobs under a
  configurable bound, `ingest.max_concurrent_jobs`, default 10.
  Note the interaction with the retained-memory items below - N concurrent
  imports means N concurrent `WriteHandle`s against the same durable-lower
  budget, so the bound is a memory knob as much as a throughput one.

- [x] **A publication whose basis went stale retried forever, silently - found
  live on node-c 2026-09-10, FIXED 0.37.1.** One inode failed 68 consecutive
  times with `parked_publications` at 0 and health `healthy`. Three defects in
  series: `commit_file`'s content-change guard reported a permanently stale
  publication basis as retryable `EAGAIN` (now `ESTALE`, which replays against
  a fresh writer); the park budget's density rule was unreachable at the
  backoff ceiling, 30 min / 30 s = 60 attempts against a threshold of 100 (now
  backstopped by `RetryPolicy::max_failing_duration`, default 1 h, deliberately
  separate from `failure_window` so a long WAN/wifi outage does not park every
  publication); and a long failure run was DEBUG-only (now WARN plus
  `publications_retrying_persistently` on `diagnostics.filesystem`).
  Trigger was rsync `--append-verify` appending to a file whose publication was
  in flight - a legitimate thing to do that the system mishandled.

- [x] **node-e publication livelock starves RPC and takes the node out of the
  cluster - FIXED 0.36.8 + 0.36.9, deployed 2026-09-09, see `COMPLETED.md`.**

- [x] **`WriteHandle::drain_one_extent` waits on its extent future with no
  deadline - FIXED 0.37.0.** The real mechanism was one layer down:
  `put_impl` spilled a silent replica after `write_stall` and looked for a
  replacement, but a spilled put still counted as unfinished, so with none
  available the loop never concluded (an infinite 1 ms spin). The extent put
  now carries the pipeline's `DataWorkContext` and fails retryably once
  nothing has moved for the no-progress budget. The fault-injection hook this
  was waiting on now exists (`RpcClient::stall_peer_for_tests`); gated by
  `test_extent_put_to_a_silent_peer_fails_within_the_no_progress_budget`,
  confirmed to hang against the pre-fix code.

### From: P1: Cluster connectivity, status and operations

- [x] **Two torrents stuck in `metadata` forever with no error - found live on
  node-d 2026-09-10, FIXED 0.37.2.** libtorrent's default `listen_interfaces`
  enumeration binds `eth0` and loopback but never `wlan0`; node-d's `eth0` is
  `NO-CARRIER`, so its session held loopback sockets alone and could reach no
  peer. Deterministic, not a startup race - a restart rebound identically. The
  engine now binds the node's advertised address (`torrent.listen_interfaces` /
  `torrent.listen_port` override), and the plugin consumes libtorrent alerts at
  all for the first time, so a loopback-only session, a failed bind, a DHT
  bootstrap or a tracker refusal is now in the journal instead of silent.
  **Still open:** none of this reaches the HTTP API. `torrents/status` says
  nothing about listen endpoints or DHT, and `TorrentJob` carries `peers`/
  `seeds` as bare counts with a free-text `error` - so a client cannot tell a
  dead session from a slow swarm. The macha-client team asked for exactly that
  on 2026-09-10 (session health with structured warning codes; per-job
  trackers, stall durations, connected-vs-candidate peers, structured errors).
  It needs new `TorrentJob` fields, a persistence-shape change and the
  cluster RPC bridge to carry them, so it is real work, not serialisation.

- [x] **Sanitizer build - shipped 2026-09-08. CI - declined by the operator,
  not deferred.** `MACHA_SANITIZE` builds the whole tree (core, executables,
  plugins, both test binaries) under `address`, `undefined`,
  `address,undefined` or `thread`; whole-tree rather than per-target because
  `macha_core` is a shared library the executables link and the plugins
  `dlopen`, so partial instrumentation would leave the interposed allocator
  and the shadow memory disagreeing across that boundary. `thread` combined
  with `address` is refused at configure time. Case deadlines now scale
  automatically under instrumentation (3x ASan, 10x TSan, `--timeout-scale` /
  `MACHA_TEST_TIMEOUT_SCALE` to override), because the declared 30/60/120s
  deadlines were chosen against an ordinary build and a spurious timeout would
  hide the report the run existed to produce. Documented in
  `tests/TESTING.md`; the LSan hook the runner already had is unchanged.
  The CI half of this item was **declined by the operator on 2026-09-08** -
  it is not a backlog item awaiting time. The gap it named is therefore real
  and standing: every regression gate remains a human running
  `./run-tests.sh` before deploying, and nothing runs TSan periodically
  unless someone does. Do not re-file CI as an open item; the sanitizer build
  is the part of it that was wanted.
  - [ ] Still open, and now cheap: no TSan run has been made yet against the
    concurrency-heavy subsystems (`net.cpp`/`metadata.cpp`/`playback.cpp`).
    The ~47-thread hand-reasoned lock ordering that made this the audit's
    biggest process gap is still unexercised by a sanitizer. ASan+UBSan
    across the full suite is green as of 2026-09-08.

### From: P2: Raised by client teams and the operator, not yet decided (2026-09-13)

- [x] **The anonymous account has no password, and a roles-less anonymous
  account is no longer reported as "disabled" - raised by the operator and,
  independently, by the web client session; both fixed in 0.38.4 and deployed
  to node-c and node-e on 2026-09-13, verified live against the cluster's own
  roles-less anonymous account (403 `anonymous_disabled` before, 201 with
  `roles: []` after).** The reported "cannot set a password" turned out to be the right
  behaviour arrived at for the wrong reason: the API *did* permit it, and that
  was a live privilege hole. `/api/v1/users/me` needs only `media_viewer`,
  which anonymous holds at genesis, so any unauthenticated visitor could
  `PATCH` a password onto the anonymous account and then log in as it - and the
  username/password mint path never consults `session.allow_anonymous`, so the
  resulting bound session survived anonymous access being switched off.
  Anonymous now has no credential at all (`kdf` 0) and `verify` refuses the
  username outright, which also makes the random password existing clusters
  carry inert without a migration. Separately, an anonymous account with no
  roles now mints a session carrying `roles: []` instead of `403
  anonymous_disabled` - that is how a registered-users-only deployment is
  expressed, and the client needs the empty list to know to show a login.
  Details in `CHANGELOG.md` under 0.38.4.

- [x] **Status has no role of its own - requested by the operator via the web
  client session, 2026-09-13; shipped in 0.38.5 as `view_status`, with
  `/api/v1/health` added for liveness.** The operator's decision on the crux
  below was that Status *should* be gated: an anonymous visitor sees cluster
  health only if the anonymous account holds `view_status`, which it might not.
  Anything using `/api/v1/status` as a health check was using the wrong route,
  so there is now a right one - unauthenticated, role-free, and reporting only
  whether this node is serving. The upgrade problem was solved by resolving
  role implications at mint rather than only at write, so existing accounts
  gain the role on their next login with no migration. Details in
  `CHANGELOG.md` under 0.38.5.
  **Original framing, kept because the reasoning is the record:** The client gated its Status
  section on `manager`, which takes the diagnostic screen away from an ordinary
  viewer at exactly the moment it earns its place; leaving it ungated shows it
  to a session the server granted nothing. The capability being asked about is
  neither "manage the library" nor "view media" but "see the health of this
  cluster", and no role says that. A `view_status` role would.
  **What has to be decided first, because it is a reversal.** `/api/v1/status`
  is deliberately ungated today (`service.cpp:191`) and the comment there
  argues the case: an importer-only account watching an ingest is the person
  who most needs to see whether the cluster is healthy, so requiring a role
  would tell them nothing. Introducing `view_status` means that route stops
  answering for any session that lacks it - including the roles-less anonymous
  session a registered-users-only deployment now mints, which is currently how
  a client reaches Status to render a login wall at all. So the question is not
  only the role's name but whether Status becomes gated, and what an
  ungated-but-sessioned caller sees instead. Also needs: the route set
  (`/api/v1/status`, `/api/v1/status/*`, connectivity checks), whether
  `manager` implies it (roles are capabilities, not a ladder, so implication
  has to be argued rather than assumed), and what existing accounts get at
  migration. The client is unblocked - it is on `manager` today and says
  switching is a one-line change once a name ships.

- [x] **Session TTL: 30 days stands - DECIDED by the operator 2026-09-13
  ("30 days is good for now"), asked directly and answered short. Nothing to
  build. DO NOT RE-RAISE AS A DEFECT.** The consequence is understood and
  accepted: a signed-in viewer is logged out 30 days after minting, counted
  from creation rather than last use, so it expires even under daily use. What
  made that affordable is that the client half is fixed - the phone client was
  writing its token to disk and never reading it back, so the 30 days was being
  cut short by the first cold start rather than by the expiry; released as
  their 0.5.1 and verified on device.
  **Keep this fact, whatever a future scheme looks like:** `AuthSession` is
  gossiped to every node *and* persisted on each, so extending `expires_unix_ms`
  on every request would be a replicated cluster-wide write on the hot path of
  every API call. That is what forces any sliding-expiry design to use a
  threshold (extend only when less than half the TTL remains) rather than
  extending on use, and it is not visible from outside the server.
  The three schemes considered, recorded against a revisit rather than deleted:
  sliding expiry with a threshold (recommended at the time); a much longer TTL
  plus "remember me" at mint (cheapest, but a stolen token then lives a year
  unrotated); refresh tokens with short-lived bearers (real per-device
  revocation and "sign out everywhere", far more machinery than a self-hosted
  cluster needs today). Revocation already works under all three - `DELETE` is
  replicated and `credential_generation` invalidates cluster-wide.
  Original finding, kept because it is the evidence: Confirmed against the code rather than the report:
  `SessionManager::create()` (`session.cpp:177`) sets
  `expires_unix_ms = now + anonymous_ttl_` for **every** session, credentialed
  or not - the name is misleading, and a username/password mint takes no
  separate path - while `validate()` never extends it. So every signed-in viewer
  is logged out 30 days after signing in, with no warning and nothing a client
  can do about it. The client-side half (a token thrown away on every launch)
  was theirs and is fixed.
  Three schemes were put to the operator, with sliding expiry recommended:
  extend `expires_unix_ms` on use when less than half the TTL remains - the
  threshold matters because `AuthSession` is gossiped to every node, so
  extending per request would mean a replicated write per request; or a much
  longer TTL plus "remember me" at mint, cheapest, but a stolen token then lives
  a year unrotated; or refresh tokens with short-lived bearers, which buys real
  per-device revocation and "sign out everywhere" and is far more machinery than
  a self-hosted cluster needs today. Revocation already works under all three -
  `DELETE` is replicated and `credential_generation` invalidates cluster-wide.
  **Still open, and deliberately not closed by the 30-day decision: the web
  client should not hold a bearer token at all.** That is a separate question
  from how long a session lives, and the operator answered only the TTL one.
  Anything in JS-reachable storage is XSS-readable. The node already serves the
  web client, so a `Secure`, `httpOnly`, `SameSite` cookie set on a successful
  `POST /api/v1/session` and accepted alongside the `Authorization` header is
  same-origin and natural. No client can substitute for that; it is server work,
  and it belongs with the P0 security items rather than here.

- [x] **`GET /api/v1/users` returns `{"users": [...]}` while every other
  collection in the API uses `items` - CHANGED to `items` in 0.40.0 on the
  operator's decision, 2026-09-13.** Core has accepted either key since its
  0.8.0, so no client needs a release, and node-d goes on emitting `users`
  until it can be upgraded. The operator's other point: the web client should
  not be reading that endpoint directly at all, since it is core's surface.
  Core checked and reports the web client uses its `UsersApi` accessor
  throughout with no envelope handling anywhere - so the accept-either shim is
  in the phone client or one of the two TV clients, and is worth finding: a
  client holding its own copy of a wire format will not notice the next change
  either. Original note: Raised independently by the mobile
  session, which read `users_api.cpp` directly; the web client had already
  built an accept-either shim after its page silently rendered nothing (reading
  `.items` off a payload without it yields `undefined`, which throws nowhere).
  Single records from `POST`/`PATCH` are returned bare, which both clients
  assumed correctly. Cheaper to settle now than after a client ships around it.
  The inconsistency was inherited from the manage endpoints rather than chosen.

- [x] **Clients cannot tell which build a node is running - DECLINED
  2026-09-13. The answer is semver and nothing else.** No git describe, no
  commit hash in Status. The consequence is accepted rather than unnoticed:
  a behavioural claim pinned to a version is only as good as the discipline
  that every behaviour change moves the version, which is what the 0.40.0 bump
  for a removed response field already demonstrates.

### From: P2: Catalogue and media model

- [x] **Make signed artwork capability URLs actually cacheable - FIXED in
  0.40.0 on the operator's instruction, 2026-09-13.** `exp` is now quantized to
  a bucket of the TTL (rounded up to the bucket after next, so remaining
  validity is always between one and two TTLs), making the URL byte-identical
  for every request inside a bucket and letting the existing 24 h `immutable`
  header be consulted for the first time. Gated by
  `test_catalogue_artwork_url_is_stable_so_it_can_be_cached`. **Not deployed**
  - 0.40.0 is unreleased. Clients need no release; the two id-to-URL memos can
  be deleted once it ships. The "cached posters go stale after a minute or two"
  symptom that came with it is **also resolved, and was never ours**: core
  measured it to a preferred-endpoint swap restamping a different host onto the
  same artwork id, so identical bytes arrived under a new name and were
  re-downloaded (same id, same `?exp&sig`, three hosts, one served in 3 ms and
  another in 923 ms). Their sticky-artwork-host fix landed the same day, and a
  reload then issued **zero artwork requests at all** - not cache hits, no
  requests - which is this `immutable` directive finally being consulted.
  Neither fix alone would have done it: stable URLs with a wandering host still
  re-download, and a sticky host with a per-millisecond `exp` still churns the
  key. The
  measurement behind the fix: ("images load slowly, and when 'cached' they're just less slow").
  What the measurement settled, against current source, so nobody re-derives it:
  the artwork response already sends `public, max-age=86400, immutable`
  (`catalogue_api.cpp:551`, the max-age being `artwork_capability_ttl` in
  seconds), so the header is not the problem; `exp` is **not bucketed at any
  granularity** - `signed_artwork_url()` uses `unix_ms() + ttl` per call
  (`catalogue_api.cpp:99`), and `artwork_json()` runs it for every item on every
  `/items` and `/items/{id}`, twice per item since `artwork` and
  `effective_artwork` are both emitted; and a stable content identity for the
  bytes **already exists on the wire** as the artwork `id` (a SHA-256 of the
  bytes), which core already carries as `ArtworkRef.id`. Two clients
  independently built an id→url memo beside a key they already had; that was a
  core documentation gap, not a missing field, and core is fixing the comment.
  A header-free URL form is also already guaranteed - the signed capability is
  bearer-exempt (`capability_request()`, `catalogue_api.cpp:564`) - so a client
  reporting that artwork needs a header is constructing its own URL instead of
  using the payload's.
  Because there is no bucket, "cached ones go stale after a minute or two" is
  **not** a bucket expiring and has a different, unmeasured cause. Do not
  attribute it; the web client is measuring it.
  The fix, agreed in shape with core: round `exp` **up to a bucket boundary of
  the TTL** rather than to a bare hour - a naive hourly bucket would give a URL
  minted at 10:59 an hour of life instead of a day, invisibly to clients. One
  consequence core flagged: it treats a capability whose `exp` has passed as
  non-re-hostable onto other nodes, so that path will fire more often near a
  boundary. Correct behaviour, and the authenticated URLs are the recovery.
  Original filing: `exp`/`sig` are
  recomputed fresh on every `/items`/`/items/{id}` catalogue call, so the same
  artwork object gets a different query string (and therefore a different full
  URL, which browsers key their cache on) every time - the existing 24h
  `Cache-Control: public, max-age=86400, immutable` on the artwork endpoint
  never gets consulted, and posters are re-fetched over the network on every
  page load. Fix by quantizing `exp` to a coarser bucket (e.g. top of the next
  hour/day) so `sig` becomes a pure function of `(artwork_id, quantized_exp)`;
  repeated fetches within that window then return an identical URL. No
  client-side change needed. Found 2026-09-04 via `macha-client-b8`.

### From: P2: Diagnostics and repeatable proof

- [x] **"Are any extents unavailable?" could not be answered from the running
  system - asked by the operator 2026-09-13 after node-d was removed, answered
  in 0.40.1.** `diagnostics.repair` now carries `unsourceable_objects`,
  `unsourceable_sample` (up to 32 ids) and `local_unreadable_objects`, and
  repair warns once a minute per kind instead of saying nothing at all.
  **What this does not do, and the reasoning that still stands:** the count is
  evidence, not a verdict - a pull also misses on a busy peer, a failed RPC or
  an exhausted budget, so only a total that climbs across passes, or the same
  ids recurring, means loss. And it only ever sees objects *this* node should
  own: a complete cluster-wide answer still needs the join nobody has built -
  enumerate `FileSystem::live_objects()`, ask every node `StoragePool::has()`,
  report what no node holds, mapped back to paths. That was option 1 of the two
  put to the operator; he chose the logging first. Note a naive `test -f` over
  `objects/xx/yy/<id>.obj` cannot substitute for `has()`: packed objects live
  inside pack files and would every one of them read as missing.
  **Why it mattered here:** `replicas: 2` across three nodes means every object
  that reached its target still has a copy after one node leaves, so the
  expected state is under-replicated rather than unavailable. The exception is
  `min_write_replicas: 1`, which lets a write commit with a single copy - if
  that copy was node-d, the extent is gone, and nothing in the metadata records
  which objects only ever had one replica. Stored bytes at the time of removal:
  node-c 737 GB, node-e 1.82 TB.

### From: P2: Code health and error-handling consistency (found 2026-09-05)

- [x] **`MANIFEST.sha256` - DELETED in 0.40.0.** 104 of its hashes failed
  `shasum -c`, nothing in the build referenced it, and the operator's decision
  on 2026-09-13 was that the file has no purpose. Do not reintroduce it
  without a build step that maintains it.

## Archived from ACTIVE.md on 2026-09-29

Moved verbatim: the first is resolved, the second is a state snapshot
superseded by ACTIVE's "Cluster state" (node-e has been offline since
2026-09-24).

### HANDED OFF AND FIXED: DELETEs were being swallowed inside core (2026-09-21)

**Cause found and fixed the same evening, and it was one bug in core rather
than four clients each failing to clean up.** `ClusterPlaybackResolver.stop()`
looked the session id up in an in-process map and **returned silently when the
entry was missing** - no request, no log, a resolved promise. Every client's
cleanup was being thrown away one layer below it. Core `61e4d74`, 1000/1000.

It was the ordinary case rather than an edge: the map is in-process, so nothing
survives a reload, a relaunch or a crash, and a failover or a move replaces the
entry. It was also caching something the id already states, since core mints
`${endpoint.id}::${nodeSessionId}`, so `stop()` now recovers the node from the
id and issues the DELETE.

**Correction to what this file said before.** It recorded "every client, by a
different route", which was wrong and is exactly the hazard of writing down a
client's self-diagnosis as a finding. The web client's UI stops **were** real
and were being discarded downstream - it said so at the time ("if those stops
are not expiring sessions on the node that is a finding in itself") and it was
right. The 24 creates with zero expiries on node-f were its sessions, and it had
been blaming its own teardown for them.

**What it does not fix, so the server's half stays justified:** a client that
never calls stop at all, a reinstall, cleared storage, a crash before an id was
persisted, or any client that is not ours. The `transcode_entitlement_idle`
release and the node's own timers remain the backstop for those and should not
be weakened on the strength of this.

- [ ] **Verify from this side once live runs resume**: `DELETE` requests should
  start appearing on the nodes, and creates should stop outrunning expiries.
  Nothing has been confirmed in the field - the fix was handed to the clients
  with instructions to run suites only, no device and no live-cluster runs.

Original handoff, with the evidence that produced it:

Measured on node-f, not inferred: **24 session creates in three hours and zero
expiries**; **zero `DELETE` requests to `/api/v1/playback/sessions/{id}` in the
entire day** on the busiest node; and earlier the same day 57 creates against 0
deletes since 13:00, with 18 in the preceding half hour - roughly 18 live
sessions nobody wanted, continuously.

Every client, by a different route. The web client's UI stops produce no
`DELETE` and it said so itself. The television's harness leaked ten in one run,
one holding the node's only video transcode slot. The phone reinstalled four
times, twice mid-playback.

**Why it is a P0 rather than housekeeping:** it closes a node to transcoding at
`max_video_transcodes: 1`; it is the precondition for the unexplained
stale-session `503` above; and it consumes the per-account cap against real
viewers.

**What the server does about its half, and its limit.** The entitlement release
below bounds the damage from thirty minutes to five. It does not fix the leak:
the session still occupies `max_sessions` and the per-account cap until
`session_idle`, and an orphan remains the precondition for the `503`. Core's
reconciliation plan - persist each id, clear on clean close, reconcile against
each node's listing at start - is the right shape and covers force-stop, crash,
OOM and background reaping; reinstall, cleared storage and non-our clients are
what the node's timers are for.

### Cluster and repository state as of 2026-09-20

Facts a new session needs before touching anything. None of this is a task.

**Nodes - three are live, all on 0.47.0** (2026-09-20 evening), converged at
generation 31663, `replicas=3/3 required=2`, writable.

node-e is `198.18.34.50` / `node-e.example.net` (failure domain `site-e`),
behind haproxy terminating TLS on 443 with no upstream proxy; it also hosts
Plex and qbittorrent-nox, which share its disk. **It is the build node** - it
has `zlib1g-dev`, which node-f does not, so node-f cannot build even though it has
more RAM.

node-f is `root@198.51.100.50`, an edge node behind CGNAT (`inbound_capable` false,
hosts no extents) that is nonetheless a full metadata replica. **Port 80 on
node-f is not Macha** - it is the T.O.M.S web app, which answers
`/api/v1/health` with a `200` and an HTML body. Macha is on **7438**. Anything
probing node-f must check `service == "macha"` in the response, not the status
code, or it will report Macha healthy while Macha is down.

node-c is `192.0.2.50` / `live-a.example.net` (`test-lab`), back in the
cluster and current. It serves the web client from `/etc/macha/web`. **Never
build on it**; it browns out under load, has no remote power control, and
needs someone on site if it does not come back. Its clock is capped at
1.5 GHz. SSH as `root@`, not `maintainer@`.

With `metadata_min_write_replicas: 2` and three replicas there is now one
node of margin: **any one node going down leaves metadata writable; any two
takes it read-only** (reads and playback continue; FUSE writes, ingest and
catalogue mutations stall). That margin is new - it did not exist while
node-c was away. It went read-only 5 times across node-e and node-f in the seven
days to 2026-09-20.

**node-d is defunct and expected to stay that way for some months** (operator,
2026-09-20). Do not include it in a deploy, do not wait for it, do not treat
its absence as an incident.

**node-d (live-b) was removed from the cluster**, not merely unreachable.
Verified in both nodes' own `known-nodes.bin` **while the cluster was two
nodes**: each listed one known node - the other - plus a tombstone for
`[live-b.example.net]:7437`, `stale=68836f3e0a8b…`, epoch 1, at 18:47:42Z,
propagated to both. That roster description predates node-c rejoining on
2026-09-20; the tombstone is the part that still holds. It was removed because its sshd began offering password
authentication only (`Authentications that can continue: password`) with the
host key unchanged - the same machine, reconfigured - so it could not be
deployed to and was four releases behind. **See the first P0 item: this is a
freshness boundary, not a decommission, and the node rejoins if it ever
completes a handshake again.**

**All three nodes now carry `dht.metadata_materialization_cache_bytes: 512M`**
(2026-09-20, operator-authorised manual step; backups
`macha.yaml.bak-20260920-matcache`). It is a workaround for the P0 above, not
a fix, and a fresh node will hit the 128 MiB default again.

**Versions deployed.** All three nodes run **0.47.0** (verified 2026-09-21:
node-e answers `/api/v1/health` 200 with `"version":"0.47.0"` unauthenticated,
macha restarted 21:46:57 on 2026-09-20). The paragraph that stood here said
0.46.2 and was already stale when the section above it was rewritten the same
evening - check `/api/v1/health` rather than trusting this line.

**Repository.** `main` and `develop` are both at `cd35f22`, tagged `0.46.3`
(annotated), both pushed. `0.46.0`, `0.46.1` and `0.46.2` are lightweight
despite the convention; left alone rather than rewritten, like the 105 older
ones.

**Branching convention (confirmed by the operator 2026-09-13).** Work on the
long-lived `develop`; releases are tagged on `main`; bare semver; annotated
tags; never name a branch after a version; the version bump goes inside the
release commit. `work-0.38.2` was deleted when this was adopted. Only `main`
and `develop` exist.

**Pushing is allowed when asked**, and only when asked - the operator said
"Yes, pushes are ok" on 2026-09-13 after an earlier "you must never push".
Never push unprompted; never open a PR unless told.

**Live account roles (read off node-e with `macha-users list`, 2026-09-19).**
Ten accounts: `maintainer`, `root`, `user-1`, `rnclient` (every role); `user-2`,
`user-3`, `user-4` (manager, importer, media_viewer, view_status); `webclient`,
`tvtest` (media_viewer, view_status); `anonymous` (**no roles**, generation
2). `view_status` **is** on disk for every real account now, contrary to the
2026-09-13 note. **The roles-less
anonymous account is a deliberate experiment**, not an oversight - the operator
is exercising how the system behaves as a registered-users-only deployment. It
means the manage and status APIs refuse an anonymous session, which has already
cost one diagnosis; if something "does not work" from a client, check the role
before reading code.

**The HTTP layer has a slow-request log (0.43.0, `slow_request_threshold_ms`)
and nothing else.** There is still no access log, and - found 2026-09-19 -
**no line at all for a 401, 403 or 400 refusal**, so an auth failure is
invisible on-box and haproxy's access log is the only record. A `CD--` line
there carries a substituted `400`: read the termination-state field before
believing a 4xx.

**Open cross-session threads as of 2026-09-20.** The Android TV RN client
session is actively play-testing against node-e and has agreed the priority
order above (stalls first; it confirmed the read-only windows cost a viewer
nothing and an ingest everything). Two things are owed in that direction: it
is driving the reaped-session finding - a session reaped on node-f came back as
a **video transcode on node-e** for a stream the television had been copying
natively, costing the cluster a transcode slot - and it has taken an action to
log the exact recovery request body, because the server does not log request
preferences anywhere and that is the only way to settle whether core asked for
the transcode. The server side is already cleared: the one documented
substitution path (`media_engine.cpp:1770`, remux→transcode on an unusable
keyframe index) logs at INFO and **that line is absent**, so the server did
not downgrade the mode. A second Macha session was asked to
deconflict and had not replied by the end of this session.

**A test account exists:** `servertest` / all five roles, created by the
operator 2026-09-20 for harness probing. `anonymous` still holds no roles, so
every gated route 403s without a token - and note credentials nest under a
`credentials` key in `POST /api/v1/session`; a flat `{username, password}`
body is silently treated as an **anonymous** request and returns 201, which
cost this session a wrong-turn diagnosis.

**Build once, ship the artefacts.** Both nodes are aarch64 Debian 13 on glibc
2.41. A `-j2` build on node-c takes ~25 minutes; staging with `DESTDIR` and
shipping a 3 MB tarball takes about a minute. Sync with plain `rsync` and
**never `--delete`**. See `project-cluster-deployment` in session memory.

**Run the test suite on a node, not only locally.** A clean macOS/clang build
is not evidence: 0.38.0 shipped two defects only GCC caught. **Expect it to be
green** - the full suite passed on node-e at 0.45.0, 0.46.1 and 0.46.2, and a
red run is P0 work, not a footnote (operator, 2026-09-15). The sentence that
stood here until 2026-09-20 told the reader to *expect* a named case to fail
as a "known pre-existing flake": that case was fixed on 2026-09-15 and the
category was abolished the same day. One platform split is real and recorded:
`test_durability_barrier_rederives_placement_after_peer_restart` fails on
macOS/clang and passes on the nodes.

**Commit messages carry no attribution trailers**, by standing instruction. All
refs were scanned on 2026-09-13 and are clean. `CLAUDE.md` in the repo root is
the operator's and is deliberately untracked.
- Docs to the current system (Tom 2027-01-01), `e423401b`: every document outside CHANGELOG and TODO read against
  the code and rewritten; ath-map to `TODO/2026-12-06-ath-map.md`; ROADMAP.md and install-macos.md deleted;
  durability.md's metadata half folded into metadata.md; HA.md merged into cluster.md (Recommended policy); LLMS.yaml
  on the branch for 0.98.0, the LLMS.yaml checker passes it. No build or tests (docs only, Tom's ruling).
