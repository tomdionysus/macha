# Active tasks

Last updated: 2026-12-07, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.

1. **Now: finish 0.97.2.** Released on GitHub: `main` `30cfa293` "Release 0.97.2", tag `0.97.2`, pushed to origin
   and the forge. Gate: release build clean, suite 605/605, runtime 32/32 on build-5. The arm64 deb (lintian clean)
   is staged in `tomcully-apt/incoming/macha/0.97.2/`.
   - CI on `main` failed clang-format 19, then on `develop` clang-tidy; both layout-only, fixed on `develop`
     (`b2fd870d`, `1edc4fd7`). 0.97.2's sanitizer result: run 47725516141 on `develop` `1edc4fd7` green
     (format, tidy, release tests, ASan, UBSan; 2026-12-07). `main` stays red until the next release.
   - **Waits on the maintainer:** sign and publish the deb. Then `apt install macha` one live node at a time, health
     between; then COMPLETED.md, found-issues 0 and 27 "released in 0.97.2", merge `develop` into this branch, and
     delete `fix/split-ac3-seek`, `fix/http-multirange`, `docs/ath-map` and their worktrees.
2. **Then P0, post-quantum cryptography** (`2026-12-06-pqc.md`, step 4's "Resume here" is the live list). HAProxy
   groups are deployed; live-a runs the hybrid-only trial. Next: repin to Dannan 0.15.0 when tagged, then replace
   `src/crypto.*` with Dannan's adapters and `ClusterKey`.
3. **Then the config reader and 0.98.0** (below).

**Who waits on what:**
- The maintainer: sign and publish 0.97.2; the hybrid-only trial on live-a refuses one client address every 10 s
  ("no suitable key share"), one of his devices lacks X25519MLKEM768 (told, answer awaited); the config reader
  questions below.
- Dannan: the 0.15.0 tag, adapters and `ClusterKey`; the D1 range design note (If-Range does not matter to Macha,
  whose media are immutable).
- The coordinator: answers on the Dagda v20 draft. live-b is reachable only through its tunnel.
- Ath: the content identity hook interface, before Ath's step 3.
- Owed by Macha: the stutter repro and heap check on 0.97.1; the GitHub release pages for 0.97.1 and 0.97.2.

## Open items

- **Config reader questions (the maintainer):**
  1. Dannan 0.13.1 is the pin but no build Pi has it (build-2 has a 0.13.0 prefix; the Pis' system debs are 0.9
     to 0.11). Proposed: build a 0.13.1 prefix on a Pi from Dannan's tag, or he supplies one.
  2. Macha's ad-hoc flags (`--replicas`, `--extent-size`, `--mount`, `--cache-blocks`, `--write-stall` and the rest,
     `parse_config()` in `src/config.cpp`): proposed to drop them, so only declared settings carry flags and Macha's
     sections are file-only. Only `docs/quickstart.md` and `run-io-pressure.py` use them.
- **0.98.0 (the maintainer, 2026-12-02):** waits on the config reader and converter (steps 1-3 below), Dagda 0.5.1's
  tag and the Dannan 0.13.x / Dagda 0.5.1 debs (his). Carries `feature/segment-clock` (`add94cb1`, profile schema
  5), `feature/remux-unavailable` (`a392fca8`, `422 remux_unavailable`), `feature/session-renewal` (`3c94d564`,
  `PATCH /api/v1/session`) and `feature/stack-config`; each green alone, local only. Packages: arm64, amd64 (builder
  to ask), macOS (on the Mac, this release only). A minor: the full matrix once. His word covers merge, push, tag
  and the GitHub release. Owed then: tell Core 0.98.0 is built; the 0.98.0 client notice.
  - `feature/stack-config` done so far: pins Dannan 0.13.1 and Dagda 0.5.1, `refuse_unreachable_cluster = true`,
    `forget_after` at least twice `dead_after`; suite 598/598.
  - **Step 1, the reader:** `dannan::config::Reader` with `supervise::add_program_settings(reader, "MACHA")`;
    layers defaults, file, `secrets.yaml`, `MACHA_<KEY>`, `--<key>`; unknown keys warned. Node keys move to
    `cluster.*` (`state_path` to `cluster.state`, `key_file` to `cluster.key`, `node_name` to `cluster.name`,
    `bootstrap`, `custody.*`, `network.{listen,port,advertise}` to `cluster.listen.*`, `inbound_capable` to
    `cluster.listen.inbound` yes/no/auto, `failure_domain` to `cluster.domain`, `heartbeat_ms`, `upnp.*`,
    `connectivity_check.*`, `external_ip.timeout_ms`; `log_level` to `log.level`), taken only where given. Macha's
    flat keys: `plugin_path`, `ffmpeg_log_level`, `service_startup_*`, `rpc.*` timings, `rpc.connect_timeout_ms`,
    `rpc.max_frame_size`, `membership.dead_after_ms`, `membership.telemetry_interval_ms`; the `network` section
    goes. Macha's sections stay `Kind::node`, parsed by the existing `parse_*`. Dannan's headers for this are
    copied in `build/dannan-*.h`.
  - **Step 2, the converter:** old keys to new, shipped in the package, run from postinst with a backup.
  - **Step 3:** `main` on `run_node_program`; SIGHUP reloads, a second SIGTERM stops at once.
