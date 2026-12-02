# Active tasks

Last updated: 2026-11-30, on `feature/integration`. **State a branch's content from its diff and a node's state from
its files, never from a prior note.** The version before this rationalisation is
`archive/2026-11-29-ACTIVE-before-rationalisation.md`. Alongside: `BACKLOG.md` (not ordered),
`2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated plans, `archive/`
(a record, not requirements). **Commit hashes written anywhere in `TODO/` before 2026-11-25 05:00Z name commits from
before that day's history rewrite** (and before 2026-11-20 18:10Z, from before that day's); the maintainer's backups
hold the old-to-new maps.

## Resume here (written 2026-12-02 ~01:55Z for a restart)

The maintainer chose leaner sessions (2026-12-01): small reads, short replies, scripted steps.

Start fresh; before the context passes about 200k tokens, write this section again and ask for a /clear.

- **Released:** 0.97.0 (develop `f4aaa422`, main `d7f370de`, tag `0.97.0`, GitHub CI and CodeQL green, GitHub
  release with the arm64 deb). The maintainer published Macha 0.97.0, Dannan 0.12.4 and Dagda 0.5.0 to the
  tomcully.com apt repository (verified: index entries present, the deb's SHA-256 matches the build).
- **0.97.1, tagged and pushed (2026-12-02):** release `e78e3b4f`, main `f4cd2c71`, tag `0.97.1`; GitHub CI run
  46738807431 green. The packaged node's FUSE mount (lift the mountpoint's immutable flag for fusermount3, set it
  again after), apt install docs, the tarball-to-package steps. The deb is built on build-2 from the tag (the
  build script is untracked: copied to `/home/maintainer/macha_deb_container.sh`; the tag pushed into
  `/home/maintainer/macha-deb` from the Mac, the Pi has no GitHub access).
- **Live nodes:** live-a moved to the 0.97.0 package (runs as `macha`, healthy, metadata writable 3/3) but **its
  FUSE mount is down** until 0.97.1 (fusermount3 refuses the immutable mountpoint). Its backup and the cutover
  script are in `/root/pre-0.97.0/` there; `/mnt/diskB` itself was given to `macha` (the FUSE journal's
  directory). live-b and live-c are still on the 0.96.2 tarball, FUSE working. The rollout is paused.
- **2026-12-02 00:30Z, live-a on 0.97.1** from the staged deb (the maintainer's word: install before publication).
  FUSE mounts, owned by `macha`, `allow_other` off, so only `macha` reads it (root's `ls` is refused, as designed).
  Stutter repro, "Travelers" (`macha:9d773252...`) at 600 s, 40 fragments, transcode and remux: no inter-fragment
  gap on either track, drift a constant -0.043 s, A/V start skew at most +0.204 s. `allocator_in_use` is not in the
  diagnostics; RSS about 1.0 GB minutes after start (live-b 1.9 GB, live-c 1.3 GB, both a week up); recheck later.
- **2026-12-02 01:22Z, every node on the 0.97.1 package** (the maintainer published it). live-b 01:15Z and live-c
  01:22Z moved from the 0.96.2 tarball by `/root/pre-0.97.1/cutover.sh` on each (backups of `/etc/macha`, the unit and
  drop-ins, and the tarball manifest beside it); both run as `macha`, FUSE mounted, health ok; cluster healthy, 3/3
  online, metadata writable 3/3. live-b keeps its `dannan-root` custody drop-in. Tizen and Android TV told.
- **Next, in order:** (1) done; (2) done, published; (3) done on every node; (2, old text) build the package from
  the tag on a build Pi (`build/pi/macha_deb_container.sh` with `/home/maintainer/macha-deb` checked out at the
  tag; stage the debs in `tomcully-apt/incoming/macha/0.97.1/`); the maintainer publishes; (3) `apt install macha`
  on live-a and confirm FUSE mounts; (4) live-b, then live-c, one at a time, by `docs/packaging.md` "Moving a node
  from a tarball install" (back up `/etc/macha`, the unit and drop-ins; pre-download; remove the tarball's own
  file list; chown the paths listed there; the secrets `0640` group `macha`); (5) on the first 0.97.1 node rerun
  `build/stutter/repro.py` and check the heap; (6) GitHub release 0.97.1 (notes from the CHANGELOG, the deb
  attached).
- **Found 2026-12-02, reported, not fixed:** skip segments are raw container chapter times (`probe_chapters`,
  `media_engine.cpp`), while the playback clock runs from `format->start_time`; a file with a nonzero start time
  gets segments late by it. Tizen told not to offset in the client (sent two test ids on live-a). Awaiting the
  maintainer's word on 0.98.0.
- **0.98.0 branches (2026-12-02, local, unpushed):** `feature/segment-clock` (`add94cb1`, segments on the playback
  clock, profile schema 5; release build running on build-1 in `/home/maintainer/macha-repin/build-0.98` against
  Dannan 0.12.4 and plain Dagda 0.5.0 prefixes copied from build-2) and `feature/remux-unavailable` (`a392fca8`, 422
  remux_unavailable, fallback removed). Both green on build-1 (segment-clock: the media_engine suite, 8; remux-unavailable: media_playback 21, media_engine
  7). `feature/session-renewal` (`3c94d564`): PATCH /api/v1/session, `session.ttl_ms` and `max_lifetime_ms`; green on
  build-2 (2026-12-02 02:15Z: release build rc 0, session 18/18, config 9/9; claim released). Next: the exact-start timeline shift (below), then the 0.13.0 repin and config.
- **Exact-start remux, timeline shift (the maintainer, 2026-12-02: "Try a timeline shift first"; raised by Tizen).**
  A remux generation copies from the keyframe at or before the request (`seek_offset_ms` the rest); the Samsung's
  player starts only at a keyframe, so seeks and skips land up to a GOP off (Tizen measured: offset 2.954 s played
  from the next keyframe). Try: keep the copy from the keyframe but put the generation's timeline origin at the
  request, the frames before it presenting below zero (negative composition offsets, or an `elst` in the init), so
  a player decodes from the keyframe and shows from the request, `seek_offset_ms` 0. Behind a switch; test on the
  Samsung (Tizen session) before it becomes the default. Not chosen: re-encoding the partial GOP (no hardware
  encoder on the Pis; weeks). Tizen meanwhile aims seeks at keyframes from the playlist.
  Design notes (2026-12-02): the pipeline (`media_engine.cpp` ~1636-1740) makes output timestamps relative to
  `plan.seek` (the keyframe) and muxes fMP4 with `negative_cts_offsets` and `avoid_negative_ts
  MAKE_NON_NEGATIVE`. Negative decode times are impossible in fMP4 (`tfdt` is unsigned) and the muxer would shift
  them back, so the shift is an edit list: keep `tfdt` from 0 at the keyframe and write an `elst` in the init whose
  `media_time` is `seek_offset_ms` in the track timescale, the playlist then counting from the request. Players
  that ignore `elst` (MSE-based ones) start at the keyframe as today, so the switch is per session (a
  preference) and the Tizen session tests it. Tizen's baseline: skip intro on `macha:070e3a05...` asks 102000,
  gets seek 96555 + offset 5445, plays from 96.555 s, 0.64 s to playing.
  **Proof first (the maintainer, 2026-12-02), built:** `build/exact-start/elst_probe.py` fetched that request's
  remux generation (8 fragments) and wrote three playlists over the same fragments: `control` (as today), `elst0`
  (edit list, duration 0, the form ffmpeg writes) and `elstdur` (explicit duration); the shift absorbs the audio's
  existing 20 ms empty edit first. ffmpeg honours both: presentation starts at the request on both tracks. Served
  LAN-only at `http://<live-a LAN>:8099/{control,elst0,elstdur}.m3u8` (unit `elst-probe-http`, stops itself 12 h
  after 02:05Z; files in `/root/elst-probe`, delete after). **Next:** the Tizen session plays all three on the
  Samsung and reports where each starts (control from 96.555 s; a pass shows 102.0 s). Only on a pass build it
  into Macha behind the per-session switch.
