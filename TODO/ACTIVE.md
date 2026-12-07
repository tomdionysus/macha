# Active tasks

Last updated: 2026-12-06, on `feature/stack-config`. **State a branch's content from its diff and a node's
state from its files, never from a prior note.** The version before this rationalisation is
`archive/2026-12-02-ACTIVE-before-rationalisation.md`. Alongside: `BACKLOG.md` (not ordered),
`2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated plans, `archive/`
(a record, not requirements). **Commit hashes written anywhere in `TODO/` before 2026-11-25 05:00Z name commits from
before that day's history rewrite** (and before 2026-11-20 18:10Z, from before that day's); the maintainer's backups
hold the old-to-new maps.

## Resume here (written 2026-12-06 ~16:50Z for a /clear)

Context: auto-compaction at 200k (the coordinator's standing order); after one, resume from this plan unprompted.
Peer messages are not the maintainer's approval.

- **Now: P0, post-quantum cryptography.** Plan, decisions and the Dagda v20 draft: `2026-12-06-pqc.md` (step 4's
  "Resume here" a-d is the live list). HAProxy groups are deployed (step 2); live-a runs the hybrid-only trial.
  Next, in order: (1) dannan-libtorrent done (its `TODO/COMPLETED.md`): `c716e5b` on `develop`;
  published by the maintainer (2026-12-06): 2.0.11-1 arm64 is served, signature and hashes checked, as is Dannan
  0.14.1 (arm64, amd64). Forge push waits on the token. (2) Repin to Dannan 0.15.0 when tagged.
  (3) Replace `src/crypto.*` on Dannan's adapters and `ClusterKey`.
- **Told the maintainer, his answer awaited:** the hybrid-only trial on live-a refuses one client address every
  10 s ("no suitable key share"): one of his devices lacks X25519MLKEM768, not yet identified.
- **Ath map done (2026-12-06 ~21:10Z):** `docs/ath-map.md` on `docs/ath-map` `cd0cf754` (worktree
  `../macha-athmap`, off `main`), pushed to origin; path sent to Ath. Eleven open questions are Ath's; answers come
  here, decisions go to the maintainer. It goes to `main` with 0.97.2 (the maintainer). Its Macha defects are found-issues
  26; also from it: the metadata `journal.log` has no writer (checked), so its reader is legacy to drop.
  Ath answered all eleven (map `80e37ab7`, "Ath's answers"). Macha's answers back: object ids are plain SHA-256 of
  extent bytes; FrameType maps to Dannan's work class; media ids hash the extent list, so readdir extents or a
  content identity hook. Media ids: kept (the maintainer, below); Ath told. Settled decisions and the extent size
  added to the map (`e8a87596`). Ath will send the hook interface
  before its step 3.
- **Identifying data scrubbed (2026-12-06, the maintainer: rewrite and force-push):** this session's commits on
  `feature/stack-config` (after `develop`), `fix/split-ac3-seek` and `docs/ath-map` carried real node names, a client
  address and home paths. Rewritten with git filter-repo (rules and a bundle of the old tips in
  `build/scrub-2026-12-06/`), trees at the tips unchanged, and force-pushed. GitHub may keep the old commits
  reachable by hash until it collects them; no purge request (the maintainer).
- **Releasing 0.97.2 (the maintainer, 2026-12-06):** `develop` `16bf365d` squashes `fix/split-ac3-seek`,
  `fix/http-multirange` and `docs/ath-map`. Release build clean (0 warnings), suite 605/605, runtime 32/32 on
  build-5. Merged to `main` as `30cfa293` "Release 0.97.2", tag `0.97.2`; `develop`, `main` and the tag pushed to
  origin (the forge waits on the token). The arm64 deb (built from the tag in the container on build-5,
  which now also holds the stack debs and a source copy; lintian clean) is staged in
  `tomcully-apt/incoming/macha/0.97.2/`. Waits on the maintainer: sign and publish. CI on `main` failed its clang-format 19 check (one
  warning call in the AC-3 fix; branch pushes do not run CI), so its sanitizers never ran: the layout fix is
  `develop` `b2fd870d`; its run then failed clang-tidy (string `+` chain in the multipart loop, fixed in
  `1edc4fd7`, tidy-clean on build-5); that run is the sanitizer result for 0.97.2's code; `main` stays red until the next
  release carries it. Next: read that run when it ends; after publication deploy one node at a time; then COMPLETED.md, found-issues 0 and 27 "released in 0.97.2", merge `develop` into this branch, and drop
  the three merged branches and worktrees.
- **git.tomcully.com mirror (the maintainer, 2026-12-06):** remote `forge`, credential helper in the local
  git config reading Ilmarinen's token file. First push 2026-12-07: every branch and tag, no refusals. Every push
  to origin is followed by `git push forge --all` and `--tags`; no force, no `--mirror`.
- **Waits:** Dannan 0.15.0's tag, adapters and ClusterKey; the coordinator's answers on the v20 draft; live-b is
  reachable only through the coordinator's tunnel.
- **Notes:** `python3-libtorrent` was installed on build-2 (2026-12-06) to read a torrent's metadata; left in place.
- **Held behind P0:** the config reader (below), 0.98.0. 0.97.1 is live on every node; still owed: the stutter repro
  and heap check, the GitHub release 0.97.1.
- **Config reader questions, still open with the maintainer:**
  1. **Dannan 0.13.1:** the pin is 0.13.1, but no build Pi has it. build-2 has only
     `/home/maintainer/deps/prefix-dannan-0.13.0`, and `/home/maintainer/macha-stack/build-stack` is configured
     against it; the system debs on the Pis are 0.9 to 0.11. Proposed: build a 0.13.1 prefix on build-2 from Dannan's
     tag (check the tag exists first), or he supplies one.
  2. **Macha's ad-hoc flags** (`--replicas`, `--extent-size`, `--mount`, `--cache-blocks`, `--write-stall` and the
     rest, `parse_config()` in `src/config.cpp`): proposed to drop them, so only declared settings carry flags
     (`--cluster-*`, `--log-level`, Macha's flat keys) and Macha's sections are file-only (`Kind::node`). Only
     `docs/quickstart.md` and `run-io-pressure.py` use them. The alternative declares each under its YAML key.

## Decisions (2026-12-06)

- Split AC-3 seek: drop invalid-data packets with one WARN per stream, as ffmpeg does; no parser change, since
  libav's parser already runs and only the first packet after a seek is partial.
- Mirror to git.tomcully.com (the maintainer, in the question dialog): macha and dannan-libtorrent, all branches
  and tags, with every push; no force, no `--mirror`.
- Ath map after the P0 steps (the maintainer). Ath's cutover migrates Macha's stored formats once; no permanent
  old-format reader (no legacy before public release).

- Media ids are kept across the Ath cutover (the maintainer, question dialog): Ath names each piece by the plain
  SHA-256 of its bytes and gives Macha a file's extent list on demand, with the Dagda object id separate and opaque
  (SHA-384 from Dagda v20, relayed by Ath); clients are untouched.
- Relayed by Ath as the maintainer's rulings: every piece is named by plain SHA-256, no domain separation (Dannan
  0.15.0's `crypto::Hash`); the merged engine is built first; stable inodes, no hard links at first; Macha's cluster
  policy and telemetry live in Macha's own Dagda state, outside Ath's head. Reason: pieces carry over unrewritten.
- The AC-3 seek fix and the range fix ship now as patch 0.97.2, with the Ath map (the maintainer, question
  dialog): merged to `main`, a release build and the suite on the cluster, sanitizers on CI, then deployed.
  Reason: users get the seek fix without waiting for 0.98.0's config reader.
- Found-issues 26 is left to Ath's cutover (the maintainer): the code it names goes away there, and P0 comes first.
- No purge request to GitHub for the commits the rewrite replaced (the maintainer): they go when GitHub collects them.
- Multi-range requests are served (the maintainer, question dialog: "Serve the ranges"): `206
  multipart/byteranges`, as RFC 9110 has it, rather than only answering 200. Reason: a client asking for several
  ranges gets what it asked for; a deterministic boundary keeps a resumed send byte-identical.
- Extent size: the live cluster cuts at 4M (`dht.extent_size`, a maximum); Ath takes pieces of any length at any
  offset and inherits no fixed size, so Macha need not confirm the mid-file shape.

## 0.98.0 (the maintainer, 2026-12-02)

Holds until the config reader and the converter land (steps 1 and 2 below; step 3 with them), then carries four
branches: `feature/segment-clock` (`add94cb1`, segments on the playback clock, profile schema 5),
`feature/remux-unavailable` (`a392fca8`, `422 remux_unavailable`, the H.264 fallback removed),
`feature/session-renewal` (`3c94d564`, `PATCH /api/v1/session`, `session.ttl_ms`, `session.max_lifetime_ms`) and
`feature/stack-config`; all local, unpushed, each green alone. Packages: arm64 deb as before, amd64 (the builder is
still to ask: CI or another machine) and macOS (built on the Mac, this release only). A minor: the full matrix once.
Deploy to the three live nodes one at a time from the published package. His word covers merge, push, tag and the
GitHub release once it is ready. Waits also on Dagda 0.5.1's tag and the Dannan 0.13.x / Dagda 0.5.1 debs (his to
publish). Owed then: confirm to Core that 0.98.0 (renewal, remux refusal) is built; the 0.98.0 client notice.

### `feature/stack-config`

**Done:** `3c67c634` pins Dannan 0.13.0 and Dagda 0.5.1, `refuse_unreachable_cluster = true`, `forget_after` at least
twice `dead_after` (each broke a test on 0.13.0; the maintainer chose both), CHANGELOG; suite 598/598 on build-2.
`cbbea600` moves the pin to Dannan 0.13.1 (UPnP, the connectivity check and the external IP timeout read by
`node_config()`; ABI-compatible). Dannan's headers for this work are copied in `build/dannan-config.h`,
`build/dannan-node_settings.h`, `build/dannan-node_program.h`; `NodeConfig` is in `dannan/node.h` in the prefix.

**Step 1, the reader** (`src/config.cpp`: `load_yaml_config()` and `parse_config()` today, with the `ConfigNode`
read-tracker refusing unknown keys):
- Read through `dannan::config::Reader` with `supervise::add_program_settings(reader, "MACHA")` (cluster.*, log.*,
  node.*). Layers: defaults, the file, `secrets.yaml` beside it, `MACHA_<KEY>`, `--<key>`. Unknown keys warned, not
  refused.
- **To `cluster.*` (Dannan's, read by `node_config(settings)`):** `state_path` to `cluster.state`; `key_file` to
  `cluster.key` (the key file is compatible as it is; Macha still calls `load_cluster_keys()` on that path for its
  own keys); `node_name` to `cluster.name`; `bootstrap` to `cluster.bootstrap`; `custody` to `cluster.custody.*`;
  `network.{listen,port,advertise}` to `cluster.listen.{address,port,advertise}`; `network.inbound_capable` to
  `cluster.listen.inbound` (yes/no/auto); `network.failure_domain` to `cluster.domain`; `network.heartbeat_ms` to
  `cluster.heartbeat_ms`; `network.upnp.*`, `network.connectivity_check.*`, `network.external_ip.timeout_ms` to
  `cluster.upnp.{enabled,external_port,discovery_timeout_ms,lease_seconds}`,
  `cluster.connectivity_check.{enabled,timeout_ms}`, `cluster.external_ip.timeout_ms`. `log_level` to `log.level`.
  `Config`'s node fields take `node_config()`'s value only where the `cluster.*` key was given (`settings.find`), so
  Macha's own defaults stand: one parse, Dannan's.
- **Macha's flat keys** (`Kind::value`): `plugin_path`, `ffmpeg_log_level`, `service_startup_timeout_ms`,
  `service_startup_no_progress_ms`, `rpc.{control,data}_stall_notice_ms`, `rpc.{control,data}_no_progress_ms`, and
  (the maintainer, 2026-12-02: split by subject) `rpc.connect_timeout_ms`, `rpc.max_frame_size`,
  `membership.dead_after_ms`, `membership.telemetry_interval_ms`. The `network` section is gone.
- **Macha's sections** (`Kind::node`, parsed by the existing `parse_*` from `Settings::document()` / `node()`, their
  unknown keys warned): storage, cache, dht, maintenance, filesystem, fuse, catalogue, ingest, torrent, books,
  streaming, hydration, runtime, session, web.
- No Dannan decoder is called, so 0.13.0's lenient decoding needs nothing.

**Step 2, the converter:** old keys to new (the mapping above; `inbound_capable` true/false/auto to yes/no/auto;
`max_frame_size` to bytes), shipped in the package, run from postinst with a backup; `docs/packaging.md`.

**Step 3, `main` on `run_node_program`:** the helper builds the node (Macha builds its own in `dannan_host.cpp`
today); SIGHUP reloads, a second SIGTERM stops at once.

## Exact-start remux, timeline shift (the maintainer, 2026-12-02: "Try a timeline shift first"; raised by Tizen)

A remux copies from the keyframe at or before the request; the Samsung's player starts only at a keyframe, so seeks
land up to a GOP off. The design: keep the copy from the keyframe and write an `elst` in the init whose `media_time`
is `seek_offset_ms` (`tfdt` cannot go negative), behind a per-session switch, since MSE-based players ignore `elst`.
The pipeline is `media_engine.cpp` ~1636-1740. **Proof built:** `build/exact-start/elst_probe.py` wrote `control`,
`elst0` and `elstdur` playlists over one real generation (`macha:070e3a05...`, asks 102000, gets 96555 + 5445);
ffmpeg starts both edit-list forms at the request. Served LAN-only from live-a `:8099` (unit `elst-probe-http`,
stops itself about 14:05Z 2026-12-02; delete `/root/elst-probe` after). **Waiting:** Tizen plays all three on the
Samsung (a pass starts at 102.0 s). Only on a pass build it into Macha behind the switch.

## Found, reported, not fixed

- Skip segments were raw container chapter times while playback runs from `format->start_time`: fixed on
  `feature/segment-clock` (0.98.0). Tizen told not to offset in the client.

## Later, in order

1. **Skip intro and credits, phase 2:** green on `feature/skip-segments-fingerprints` (`6b5084fe`); ships once it
   has run on a node.
2. **The classifier and matcher:** the rest of `BACKLOG.md`, "Import" (episodes filed as films, specials by title).
3. **The catalogue's common error envelope:** on `feature/catalogue-envelope` in the worktree `../macha-envelope`,
   uncommitted and unbuilt; ships only once web, Android TV and phone are told (`CLIENT-CONTRACTS.md`).
4. **Report the Dannan and Dagda versions** in Status and the clients (`BACKLOG.md`, "Status and clients"); an API
   change, announced to Core and every client first.
5. **Dagda's caught-up signal** (a later Dagda minor) for the formation and FUSE initial-namespace waits: with no
   peer it answers `caught_up: true`, `peers_compared: 0`, so read the count.
6. **GoogleTest:** Macha's `MACHA_TEST` cases move on their own branch, one process per case, the count matching.
7. **The stack audits** (`2026-11-20-duplication-audit.md`, `2026-11-20-no-special-node-audit.md`) and the deferred
   API intents (`2026-11-18-port-api-announcement.md`): through the coordinating session; on the maintainer's word.
8. **Macha's defects**, `2026-11-08-found-issues.md` in its order. 22 (`hosts_extents: auto` makes a node with disks
   cache-only when unreachable) waits: the maintainer, 2026-11-24, "revisit later".
9. **Coverage** was 82.8% of lines at 0.95.5 (`build/evidence/coverage-2026-11-23/list.txt`); measured again at
   0.98.0's gate.

**Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Owed and waiting

- The web client and the phone client have not had the 0.97.0 notice (text in `CLIENT-CONTRACTS.md`).
- Where the Dagda 0.3.3 debs go (built by Dagda, local only).
- Carried, unchecked: the media-kind import hint; truncated pack records; the `*.pre-migration.*` archives; the
  replica journal reader with no writer left.

## The live nodes (read 2026-11-24; packages 2026-12-02)

Real names and addresses are in the untracked `CLAUDE.local.md`. Never build on a live node.

- **live-a** (root@192.0.2.50, Pi 5, 8 GB, site-a, API 192.0.2.50:7438 behind haproxy for https, `bootstrap: []`).
  Undervoltage logged through its boots; a power loss reset it 2026-11-24 11:34Z (the known supply problem; never
  recommend another supply). Its import sources and the hand-run scripts are in `/root/diska-import/`.
- **live-b** (Pi 5, 16 GB, site-b, API on its LAN address, not loopback, inbound at :7437, bootstrap live-a,
  haproxy for https; haproxy's journal logs every request with its timings). Undervoltage since 2026-11-27, at its
  worst dozens of events an hour (`throttled=0x50000`, 5 V at 4.85 V); it did not cause the 2026-11-28 stutters.
- **live-c** (Pi 5, 4 GB, site-c, its own site since 2026-11-24): bootstrap live-a and live-b; memory sized for 4 GB
  (retained 512M, reserves 128M viewer, 48M loader, 48M control); `hosts_extents: true` (set by hand, found-issue
  22). State on the NVMe; DATA on a 10 TB USB disk (JMicron 152d:0580 under UAS; it dropped once, 2026-11-24 17:10Z;
  the maintainer: leave UAS on and watch, the remedy on a repeat is `usb-storage.quirks=152d:0580:u`), ext4 labelled
  `diskB`, mounted at `/mnt/diskB` with `nofail`, the unit requiring the mount. Its own DNS updater (Manannan 0.4.0,
  one record, its own name) and haproxy with a Let's Encrypt certificate renewed by http-01 through haproxy (certbot
  on 127.0.0.1:8888). Its install kit is in the untracked `build/cutover/`.
- **All three:** the Macha 0.97.1 package (apt, the maintainer's repository) with Dannan 0.12.4 and Dagda 0.5.0,
  running as `macha`, FUSE mounted (`allow_other` off); the tarball installs' backups in `/root/pre-0.97.x/` on each;
  live-b keeps its `dannan-root` custody drop-in; custody sealed by systemd-creds; DATA `/mnt/diskB/data`, cores to
  `/mnt/diskB/crash`. Playback diagnosis: `build/stutter/repro.py` (untracked) opens a session on any node and checks
  every fragment's fMP4 timing against the playlist. dht replicas 2, write_copies 1, metadata_write_copies 1, extent 4M; control store 8G;
  `collect_garbage: true`. Observations once a minute in `/var/lib/macha/observation/observations.jsonl`.
- **Deploying:** `apt install macha` from the published package, one node at a time, waiting for health before the
  next (`docs/packaging.md`).
- **Access:** anonymous sessions are off on this cluster, so the API needs a sign-in: `POST /api/v1/session` with
  `{"credentials": {"username", "password"}}`. The test account's credentials are on live-a only (a two-line file:
  never print it); a session minted there also works on the other nodes' https endpoints. Sync a tree to a Pi with
  `rsync -rlp --checksum --exclude '/build*' --exclude /.git --exclude CLAUDE.md --exclude CLAUDE.local.md`; no `-t`,
  no `--delete`.

## Builds

**No preferred node (the maintainer's rule, 2026-11-23):** take whichever Pi has the cores free now; rsync the tree
there and build, installing any missing -dev package (1 core, nice 19, a board note). Wait only when none has them,
with `claim-board wait --any`.

The shared build Pis are build-1 `root@192.0.2.169`, build-2 `.170`, build-3 `.202` (Pi 5, 16 GB, Debian 13 arm64,
shared by every session); build-4 left the build cluster and is live-c. build-5 `root@192.0.2.227` (Pi, 8 GB: -j3 for Macha) has Macha's
-dev packages and `/home/maintainer/deps/prefix-dannan-0.12.4-plain`, `prefix-dagda-0.5.0-plain`; tree
`/home/maintainer/macha-ranges`. No builds on the Mac (but the macOS package
for 0.98.0). Claim per step, only the cores the step uses, release when it ends.

build-2 holds the prefixes in `/home/maintainer/deps/` (`prefix-dannan-0.13.0`, `prefix-dagda-0.5.1`, and older) and
the stack tree `/home/maintainer/macha-stack` (`build-stack`, against 0.13.0). The 0.98.0 branch builds ran on
build-1 in `/home/maintainer/macha-repin/build-0.98`. The deb is built from a tag on build-2 with
`/home/maintainer/macha_deb_container.sh` and `/home/maintainer/macha-deb` (the tag pushed in from the Mac; the Pi
has no GitHub access). Scripts in `build/pi/`: `macha_repin_build.sh` (`J`), `macha_package.sh`, `deps_repin.sh`,
`macha_sanitize.sh`, `macha_coverage.sh`. Tests: `build/macha-tests --jobs N` (and `-runtime`, `-torrent`), or
`--serial [--verbose] --filter NAME`; tee results into a log on the Pi. Format with the Pi's clang-format.

## Standing rules

- **Laws** ([Principles and laws](../docs/principles-and-laws.md)): 1. Thou Shalt Not Make Control Wait. 2. Thou
  Shalt Not Make The Viewer Wait. 3. Thou Shalt Not Make The Ingester/Loader Wait, Unless It Would Make The Viewer
  Wait. 4. Thou Shalt Not Shoot Thyself In The Foot.
- **Everything the API and the web serve is viewer work**, including the bytes still draining to a client.
- **Pace, never gate.** No subsystem waits for a higher class to go idle; a new signal feeds the existing pacer.
- **Local is always fast; the cluster converges behind.** Absent nodes never block.
- **No vacuous truths.** An empty set never satisfies "all" or "enough".
- **Three answers, HTTP numbers below as above**; refusals carry an HTTP status and a snake_case code; nothing
  matches English text.
- **Proportion.** Account for and control what matters to the user's experience.
- **Fix forward, each mechanism proved before a change.** A Dannan or Dagda cause goes to its session with the
  mechanism; a library's release is that library's and the maintainer's. A Macha defect is fixed in Macha first.
- **Sanitizers** for a release or to hunt a named bug. **Testing**: once on a Pi; repeats only to measure a flake.
- **Coverage about 100%**: every change brings tests reaching its lines; measured at a branch's pre-merge gate.
- **Report findings before fixing.** Questions go to the maintainer through the question dialog, recommendation first.
- **Every response has a snake_case code; clients own sorting and presentation; every API change is announced to Core
  and every client before it ships.**
- **One definition per concept**: a type Dannan or Dagda defines is aliased, never twinned. **Agreement is Dannan's.**
- **Builds** only on the Pis, claimed per step, nice 19. clang-tidy reports nothing.
- **Git**: features on their own branch, squashed onto the port; push `port/dannan-dagda` freely, anything else on his
  word; no tag, merge or PR unasked; stage named paths; no attribution trailers; no em dashes; versions in full
  x.y.z; placeholders only for hosts, addresses and people in tracked files; no copyrightable material: invented
  titles, names, blurbs and metadata in code, comments, tests, fixtures, docs, TODO and messages.
- **Text tools**: code lookups through basemind or Read; scratch files and logs in `build/`, never `/tmp`.
- **The composition root is code**: concrete classes, constructor references, dependency order.