- **Exact-start remux, timeline shift** (the maintainer: "Try a timeline shift first"): an `elst` in the init with
  `media_time` = `seek_offset_ms`, behind a per-session switch. The probe (`build/exact-start/elst_probe.py`) showed
  ffmpeg starting at the request. Waits on Tizen playing the probe on the Samsung; the probe server has stopped, so
  serve it again on Tizen's word. Build into Macha only on a pass.
- **Later, in order:** skip segments phase 2 (`feature/skip-segments-fingerprints` `6b5084fe`, ships after a run
  on a node); the classifier and matcher (`BACKLOG.md`, "Import"); the catalogue error envelope
  (`../macha-envelope`, uncommitted, ships after web, Android TV and phone are told); Dannan and Dagda versions in
  Status (an API change, announced first); Dagda's caught-up signal (read `peers_compared`); GoogleTest on its own
  branch; the stack audits and deferred API intents (on his word); found-issues in order (22 waits: "revisit
  later"; 26 left to Ath); coverage (82.8% at 0.95.5) measured at 0.98.0's gate.
- **Owed:** the 0.97.0 notice to the web and phone clients (`CLIENT-CONTRACTS.md`); where the Dagda 0.3.3 debs go;
  unchecked carry-overs: the media-kind import hint, truncated pack records, `*.pre-migration.*` archives, the
  replica journal reader with no writer, the metadata `journal.log` reader with no writer (legacy to drop).
- **Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
  corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Decisions that govern work

- 0.97.2 is a patch now, with the AC-3 seek fix, the range fix and the Ath map (the maintainer): users get the seek
  fix without waiting for 0.98.0. A patch gets a build and the suite on the cluster; sanitizers on CI.
- Multi-range requests are served as `206 multipart/byteranges` per RFC 9110 (the maintainer): a client gets what
  it asked for; a deterministic boundary keeps a resumed send byte-identical.
- Mirror macha and dannan-libtorrent to git.tomcully.com with every push, all branches and tags, no force, no
  `--mirror` (the maintainer): a copy off GitHub.
- No GitHub purge of the commits the 2026-12-06 rewrite replaced (the maintainer): they go when GitHub collects them.
- The Ath map's work comes after the P0 steps (the maintainer); Ath's cutover migrates Macha's formats once, with no
  permanent old-format reader (no legacy before public release). Found-issues 26 is left to it: its code goes there.
- Media ids are kept across the Ath cutover (the maintainer): Ath names each piece by plain SHA-256 of its bytes and
  gives Macha a file's extent list on demand; the Dagda object id stays separate and opaque; clients are untouched.
- Relayed by Ath as the maintainer's rulings: plain SHA-256 piece names, no domain separation; the merged engine
  first; stable inodes, no hard links at first; Macha's policy and telemetry in its own Dagda state. Reason: pieces
  carry over unrewritten.
- Extent size: the cluster cuts at 4M as a maximum; Ath takes pieces of any length, so nothing to confirm.
- `hosts_extents: auto` behaviour (found-issue 22) waits (the maintainer, 2026-11-24: "revisit later").