- **Repin and config, `feature/stack-config` (2026-12-02):** pins moved to Dannan 0.13.1 and Dagda 0.5.1
  (`9f72886`, Dagda's 0.5.1 on 0.13.0, untagged until its CI ends; caught-up is Dagda 0.6.0). Prefixes on build-2
  in `/home/maintainer/deps/prefix-{dannan-0.13.0,dagda-0.5.1}`; Macha builds in `/home/maintainer/macha-stack`.
  No Dannan decoder is called, so lenient decoding needs nothing. The maintainer's choices: UPnP, the connectivity
  check and the external IP timeout go to Dannan's node settings (Dannan agreed, 0.13.1, ABI-compatible, a
  patch pin move: `cluster.upnp.{enabled,external_port,discovery_timeout_ms,lease_seconds}`,
  `cluster.connectivity_check.{enabled,timeout_ms}`, `cluster.external_ip.timeout_ms`); the stall notices and no-progress deadlines stay Macha's own (its per-call waits); operators'
  files move by a converter in the package, run from postinst with a backup.
  **Done:** `3c67c634` (local, unpushed): the pins, `refuse_unreachable_cluster = true` and `forget_after` at least
  twice `dead_after` (each broke a test on 0.13.0; the maintainer chose both), CHANGELOG; suite 598/598 on build-2.
  **Next, the config reader, in steps:** (1) `config.cpp` reads through `dannan::config::Reader` with
  `supervise::add_program_settings(reader, "MACHA")`; Macha's sections (storage, cache, dht, maintenance,
  filesystem, fuse, catalogue, ingest, torrent, books, streaming, hydration, runtime, session, web) declared
  `Kind::node` and parsed by the existing `parse_*` from `Settings::document()`, their unknown keys warned, not
  refused; flat keys `plugin_path`, `ffmpeg_log_level`, `service_startup_*_ms`, `rpc.{control,data}_stall_notice_ms`,
  `rpc.{control,data}_no_progress_ms`; the seven connectivity keys are Dannan's (0.13.1), read by `node_config()`. Design, settled
  2026-12-02: the key file is compatible as it is (Dannan's `load_cluster_key` is SHA-256 of the trimmed file, then
  `dannan/auth/1` and `dannan/cluster-id/1`, exactly `dannan_cluster_key()`); `cluster.key` replaces `key_file`, and
  Macha still calls `load_cluster_keys()` on that path for its own keys. `Config`'s node fields come from
  `node_config(settings)` (Dannan's parse, one definition), each only where its `cluster.*` key was given
  (`settings.find`), so Macha's own defaults stand. (2) the converter
  (old to new keys; `inbound_capable` true/false/auto to yes/no/auto; `max_frame_size` to bytes) in the package,
  postinst with a backup, `docs/packaging.md`. (3) `main` on `run_node_program` (the helper builds the node;
  Macha builds its own in `dannan_host.cpp` today). Dannan's headers for this are copied in `build/dannan-*.h`.
- **0.98.0, the maintainer (2026-12-02):** holds until the config reader and converter land, then carries all four
  branches; packages arm64, amd64 and macOS (the macOS one built on the Mac, this release only; amd64's builder
  still to ask); deploy to the three live nodes one at a time; merge, push, tag and GitHub release on his word,
  given. Waits also on Dagda's 0.5.1 tag and the Dannan 0.13.0 / Dagda 0.5.1 debs.
- **Owed:** Core: confirm when 0.98.0 (session renewal,
  remux refusal) is built. The web client and the phone client have not had the 0.97.0 notice (text in
  `CLIENT-CONTRACTS.md`).
- **Rules from 2026-12-01** (`CLAUDE-STYLE-2026.md`, Tests): full matrix only for x.y.0, once, reruns only until a
  problem it found is fixed; patches get a release build and the suite, sanitizers on CI; never repeat a test run
  more than 10 times; background jobs with one wake-up; claims released at once.

## Where it stands

- **Three live nodes, all on Macha 0.96.2 with Dannan 0.11.1 and Dagda 0.4.0**, healthy, 3 of 3 online and storing,
  28 TiB, two copies on two different sites (live-a site-a, live-b site-b, live-c site-c). Details below.
- **The branch:** `port/dannan-dagda` at 0.96.2 (`9e14c4a4`) plus TODO commits, pushed, untagged, not merged.
  `develop` and `main` are 0.94.2 and older; merges, tags and the release go on the maintainer's word.
- **History rewritten 2026-11-25** (the maintainer: no copyrightable material anywhere): every commit, tag and
  message carries invented titles and names, tests and fixtures included; force-pushed. Every tracked file and
  commit message from now on uses invented names only.
- **live-c is filling:** repair still pushing onto it (live-b had sent 102.7 GB by 2026-11-29, its push phase not
  complete). Nothing is at risk meanwhile: every extent keeps two copies.
- **Repin to Dagda 0.5.0 on Dannan 0.12.2, in 0.97.0** (the maintainer, 2026-11-29). Dagda 0.5.0 is tagged
  (main 13ae9ff): contract versions 1 and 2 still served; a node with heads opens a "lease" space at start; Dannan
  0.12.2's pool fix closes the repair memory retention (the live-a creep). Read Dagda's "What a host does on adopting
  0.5.0" and Dannan's "Adopting 0.12.0" first.
- **No RSA anywhere we run or serve** (the maintainer, 2026-11-30; standing order in the global CLAUDE.md): SSH and
  TLS on the live nodes, the build Pis and the router no longer offer or accept RSA. Never add any.

## Now, in order

1. **Release 0.97.0, in progress** (the maintainer, 2026-11-29: a full formal release;
   `2026-11-29-release-0.97.0-plan.md`). Done on the integration (2026-11-29): clear asks before an owned source goes
   with failed files (`d8c5001b`), sessions reach late joiners (`90558cff`), a reclaimed pipeline resumes at the
   fragment asked for (`56ddfee6`). Next: the repin, the envelope once the clients are told, the announcements, then
   packaging, CI, the gate, docs, tag and deploy. **The next release, integrated on `feature/integration`** (local; the maintainer, 2026-11-29: integrate now,
   release later). Four branches merged onto the port head, green alone and together (suites 590 / 30 / 21,
   2026-11-29):
   - `feature/copied-video-plan`: found-issue 24, the stutters and slips (plan by video transform, plan
     `2026-11-29-copied-video-plan-fix-plan.md`), and every fragment opening on a sync sample (the interleaver
     drained at each cut);
   - `feature/fuse-extents-on-open`: found-issue 23, an idle file's inode holds no extent list;
   - `feature/match-fixes`: music decorations, extras under their title, film years a year off, `( (` folders,
     `Unknown Album` tracks by recording; found-issue 25 instrumented;
   - `feature/skip-segments`: phase 1, the `/segments` route from chapters (profile schema 4).
   For the release (item 6): the CHANGELOG entry, the client announcement (`CLIENT-CONTRACTS.md`, both items),
   then on the first node to run it rerun `build/stutter/repro.py` and measure the heap (`allocator_in_use`;
   `extent_lists_loaded` small on an idle mount).
2. **The stack's configuration, in the release after 0.97.0** (the maintainer, 2026-12-01: "Next release"; Dannan's
   answer of 2026-12-01, from its `docs/config.md` and `docs/guide/settings.md`). Read `config.yaml` through
   `dannan::config::Reader` with `add_node_settings(reader, "MACHA")` and `node_config()`, and run `main` through
   `dannan::supervise::run_node_program`. Every node setting goes under `cluster.*` (`state_path`, `key_file`,
   `custody` as `cluster.custody.*`, `network`'s listen keys as `cluster.listen.*`, `bootstrap`); `log_level` becomes
   `log.level`; `node.*` is run_node_program's (Macha has no `node:` section, so there is no clash). Layers: defaults,
   the file, `secrets.yaml` beside it, `MACHA_<KEY>`, `--<key>`. Unknown keys are warned about, not refused. SIGHUP
   reloads; a second SIGTERM stops at once. Macha's own sections are read on Dannan 0.13.0's reader, whose shape
   Dannan gave on 2026-12-01 (its `TODO/2026-12-01-config-native.md`): `Settings::document()` is `config.yaml` with
   `secrets.yaml` merged over it as a `YAML::Node`; `Settings::node(key)` returns a block whole; sections declared as
   `Setting::Kind::node` are read as nodes and not warned about; yaml-cpp joins Dannan's interface (on Dannan's
   develop as `ffa2c95` for 0.13.0, with `supervise::add_program_settings`; libdannan-dev depends on
   libyaml-cpp-dev). **Dannan 0.13.0 is tagged (2026-12-02, main `cfb3995`; libdannan0.13; ABI change, pin
   0.12.x to 0.13.0 in one step; read "Adopting 0.13.0" in its CHANGELOG first: decoding is lenient by default).**
   0.98.0 is a minor, so it repins there. Operators
   migrate once. Lugh and Manannan (0.12.4) are the reference consumers. Together with 0.12.0's readiness checks,
   RateLimiter, stored password and ProcessCommands.
   Dagda's caught-up signal (its `TODO/2026-12-01-caught-up.md` on `feature/caught-up`, a later minor release) is
   for Macha's formation and FUSE initial-namespace waits: with no peer holding the space it answers
   `caught_up: true` with `peers_compared: 0`, so Macha reads the count to tell "no peers" from caught up.
   **0.98.0, remux never silently transcoded** (the maintainer, 2026-12-01, raised by Core): an unusable keyframe
   index refuses a remux on create, PATCH and the cached-plan path with `422 remux_unavailable`, reason
   `unusable_keyframe_index`, scope request, node_healthy true, alternative_may_succeed true; the planner's H.264
   fallback (`media_engine.cpp`, the VOD planner) and `allow_video_transcode_fallback` are removed. Core told; the
   other clients with the 0.98.0 notice.
   **0.98.0, sessions renew** (the maintainer, 2026-12-01, via Tizen: "The session should refresh on one device,
   until logged out, or the max session trip happens (min monthly, think its configurable)"). `PATCH
   /api/v1/session` with the bearer renews the caller's own session (same token): `expires_unix_ms = min(now +
   session.ttl_ms, created + session.max_lifetime_ms)`, replicated to every node as a mint is. Answers `200
   {"status": "ok", "expires_unix_ms", "renewable_until_unix_ms"}`; a revoked, signed-out or expired token is
   `401` as today. `session.ttl_ms` (30 days, the renewal window) replaces `anonymous_ttl_ms` (read as the old
   name once, with a warning); `session.max_lifetime_ms` (default 90 days, at least 30) is the absolute cap.
   Sign-out and revoke stay final. The mint (`POST /api/v1/session`) also answers `renewable_until_unix_ms`
   (the `_unix_ms` convention; the mint already sends `expires_unix_ms`). Core schedules the renewal (core
   `e3edfa9`, unpushed: renews at the lesser of a day and half the window, walks past 404/405); Core and Tizen
   told the contract; confirm to Core when 0.98.0 is built.
3. **Skip intro and credits, phase 2:** done and green on `feature/skip-segments-fingerprints` (`6b5084fe`); ships
   in the release after 0.97.0, once it has run on a node.
4. **The classifier and matcher:** the rest of `BACKLOG.md`, "Import" (episodes filed as films, specials by title).
5. **The repin** above: in 0.97.0 (item 1).
6. **The release** (`project_release_procedure`). The maintainer's gate rule of 2026-12-01
   (`CLAUDE-STYLE-2026.md`, Tests): the full local matrix (ASan, UBSan, TSan, fuzz, coverage, tidy, package) runs
   only for a minor release (x.y.0), once; a finding is checked by the one configuration that found it, never by
   rerunning the matrix. A patch release or a branch gets a release build and the suite on the cluster; its
   sanitizers run on GitHub CI, read when it ends, never watched. A new Dannan or Dagda only at a minor release or
   for a fix it carries. For 0.97.0: the one gate, then squash the port onto `develop`; GitHub CI green on `develop` (red since 2026-11-13 on the
   ingest/torrent ASan CHECK: ASan's registry overwritten, libtorrent the uninstrumented suspect); debs; tag; merge
   to `main`. Coverage at 0.95.5: 82.8% of lines; per file in `build/evidence/coverage-2026-11-23/list.txt`; untested (JSON `\u` escapes, FUSE chown/truncate/statfs, the remux packet
   path, WebVTT, playback rollback, media error answers, unmatched probing, acquisition file actions, Torznab).
7. **Report the Dannan and Dagda versions** in Status and the clients (`BACKLOG.md`, "Status and clients"); an API
   change, announced to Core and every client first. The catalogue's common error envelope (0.95.7) is held the same
   way (`CLIENT-CONTRACTS.md`).
8. **GoogleTest:** Macha's `MACHA_TEST` cases move on their own branch, one process per case, the count matching
   before and after; GoogleTest from Dannan's `dannan::testing` export.
9. **The stack audits** (`2026-11-20-duplication-audit.md`, `2026-11-20-no-special-node-audit.md`) and **the deferred
   API intents** (`2026-11-18-port-api-announcement.md`): through the coordinating session; on the maintainer's word.
10. **Macha's defects**, `2026-11-08-found-issues.md` in its order (24 and 23 fixed on the integration, item 1). 22 (`hosts_extents: auto` makes a
   node with disks cache-only when unreachable) waits: the maintainer, 2026-11-24, "revisit later".

**Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
corruption; a Macha restart on any live node; a USB disconnect on live-c.

## In flight (2026-12-01)

- **Repin done** (`4520edcf`): Dannan 0.12.2 / Dagda 0.5.0, suites 594 / 31 / 21; the status test's join race fixed.
- **Packaging done** (`cf103db1`): `debian/`, `tools/build-deb.sh`, `docs/packaging.md`; config.yaml; the `macha`
  service user; the allow_other check; the packaged web root. Built in a trixie container on build-2 against Dannan
  0.12.4 and plain Dagda 0.5.0 debs: depends `libdannan0.12 (>= 0.12.4)`, `libdagda0.5.0 (>= 0.5.0)`, lintian
  clean (CHANGELOG.md no longer taken as the Debian changelog).
- **Gate, 2026-12-01:** ASan/UBSan green (597 / 31 / 21). TSan found a playback lock-order inversion, the FUSE
  batch-identity recovery that published files empty, FUSE idle-accounting gaps and two test races; all fixed
  (the maintainer: fix first). `tests/tsan.supp` covers uninstrumented system libraries only. The rerun is green
  but for one known Dannan 0.12.x race (`TimeWait::poll` re-arm against cancel, `time_wait.cpp`), fixed in Dannan
  0.13.0: Dannan's, recorded, not suppressed. Fuzzing: six targets; fuzz_json found -0 written as `-0` (fixed).
- **Envelope:** prepared on `feature/catalogue-envelope` in the worktree ../macha-envelope (0.95.9 reverted, conflict
  resolved), uncommitted and unbuilt; ships only once web, Android TV and phone are told.
- **Announcements:** Core and Tizen were not running; the text to send is in CLIENT-CONTRACTS.md. Before any deploy.
- **Next:** the fuzz rerun and coverage, the commit, CI, the announcement, squash, merge, tag, deploy from the
  package with each node moved to the `macha` user.

## Waiting on the maintainer

- The word for the release (item 1, then item 6's gate).
- Where the Dagda 0.3.3 debs go (built by Dagda, local only).
- Carried, unchecked: the media-kind import hint; truncated pack records; the `*.pre-migration.*` archives; the
  replica journal reader with no writer left.

## The live nodes (read 2026-11-24; live-b and access 2026-11-29)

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
- **All three:** Macha under `/usr/local` with `libdannan.so.0.11`, `libdagda.so.0.4.0`, `dannan-custody`,
  `dannan-import-macha`, `dagda-migrate`; custody sealed by systemd-creds; DATA `/mnt/diskB/data`, cores to
  `/mnt/diskB/crash`. Playback diagnosis: `build/stutter/repro.py` (untracked) opens a session on any node and checks
  every fragment's fMP4 timing against the playlist. dht replicas 2, write_copies 1, metadata_write_copies 1, extent 4M; control store 8G;
  `collect_garbage: true`. Observations once a minute in `/var/lib/macha/observation/observations.jsonl`.
- **Deploying:** a tarball built on a Pi (`build/pi/macha_package.sh`) and an install script per release in the
  untracked `build/cutover/stage-<version>/`, one node at a time, waiting for health before the next.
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
shared by every session); build-4 left the build cluster and is live-c. No builds on the Mac. Claim per step, only
the cores the step uses, release when it ends.

build-2 holds the current tree `/home/maintainer/macha-repin` (`build`, 0.96.1, suite 584/584) and the prefixes
`/home/maintainer/deps/prefix-dannan-0.11.1` and `prefix-dagda-0.4.0`. Scripts in `build/pi/`:
`macha_repin_build.sh` (`J`), `macha_package.sh` (`S`, `B`, `V`, `DANNAN`, `DAGDA`, `OUTDIR`), `deps_repin.sh`,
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
