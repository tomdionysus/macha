# Active tasks

Last updated: 2026-12-26, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

Build cluster (the maintainer, 2026-12-07): priority Dannan, Ilmarinen, Dagda, Manannan; another project keeps 1 core per Pi;
yield a claim when the scheduler asks.
After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.
**Done, 2026-12-28: one read-only check of the live nodes** (the maintainer, relayed by LDC: "Macha checks live, read only"; the stand-down holds for all else).
Released Dagda drops a CONTROL object it cannot fetch from a claim and still answers "held here". For each live node: the Dagda version running; whether
any current head or generation names a CONTROL object that no live node holds (DATA too if cheap); any member that could not be asked, never counted as
loss. Report to LDC, then stand down. No write, restart, repair, sweep or install on any node; if the check needs one, stop and tell LDC.
- Found so far: all four nodes (live-a, live-b, live-c, node-e) answer, run macha 0.97.3, and have libdagda 0.5.0 and libdannan 0.12.4 mapped in the process.
- **Never give `macha-metadata-dump` `--objects` with a live node's store** (found by reading, 2026-12-28; not run): it opens a Dagda `LocalStore`,
  with no lock, whose start-up removes `.tmp` files and truncates an incomplete pack tail, which on a running node may be a write in progress.
  Rule (LDC, 2026-12-28): only on a stopped node or a copy. No such run is known since 2026-11-22 (transcripts); before that only notes remain.
- **On resume:** the tool takes Dagda's state and control locks as `dagda-restamp` does and refuses a running node, red test first; the warning
  goes into `docs/operations.md` and `docs/metadata.md`, which call the tool read-only.
- Live Dagda 0.5.0 also has the CONTROL fault (Dagda, by reading, 2026-12-28).
- Way instead: `build/scratch/ctl_check.py` (untracked), sent over ssh on stdin so no file is written on the node, opening files read-only. It lists
  the ids each node's CONTROL store holds (loose names, pack headers), and walks the current head from `checkpoint.meta` (the journal is empty):
  tree nodes, catalogue manifest and shards, tombstone batches. Compare the four listings here. State on every node: `/var/lib/macha`; CONTROL
  `/var/lib/macha/metadata-objects`; DATA `/mnt/diskB/data`, `replicas: 2`.
- All four accept one and the same head, generation 205983.
- **Result, 2026-12-28: nothing missing.** All four nodes answered (Macha 0.97.3, Dagda 0.5.0, Dannan 0.12.4). The head names 17,930 CONTROL objects
  (509 namespace nodes, 17,355 extent nodes, 1 catalogue manifest, 64 shards, 1 tombstone batch; no conflicts); each node holds every one in its own
  store, and each was opened and its hash checked. No damaged pack region on any node. The head had not moved by the end of the walk.
- Not checked: DATA (1,655,112 objects named; listing the disks is not cheap), and older generations still in the history logs.
- The task is done; the stand-down holds again.
- Later, not now: Macha's change for Dagda 0.9.0's CONTROL evidence is described in Dagda's repository, `TODO/2026-12-28-macha-control-evidence.md` on
  `feature/upgrade-check` (keep the whole evidence in `retain_metadata_publication`; refuse a commit whose own new object is unheld; publish with a
  WARN when only objects a parent already named are).

