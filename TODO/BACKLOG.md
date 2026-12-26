# Backlog

Last rationalised 2026-11-22, after the store cutover. `ACTIVE.md` outranks everything here; Macha's defects are in
`2026-11-08-found-issues.md`. Grouped by area, not ordered. Items whose subject the port moved into Dannan or Dagda
are gone (the version before is `archive/2026-11-22-BACKLOG-before-rationalisation.md`). **Line references were
written before the port; re-read the code before acting on one.**

## The maintenance thread's CPU has no bound (2026-12-25, measured on live-a, 0.97.3 on Dagda 0.5.0)

`macha-maint` averages 31% of a core there. Repair's bytes and turns are paced; this CPU is not. Two patterns, from the node's
minute records (`observation/observations.jsonl`) and its thread counters:
- **Mostly one pass a minute** (14:49 to 16:00 UTC): 13.2 to 14.7 s of CPU and about 1.1 million small reads each. Cause not
  known. Candidates in Dagda: a survey after a gain alone walks everything and does not move the time its pacing counts from
  (Dagda confirms the defect by reading, mend planned for 0.9.0), and an inventory rebuild with no pacing. Macha's own path
  table is normally under 0.4 s a build, with a few whole walks of 51 to 92 s.
- **Fruitless repeats** (from 16:02 UTC, and in many earlier hours): about 32 repair passes a minute, each over the same 27,220
  listed objects, no byte moved, a third of a core. Likely cause, read and not proven: `Repair::settle` answers `more_work`
  while the claim walk is unfinished, and `Maintenance::run` then repeats the whole pass every `interval`.
  This breaks the rule against work that cannot complete.

Belongs with law 2's shares. To settle: the stage by name on a build node, not on the live one; the wake below.
Dagda's answer, by reading (2026-12-25): its 0.9.0 branch still goes through the list once for each page of the claim walk. It
proposes the mend inside `repair_step` or `transfer()`, with the walk's position, the reason for `more_work` and pulls due as
status; LDC placed it in 0.9.0 (2026-12-25). Survey and inventory build are paid from the share on its `feature/background-share`, not yet built.
At the repin, `Maintenance::run` must handle `inventory_step` answering `held_back` (no sweep that pass) and take
`InventoryStep::retry_at` into its deadline, or it sleeps until an unrelated event; a held survey is in `availability().due()`.
`CollectorServices::share_open` becomes `share_wait` (how long until a build may run). Both are on Dagda's branch, not yet built.

## Status and clients

- **Catalogue routes answer errors in two shapes.** Their own refusals are `{"error": code, "message"}`
  (`catalogue_api.cpp`, `error()`); those of the shared page reader and `http_error()` are
  `{"status": code, "error": {code, message}}`, so `bad_cursor` comes in either. One shape for all is a contract change:
  announce it to Core and every client first. Found 2026-12-24.
- **Report the underlying Dannan and Dagda versions** (the maintainer, 2026-11-21; after the cutover): the status
  API names each node's Dannan and Dagda versions beside Macha's, in full x.y.z, and the clients show them. It changes
  what the API sends, so it is announced to Core and every client session first.

## Playback

- **A stale session for the same media may produce a 503 on the next create**
  (n=1, 2026-09-21, unexplained). The throw is unchanged
  ("timed out waiting for first fragmented-MP4 segment",
  `src/playback/playback.cpp:2084`). Reproduce: play, abandon without DELETE,
  create again for the same media on the same node.
- **A generation can be reclaimed between its playlist and its first
  fragment.** A reclaimed pipeline is not revived: the stream route answers
  `404 transformed stream is not active` (`playback.cpp:2720`). Decide whether
  a request revives it; the client's measurement from a visible tab.
- **`look_ahead_ms` after a config reload** is computed from the current
  config (`playback.cpp:2453`), while a running session's segment store keeps
  the `max_ahead` it was built with (`media_segments.cpp:190`). Pick one of
  the three options and announce it.
- **The seek fast path's remux decline** is unobserved: capture a pure seek
  PATCH, read its reason, then decide the bound.
- **Poor-network resilience**: measure on iOS; design pre-packaging; the A/V
  timeline items; a buffer-margin bound and an eviction bound on
  `MediaSegmentStore` spill; coalesced extent fetch in hydration; the UAT
  matrix.