**STOOD DOWN, 2026-12-26 19:40Z** (the maintainer, relayed by LDC: "Everyone is to finish up their current task and stand down, except: Dannan,
Dagda, TirML and Forestquest"). Macha starts no run, branch, code or design question until the maintainer or LDC says work starts again. The queued run was
cancelled; Macha holds no claim, no wait and no process on a build machine. To resume:
1. Leave as they are: this tree's uncommitted code (the first layer staged), `../macha-cluster` with its staged index, `refs/scratch/hold`,
   `refs/scratch/standing` and every `build/scratch/*-tree`. None of that code is built and green, so none of it is committed; it is on this Mac only.
2. Read the queue. When no priority session waits, start `bash build/scratch/keep-go.sh` in the background (it waits in line and checks again
   when its cores come), then act on `keep-run.log` as point 1 below says.
3. Then, one after another, each only when the one before is green and committed: `playback-go.sh`, `places-go.sh`, `channels-go.sh`,
   `recording-go.sh`, `shares-go.sh`.

**The forge is decommissioned and gone** (LDC, 2026-12-28): push to GitHub only; every "both servers" and "forge" below is history. GitHub held every
branch and tag on 2026-12-26. The maintainer had the redundant branches removed that day: `feature/book-converter`
(`910e21ba`, its one unmerged commit puts book conversion behind an interface) and `feature/catalogue-envelope` (`a2a6cb10`, its work is in 0.97.0). Both are in
`build/2026-12-26-removed-branches.bundle`, on this Mac only. The four other older branches were scanned whole, nothing new private found, and pushed.

**Live nodes' firewall** (LDC applies it; the maintainer chose "Default-deny, per node", relayed 2026-12-25). Macha's answer is given:
missing from its first draft were UPnP replies (udp source port 1900 to random ports), IGMP and DHCP; 7437
open to any address; 7438 (plain HTTP behind the proxy) from the local subnet only, as a television uses it there; no router forwards it.
The phone client makes a typed bare name `http://name:7438`; https for DNS names is ruled (below). A new listening port in Macha is named to LDC before it is deployed.

**First: finish and release 0.98.0** (the maintainer, relayed by LDC, 2026-12-26: "0.98.0 first"). It carries the live crash fix. The
cluster-model work goes in the next minor, on its own branch. The tag waits for the maintainer's fresh yes: send LDC the gate counts and the diff when
ready. Merges to `develop`, tags and releases need that yes; feature branches are committed and pushed freely, to both servers.
In order:
1. **The set-aside head and the small rule.** Both are in 0.98.0. Written in `../macha-cluster` (branch `feature/cluster-model`, from
   `b68c80ae`); its run gave its cores up to the scheduler twice on 2026-12-26 (17:46Z, and 18:48Z after 20 minutes of compiling) with no step finished, and its wait was cancelled at the stand-down (the maintainer, relayed by LDC, 2026-12-26: "Start only when clear": a run starts only when no priority session waits for that machine, and still
   yields when asked. `build/scratch/clear.sh` checks it at the top of each of the six run scripts; a run that exits 75 was refused by it and is queued again): step 1 (a head set aside is never dropped by age) is the staged index; step 1 and
   the small rule together are `refs/scratch/hold`. One run proves both, red then green (`build/scratch/keep-go.sh`; log
   `keep-run.log`, which prints `step 1 bad=` and `all bad=`, then
   `window bad=`, `sessions bad=`, `config bad=`, `inputs bad=`, `ts bad=` and `api bad=` for the live work below). When green: commit the index, then `git read-tree refs/scratch/hold`
   and commit that, bring both commits to `feature/stack-config`, push to both servers, tell LDC. The worktree's files hold more
   than this (next point), so never commit them as the small rule. If the run asks for a mend, make the ref again.
2. The live inputs, then the rest, as listed below.

**Releases:** the 4f line replaces Dannan 0.16.0 and Dagda 0.9.0 (relayed by LDC, 2026-12-26 16:00Z). Read every "0.16.0" and "0.9.0" below as that line.

**Next minor: conforming to the cluster model, drafts 4f and 4g** (4g answered up to entry 134 on 2026-12-26: no objection; Macha's conditions on 110, 124 and 128 are taken as entries 126, 128 and 132. Dannan's hold stands: build no engine change over several keys or sets) (`TODO/2026-12-26-cluster-model.md`). Step 2, the standing port, is written and
parked, unbuilt, in `../macha-cluster` and as `refs/scratch/standing` (local, never pushed).

**The live-input plugins** (`TODO/2026-12-23-live-input-plugins.md`), then the rest of 0.98.0. The catalogue lists
are finished and in `COMPLETED.md`. Next, in order:
1. The `macha-live-http` plugin works against a test server and is installed with its runner and units (COMPLETED.md,
   2026-12-24). Not yet seen: the installed units running it under systemd, and the Debian package built with them; both come
   with the node's first use of the socket. The JSON and HTML mappings and the graphics come after the channel session.
   **Law 2's background share goes into 0.98.0**, the next open minor, after the live inputs and before the release steps
   (relayed by LDC from the maintainer, 2026-12-25: "On by default, in next minor"). The law's text is in
   `docs/principles-and-laws.md` and every client repository's copy. Design: `TODO/2026-12-26-background-shares.md`. Slices 1 (defaults, zero refused, the WARN), 1b (a busy node collects in short turns) and 3 (a repair turn that found nothing rests) are written, unbuilt and frozen together as the eleventh layer (`shares-go.sh`, run after `recording-go.sh`). What is left waits on Dagda: repair's rising share (slice 2) and the backlog figure for operators (Dagda plans it for its 0.9.0). Each red before green:
   - `maintenance.collect_garbage` on by default, at the background share. Off stays possible, with a WARN. This replaces the
     earlier ruling that it is off by default. It removes data on a node that never swept: before the first deploy, show what a
     sweep would remove on each live node, and name it when asking the maintainer for that deploy.
   - `busy_bandwidth_fraction` above 0 by default and zero refused, `idle_bandwidth_fraction` likewise.
   - Repair's share rises with its backlog, to a bound; `repair_weight` is a fixed 5 to 95 now.
   - The maintenance thread's CPU has no upper bound (measured on live-a, 2026-12-25; `BACKLOG.md`): settle it in this design.
     Asked for by LDC, 2026-12-25: a test that this thread's CPU is bounded by the share, counted on a stepped clock, red first;
     and a backlog figure an operator can see that falls as repair works, since nothing now tells progress from a stall. It must
     count only what this node should still copy, not every listed object. No DEBUG logging or profiler on live-a for now.
     And one of mine: a repair pass with nothing due must not go through the whole list again every second (`BACKLOG.md`).
     Dagda mends its survey's pacing and puts survey and inventory build under the share in 0.9.0, and proposes the
     repeated-pass mend there too: both reach Macha only with a repin, so they hang on the Dagda choice at the release.
   - To check in code: whether media profiling and the scanner stop outright while something plays (`yielded_to_playback`),
     what `foreground_quiet_ms` still gates, and the loader's reserved share outside FUSE and memory.
   - Repair, rebalance, scrub and sweeps run in Dagda (0.6.1 here, on Dannan 0.13.1). LDC names Dannan 0.16.0's shares; that
     needs a repin of both, so it hangs on the Dagda choice at the release. Until then the shares are Macha's own options.
2. The channel session, in slices:
   - Done and in COMPLETED.md: `LiveWindow`, `LiveSession` against fakes, `LibavIngest`, a film's copied AAC and last segment.
   - The window's bytes on the node's retained-memory ledger: written, uncommitted in this tree (`src/live/live_window.*`,
     `live_session.*` and their tests). The red cases fail as intended. The one failure of the finished code
     (`test_what_it_holds_is_charged_to_the_node`) was the test's: a segment a viewer is still being sent stays charged after the
     window drops it, and the check in the loop left it out. Mended; **staged here**, and the queued
     run's `window` step proves exactly that. When green, commit the index.
   - `LiveSessions`, the owner that keeps one session for each channel being watched (designed in the plan file): written, **unstaged
     here** (`src/live/live_sessions.*`, `tests/live_fakes.hpp`, `tests/test_live_sessions.cpp`), with a mend in `LiveSession`: a
     source that throws is a lost connection, not the end of the thread. The queued run's `sessions` step proves it, red then green,
     from `build/scratch/sessions-tree`. Commit it after the window's.
   - The `live` part of the configuration (`live.channels`, `live.sources[]`; `docs/configuration.md`, "Live channels"): written, **unstaged
     and unbuilt**, on top of `LiveSessions`: `src/config*`, `src/live/live_channels.*`, `src/live/socket_plugin_process.*`,
     `tests/test_runtime_dependencies.cpp`, `macha.yaml.example`. Frozen in `build/scratch/config-tree`; the queued run proves it last,
     red with the previous `config.cpp`. Commit it after `LiveSessions`, on its own.
   - The owner of the live parts, `LiveInputs`, and its place in the composition root (the plan file, "The wiring"): written,
     **unstaged and unbuilt**; frozen in `build/scratch/inputs-tree`, on top of `config-tree`. The queued run's `inputs` step proves it:
     red without `finish()` and without the place given back, green with the services' and the lifecycle record's tests, then a build
     of `macha` itself. `src/live/live_sessions.cpp`, `tests/test_live_sessions.cpp`, `tests/live_fakes.hpp` and `CMakeLists.txt` hold
     more here than in `sessions-tree` and `config-tree`: commit each layer from its frozen tree, this one last.
   - **Then:** the API for watching. Its design is settled in the plan file, "The API for watching". Announced 2026-12-26
     to Core, the phone client and the Tizen client (`CLIENT-CONTRACTS.md`); all three answered, and what they asked for is settled in the plan file ("Settled with Core,
     the phone client and Tizen"). Core carries it to web and Android TV when their sessions start.
     MPEG-TS beside fMP4 from the one connection (`src/live/live_ingest.hpp`, `libav_ingest.cpp`, `live_session.*`, `live_sessions.*`, their
     tests, `tests/synthesized_media.hpp`): written, **unstaged and unbuilt**; frozen in `build/scratch/ts-tree`, on top of `inputs-tree`.
     The queued run's `ts` step proves it. Commit it from that tree, after the live inputs.
     `LiveApi` (`src/live/live_api.*`, `tests/test_live_api.cpp`, `LiveWindow::ready`, `LiveSession::ready`, `LiveNotWatched::other_container`;
     `session_account` moved to `src/types.*` and `MemoryBody` to `src/http/http.hpp`, both out of `playback.cpp`): written with its wiring, tests and docs, **unbuilt**, frozen as
     `build/scratch/api-tree` (the sixth layer), its red and green the queued run's last step, `api`. Commit it after the MPEG-TS. Core has the contract
     (`docs/streaming.md`, "Watch a live channel") and was asked, 2026-12-26, to carry it to web and Android TV, whose sessions are not running.
     Next: the channel list, guide, graphics and change feed. Designed in the plan file, "The API for the channel list", with the answers of
     Core, the phone client and Tizen taken in. Next is the list. **The two playback faults are written, tests
     and mends, and unbuilt** (frozen as `build/scratch/playback-tree`, the seventh commit, on top of the six; red overlay `build/scratch/red/playback` = the code
     as it was). Sound alone is cut by the plan before its packets, no `frag_duration`; `prepare_hls_vod` reads the file's opening for how much picture
     comes before the sound (`picture_before_sound_seconds`) and drops the boundaries within it, on a re-seek too. Read, not taken from
     `AVStream::start_time`, because Matroska need not give one, and because the pipeline's own reading order is what decides. They need a run of their own:
     red `test_a_plan_has_no_boundary_before_the_sound_begins` and `test_sound_alone_is_cut_where_its_plan_says`, then green with the whole of
     `media_engine` and `media_playback` (`build/scratch/playback-go.sh`, log `playback-run.log`; start it only after the queued run ends, as both use one directory on a Pi). **The three additions to watching are written and unbuilt**: the eighth
     commit, frozen as `build/scratch/places-tree`, red overlay `red/places`, run by `places-go.sh` (log `places-run.log`) only after the playback run has
     ended, for the same reason. Core, the phone client and Tizen were told of the 20 s limit on a wait, of places and of the quick first segments
     (2026-12-26; no answer needed).
     **The channel list (ninth commit) is written and unbuilt**: every difference between this tree and `places-tree`:
     a programme's `id`, `subtitle`, `episode`, `live` and `repeat` in the plugin protocol (`live_protocol.*`, its test), in the XMLTV reader and in what the HTTP plugin
     sends, with tests of each; `LiveChannels` revisions (`listing()`, `changes_since()`); `LiveChannelOrder` (`src/live/live_channel_order.*`,
     `tests/test_live_channel_order.cpp`, both in `CMakeLists.txt`); `src/live/live_channels_api.*` (list, one, groups, guides, graphics)
     with `tests/test_live_channels_api.cpp` (15 cases); the member `live_channels_api_` in `NodeServices`, the route in `Service::handle_http` (before `LiveApi`'s) and
     checks of both in `tests/test_node_services.cpp`. `/api/v1/live/changes` is written too, with its tests, `docs/streaming.md`, `docs/api.md` and the
     CHANGELOG's live entry. All of it unbuilt, and frozen as `build/scratch/channels-tree`, red overlays `red/channels-a` and `red/channels-b`: `bash build/scratch/channels-go.sh` runs it, only after the places run has ended. How it is built: the plan file, "How the channel list is built".
     How the ingest works:
     - fMP4 and MPEG-TS out, each once wanted, copy only. In fMP4 each segment is a fragment timed from the first keyframe, with no edit list. The bytes before the
       first `moof` are the init segment.
     - Cuts on the reference stream (video, else audio): at a keyframe from half the target on, and before any packet that would
       pass the target. A clock that jumps ends the connection as lost, so the next is a new run.
     - The interrupt callback answers to the stop token and to a deadline moved at each segment (20 s). A segment holds at most
       64 MiB.
     - Allow-lists for protocols (never file), demuxers and decoders. Every connection is opened through a hook that sets
       `tls_verify=1`, because HLS is believed not to pass it to its own. **No test covers the TLS check**: the test server is
       plain HTTP. It needs a check of its own.
     - Streams not chosen are discarded. Sound that a container does not carry (MP2 in fMP4, common on broadcast) is left
       out of that container with a warning until there is an audio transcode; a picture it does not carry refuses that container alone.
       A stream that no container carries is `unusable`.
   - Then recording, begun 2026-12-26 (see "Recording" in the plan file). Everything under the wiring is written, unbuilt: the
     records and their merges, the decider, the schedules, the recorder, the parts and their joining, the worker and its threads, the questions between nodes,
     the role `recorder`, `RecordingsApi` and the change feed's `recordings`. It is the tenth layer, frozen as `build/scratch/recording-tree` (all that differs from
     `channels-tree`, with `safe_component` moved from `src/acquisition/ingest.cpp` to `src/types.*`), red overlay `red/recording`:
     `bash build/scratch/recording-go.sh` runs it (log `recording-run.log`, which prints `recording bad=`), only after the channels run has ended.
     Next, once the small rule is on this branch (both change `src/metadata/metadata.{hpp,cpp}`: leave those two untouched until then): the adapter for the
     records, both collections in the snapshot and delta, and the wiring in the service. Then pause over the recording. A recording and its schedule are
     held under a lease another node can take over, never by one node for good (the maintainer's order of 2026-12-24).

The plugin protocol, the channel directory, the source that runs a plugin and its sandbox are finished and in `COMPLETED.md`. Core will run its
contract cases when a node runs 0.98.0: tell it then.

**Ruled by the maintainer, 2026-12-25 and 26, direct:**
- "Yes, https for names": a typed domain name uses https on 443; IP addresses, .local names and anything typed with http:// or a
  port stay as they are. The phone client's session makes the change; no release or install without the maintainer's word.
- "Yes, in 0.98.0": the two playback faults in `BACKLOG.md`. First a test that shows each, then only what it proves; after the
  live inputs, before the release steps.

**Ruled by the maintainer, 2026-12-24, direct:**
- "Finish live inputs first": 0.98.0 keeps its order (live inputs, then the release steps), although the phone client wants
  its paged lists on the live nodes; on 0.97.3 the phone falls back to whole lists and locks up. Not a deploy approval: ask
  again when it is released. Tell the phone client (session "Macha Phone Client") as each node reaches 0.98.0; it then checks.
- "Yes, fix in 0.98.0": a renamed item's sort title follows. Done (`03e1f170`, COMPLETED.md).

**Owed:**
- The node-equality audit is with the coordinator, accepted 2026-12-24 (its gaps are numbered in `BACKLOG.md`). Macha's own,
  after the live inputs, a design for each before any code, in this order: 10 (a reinstalled founder founds a second cluster;
  inferred, so prove it first), 2 (ingest jobs lost with their node), 8 (the replica count is each node's), 9 (scans run only on
  the lowest id). Which release takes them is the maintainer's to say. Gap 1 is Dagda's to mend (proposed for its
  0.10.0; `BACKLOG.md`); the coordinator takes the rest to the maintainer.
- Dagda 0.9.0 (contract version 9), at its repin: a lease answer says how it settled (`lease::Settled`) and carries `proposed`; after
  `may_land` or `short_of_majority` ask `standing()` with it, and stop parsing `why`. Guide: its `docs/guide/leases.md`.
- CodeQL #2 (cleartext root password) is mended on this branch and stays open until it reaches `develop`.
- Remove `/home/maintainer/macha-rootpw` from every build node once the live plugins no longer build in it.
- The web and Android TV clients take the catalogue contract through Core, and no session of theirs is known (Core,
  2026-12-24): they do not compile against Core's develop until they take its title-articles change. `LLMS.yaml` at the release.
- With the next change on live-c, then on node-e, one node at a time: line 9 of `haproxy.cfg`, a comment, shows
  `X25519MLKEM768:X25519`; make it `X25519MLKEM768/X25519`. No reload for it alone. The maintainer's yes came through the
  coordinator (2026-12-24), so name it when asking for that change; tell the coordinator when both are done.
- The MCAT0023 reader goes once every shard has been rewritten. A rescan that gives a file a new item id dates it as newly
  added.

**Artwork at six widths: moved to Taliesin, the shared media library (the maintainer via the coordinator, 2026-12-23).**
Taliesin, a new stack library below Macha and Hearth, takes the MediaEngine port, the libav adapter, the bounds and the resize engine, built there
first; it waits for the maintainer to open its session. Do not build the resizer in Macha; until the move (at a minor),
artwork lists only the original. Macha's needs list went to the coordinator 2026-12-23. The design below is the input.
**Original ruling (the maintainer, 2026-12-22, direct).** "Make it 6 sizes 160 -
1920"; "Generate a resize engine with a priority queue and hints. The ingest prompts it, as does views of a season etc, as do
requests."
- Widths 160, 320, 480, 720, 1280, 1920 for every role, aspect kept, never upscaled; each one its own content-addressed
  artwork object, replicated like the original. Decode and scale with the ffmpeg libraries already linked.
- The engine: one priority queue, deduplicated by (object, width). Request hints first (viewer class), then view hints (a
  season, show, album or list page names the artwork on it), then ingest, paced as ingest; existing artwork backfills at
  ingest class.
- Each artwork entry lists `sizes: [{width, height}]` for the sizes made, plus the original's own `width` and `height` on the entry. Core asks only listed sizes, so view hints drive making them. The URL is the same signed URL
  with `w=<width>`; the MAC covers id and expiry only (`artwork_capability_mac`), so one signature serves every size and an
  older node ignores `w` and sends the original. A made size is `immutable` with its own object id as ETag. A size not yet
  made answers the next size up that exists, else the original, not immutable (short max-age), and adds a request hint.
- Tests from the spec, red first: the queue order and dedup, never upscaling, the fallback, the signature over every size.

**Outbound-only nodes must hold extents (the maintainer, 2026-12-19, direct): "macha needs to sync extents to nodes that are
outbound only".** It is not true today. In automatic mode `resolve_hosts_extents` (`src/cluster/dannan_bridge.cpp`) gives
`hosts_extents = storage configured && inbound_capable`, so a node behind carrier NAT is never a DATA owner or fallback holder,
and a node whose inbound probe flips to false loses the role and drains its backends. Only an explicit `hosts_extents: yes`
keeps it, with the warning "reachable from inbound-capable peers only". Found on node-e (site-e): no extents until its inbound
flipped true at 18:28Z. To do: automatic mode follows configured storage alone; an outbound-only owner is filled and read over
the lanes it opens (dial_request), and placement keeps at least one inbound-capable copy so two outbound-only nodes are never the
only holders; forced tests for the outbound-only owner and for the inbound flip not draining. Behind the stop and 0.98.0.

**Found on node-e, 2026-12-19, at one restart (the maintainer agreed they join the TODO).** Behind the stop and 0.98.0:
(The restart of 2026-12-23 for 0.97.3 showed none of these: a two-second stop, mounted within seven seconds.)
- **A stop that never ends.** `systemctl restart macha` at 18:47Z: SIGTERM ran past the unit's stop timeout and systemd killed
  the process. Find what the stop waits on (a FUSE or peer call with no bound?); a stop finishes within its budget.
- **A start that cannot clear a dead FUSE mount.** The kill left `/mnt/machamedia` as "Transport endpoint is not connected". Each
  new start logged "cannot unmount stale Macha FUSE mount ... Operation not permitted" (the service runs as `macha`) and exited;
  39 restarts until root ran `umount -l`. A start must settle its own dead mount without root (`fusermount3 -uz` is allowed
  to the mount's owner), or run without the mount and say so; never loop.
- **Local start waits on peers.** After a restart, the FUSE subsystem's constructor (`FuseFrontend::State::initialise_namespace`)
  walks the namespace and fetches every CONTROL object it lacks from peers one at a time (`ensure_control_local`,
  `ControlObjectFetch::pull`); the torrent coordinator's first pass waits in `discover_accepted_heads`. On node-e the mount and
  the torrent listener were still absent 10 minutes on, the store growing about 2 MB a minute. The catalogue scanner waited the
whole time on a mutex in `FileSystem::find_media`, very likely held by that walk across its remote fetches, so cataloguing
(and artwork requests, 40 to 120 s each) stopped with it: no lock may be held across a peer call. Against "local always fast":
  mount at once and fill behind, and the torrent engine starts without the namespace.

**In hand (2026-12-11 15:15Z).** The three mends are committed at `719f2595` (with `c9bdb29c` the workflows' pins and `9482dcee`
the upgrade and refused-store tests), pushed to GitHub, reported to the coordinator. What they are and what proved them:
`COMPLETED.md`, "0.98.0's last mends".
- **First, the small rule (the coordinator, 2026-12-11; the last source change of 0.98.0).** While an accepted head is set aside or
  cannot be read, no DATA or CONTROL is deleted and no claim is released (found-issues 31, case 1). Its terms:
  - one place decides; the sweep and the release both ask it at the moment they act, not only when the pass starts;
  - it holds from the first pass after a restart, before the heads are read: "not known yet" counts as "stands";
  - no time limit; a WARN when it begins and when it ends, with the head's hash and the reason, not once a pass; the state in
    Status if that needs no stored format;
  - forced tests, red first, once each: one per kind of head (the claim stays and the object stays), and one that collection goes
    on once the head is usable or dropped. No stored format changes.
  An earlier version, in `../macha-stack`, kept a flag; its tests failed in their set-up, and it is superseded by the one written in
  `../macha-cluster` ("Resume here", point 1; how it works: `2026-12-26-cluster-model.md`, step 1). Found by reading: the
  CONTROL sweep asks the flag before every removal; the DATA sweep asks it before every delete only from Dagda 0.8.5 on (in 0.8.2
  once, as a sweep starts). `gate.sh`'s TSan step has `-fsigned-char`.
  Macha never calls Dagda's direct removal (`Objects::remove`), so nothing goes round the collector; the sentence in
  `configuration.md` and `config.hpp` that said a file's delete removes copies at once was wrong and is corrected. A held pass does
  not spin the maintenance loop: a shut gate sets no deadline. Repair's removal of surplus copies leaves the wanted number of copies.
- **Then, on that source, once each:** release build and the ordinary suite; ASan with UBSan; lint; tidy; TSan with `-fsigned-char`
  (`gate.sh`'s `tsan` step needs the flag; a failure is read for which of the two it is). One claim per step. The ASan run on
  `719f2595` was stopped while it built its dependencies, on the coordinator's word: no result. Ship a new `macha.bundle` first.
  Then delete `test/author-rotation` and `fix/author-change` on both servers (the forge once its hold ends) and the author worktree.
- **Pushes to the forge are held** (the coordinator, 2026-12-11, from 13:18Z, until it says so): push to GitHub only, then
  bring the forge level. It stands at `224b642c` (this branch) and `89d7203e` (`feature/stack-0.14`).
- **At the repin to Dagda 0.8.5:** put `test_a_head_accepted_during_a_sweep_keeps_what_it_names` (local,
  `build/gate-098/mid-sweep-case.cpp`) into `tests/test_maintenance_trace.cpp`, before "A viewer arriving while a repair step
  runs". Red on 0.8.2 as expected (build-5, once), since 0.8.2 does not ask again between deletes; it is not passed yet.
- **Text for 0.98.0: written** beside the rule (four known limits in `CHANGELOG.md`, the rule in `docs/operations.md`, `metadata.md`,
  `storage.md`, `garbage_grace_ms` in `configuration.md`, `node_starting` in `api.md`, `LLMS.yaml`). The writer test's comment names its rule.
- **A condition of the live install** (coordinator, 2026-12-11; case 3): before each stop the node's accepted head and clock are
  written down, and the head in use afterwards must cover them before any write; if the head is unreadable, the node stays
  stopped and nothing is written. Written into `docs/packaging.md`, "Upgrading a node", steps 3 and 4: `macha-metadata-dump`
  on the stopped node, before `apt install` (the package starts an enabled service by itself), must give one head that
  reads back, no older than the `generation` the running node showed. The head's hash covers the clock. After the start only
  `generation` can be read, and no setting keeps writes out. **The commands have not been run yet.** `tools/upgrade-test.py`
  (written with the small rule, uncommitted) runs them at every change of release, and once on 0.97.2 and once on 0.98.0 on
  copies of the records whose newest one is overwritten or cut at its end: the check must refuse both.
- **`node_starting` in the clients**: reported to the coordinator on 2026-12-11 (safe for one retry, header already exposed). Macha looks
  after none of the clients, so it has no client plan to write it into; the coordinator takes the five to Tom. Not a condition.

0. **Now: the 0.98.0 gate**, on Dannan 0.14.1 / Dagda 0.8.2 (resumed 2026-12-10, the maintainer via the coordinator).
   Branch `feature/stack-0.14` from `develop` (worktree `../macha-stack`), pushed. Release build and
   suite green against the installed debs: 605 + 32 + 21. Steps run one claim each, `-j2`, nice 19, with
   `build/gate-098/gate.sh`, copied with the sources to `/home/maintainer/gate-098` on build-1 and build-2 (logs
   in `logs/` there). On build-3, whose own Dagda is older,
   only steps that run in a container (package, the upgrade test). In order:
   1. Done (COMPLETED.md): coverage at `42364814` (85.6% of lines), TSan at `e1790057`, lint, tidy, fuzz and ASan+UBSan at
      `6c29da6c`, the last one's finding fixed in the build at `56c36dfc`. After `6c29da6c`
      only the sanitizer build option, the lintian override, documents, `LLMS.yaml`, the two container tests and the two
      lint scripts changed, no source file (branch at `feature/stack-0.14`'s head).
   2. **Package, and what is next.** `watch.sh <address> <host>
      <step> <log> [claim]` ends when a `gate.sh` step ends or its claim is gone; it does not know the upgrade test.
      The package step passed at `afe8a930` in a clean `debian:trixie` container (COMPLETED.md); the deb is in
      `build/gate-098/debs` here. It is built again on 0.8.5, from nothing (`CCACHE=off`), and that one is tested and
      staged. `gate.sh package` takes the stack's packages from `$G/stackdebs` when debs are there and apt otherwise, at
      the versions installed on that Pi; where those are older name them: `STACK="libdannan-dev=0.14.1
      libdagda-dev=0.8.2"`. On a new Pi copy `gate.sh` and `macha.bundle` there first.
      **Watch it with `package-watch.sh <address> <host>` and the upgrade test with `upgrade-watch.sh`**, in the
      background: the scheduler gives two minutes' notice to yield to a priority session, and these stop the job and
      release the claim by themselves. `refusal-watch.sh` is the same for the refused-store test.
   3. **GitHub CI repaired** (the maintainer, 2026-12-10: "you need to fix Github CI so it works properly"; order:
      `build/github-ci-order.md` in the coordinator's tree). Causes of the 2026-12-06 failures, from the logs: a
      clang-format violation in `media_engine.cpp` (`main` `30cfa293` and develop), then a clang-tidy finding in
      `http.cpp` (develop). Both were fixed on develop, whose latest run passed; `main` gets the fix with 0.98.0.
      Both workflows are restored on `feature/stack-0.14`, arm64 runner, packages from apt, `develop` and
      `main` only; CodeQL supports Linux arm64 since 2.27.0. **Left:** run both jobs' own commands in a
      debian:trixie container on a claimed Pi (Docker is on all four) before develop is pushed, and the `deb`
      workflow's steps too, which nothing has run: `hosted/run.sh ci|codeql|deb` in the gate directory on build-1
      and build-2, made from the workflow files by `build/gate-098/hosted/make.rb` (`deb` on the 0.97.2 tag;
      make them again if a workflow changes; CodeQL's own analysis cannot run there); then watch the first run on each branch
      and report both to the coordinator. `ci/stack-packages` is superseded. **State
      2026-12-11 08:25Z, all at `1ec7d6c5`:** passed are install, checkout, format, SPDX, release build and tests (605 +
      32 + 21), clang-tidy, coverage, and CodeQL's build; the counts are in COMPLETED.md. **`ci-asan` ended 09:14Z with one
      case of 605 failed** (32 and 21 passed, no sanitizer report): a defect of Macha's since 0.91.1, found-issues 25,
      not caused by the repin or the workflow. Its fix goes into 0.98.0 (Open items); after it, only this
      configuration is run again. `deb` passed at 09:49Z. Nothing of the
      rehearsal is running. Logs `logs/hosted-<name>.log`. To run one again:
      `hosted/run.sh <name>` on the Pi, then `hosted-watch2.sh <ip> <host> <name> "<text of the claim's job>" [claim]`.
      When `ci-asan` is settled, the rehearsal is done; only CodeQL's analysis is first tried on GitHub.
   4. `LLMS.yaml` was compared whole with the tree for 0.98.0 (`project.checked_against`) and has the coordinator's
      corrections of 2026-12-10 (`8dfd77f9`), who clears it without another reading; it passes the format's checker
      (`build/llms-venv`, `checker/check.py` in the format's repository). At the tag: compare only what changed since, and
      look again for the linked projects' own files (none published on 2026-12-10), for `manifest` and Dannan's interface
      name in `provided_by`. **amd64** is not claimed: `architectures`, the environment and the package route gain it when
      an amd64 package of 0.98.0 has been built and passes. The tag does not wait for it (the coordinator, 2026-12-10).
      `main` has held the 0.97.2 version of the file since 2026-12-11 (`55f3f673`, one commit, `[skip ci]` because
      main's CI still fails on its old formatting), merged into the release branch, which keeps the 0.98.0 text.
   5. **The history rewrite** (the maintainer, relayed: "Rewrite all three"), after the gate, before the tag: live host
      names, public addresses, build node names and the names of repositories that are not public, out of `TODO/`
      files and messages. **Prepared and tried on a throwaway copy; nothing real is rewritten.** In `build/rewrite/`
      (local): `clone-2` (bare, branches and tags only; made again from the final tips first), `key.tsv` (the rules),
      `rewrite.py <copy>`, `verify.py <clone> <copy>`. Trial repeated 2026-12-10 with
      the final rules, after the branch clean-up: 1289 commits, 1143 changed, 0 failures: trees equal
      outside `TODO/`, identities, dates, parents and `TODO/` file lists equal, every ref on its matching commit, no
      rule's text left. 125 tags move, 0.24.0 to 0.97.2; with the host and address rules alone it was 60, from
      0.47.0 (the private project names and the laptop's host name entered earlier). Release pages on moved tags:
      0.71.0, 0.97.0, 0.97.1, 0.97.2. All 13 branches on the forge move, 7 of
      them on origin; 183 tags on each, no pull request refs. Left as they are, to be told
      to the maintainer: author e-mail addresses; six old README versions linking a repository that is not public;
      an old id in past versions of `docs/ath-map.md`. In new plan text use `key.tsv`'s neutral names.
      **Approved by the maintainer here, 2026-12-10, once the gate passes: the full rewrite, 125 tags, force pushed
      to GitHub and the forge.** Nothing more to ask, unless the final trial's refs differ from the ones above. Order:
      fresh `clone-2` from the final tips, trial, verify, a local bundle of the old history (never pushed), both
      workflows switched off (`gh workflow disable`), the push, every ref compared on both servers, workflows on
      again, then the four release pages checked on their moved tags.
   6. `LLMS.yaml` as in 4, committed; the release report says so. Then, with item 8 passed, tag 0.98.0, push to origin and the forge, the release page (notes only), stage the arm64 debs and send the
      coordinator their sha256s.
   7. **Deployment is held: Dagda's collector fault** (the coordinator, 2026-12-11; order:
      `build/dagda-collector-order.md` in its tree). Dagda 0.8.1 and later can release another space's claims where a
      register space shares its author, on a store 0.5.0 wrote; the fix is Dagda 0.8.5. Answered from the code, the
      records and the files of live-b and live-c, not by a test: Macha is not exposed. It opens Dagda with `heads = false`,
      so no register or other Dagda space exists, and 0.8.2's union of providers is then Macha's provider alone. Macha
      registers one always, and `collect_garbage` is true. The stores were migrated or made under Dagda 0.3.2
      (live-a, live-b) and 0.3.3 or 0.4.0 (live-c), and written by 0.5.0 since 2026-12-02. Until the coordinator says so:
      no upgrade of Macha or its Dagda on the live nodes, and no restart for this. Once 0.98.0 is on apt, an `apt upgrade`
      by hand there would take it: no hold is set. The coordinator's answer
      (2026-12-11): stage the debs and send their sha256s, and it holds their publication. Dagda has confirmed this reading (0.5.0, 0.8.2, 0.8.4, 0.8.5); and its reading of 0.5.0 to 0.8.2 is in (item 9). `collect_garbage` stays on. The install on the nodes is the maintainer's decision.
      To turn collection off, should it ever be needed: on one node at a time, `collect_garbage: false` in
      `/etc/macha/config.yaml` (keep a copy), then restart `macha`. **A `SIGHUP` reload does not change it**:
      `NodeRuntime::reconfigure_local` copies only backends, cache, hydration and read-ahead, yet the reload logs success
      (to look at after 0.98.0: apply `maintenance.*` on reload, or refuse the change by name, and document it).
   8. **The upgrade test, before the tag.** Passed on Dagda 0.8.2 on 2026-12-11, its sixth run (COMPLETED.md).
      `tools/upgrade-test.py` is committed on `feature/stack-0.14` (`bff727ed`) with its section in `docs/packaging.md` and
      its line in `LLMS.yaml`. **The run that counts is on Dagda 0.8.5** (item 9), once. `--new-libs` takes debs that apt
      does not have yet. Run a copy in a directory named for its commit. Still to learn from that run:
      - whether dannan-tools 0.14.1 reads custody made by 0.12.4: the sixth run asked while macha ran, so its "does NOT
        read it" is wrong (corrected in the result file); the script now stops the node first;
      - writes on a peer while a node is being put back, and new files on the node as soon as it serves;
      - *standing conflicts* (the coordinator, 2026-12-11; a live node may already hold one made by 0.97.2). **Written at
        `7be197e8` (scripts) and `306d27c4` (install document); the upgrade test has not run with it yet:** (1) after each stage list them at every node (`GET /api/v1/manage/metadata/conflicts`, signed in as
        root); any but the planted ones fails the run. (2) In the upgrade test, before the first upgrade, make two on files
        no other step touches: nodes 2 and 3 write a file with node 1 stopped, then node 1 alone writes it with them
        stopped, then all start. The record (id, installed, left, right) and the file served must be the same on 0.98.0 and
        after the way back. One is resolved to its other side on 0.98.0, one on 0.97.2 at the end, and the file then read:
        that shows neither version was lost. Say which version wins (by `docs/metadata.md`, the later modification time).
        (3) `docs/packaging.md`, "Upgrading a node": a read-only way to list them, before the first node is stopped.
        It says: if any is listed, stop and ask; a new one after a node's upgrade always stops the next node. **Once the run
        on 0.8.5 has carried both through,** and only then, write instead that a conflict already standing is no reason to
        stop and need not be settled first (the coordinator, 2026-12-11).
        (4) Done. Two lines to the coordinator: what a person sees and how it is cleared. Already in `docs/management.md`,
        "Metadata conflicts", and `docs/metadata.md`; so 0.98.0's notes need nothing more.
      - the warnings and errors of each node by stage, with `metadata author chain cannot be continued` apart (the
        coordinator's condition, 2026-12-11): both scripts print them and keep every node's log in the current directory,
        pass or fail (`94b9a2e7`). A count that differs between stages is explained in the result sent to it.
      A failed rollback does not stop 0.98.0 by itself: the CHANGELOG then says so plainly, and the maintainer decides.
   9. **0.98.0 goes out on Dagda 0.8.5; the tag waits until it is staged** (the coordinator, 2026-12-11). On 0.8.2 the
      owed-copies journal only grows once it holds 512 frames and nothing is owed, with a warning each time; nothing is
      lost, but the nodes should change Dagda once. Fuzz finishes on 0.8.2. On the coordinator's word: read 0.8.3 to
      0.8.5's release notes, repin, then once each the release suite, the upgrade test (both directions) and package;
      sanitizers and fuzz again only if the repin changes Macha's own code. Then the rewrite, the tag, the staging.
      - 0.8.5 also fixes a repair stall in 0.5.0 to 0.8.4 (the coordinator, 2026-12-11): the only holder of a full extent
        with two owners to serve needs credit for both, and below 1.6 MiB/s measured it never saves enough, so the rest of
        that node's repair waits. Nothing is lost. Dagda's correction (read, not run): the stall
        outlasts the copies arriving by another route, since repair's list is not refreshed, and the log says nothing;
        whether a new commit clears it is being run there. Our nodes set no cap (`max_bandwidth: 0B`, from the configuration copies
        of November); the speed they measure has not been looked at. Nothing to do on them.
      - Dagda's reading of 0.5.0 to 0.8.2, from the diffs, not tested: the store opens unchanged and only
        `ledger/owed-copies.bin` is new; nothing is released or pruned that 0.5.0 would keep; 0.5.0 can open it again
        and ignores the debts. Mixed versions in one cluster are not covered: the upgrade test shows that.
      - Opening is newly refused for a journal frame that decrypts but cannot be read (0.5.0 cut the journal there
        silently), and for settings past a limit. Read on live-b and live-c 2026-12-11: packing threshold 1M for DATA
        and metadata (limit 128M), extent 4M (128M); Macha never sets the claim batch, whose default is the limit. live-a
        is not read and stays so: both its values are unconfirmed (REFERENCE.md gives a 4M extent), and the coordinator
        puts it to the maintainer as a check before that node is upgraded. The limits were read at Dagda `21b07b62`, not
        a release: read them again at the 0.8.5 tag when repinning. **The claims journal**
        (2026-12-11, from the code and the service logs, not tested): 0.5.0 logs `retention journal recovered` at WARN when a
        frame fails to decrypt or decode and cuts there; a frame of impossible length, or past the file's end, it cuts
        with no line. live-b: no such line since 2026-11-14, its latest start (2026-12-08) included. live-c: its log
        begins after its latest start, so unknown, and stays so (no restart for it). live-a not read. Dagda has the
        silent cut to answer for 0.5.0 and 0.8.5. Run nothing on the live stores. Macha refuses an extent past 64M
        itself, but does not check the packing threshold, so there Dagda's refusal is what an operator sees.
   10. **The install steps** (for `docs/packaging.md`, written in
      `../macha-stack`, `bff727ed`; not tried on a node). Before the upgrade, with the
      service stopped: copy the whole state directory, `retention/` included; say how much space it needs, and prove the copy
      by comparing sizes and sha256s. If 0.98.0 refuses the store: stop the service, keep the directory and the journal,
      **never start 0.97.2 on it** (0.5.0 would cut the journal, and its collector may then delete what those claims
      kept), and tell the coordinator; the way back is the copy. No step or script may revert by itself: none does
      today (the package's scripts, the docs and this plan were read). An ordinary way back after a good upgrade is
      expected to lose nothing (Dagda, by reading); the upgrade test shows it.
      **Key custody is never rewritten** (read in the code): `<state_path>/identity/custody` has one writer,
      `KeyCustody::make` (Dannan 0.14.1, `key_custody.cpp:158`), which refuses when the file exists; a node only opens it
      (`node.cpp:623`), and no Macha setting reaches a create.
   11. **What is staged is what was tested:** the upgrade test installs the very file that is staged, the same
      sha256, built in the clean container. Before staging, every dependency must resolve on plain Debian trixie plus our
      apt, for arm64 and for amd64.
1. **Paused: P0, post-quantum cryptography** (`2026-12-06-pqc.md`, step 4's "Resume here" is the live list). HAProxy
   groups are deployed; the hybrid-only trial on live-a is done and relaxed again. Next: repin to Dannan 0.15.0 when tagged, then replace
   `src/crypto.*` with Dannan's adapters and `ClusterKey`.
2. **Paused, for the minor after 0.98.0:** `fix/fsync-metadata` (found-issue 29, `775cf661`, worktree
   `../macha-fsync`, green on build-5); issue 28's merge test on `test/crossed-moves` (`cad87b7f`, `../macha-crossed`);
   the config reader on `feature/stack-config` (its uncommitted 0.6.1 repin edits are superseded by 0.98.0's and
   are held untouched); `ci/stack-packages` is taken up by item 0.3.
3. **CORS** (the maintainer, 2026-12-11: "Every API needs to do CORS"), after 0.98.0: Macha answers it itself today
   (`src/http/http.cpp`, any origin, preflight included). Take Dannan's, in its HTTP core from 0.16.0, and drop ours with
   that repin; write nothing new here. Each API is to require its own scope in the token: plan it with the same work.

**apt serves the amd64 packages of Dagda 0.8.2, Dannan 0.14.1 and dannan-libtorrent 2.0.11-1** (checked 2026-12-11 00:40Z),
so nothing outside Macha holds its amd64 run. **Dagda 0.8.4 is there too, amd64 only, by accident: never use it.** `deb.yml`
cannot pick it, as `debian/control` caps Dagda in every tag (0.98.0 below 0.8.3, 0.97.x below 0.5.1); the repin to 0.8.5
must make the lower bound 0.8.5. A job that installs `libdagda-dev` by hand names the version. dannan-libtorrent's published `LLMS.yaml` still says arm64 only: add amd64
in three places (requirements, both packages) once the maintainer approves another push to its `develop`.

**amd64 packages** (the maintainer, 2026-12-10: every package, every version, on GitHub's runners). Macha's are 0.97.0,
0.97.1 and 0.97.2 (Debian's libtorrent, so nothing is needed first), then 0.98.0 (needs amd64 of Dagda 0.8.2 and
dannan-libtorrent 2.0.11-1). `.github/workflows/deb.yml` is written (`e1790057`), not run; GitHub offers it once it is
on `main`. After the rewrite and the tag: one version at a time, the artifact by `gh run download`, `*_amd64.deb` only
to the apt repository's incoming directory, sha256s to the coordinator. dannan-libtorrent's amd64 build is Macha's too,
and its repository is public on GitHub since 2026-12-10 (the maintainer's answer here: clean commit, then publish).
Its files and history were checked first and four private names folded out; the old commit is in
`build/dannan-libtorrent-before-publish.bundle`, never to be pushed. Its CI builds both architectures' packages on develop and main. 2.0.11-1 amd64 is built and staged for apt
(COMPLETED.md); publishing it is the maintainer's. A tag there needs an `LLMS.yaml` first, and the maintainer's word.

**Who waits on what:**
- Dannan 0.15.0's partition counts votes (its `docs/guide/membership.md`, "Votes", "Partitions"): `membership::Partition`
  gains `reading`, `voting`, `departed`, `draining`; `majority` stays. A peer that stops on purpose reads whole, not minority,
  so a test that expects a minority after a stop changes. `stop()` may wait `NodeConfig::leave_notice` (1 s). `silent_vote_timeout`
  stays off. The stored roster becomes DNNAGR02 and reads DNNAGR01: an upgrade and rollback question for that repin.
- Later, Dannan 0.15.0 (`b4f9240`): `steady_time_source()` and `system_wall_clock()` go, clocks come through
  constructors; `237b3f2`: a cleanly stopped peer reads as whole. Ath's cutover notes: the Macha row of
  the coordinator's `TODO/ACTIVE.md`, to read in full then.
- dannan-tools is 0.14.1 on all three live nodes beside libdannan0.12 0.12.4: prove it reads 0.12.4's custody files
  before any hand-run command there.
- Nobody yet: whose `gfx/macha_logo.png` is (the coordinator asks the maintainer). The five uncommitted files in the
  main worktree are Macha's superseded 0.6.1 repin; left in place, never in the release.
- The maintainer: which device on site-a's LAN retries with TLS 1.2 and older (he will find it; the hybrid-only
  trial is over, all three nodes accept X25519 with a WARN).
- Dannan and Dagda: sanitized -dev packages (arm64), `libdannan-{asan,tsan}-dev` and `libsha1dc-dev` in Dannan 0.16.0
  (not 0.15.x), and `libdagda-{asan,tsan}-dev` under `/opt/dagda/` with Dagda's first release on Dannan 0.16.0
  (Dagda, 2026-12-07); no backports. The
  source-built sanitizer step stays until Dannan says they have landed.
- Dagda: the shape of moving Macha's owner collector pass into Dagda's own maintenance (the rule below); nothing
  changes in Macha until it comes.
- Dannan: the 0.15.0 tag, adapters and `ClusterKey`; the D1 range design note (If-Range does not matter to Macha,
  whose media are immutable).
- Dagda 0.9.0 (after Dannan 0.15.0's tag): `migrated_id`, `register_migration_consumer` and
  `migration_done(name)`, Macha on the consumer list (confirmed 2026-12-07); the v20 cut is Dagda 0.10.0. Ath: the hooks in its step 3c. Lugh: P13, SSO for Macha, not started (no Macha work
  until Lugh plans it).
- Owed by Macha: the stutter repro and heap check (now on 0.97.2); a seek in V S01E05 on a live node to confirm
  found-issue 0; the 0.98.0 GitHub release page at its tag (0.97.1 and 0.97.2's made 2026-12-08).

## Open items

- **Found 2026-12-11, by reading, not reproduced: a rename reaches other nodes before the file's contents.** The mount
  publishes names and contents through separate queues: contents wait for the renames before them
  (`required_namespace_sequence`, `src/fuse/fuse_frontend.cpp`), a rename does not wait for contents. Writing a
  temporary file and renaming it over an old one, as rsync does, therefore commits an empty file at the final name
  first; another node reads it empty until the contents' commit. The website's session saw 1 to 6 s of it on live-b and
  live-c after writing through live-a. Same code in 0.97.2 and 0.98.0. `fsync` before the rename avoids it (it waits for
  the contents' commit); one copy with
  `rsync --fsync --checksum` (two files, about 150 KB, 2026-12-11) read whole on all three nodes from the first round,
  where the same copy without it had shown empty files for about 6 s; one sample, and that session goes on reporting. Not in 0.98.0 (repin only):
  the maintainer was told 2026-12-11. For the next minor, the failing test first: a file replaced by a temporary one and
  a rename on one node, read in a loop on another, shows the old contents or the new, never empty or short. The cure is
  in Macha, in what the rename makes visible to other nodes, not in telling writers to fsync. Beside found-issue 29.
- **Found 2026-12-11 and reproduced on the upgrade test's 0.97.2 nodes: the collector stops after 64 objects on a quiet
  cluster.** A DATA sweep takes 64 objects; `Maintenance`'s loop sets the next GC time only when the sweep is complete,
  and gives a pass that was due and is not complete no deadline (`src/service/maintenance.cpp`, after `data_step` and at
  the deadline for `gc_quiescent_until`), so it sleeps until some other event. All three nodes stopped at 01:22:20Z with
  `complete=0` and swept nothing for six minutes at `no_progress_backoff_ms` 5000; one file written and removed made each
  sweep 64 more within 3 s, and stop again. The file is the same in 0.97.2 and 0.98.0. Nothing is lost: deleted media's
  space comes back late, 64 objects an event; how late on the live nodes is not measured. Not in 0.98.0 unless the
  maintainer says so: both were told 2026-12-11. For the
  next release, beside the rename defect (the coordinator agrees): the failing test first (more than 64 objects, no other
  event, an injected clock), then the cure in `maintenance.cpp`, where an incomplete sweep sets the time of the next one
  itself; not a larger limit, and not a periodic event. The upgrade test wakes the collector, so its pass does not
  show that the collector finishes by itself: say so wherever its result is reported (the fifth run's log does not).
  Named in 0.98.0's known limits: no bound on how long the space stays used. Reproduced on 0.97.2 only;
  for 0.98.0 it is by reading, `maintenance.cpp` being the same file.
- **The author-change fix is in 0.98.0**: squashed onto `feature/stack-0.14` at `89d7203e` (2026-12-11, both servers).
  **Owed, once each, a claim per step, on Dagda 0.8.2, after the starting-node fix is in (not before):** `gate.sh tidy` (any Pi), `gate.sh lint`, `gate.sh asan`
  (build-2, which holds `deps-asan`), `gate.sh tsan` (build-1, `deps-tsan`). `macha.bundle` and `gate.sh` are
  on build-1, build-2 and build-3. Not fuzz (no target reads a changed file), not coverage. Then delete `fix/author-change` and
  `test/author-rotation` from both servers and the worktree `../macha-author`.
- **A starting node taken for an old one** (found-issues 25): **goes into 0.98.0** (the maintainer, 2026-12-11, relayed).
  - Cause: a node is an active member before `NodeServices` binds its ingest routes, and `MessageRoutes::dispatch`
    (`src/cluster/message_routes.hpp`) answers an unbound type 501, which `submit_ingest` (`cluster_jobs.cpp:482`) turns
    into 409 `node_not_ingest_capable`.
  - Fix: until the node has started, an unbound type is answered `503 node_starting`; after it, 501 as now. "Started" is after
    `services->start()` (`service.cpp:585`). The plugins start on threads of their own, so a torrent type may still be
    501 for a moment after it: a peer then lists no torrents for the node until its next poll, as before. A failed start ends the
    process and systemd starts it again, so it goes on answering `node_starting`.
  - Design (2026-12-11): `MessageRoutes` gets `starting()`, called in `Service::start` before the node listens, and
    `started()`; without them an unbound type is 501, as stand-ins and tests expect. `submit_ingest` gets an outcome
    `starting`, and the API answers HTTP `503 node_unreachable` with the new reason `node_starting` and `Retry-After`.
    Not a new code: core 0.24.0 (`endpointFailure.ts:264`) charges a 503 to the node that answered, unless its code is
    `node_unreachable`, and would put a healthy node on cooldown. The web client already words that code as "try again".
  - Read: the job action, the torrent action and the torrent intent already turn any error reply into `503
    node_unreachable`; the torrent job list took the 501 as "no torrent plugin" until its next poll, and with the 503
    keeps what it last knew. No other caller in `src/` looks at the refusal's code.
  - Tests: node 1 held in recovery by the stage hook, submit through node 2 gives 503, then 202 once it has started; a
    peer that really cannot ingest (`tests/stand_in_peer.hpp`) keeps the 409.
  - Callers to check: macha-core, the command line, peers that forward an ingest, the torrent coordinator and the job list.
    They must try again on 503, within a bound. Tell the coordinator if a published client treats 503 worse than 409.
  - No stored format may change; if one must, stop and tell the coordinator.
- **Dannan 0.14.2** mends `http::Server`. Macha does not use it: its own server is `src/http/http.cpp`, and no file includes
  a Dannan HTTP header. So 0.98.0 stays on 0.14.1. But the package admits any 0.14 from 0.14.1, so a node that
  installs from apt gets the 0.14.2 library. Accepted by the coordinator (2026-12-11), **to do with the 0.8.5 run**:
  - the upgrade and rollback test installs everything but Macha's own package from the live apt index (not `--new-libs`),
    and logs `libdannan0.14` and `libdagda` on each node at each stage; its result says which library 0.97.2 ran with
    after the rollback. **The log is written (2026-12-11, uncommitted):** `Node.libraries` names the packages of the
    files the running process has mapped, at each change of release and each stage's end; tried on build-5 against a
    process with both loaded;
  - the release suite runs once more against the 0.14.2 library with the binary built on 0.14.1, if no rebuild is needed
    (`LD_LIBRARY_PATH` over the unpacked deb); the sanitizers stay on 0.14.1;
  - install document: no pin; if apt has a Dannan newer than 0.14.2 on the day, stop and ask; and **before the first node
    is stopped** check the free space of each state disk and that its log has no "no space left"; if it has, stop and ask
    (Dagda from 0.5.0 can lose a claim recorded after a full state disk, at the next restart). Do not look at the live
    nodes for it now. **Written in `docs/packaging.md` (uncommitted).**
- Dagda 0.8.5 is later than planned: that mend goes in first and its gate starts again (the coordinator, 2026-12-11).
- **To confirm in the upgrade run on 0.8.5:** no node takes a new author at its first open. Dagda 0.8.5 gives one, once,
  to a tree space written under the node's id; heads are off here, so none is expected.
- Small, after 0.98.0: a build tree configured before the repin keeps `LibtorrentRasterbar_DIR` at Debian's libtorrent,
  and the torrent cases then crash (signal 11, Boost 1.83 beside 1.92). `CMakeLists.txt` could refuse a system path from
  the cache. Until then: `cmake -U LibtorrentRasterbar_DIR -U CMAKE_PREFIX_PATH <tree>`. Done on build-2's
  `macha-repin/build-0.98`; **build-1's has the same stale path.**
- Both build-1's and build-2's `macha-repin` sources are the fix branches' (`test/author-rotation`, `fix/author-change`):
  sync `feature/stack-0.14` there before any release use.
- Done at `1ec7d6c5` on `feature/stack-0.14`, **not run yet** (they run with the 0.8.5 gate): the install document asks for
  no writes on any node until every node is upgraded and the nodes agree on one head, and says how that is read (same
  `generation`, `head_holders` = `head_holders_present` = the number of nodes, `heads_set_aside` 0, twice); both container
  tests count `fuse_writes_retired_unlinked` and fail on it (the wake file is synced before it is removed); the
  refused-store test has the case `second` (first node upgraded, second refused). The live cluster's own writers to pause:
  torrents, ingest, and the website session's apt upload through the mount.
- **First in the release after 0.98.0, ahead of the collector stall (the coordinator, 2026-12-11): a node started from a
  copy of its state can lose acknowledged changes in silence.** By reading, not reproduced; 0.97.2 and 0.98.0 alike
  (`metadata.cpp` is the same file in both). It does not hold 0.98.0, whose known limits name it.
  - *Author numbers.* `reserve_mutation_dot` (`src/metadata/metadata.cpp:2207`) takes a new author only for the marker or
    a head that lacks an accepted mutation; in a copy both are equally old. Nothing holds a write back:
    `mutate_delta` asks no peer (`metadata_manager.cpp:1653`), except in recovery or at generation 1 or below.
  - *What the merge drops* (`metadata_merge.cpp:178-189`): an entry on one side whose numbers the other's clock covers
    counts as removed. So new files and directories of the restored node go, and so do those its earlier self wrote
    under the reused numbers, which are safe on the peers. An edit loses to the other side's (`:146-155`), no conflict
    recorded. Neither path logs.
  - *FUSE batch numbers*: a second counter a new author does not cure. The origin comes from the node, and the next number is
    worked out only at start (`fuse_frontend.cpp:5116`), from this node's own head alone: `wait_for_initial_namespace`
    (`:4807`) returns the first valid local record and asks no peer (read again 2026-12-11, Dagda's question). Once the
    peers' head arrives, anything at or below its clock is taken as already published (`:3347`) and never applied,
    **a single operation too**, as `identity_batch` starts true for every batch (the comments at `:3339` and `:3360` say
    otherwise). Waiting for peers at start is no cure: an absent node may never return. Raising the number when a later
    view shows a higher clock must also renumber what is journalled and unpublished, or such a node takes a new origin.
    Dagda's draft for 0.8.6 (2026-12-11, not accepted, **do not build on it**): the node's state directory carries a
    "restored" mark, kept until the host clears it by id; "no peer compared yet" and "cannot tell" are answers of their own.
    A disk or VM snapshot shows only when a peer's head arrives, so the design must take a late "restored". It does not
    see a journal or spool kept outside `state_path` (`fuse.operation_journal_path`, `fuse.spool_path`): neither one
    restored alone, nor a newer one left beside restored metadata. Both are ours to handle.
  - *User records* count versions (`auth/users.cpp:432`): an edit made before the sync loses to a higher version (`:110`).
  - *Not affected*: file ids are random 128-bit (`metadata.cpp:130`); FUSE inode numbers stay on the node and are not in
    the metadata. Not checked: an old copy's unfinished FUSE operations being replayed, and the retention ledgers.
  - *Already half known*: `docs/operations.md` told operators to delete `metadata/author.meta` after a restore. That has the
    marker's effect and misses the FUSE numbers. The section is rewritten as "Starting a node from a copy
    of its store", linked from `docs/packaging.md` and the changelog: never while other nodes are alive.
  - *Refilling an empty node*: `rpc_cluster/test_replacement_node_recovers_namespace_and_replication` shows one
    directory and one file, two nodes, two copies. Nothing shows accounts, catalogue or artwork, so it is not recommended
    yet as a complete restore. Wanted: a test that does.
  - *A refused store, to check after the upgrade run and before the install, not before the tag* (the coordinator,
    2026-12-11; one core). Without it a refusal in the live install leaves a node with no tested way on. If it passes,
    the document may allow 0.97.2 on a refused store in exactly this case: stopped for the upgrade, refused, nothing else
    ran on the store. Until then 0.97.2 is never started on a refused store. If it fails, tell the coordinator before the
    maintainer is asked about the install. A pass before the tag goes in 0.98.0; otherwise the document ships strict.
    **Step 1 done, by reading** (Macha `afe8a930`, Dagda 0.8.4; nothing run; read again on 0.8.5, which adds a refusal
    for a read error in any of the three journals: say where it falls in this order). **A refusal does not leave every
    file unchanged.** Macha opens accounts, sessions and rates, joins the cluster and starts the accounts' gossip
    (`service.cpp:605`) before it opens the store on another thread (`service.cpp:554`). On a refusal it logs `server
    service initialization failed` and **goes on running**, still taking account changes, until it is stopped by hand
    (said in `docs/packaging.md`). Dagda (`node.cpp:227`) refuses (a) early, for locks, a v18 backend or
    the state layout, before any object is touched; (b) late, for a packing limit, the claims journal or an unmarked
    claims ledger, with CONTROL and the cache open and DATA recovering on its own thread: these may cut an incomplete
    pack tail, remove leftover temporary files, rewrite accounting or write a missing marker. The refused journal is
    closed unchanged (`sealed_journal.cpp:156`); the frames before the bad one are in memory, and whether any reaches the
    disk is not read. (c) Macha's own metadata comes after. Macha's own code for all this is the same in 0.97.2.
    **Step 2, the test, to the coordinator's terms:** one node refuses, both peers on 0.97.2 (what the install has);
    peers on 0.98.0 are named as not tested.
    1. Keep the store as it was before the refused start. Claims journal, claims tries and every stored object the same
       by id and by content, read back, not counted. Where a pack tail was cut, show the bytes held no complete record.
       Every other changed file named, and one 0.97.2 also writes at a start.
    2. Two refusals at least: one early, and the claims journal. For the journal, stop the node only after DATA's
       recovery has ended; and once more with kill -9 during it.
    3. Dannan's state (custody, roster, keys, clock), which 0.14.1 has written by then: 0.97.2 starts, its peers accept
       it under its own identity and count it in votes. Custody is tried in both directions.
    4. An account changed on the refused node is at the peers before it is stopped, or the document says it can be lost.
    5. Then 0.97.2 starts while the peers take writes, and nothing is lost.
    **How it is built:** `tools/refusal-test.py` on `feature/stack-0.14`, with its section in `docs/packaging.md`.
    **Passed whole on Dagda 0.8.2, 2026-12-11** (`7be197e8`, all three cases, 0 conflicts after each; COMPLETED.md).
    Not tested: peers already on 0.98.0. 0.12.4's dannan-tools reads custody made by 0.14.1 (shown); the other
    direction is the upgrade run's on 0.8.5.
    - **A refusal on the second node**, for that run (the coordinator, 2026-12-11): written at `1ec7d6c5`, not run. n1 is
      upgraded for good, then case `second` is the journal case on n2 with peers n1 (0.98.0) and n3 (0.97.2). The third
      node adds nothing: in every case n3 is stopped for the `pair` rounds, so n2 on 0.97.2 runs and takes writes with
      0.98.0 as its only peer, which is all a refusal on n3 would be.
    - **Run once more on Dagda 0.8.5, beside the upgrade run, with a new case: a read error in a journal** (agreed by the
      coordinator, 2026-12-11). Its notes are read
      (`build/wt-085/CHANGELOG.md` in Dagda's tree, `a6081514`): the open is refused, naming the path, the offset and the
      system's error, the file is unchanged, and the next open finds everything. **Committed at `9482dcee`, not run yet:** case `unread` of `tools/refusal-test.py`, stage 5. One start
      is made with a library loaded before the C library that fails `pread` on the claims journal from its middle on (the
      library itself tried on build-5: it fails those reads and no other file's). It fails on 0.8.2 by design, which cuts.
      The install document stays strict
      until this run has passed (the coordinator, 2026-12-11): 0.97.2 is never started on a refused store, and a refused
      node is stopped by hand at once.

    It stands on
    `upgrade-test.py`'s `Node`, `Files` and cluster (load it with `importlib`, the name has a hyphen).
    - *Compare the store:* `dagda-tools` (apt) on the refusing node, beside 0.97.2's libraries. `dagda-migrate --state
      /data/state --node-state /data/state --cluster-key /data/cluster.key --credential macha-custody --credentials-dir
      /data/credentials --backend /data/data --control /data/control --cache /data/cache --write-manifest FILE` with the
      node stopped, before and after; then `--compare-before A --compare-after B --expect-before 19 --expect-after 19`. It
      opens every object and checks it against its id, and names each lost object, claim and torn tail. Sizes and
      sha256s of every other file beside it.
    - *Early refusal:* change `/data/state/storage-layout` (text, `dagda-state-layout-v19 <hex>`), put it back after.
    - *Journal refusal:* a small C++ helper built on the node against `libdagda-dev` (CMake package `dagda`):
      `KeyCustody::open`, `StorageKey::derive_node_local(custody)`, `SealedJournal(<state>/retention/claims.log, key,
      retention_format::journal_aad, ...)`, and `append` of one frame with an unknown operation. Remove it after by cutting
      the file to its old length, so what is judged is what the refused start did, not the planted frame.
    - *DATA's recovery has ended* when the log says `node data storage ready`; it is joined, so it comes after a refusal
      too. For kill -9 during it, kill before that line and fail if it was never caught. For a cut pack tail, add part
      of a record to the newest `/data/data/packs/*.pack` first.
    - *Accounts:* root's password is a line in the founding node's `/data/state/initial-root-password` (never print it);
      `POST /api/v1/session` with `{credentials:{username,password}}` gives `token`; `POST /api/v1/users`
      `{username,password,roles}`; make one on the refused node, see it on the peers before the stop, and one on a peer.
    - *Identity and votes:* `/data/state/node-id` unchanged; the peers' `/api/v1/status` shows that id online; then, with
      one peer stopped, `metadata_write_copies: 2` needs the returned node: files written then must be right on both.
    **No way to learn of a refusal before the upgrade** (by reading, Dagda 0.8.4). `dagda-migrate --write-manifest` (package
    `dagda-tools`) opens a stopped node's store read-only, but copies each claims frame without decoding it
    (`manifest.cpp:1291`), and the refusal is for a frame that opens and cannot be decoded; it also reads the whole disk.
    `--dry-run` may leave lock files. The coordinator has asked Dagda for one, after
    0.8.5's tag; build none here. The tag does not wait for it, and the install need not if step 2 passes (its decision).
  - *The upgrade test now writes on a peer while a node is being put back*, and new files on the node as soon as it serves
    (`go_back`). It passes on stand-ins (`build/gate-098/standin/go_back.py`), and fails there when one write is lost;
    the run on 0.8.5 is the first real one.
  - *The fix* (the coordinator's terms, 2026-12-11): **design to the coordinator before any code.** Red tests: the new
    file that vanishes, the peers' safe file that is deleted, the lost FUSE batch; each with and without the marker
    (`<state>/metadata/author-chain-broken`). A restored node finds out by itself that it is one before it takes any
    write. Every entry the merge drops as removed is traceable in the log. Cover unfinished FUSE operations and the
    retention ledgers.
  - *After 0.98.0: a node whose store is refused must not look alive in the cluster* (the coordinator, 2026-12-11). It
    stops, or says in its status and readiness that it has no store, before it joins.
  - **No live store is restored from a copy, and none emptied, without asking the coordinator first** (until Dagda 0.8.6
    an empty node is not refilled with everything).
- **A Dagda limit, for when Macha first opens a register space** (the coordinator, 2026-12-11, by reading): removed keys
  come back when an old node holds commits its peers never saw; Dagda plans the fix for 0.8.6.
- **0.98.0 is the repin only** (the maintainer, 2026-12-08): Dannan 0.14.1, Dagda 0.8.2, the stack's libtorrent and
  the fixes they need. `feature/segment-clock` (`add94cb1`), `feature/remux-unavailable` (`a392fca8`),
  `feature/session-renewal` (`3c94d564`) and `feature/stack-config` wait, paused, for a later minor and its client
  notice.
- **Exact-start remux, timeline shift** (the maintainer: "Try a timeline shift first"): an `elst` in the init with
  `media_time` = `seek_offset_ms`, behind a per-session switch. The probe (`build/exact-start/elst_probe.py`) showed
  ffmpeg starting at the request. Waits on Tizen playing the probe on the Samsung; the probe server has stopped, so
  serve it again on Tizen's word. Build into Macha only on a pass.
- **Later, in order:** skip segments phase 2 (`feature/skip-segments-fingerprints` `6b5084fe`, ships after a run
  on a node); the classifier and matcher (`BACKLOG.md`, "Import"); the catalogue error envelope
  (`../macha-envelope`, uncommitted, ships after web, Android TV and phone are told); Dannan and Dagda versions in
  Status (an API change, announced first); Dagda's caught-up signal (read `peers_compared`); GoogleTest on its own
  branch; the stack audits and deferred API intents (on his word); found-issues in order (22 waits: "revisit
  later"; 26 left to Ath).
- **Owed:** the 0.97.0 notice to the web and phone clients (`CLIENT-CONTRACTS.md`); where the Dagda 0.3.3 debs go;
  unchecked carry-overs: the media-kind import hint, truncated pack records, `*.pre-migration.*` archives, the
  replica journal reader with no writer, the metadata `journal.log` reader with no writer (legacy to drop).
- **Dependency updates** (the maintainer via the coordinator, 2026-12-23: "At a low priority, update common packages and
  dependencies to their latest versions"): Macha's own third-party dependencies and GitHub Actions versions, audit
  before and after, on a branch with the usual gate; not Dannan, Dagda or the hosts' OS packages; report to the
  coordinator; a reachable fixed CVE goes to the coordinator at once. After the 0.97.3 deploy.
- **Live inputs are plugins** (the maintainer, 2026-12-23; out of process; generic HTTP plugin first): plan in
  `2026-12-23-live-input-plugins.md`. Order: after the catalogue lists and artwork, before the rest of 0.98.0.
- **Live streams** (the maintainer, 2026-12-20: "Investigate the possibility of adding live sporting events and other
  realtime streams to macha"; investigated read-only, nothing started, behind the 0.98.0 stop). His choices, 2026-12-21:
  first sources IPTV/HLS URLs and own cameras (SRT/RTMP push); recording and pausing live in phase 1. Today every layer
  is VOD: `MediaInput` is seekable with a known size (`media_engine.hpp:110`), `hls_vod_playlist` is closed with
  ENDLIST (`media_segments.cpp:323`), one session per viewer. Reused: the libav pipeline, `MediaSegmentStore`
  (progressive publish, `wait_object`, spill, memory ledger), HTTP sessions and viewer-class pacing. Phase 1: a
  live-input port with HLS-pull and SRT/RTMP adapters (each with a fake); one shared channel session (ingest, rolling
  buffer, many viewers); a live playlist (sliding window, media sequence, PROGRAM-DATE-TIME, no ENDLIST; seek relative
  to the window); recording into the store as a growing object closed into a library item, pause = playlist over the
  recording (first check whether the store takes a growing object). Copy and remux only: the Pi 5 has no H.264
  encoder. Live ingest is real-time and cannot be paced: it needs its own reserved class (the I/O control-reserve gap
  matters here). Later: tuners and XMLTV guide with scheduled recordings; cross-site fan-out and failover (the
  outbound-only rule); LL-HLS. Sources only without DRM and lawfully received; Macha never circumvents DRM. API
  change: macha-client needs a live player and guide, announced to every client first.
- **Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
  corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Decisions that govern work

- **2026-12-25, the maintainer: a film's copied AAC and its last segment are mended in 0.98.0**, with no patch release and no
  deploy. Done in `8b779e23`. Reason: the playlist named a segment that was never made, at the end of some films.
- **2026-12-25, the maintainer, relayed by LDC: law 2's shares are on by default in 0.98.0.** Collection runs at the background
  share and no bandwidth fraction may be zero. Reason: background work always has a share. It is built after the live inputs.
- **2026-12-25, the maintainer: a live channel may be paused only by somebody with the recording role.** Reason: a pause keeps
  bytes on the nodes as a recording does.
- **2026-12-25, Macha: a live window asks the ledger with its own lock free, and counts the coming segment in the three
  targets it keeps.** Reason: the ledger may call another holder's shed callback while it answers; and a window of three
  targets without the new segment would end at four.
- **2026-12-24, Macha: a plugin's sandbox is a systemd unit, one instance a connection.** `macha-live.socket` with
  `Accept=yes`, not a plain child of Macha. Reason: a child has Macha's user, its credentials directory and
  `CAP_LINUX_IMMUTABLE`; the four live kernels are built without Landlock; and Macha needs no new privilege to connect.
  Each plugin has its own socket and unit from one template, so no name is sent and none is parsed. A small runner is the unit's
  main process, since systemd then ends the whole unit, a process that left its group included. The root is an empty
  directory (`RootDirectory`): with `TemporaryFileSystem=/` the probe still read the secret.
- **2026-12-24, Macha: the HTTP plugin reads XML and HTML with libxml2, linked to the plugin only.** Reason: it parses a guide in
  pieces, so a guide larger than the plugin's memory bound can be read, and it reads HTML for the page mappings. The node does
  not link it. No outside entity or document is fetched.
- **2026-12-24, Macha: a plugin gets its configuration in Macha's `hello`.** An object Macha hands on unread; a change restarts the
  plugin. Reason: the sandbox leaves it no file to read, and one way in is enough. It must fit one unwaiting write to the
  socket, so the API is to bound it (64 KiB proposed).
- **2026-12-24, Macha: the HTTP source's configuration is in sections (`channels`, `guide`, `streams`), each with its own
  headers.** Reason: a cookie for the list's server is never sent to the guide's or a stream's.
- **2026-12-24, Macha: the HTTP source keeps what it holds when a read fails, and says only what changed.** It retries after 60 s,
  doubling up to the interval, and keeps an ETag only after the document was read well. Reason: a short outage must not empty the
  channel list, and a bad document must be read again. The guide is read whole once a day, or its later days would stay missing.
- **2026-12-24, Macha: a live window has a fixed target duration and refuses a longer segment.** Reason: an HLS playlist's target
  may not change while it is served, so the ingest cuts within it, off a keyframe if the source leaves no choice.
- **2026-12-24, Macha: each connection to a source is a run, marked as a discontinuity, with an init segment of its own.** Reason:
  timestamps and codecs may change on a reconnect, and viewers stay on the same playlist.
- **2026-12-24, Macha: a live session never gives up its source while somebody watches; it ends 30 s after a viewer last asked for
  something.** Reconnects wait from 1 s up to 15 s. Only a refusal, or a stream that cannot be served, ends it at once. Reason:
  HLS viewers hold no connection, so their requests are the only sign of them, and asking a refusing source again changes nothing.
- **2026-12-24, Macha: no recording or schedule belongs to one node for good.** A lease another node can take over, as torrents
  have. Reason: the maintainer's order that no node or permanent role is special.
- **2026-12-24, Macha: a live window over its byte limit gets shorter, down to three targets, and never fails.** What has left the
  playlist goes first. Reason: the memory rule for caches; HLS allows no playlist under three targets.
- **2026-12-24, Macha: live plugins install in `/usr/lib/macha/live`, not in `plugins/`.** Reason: Macha loads what is in
  `plugins/` into itself, and these run only in their own units.
- **2026-12-24, Macha: a listed channel's id is its `tvg-id`, or else its name, never its address.** Reason: ids are shown by
  the API, and such addresses often hold a password. A repeated id gets `#2`, `#3` in the list's order.
- **2026-12-24, Macha: a failing plugin is never given up.** After its restart budget it rests for the policy's window
  (10 minutes) and is tried again. Reason: no event says that a plugin has mended, and one start in 10 minutes costs little.
- **2026-12-24, Macha: the live plugin protocol, version 1.** JSON lines: a plugin says `hello`, `channels`, `guide`, `graphics`,
  `stream`, `refused`; Macha says `hello`, `open`, `close`. Each list replaces the one before it, everything is bounded, and one bad
  line ends the plugin. The channel directory keeps a source's guides and graphics within a byte budget, since the message bounds alone
  would allow gigabytes. A stream is an http, https, srt, rtmp or rtmps address, never a file, and its headers cannot carry another.
  Reason: a plugin is a separate program and not trusted, and libav would open the node's own files if one named them. The byte
  pipe of the plan is left for a source that needs it.
- **2026-12-24, rolling upgrade to MCAT0024 and MCROOT19: written at once, no staged switch.** Read in the 0.97.3 source
  and Dagda's `contract/gates.cpp`, not run on a mixed cluster. A 0.97.3 node throws on either magic, so `install_head`
  fails and its last view goes on being served; every catalogue mutation installs the head first, so it cannot commit over
  that root; its inventory is incomplete, which shuts the tombstone, CONTROL and DATA gates, so it deletes nothing. File
  writes leave the root alone and go on. Upgraded, it reads the root. The CHANGELOG tells the operator.

- 2026-12-24, Macha, told to Dagda: Macha holds no register space, and one it ever opens takes Dagda 0.9.0's default,
  `keep_both`. Reason: an acknowledged write is never dropped unseen; the metadata's own merge is above Dagda.
- 2026-12-23: Macha has no Tir Admin plugin, so the maintainer's word that those plugins come first (relayed) moves nothing
  here. Reason: the server has no admin UI, and the console's contract leaves Macha out. One would be new scope, on the
  maintainer's direct word; the maintainer has been told.
- 2026-12-23, Macha: the articles setting lives in the catalogue's manifest; when two nodes change it at once the later
  change wins. Reason: a list and its articles never disagree, and a refused merge would hold up the items' merge too.
- 2026-12-23, with Core: a set's children go by number (`sort=number`); an artist's albums and an author's books by year.
  Reason: title order is wrong for episodes and tracks, and albums have no numbers.
- 2026-12-23, Macha: the order cache is `CatalogueOrders`, held by `NodeServices` beside `CatalogueManager`, not in it.
  Reason: the manager's constructor and its tests stay as they are, and the cache's tests need no store.
- 2026-12-24, Macha: search keeps no folded text. ASCII is folded as before and only other characters go through ICU, so a
  query costs what it did and nothing is added to memory; this replaces the plan of text folded once per view. Not
  measured on a large library whose text is mostly not ASCII.
- 2026-12-24, Macha: a query's own leading article is dropped only against the start of a title. Reason: within one, "a s"
  would find every title with an s in it. Equal matches go by title and then id, so pages of a search do not overlap.
- 2026-12-24, Macha: the articles route answers `set`, false while they are the built-in ones. Reason: an admin page must
  tell a default from a choice that equals it.
- 2026-12-24, Macha: a shard's items carry only what their own shard says: no `ancestors`, `references` or
  `effective_artwork` beside no availability and no artwork URL. Reason: a shard is cached for ever under its id, and those
  come from other shards, so they would go stale. The ids are there to join by. Narrower than what Core was told: tell it.
- 2026-12-24, Macha: `items?ids=` repeats the parameter (`ids=a&ids=b`), as `kind` does in search, takes no other parameter,
  answers in the order asked, and leaves out an id that is not there. Refusals: `bad_sort`, `bad_offset`, `bad_query` (two
  starting places, a text over 256 bytes, over 100 ids), `bad_cursor`, `stale_cursor`. Under `title_from` the default sort
  is `title`. Reason: an id is free text, so no separator is safe.
- 2026-12-24, Macha: at most 64 articles of at most 32 bytes, each one word; an empty list is a choice (nothing dropped),
  not a return to the built-in one. A new list is always dated after the one it replaces. Reason: a bounded reader, and a
  node whose clock is behind must not lose its change in a merge.
- 2026-12-24, Macha: the manifest's format changes only once an admin sets the articles. Reason: nodes are upgraded one
  at a time, and an older node cannot read a new manifest, so it would keep an old catalogue until its own upgrade.
- 2026-12-23, Macha: the articles' format change is not begun until the lists written so far compile and pass. Reason: it
  builds on them.
- 2026-12-23, the maintainer: Taliesin, a new shared media library, takes the MediaEngine port, the libav adapter, the
  bounds and the image resizer; Macha does not build the resizer. Reason: one implementation for Macha and Hearth.
- 2026-12-23, the maintainer: CodeQL #2 is fixed in code, not dismissed; the operator sets root's first password, only
  its hash is stored. Reason: no cleartext password at rest.
- 2026-12-23, with Core: catalogue list ties stay ascending (sort_title, id) under `-year` and `-added`.
- 2026-12-23, with the coordinator: tell each other before acting on a shared host.
- 2026-12-23, Macha: a `title_prefix` holding a digit is not one binary-search range, as the accepted design said. Digits
  collate as numbers, so 1, 10 and 100 are apart; the text before the first digit gives the range and the titles in it are
  compared as written. Reason: "1" must find "10 Lamps". The API as announced does not change.

- **0.97.3 is released as a patch** (the maintainer, 2026-12-22, question dialog: "Yes, release 0.97.3"): the boundary fix
  and the unit ordering, without waiting for 0.98.0. Released and deployed 2026-12-23.
- **Artwork at six widths with a resize engine** (the maintainer, 2026-12-22, direct): "Make it 6 sizes 160 - 1920";
  "a resize engine with a priority queue and hints"; ships with the catalogue lists. Widths 160/320/480/720/1280/1920
  were my pick inside his range. Reason: grid cards download full posters.
- **In-title filtering lives in Core's shard cache** (the maintainer, 2026-12-22, direct). Reason: Core already holds
  the shards, and a server contains-filter scans the whole list per page.
- **Cursors carry the collation version** (agreed with the coordinator, 2026-12-22). Reason: pinning ICU across the
  cluster would stop a mismatched node starting, against degraded operation.
- **The server sorts, pages and searches catalogue lists** (the maintainer, 2026-12-22, direct, on the phone client's report
  that lists load whole and freeze): "All of it and a cache". This replaces the 2026-09-24 "clients sort" ruling for
  ordering only; viewer text, buckets and index strips stay the clients'. Sort keys title (articles dropped), year, date
  added; title prefix filter; free-text search; total count; ancestors' names on entries; newest N per kind. Articles: a
  **configured list, stored in the cluster and adminable**. Collation: **full ICU** (libicu becomes a dependency).
  Change feed: **by shard id** (the 64 content-addressed shards; no tombstones, no clocks). Order: after 0.97.3, before
  0.98.0.
- **Live streams' first scope** (the maintainer, 2026-12-21): IPTV/HLS URLs and own cameras first; recording and pause
  in phase 1, because the store is Macha's strength. See Open items, "Live streams".
- **All sites post-quantum** (the maintainer, 2026-12-20: "Definitely get all our sites post quantum"): servers force
  X25519MLKEM768 when the client can (`X25519MLKEM768/X25519`), ACME accounts P-256. Done on all four nodes
  (2026-12-21). The node-e plan, with real names, is untracked under `build/`.

- **The small rule goes into 0.98.0** (the coordinator, 2026-12-11), because case 1 loses acknowledged changes. Case 3 goes to the next
  release with the restore fault, in one design: it needs a damaged newest record, and its cure touches when the author's record is
  written. After this the source is closed, unless something loses acknowledged data and 0.98.0 makes it worse.
- The three mends are accepted (the coordinator, 2026-12-11). The mid-sweep case runs once on Dagda 0.8.5 after the repin and goes
  into the tree only when green; red there: stop and tell it. The sanitizers are not run again after the repin.
- The next release closes found-issues 32 with a digest of the accepted set beside the generation in the heartbeat, a difference
  counting as behind; to be said there: what an older node does with it. A forced test first, red.
- **No brute force testing** (the maintainer, 2026-12-11, word for word): "Remind all agents that bullshit brute force 1000 run
  testing is poor engineering and will not be tolerated." A race is proved by one test that forces its order through the
  injected clock, store or scheduling point, red then green, once. If an order cannot be forced, name the missing seam to the
  coordinator before building it. The gate's steps stay, once each. A fuzz run has a stated purpose and a time limit.
- An unreleased fix for a fault that can be used against a running service is pushed to neither server before its release:
  it stays on this machine, with a bundle under `../backups` (the coordinator, 2026-12-11), because both servers can be
  read by anyone. Ordinary work is pushed as before.
- The sibling head's mend (found-issues 31) goes into 0.98.0 (the coordinator, 2026-12-11): it can delete data for good, and
  0.8.5 asks for it. **It is the last source change taken into 0.98.0**, short of a fault in the mends themselves; anything
  else found goes to the next release unless it loses data. `collect_garbage` stays on at the live nodes.
- The failed writer's mend goes into 0.98.0 (the coordinator, 2026-12-11; the maintainer was told): a use after free in
  shipped code, mended at its cause, no stored format changed. Each background put has its own cancel, not the handle or
  the mount: a remount's reset lets the same handles go on.
- The starting-node fix goes into 0.98.0 (the maintainer, 2026-12-11, relayed by the coordinator). The sanitizer, lint and
  tidy runs wait for it, so that they run once, on the final source.
- The author-change fix goes into 0.98.0 (the maintainer, 2026-12-11, relayed by the coordinator), with TSan, ASan and
  UBSan, lint and tidy repeated once. A change to a stored format would go back to the maintainer first; there is none.
- The CI job stays one job with its 180 minute limit (2026-12-11, mine). On two Pi cores its parts would pass the
  limit, but on GitHub's own runner the whole job took 65 minutes (run 47725516141, develop `1edc4fd7`, 2026-12-07;
  clang-tidy 17 minutes there, 64 here). New since then is only Dannan and Dagda built with sanitizers, some 45 minutes on the
  Pi, so perhaps 12 there by the same ratio.
- The author-change fix leaves the merge's own chain check as it is (2026-12-11, mine, accepted by the coordinator):
  without it a restored node without the marker could reuse a number its peers have seen. Cost: a needless new author
  and its warning. Its two parts, the commit's own number and the last accepted number kept in memory, each cure the
  mount alone; both stay, as one also guards the served view.
- `LLMS.yaml` on a default branch describes the release that branch holds, and goes there as one commit of its own (the
  maintainer, 2026-12-11, approved for macha and dannan-libtorrent). Macha's client repositories are not this session's:
  the coordinator was told that nobody has them open.
- Plugins register no globals with GCC's ASan (2026-12-10): a workaround for a race in GCC 14's libasan, preferred to
  `report_globals=0`, which would drop the check everywhere, and to retries. It goes when Debian's GCC has a fix.
- Found-issue 28 (crossed directory moves) is left to Ath (the maintainer, 2026-12-07), as 26 is: Ath's merged
  engine defines it and replaces Macha's merge at the cutover. Macha adds only a merge test documenting today's result.
- Found-issue 29: `fsync` is fixed to make a handle's create or rename durable (the maintainer, 2026-12-07), on its
  own branch, for the minor after 0.98.0 (repin only); the 25 ms write-acknowledgement batching stays, as fsync is the durability promise.
- 0.98.0 moves from Dagda 0.8.2 to 0.8.5 before its tag: **the coordinator's decision (2026-12-11), not the
  maintainer's, and it departs from the scope the maintainer recorded.** The maintainer has been told and has not
  answered. If there is no answer when 0.8.5 is staged, ask with the question dialog before the repin; 0.8.2 wins if
  the maintainer wants it, and the coordinator gets the maintainer's words.
- A lint step that finds no file to read fails, and prints how many it read (the coordinator, 2026-12-11, after a fault in
  another project). `tools/check-format.sh` and `check-spdx.sh` passed with nothing checked in a tree without `.git`;
  fixed at `3f4a9b26`. The gate's own steps were not empty: format read 295 files and clang-tidy 109, in real clones.
- The upgrade test's pass counts only with the custody file's sha256 unchanged at every start and no cut claims journal
  (the coordinator, 2026-12-11).
- The release package is built in a clean `debian:trixie` container, never on a Pi's own packages (2026-12-11): Raspberry
  Pi's ffmpeg has epoch 8, so a package linked against it cannot be installed on Debian. The upgrade test found it.
- The collector defect waits for the release after 0.98.0, whose scope is the repin (the coordinator agrees,
  2026-12-11; the maintainer has been told and can say otherwise): it loses nothing, and 0.97.2 has it too.
- 0.98.0 is on Dannan 0.14.1 / Dagda 0.8.2 with the dannan-libtorrent swap (the maintainer, 2026-12-07 and -08).
  Dagda 0.8.1 was never packaged; 0.8.2 is its library with a test fix.
- GitHub release pages for 0.97.1, 0.97.2 and 0.98.0, notes from CHANGELOG, no binaries (the maintainer, 2026-12-08).
- Hosted CI exists, on `develop` and `main` only, and passes (the maintainer, 2026-12-10: "There absolutely should be
  Github CI. But it should work properly."), replacing its removal. It is never the gate: the gate is on the Pis.
  Its ASan step stays and builds Dannan and Dagda from source (CLAUDE.md; the coordinator agreed, 2026-12-10);
  the other jobs link the published packages. An x86-64 CI job can follow once the amd64 -dev packages are on apt.
- amd64 packages for every version on apt and every new release, built by a hand-started workflow on GitHub's runners
  (the maintainer, 2026-12-10), since a Pi cannot build them and the Mac must not. The workflow runs the tests itself:
  the package build only compiles them.
- The TSan report is fixed at its cause, not suppressed: each request gets a failure rebuilt from its values
  (2026-12-10), because libstdc++'s reference counts are invisible to TSan, a copied message's too.
- The history rewrite also takes out the forge's host name and the names of projects not public on GitHub (the
  coordinator, 2026-12-10, from the maintainer's rule that a public file names only public repositories). The
  maintainer saw both tag counts, 60 and 125, and chose the full rewrite with its force push.
- **Standing order** (the maintainer, 2026-12-10, relayed): every commit on GitHub is also on the forge, and branches
  completely merged are removed from both, as part of every merge. A branch goes only when its tip is an ancestor of
  `develop` or `main` on both servers; its name and tip are recorded here first; deleted by name, never by pattern.
  A squash-merged branch goes too, once its work is shown to be in develop by content and the maintainer says yes here.
  First pass done 2026-12-10 (COMPLETED.md).
  Kept: the worktree `../macha-envelope`, detached at `a2a6cb10`, which holds a staged, unfinished revert of
  `d22c7914` (conflict in `src/api/catalogue_api.cpp`), the start of the error envelope planned below.
- **Standing order** (the maintainer, 2026-12-10, relayed): "Before any release, LLMS.yaml MUST be updated and
  rationalised." No tag, patch releases included, until it is done: the whole file read against the release, what
  changed corrected, what a pointed-to document already says cut, every path and link resolving, validated. It names
  another project only if its repository is public on GitHub.
- Standing: LLMS.yaml in every release, changed with what it describes; it points, it does not contain (the
  maintainer, relayed 2026-12-10). Useful schema gaps go to the LLMS.yaml session by message.
- The stack on Dannan and Dagda is named the Tir stack (the maintainer, relayed by Dannan, 2026-12-10).
- No restart of Mimir, no node reboot and no package work that could restart it on a live node until its fix (the
  coordinator, 2026-12-10). Macha's own restarts are allowed.
- Dependencies are linked, never built from their sources (the maintainer, 2026-12-07): CI links the -dev packages.
  The one exception, recorded: the sanitizer build compiles Dannan and Dagda instrumented until their owners ship
  sanitizer packages (the maintainer chose to ask them). Nothing is vendored in the tree.
- Releases (the maintainer, 2026-12-07, relayed): a minor or patch is tagged as soon as its full gate passes,
  without his word; a major is his. Report the tag to the coordinator and stage the debs to the apt
  repository's `incoming`. arm64 goes out first; amd64 follows straight after the tag.
- Dagda runs the collector, always; no client runs its own (the maintainer, relayed by Dagda 2026-12-07). Macha's
  owner pass through `Node::collector()` moves into Dagda's maintenance, its `ReachabilityProvider` kept, when
  Dagda sends the shape.
- Macha's ad-hoc command-line flags are dropped (2026-12-07): only settings declared to Dannan's reader carry
  flags; Macha's sections are file or `MACHA_<KEY>` only. `docs/quickstart.md` and `run-io-pressure.py` move to a
  config file in step 1.
- Multi-range requests are served as `206 multipart/byteranges` per RFC 9110 (the maintainer): a client gets what
  it asked for; a deterministic boundary keeps a resumed send byte-identical.
- Mirror macha and dannan-libtorrent to the forge with every push, all branches and tags, no force, no
  `--mirror` (the maintainer): a copy off GitHub.
- No GitHub purge of the commits the 2026-12-06 rewrite replaced (the maintainer): they go when GitHub collects them.
- Macha meets neither of Dagda's two head-space faults of 0.8.2 to 0.8.5 (upkeep past 256 records or 64 MiB forgets older
  heads; a notice comes before `current()` shows its head), as it opens no head space (2026-12-11, read; the coordinator
  accepts). When the metadata moves onto Dagda's heads: start again at the new head, and read at the head a notice names.
- **No Dagda register space (Heads) is opened beside Macha's owner before Dagda 0.8.6** (the coordinator, 2026-12-11,
  from Dagda by reading). Macha's media is claimed under the node's id: on 0.8.1 to 0.8.4 an open register space can
  lead the collector to delete claimed DATA; on 0.8.5 it keeps everything claimed under that id, so deleted media never
  frees its space; 0.8.6 narrows the rule, and nothing need be claimed again. The move to Ath therefore needs Dagda
  0.8.6 or later, and the change that first opens one refuses an older Dagda. Today `out.heads = false` in
  `src/cluster/store_node.cpp` is the only place that sets it: no setting, tool or test turns it on.
- The Ath map's work comes after the P0 steps (the maintainer); Ath's cutover migrates Macha's formats once, with no
  permanent old-format reader (no legacy before public release). Found-issues 26 is left to it: its code goes there.
- Media ids are kept across the Ath cutover (the maintainer): Ath names each piece by plain SHA-256 of its bytes and
  gives Macha a file's extent list on demand; the Dagda object id stays separate and opaque; clients are untouched.
- Relayed by Ath as the maintainer's rulings: plain SHA-256 piece names, no domain separation; the merged engine
  first; stable inodes, no hard links at first; Macha's policy and telemetry in its own Dagda state. Reason: pieces
  carry over unrewritten.
- Extent size: the cluster cuts at 4M as a maximum; Ath takes pieces of any length, so nothing to confirm.
- Ath's hooks are settled (Ath `d8d60e7`, `TODO/2026-12-07-hooks.md`, from Macha's review 2026-12-07): read observer
  (coalesced per handle, order kept, no purpose field; Macha keeps its playback tag); tree-diff feed by
  acknowledgement with a stored resume token; one idle clock, libath's, Macha notes HTTP playback reads via
  `note_activity`; liveness from the application root, with `stage(ObjectId)` pins replacing Macha's staging and GC
  root epoch for uncommitted artwork; the root is Macha's catalogue pointer and dot plus conflict alternatives
  (64 KiB ample), committable alone; Macha's pure merge takes the changed side, else a deterministic pick with
  alternatives, refusing only an unknown version; its reconciler resolves them by an ordinary commit.
- `hosts_extents: auto` behaviour (found-issue 22) waits (the maintainer, 2026-11-24: "revisit later").