- **The joint test of the session resource** (0.48.0): watch a real 410 be
  classified after a mode switch, with a client.
- **Handover question for the operator**: should a client know a generation
  existed anywhere in the cluster?

## Storage, caches and memory

- Catch-up logs no progress and ignores a stop
  token, and `startup.phase` reads `ready` whatever the lag
  (`status_api.cpp:818`).
- **The namespace tree's Stage D**: `file_media_id` is derived on every call
  (`filesystem.hpp:607`), not persisted; the namespace tree node cache is not
  in the `memory_*` gauges (add it only if RSS grows unexplained).
- **The block cache cannot be judged from status**: counters exist
  (`status_api.cpp:302`) but a sustained zero-hit, high-eviction cache is not a
  condition. Then revisit node-f read latency and whether hydration runs.
- **An unclean exit leaks playback temp files**: no startup sweep of
  `streaming.temp_path`. (A node's own `state/tmp/write.<node-id>.*` files
  are swept at start since 0.90.42.)
- **Zero storage reported healthy**: `data_storage` is ready whether or not a
  backend is online (`local_state.cpp:85`); `storage_backends_online` feeds no
  condition (`status_api.cpp:309`).
- **Retained-memory waits**: the no-progress counter is one global count
  (`filesystem.hpp:408`), not a per-waiter predicate in
  `RetainedMemoryLedger::acquire`; smooth spool pacing; an end-to-end
  shedding test.

## Fragment plans that promise one too many (2026-12-25)

Found by reading, not reproduced. A player asking for the last listed segment would be answered `500 segment_not_ready`.

The maintainer, 2026-12-25: mend both in 0.98.0, a test that shows each first. Read further 2026-12-26, no code or test written yet:

- **Sound alone in fMP4**: the muxer cuts every `segment_duration` (`frag_duration` in `run_pipeline`, `src/media/media_engine.cpp`), the plan opens
  with a 2 s segment. With a 4 s target the plan has one entry too many when what is left over whole 4 s pieces is above 2 s and up to 4 s (11 s
  of sound and 15 s, not 9 s), and at every length its times are not the fragments'. As MPEG-TS, sound alone looks never to be cut at all: only
  a picture's keyframe calls `cut_fragment`. The mend: no `frag_duration`; cut by `FragmentCuts` before the audio packet that reaches the planned
  boundary, for both containers, copied and encoded sound, and a resumed pipeline too. Tests in `tests/test_transcode_timeline.cpp`, from a source with
  `sound_alone` (`tests/synthesized_media.hpp`): fragments as many as planned, each starting where the plan says.
- **A copied film whose sound starts after the first boundary** carries boundaries and makes fewer segments than planned;
  `test_a_remux_boundary_before_every_stream_has_started_carries_its_length_forward` holds that as it is. The mend: `prepare_hls_vod` leaves
  out the boundaries before the sound's start (`AVStream::start_time`, measured from the seek, with a margin for how the file interleaves), for a
  copied and an encoded picture alike; that test then asks for as many fragments as planned. Where the container does not say when the
  sound starts, the carrying stays as now: to settle when written.

## Catalogue

- **The catalogue's cost and residency**: the
  [plan](2026-10-06-catalogue-materialised-view.md) (stages below); `catalogue/status`
  asks the store for every artwork.
- **Clear Metadata is synchronous.** (Its descendant scan goes with the
  plan's derived parent index.)
- **Opaque work ids**: items are still `tmdb:movie:`/`tmdb:tv:`.

## Mount and ingest

- **The adoption gate**: the global `namespace-queue` and `queue-race`
  deferrals remain (`fuse_frontend.cpp:5044`, `:5081`).
- **Two inodes on one path**: resolved at recovery (`fuse_frontend.cpp:4790`);
  the cause is not found and there is no hand-built journal test.
- **`durability_poisoned` is never cleared** (`fuse_frontend.cpp:2416`).
- **Unlink does not short-circuit a pending publication**: data is abandoned
  only after a publication fails with ENOENT (`fuse_frontend.cpp:4055`).
- Unclear, to check: a job shown `queued` while importing.

## Cluster and operations

- **Retiring a node**: a forgotten node comes back on a direct connection
  (`membership.cpp:217`); there is no durable retired state, no exclusion from
  placement and no drain.
- **The control plane under loader I/O**: accept Stage 1 under a real ingest
  on node-f or node-c (node-e, where it was set up, is gone); Stage 2, viewer
  latency rather than viewer bytes; pacing must not spend publication retry
  budgets; log auth refusals (401/403); the disk control reserve.
- **Edge nodes**: the 20-minute idle DATA-lane stall check, and a FUSE
  publication from a node that then stops hosting.
- **Status**: the spool summary (only in diagnostics,
  `status_api.cpp:1253`); torrent session health (listen, DHT, trackers,
  stall durations); whether `*_validated` reads true on a converged cluster;
  a powered-off node shown online; the aggregation audit.
- **Multiple endpoints per node**, client failover across them, and `.local`.
- **Maintenance progress** for GC, rebalance, scrub and the inventory, as
  repair has (`diagnostics.repair`); benchmark recipes.
- **An optional MQTT plugin** publishing cluster state.

## Security

- CORS `*` on every response (`src/http/http.cpp:1214`).
- No cookie session for the web client.
- Allocations sized only by a constant from the wire:
  `telemetry.cpp:472`, `cluster.cpp:143`, `metadata.cpp:1951`.
- Identity-reset tombstones checked only by epoch (`membership.cpp:275`).
- Artwork MIME taken from the request, echoed and served without
  `nosniff` (`catalogue.cpp:1742`).
- Anonymous access: the operator's decision.

## Scaling

The rest of the cliffs found 2026-09-05: `fallback_score` hashed inside a
sort comparator (`placement.cpp:339`, `:395`); `node_info()` copies the roster
per id (`metadata_manager.cpp:270`); the hint store's linear `find_if` (about
eight sites in `catalogue_hints.cpp`); `StagingArea::reserve` walks its
directory (`ingest.cpp:405`); `admit_deferred` scans every inode
(`fuse_frontend.cpp:2938`); `request_shedding_locked` scans linearly
(`retained_memory.hpp:233`).

## Code health and documentation

- Dead wiring: `metadata_replica = true` (`status_api.cpp:627`);
  `PlaybackManager::request_media_profiles` stored and never called
  (`playback.cpp:902`); the `ffmpeg_available` constants (`playback.cpp:3547`).
- Duplicates: `fixed_vod_durations` in `media_engine.cpp:378` and
  `media_engine_common.cpp:17`; `catalogue_api.cpp`'s own `json_escape` and
  `url_decode`.
- Empty `catch (...) {}` blocks: count again on the ported tree (the files once counted are gone).
- `catalogue_api` answers 503 for some client errors.

## Parked for the maintainer (2026-11-05, until after the port; the port is now live)

- **Lost posters on the viewer's path**: the artwork route could answer 404
  at once for an object the last survey found no node holding (442 catalogue
  objects today), saving 1 to 2 s per showing; the cost is that a poster a
  peer gained since that survey is refused until the next one. Or the
  catalogue re-fetches lost artwork from its provider and nothing changes on
  the read path.
- The memory limit to set on each node (section 3, Memory).
- CPU priority for background work: `nice` or `SCHED_IDLE` for repair,
  scrub, transcode and libtorrent threads, a cap on encoder threads, or a
  systemd `CPUWeight`.
- The size of a viewer rate reserve on a node's uplink: a fixed figure or a
  share of the measured link (repair yields time, not rate).
- [Cost-budgeted scheduling](2026-10-03-cost-budget-scheduling-spec.md): a
  proposal with six questions. Its memory section is partly overtaken by
  0.90.69/70 (one limit, every part reported).
- Metadata editor B: the choice of fields.
- Torrent staging option A or B; stages 3 and 4 of the disk backend plan.
- A `CONTRIBUTING.md` line: "A new gate may pace lower-class work; it may
  never stop it."
- The replica's applier lifetime.
- Operator question: a configured DATA disk not yet online reads every
  extent it holds `unavailable` (seen on node-f after a reboot, about 1M for two
  to nine minutes until the USB disk mounted); Core's web queue drops
  unavailable titles. Should it read `unknown` until the disk comes up?
- From the backlog: anonymous access; whether a client should know a
  playback generation existed anywhere in the cluster.

## Import

- **The classifier and matcher, from the diskA clean-up** (the maintainer, 2026-11-24: greatly improve them; 0.96.1
  did the first part). On live-a the import's gaps were filled by scripts (`build/diska-audit/`: `tv_parse.py`,
  `tv_match.py`, `tv_plan.py`, `music_match.py`), which show what the code must do itself. Left:
  - **Extras:** done on `feature/match-fixes` (2026-11-29): with no series of its import, an extra goes under the
    film of the same import beside it, else a show the library has by its title folder's name, else that name as a
    film; never catalogued. Left: an extras folder whose show is in neither the import nor the library is filed as
    that title's film folder.
  - **Category:** films filed under a show (`Star Voyage (2009)` in the TNG folder, Clubhouse under `/TV`); an
    episode name or a season folder means TV.
  - **Filing:** every episode to `/TV/<Show>/Season NN/`; seen instead: the file name used as the show folder,
    loose episodes at `/TV`'s top, `Season 1` and `Season 01` side by side, the same file stored twice. Same-name
    shows of different years stay apart by year (All Beasts Large and Little 1978 and 2020).
  - **Parsing:** a bare year after the series and two-episode files parse right (regressions on
    `feature/match-fixes`, 2026-11-29). Left: release tags.
  - **Matching** (live-a's 551 unmatched, 2026-11-29: 389 music, 119 films, 35 TV, 6 TV with no candidate):
    done on `feature/match-fixes`: format suffixes, `;` and featuring credits, `(Disc N)` and catalogue numbers in
    album names; tracks under the import's `Unknown Album` (95) by recording; a film a year off TMDB's date;
    `( (2010)` folder names. The earlier SST S04E07 case now matches. Left: episodes filed as films
    (`Show 01 Title` miniseries numbering, `Show Jail E01 Title` with no season, `Show S05 Title`, `S08M01`),
    Christmas specials and two-part TV films by title (which needs a season's episode list); letter-suffixed
    pilots (`S01E00a`); soundtracks filed under the film's name as artist; spoken-word releases; match a whole
    album folder to one release by its track list.
  - **Samples and trailers:** skipped at import (`ignore_terms` keeps them out of the catalogue only).

- Whether an owned source should survive `clear` and `remove_after_ms` while a job has failed
  files: clearing it removes a failed file's bytes, per the docs and a review of the code, so
  the file cannot be retried. Not traced by hand. Core has been told to warn.

## Larger work

The dated plans named here are in `TODO/`.

### Left from replication by diff

The proposal (`archive/2026-10-09-replication-by-diff.md`) is overtaken: repair, holdings and the survey are Dagda's.
Still Macha's: a torrent can land on a node away from where it is watched; say why a node counts itself busy.

### Memory

Every large part is reported once a minute (0.90.69: `memory_limit_bytes`,
`memory_budget_bytes`, `memory_in_flight_*`, `memory_metadata_cache_bytes`,
`memory_ledger_caches_bytes`, `memory_catalogue_bytes`, beside `rss_bytes`),
and `runtime.memory_bytes` is a limit that shrinks the configured parts pro
rata with a `MEMORY OVER LIMIT` WARN, 0 none (0.90.70; operator,
2026-10-09: account for all memory, proportionately, no nit-picking).
- **Set a limit per node** from a day of the gauges (both today: 768M in
  flight, 512M metadata cache, 64M ledger caches; first readings RSS about
  500 MiB, of which about 100 MiB is in the counted parts).
- **A shrunk cache must not fall below its working set** (from the
  backlog): the limit can now shrink the metadata cache, so a floor at its
  unit (one materialised head) and a WARN when the limit forces it lower.
- Resident memory against 0.90.54 and 0.90.62 (the ledger's stage 3 and 4
  exits): read from the gauges after a few undisturbed hours on one version.
- The uncounted rest of RSS (code, libraries, allocator, snapshots in use):
  measure only if the gauges show it growing.

### The catalogue plan, stages 6 to 9 and 11

Plan: [`2026-10-06-catalogue-materialised-view.md`](2026-10-06-catalogue-materialised-view.md).
Stages 1 to 5 are done (0.90.27 to 0.90.33). Next: stage 6, the conflict
merge per shard; then derived indexes for list, search and the descendant
scan; the manifest change (per-family shards, growable count); batched
profile publication; measure again. Stage 10 (holdings for catalogue DATA)
was the replication-by-diff plan's stage 4, now a question for Dagda's holdings. Its residency (about 16 MiB) is now a gauge.

### Matching

- **The first track of a match pays the provider again**: the editor's
  search and artwork options were fetched, then the match looked the release
  up and downloaded the cover again (4.1 s for the first track, 0 for the
  second; node-c, 2026-10-06). 0.90.86: the cover listing is fetched once
  for the options and the match. Left, each paid once and needed: the
  release record when the editor did not list its tracks first (same seat,
  so cached when it did), and the chosen cover image itself.
- Provider caches are per editor seat and lost on restart.

### Control: what is left, all small

The control audits are done (lock audit 0.90.45 to 0.90.49 and 0.90.68;
CPU and memory audit 2026-10-08; control lane fixes 0.90.61, 0.90.64 to
0.90.66). The head record is 87,546 bytes (0.90.67), so whole-record copies
on control threads no longer grow with deletes. Left:
- A dial's peer observer can wait on another thread's roster fsync
  (`persist_m_`): `Membership::observe` writes the roster on the caller's
  thread when it changes. The fix is a combining writer (a caller finding a
  write in progress leaves its roster to the writer), but an identity reset
  must stay durable before it answers. No stall traced to it yet.
- node-c's DATA barrier (`syncfs` on `diskB`) is mean 484 ms, max 5.1 s
  under 20 torrents: it flushes torrent staging and the FUSE spool on the
  same disk, and libtorrent's writes keep no write-behind; viewer and loader
  DATA writes wait on it. libtorrent's own sockets use cubic and can fill an
  uplink. (Recorded; not control.)
- Whether a commit's control objects should reach every node present with
  the head (claims stop at `metadata_write_copies` holders).

### Features, API and optimisation

- **The API is RESTful, all of it**: audit every route; identity resets
  become a resource (decided); `providers/artwork?ref=` and
  `providers/artwork/choose` are among the routes to change.
- **OpenAPI**: generated from a declarative route table that dispatch runs
  from, served at `/api/v1/openapi.json`. Agreed, unstarted.
- **Core's request**: `providers/artwork` taking `item_id`.
- **Per-file readability**: designed; the operator chooses where it goes.
  Two of its three uses are wire changes; its answer (held by nobody
  reachable) comes from Dagda's availability survey.
- **A media-type context on torrent add** (operator, 2026-09-25).
- **People on catalogue items**: approved, with a backfill.
- **Placement API asks**: the target `node_id` and a viewer-facing detail on
  `placement_failed`; the peer's own refusal text on a forwarded add; an
  optional node `name` (operator's call).
- **Movie sets**: later; needs a proposal first.
- **Ebooks**: stages 1 and 2 of `TODO/2026-11-04-ebooks-design.md` are
  merged. Stage 3, the per-user media state, is next; OPDS is not started.
  **Audiobooks** (operator, 2026-11-04): a separate media class of their
  own, designed after ebooks; they share the per-user media state.
- Measured small, not now: ingest and data publications commit one
  operation at a time (about 100 ms each); the hint store rewrites its file
  per change (266 KB with 409 hints); the head record's largest part is now
  its 72 torrent requests (only if they grow).

## FUSE: libfuse's low-level API (operator, 2026-11-14: the way to go, done once, now the port is live)

Macha's adapter (`src/fuse/fuse_adapter.cpp`) uses libfuse's high-level, path-based API while `FuseFrontend`
keeps its own inode table, so every request is resolved twice and libfuse's node table, path cache, forget counts
and per-request read buffers run in-process, uninstrumented, beside Macha's. The move: `fuse_lowlevel_ops`, Macha's
inodes the only ones, replies from Macha's broker workers (async), Macha-owned reply buffers, interrupts
(`fuse_req_interrupt_func`), lookup and forget counts, readdirplus with a plain readdir fallback, and precise kernel
invalidation (`fuse_lowlevel_notify_inval_inode` / `_inval_entry`), which would let the 1 s entry and attribute
timeouts and `kernel_cache=0` be raised. Expected faster and more controllable; prove it with the baseline's list,
read, write and viewer phases before and after.
- **macOS (must keep working), checked 2026-11-14 against macFUSE's own header** (`macfuse/library`,
  `support/libfuse-3.18`, `include/fuse_lowlevel.h`, copy in `build/macfuse/`): every call above is declared with no
  platform guard. On Darwin `fuse_reply_entry`, `fuse_add_direntry(_plus)`, setattr and the xattr ops take Darwin
  types unless `FUSE_DARWIN_ENABLE_EXTENSIONS` is 0 (`fuse_common.h:61-71`): a thin attribute layer. macFUSE wiki and
  notes: INVAL_INODE, INVAL_ENTRY, DELETE supported; STORE, RETRIEVE, POLL not (ENOSYS since 5.4.0); interrupts
  supported; readdirplus delivery not documented; fd-based zero-copy replies not documented on macOS. Linux nodes run
  libfuse 3.17.2, macFUSE 5.5.0 ships 3.18.3: target the common API. Require macFUSE 5.x. macFUSE 5.5.0 notes its FSKit
  backend on macOS 26/27 rejects an empty FUSE_READ reply with EIO; Macha answers EOF with an empty read.
- **Fixes by design** the read late-write defect found in the heap chase (found-issues 1): `dispatch` returns
  ETIMEDOUT for a running read while the worker still writes into libfuse's buffer. With Macha owning the reply
  buffer it cannot happen; no interim patch unless the heap chase implicates it.
- The libfuse-facing adapter is separate from `FuseFrontend`'s store calls; the move is on the ported frontend.
- **Told to Dagda 2026-11-14 for the port's map:** the read API Macha's file reads use must never write caller
  memory after returning (owned results, or a cancel that waits for the copy), cancel promptly at fetch boundaries
  with the outcome told, offer an async form on a caller's executor, and carry the read class per call.
- **Aonbharr's move-down requests (2026-12-06, `../aonbharr/TODO/2026-12-06-requests.md`):** Macha's range parser
  (`src/http/http.*`) onto Dannan D1 (RFC 9110 ranges; also fixes multi-range answered 416 and the missing If-Range);
  extent cutting (`dht.extent_size`) onto Dagda G1 (large objects) once it lands; capability URLs onto Dannan D7
  (signed expiring URLs). Taken at the minor release that repins onto each; no objection sent. Extent cutting also
  sits in the Ath map's scope: its landing there settles which of G1 or Ath owns it.

## Node-equality audit, 2026-12-24

The maintainer's order, through the coordinator: "All projects that store data need to be: any number of nodes. nodes can come and
go. nodes add redundancy and capacity. No node special, no (permanent) role special." Also: "there are valid cases for full
replication", the catalogue among them; it bites on data that grows with people, content or traffic. Read from the code, nothing
run; 1, 2, 5, 8 and 9 were checked twice. The coordinator puts them in order with the maintainer: change nothing before that.

1. A node that is no longer an owner keeps its copy while a claim retains it, and Macha claims published extents on their
   holders (`node_services.cpp`, `retain_data_here`, `retain_on_peers`), so full nodes do not empty when one joins. Needs Dagda.
   Confirmed by Dagda (2026-12-24, read from its code) for 0.8.x, develop and 0.9.0: a node holding a DATA claim keeps its copy while
   the object lives, and there is no call to release one. Dagda proposes that claims follow placement, in its 0.10.0, which
   waits for the maintainer; Macha changes nothing meanwhile and `retain_data_here` stays right.
2. Ingest jobs and staging belong to one node (`ingest/jobs.json`) and are lost with it. Replicated state and a lease.
3. The FUSE spool: what is not yet published is lost with the node. When it is acknowledged is not traced.
4. The namespace tree is whole on every node and grows with files: the smallest metadata limit caps the cluster. Needs Dagda.
5. Sessions: the whole table on every node, 4096 by default; a full one refuses sign-ins.
6. Accounts: each announcement sends the whole table.
7. No retire action, and no proof that a node may go. Needs Dagda's retirement design.
8. `dht.replicas` is each node's setting, and a node writes its own over the shared value (`maybe_reconfigure`).
9. Scheduled scans run only on the lowest active id, even when scanning is off there (`CatalogueScanner::coordinator`).
10. A founder reinstalled without peers or state would found a second cluster (inferred).
