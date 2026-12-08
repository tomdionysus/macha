# Active tasks

Last updated: 2026-12-07, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

Build cluster (the maintainer, 2026-12-07): priority Dannan, Ilmarinen, Dagda, Manannan; Tir ML keeps 1 core per Pi;
yield a claim when the scheduler asks.
After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.

0. **Now, alone: 0.98.0 on Dannan 0.14.1 / Dagda 0.8.1** (the maintainer via the coordinator, 2026-12-07: every
   project gets up to date on Dannan and Dagda; other new development paused). Branch `feature/stack-0.14` from
   `develop` (worktree `../macha-stack`): pins, the dannan-libtorrent swap (Boost 1.92), packaging, docs. Building
   on venus against Dagda 0.8.0's debs unpacked until 0.8.1 is staged (Dagda builds it now). Commits `9d734eab`
   (repin, release build green unchanged) and `984da965` (hosted workflows removed). `bf01185d` keeps two node
   behaviours Dannan 0.13.0 stopped supplying (founding-node refusal; forget_after floor). Release suite green on
   saturn: 605 + 32 + 21. Next: Dagda 0.8.1 staged, then rebuild, full gate, tag, stage, tell the coordinator. Then the full gate,
   tag 0.98.0, stage the arm64 debs to tomcully-apt/incoming, tell the coordinator. Everything below is paused;
   `feature/stack-config` (0.6.1 repin uncommitted, config reader) is held and not extended.
1. **Paused: P0, post-quantum cryptography** (`2026-12-06-pqc.md`, step 4's "Resume here" is the live list). HAProxy
   groups are deployed; the hybrid-only trial on live-a is done and relaxed again. Next: repin to Dannan 0.15.0 when tagged, then replace
   `src/crypto.*` with Dannan's adapters and `ClusterKey`.
2. **Meanwhile, `fix/fsync-metadata`** (found-issue 29, the maintainer's word; worktree `../macha-fsync`):
   `775cf661`, green on venus (2026-12-07): the new test, `filesystem_fuse` 29/29, clang-format clean, no clang-tidy
   finding on changed lines; ships in 0.98.0. Correction to issue 29: creates and renames are already
   journalled with fsync before they return; the gap was fsync not waiting for them to publish, a no-op on
   read-only handles, and no `fsyncdir`. Issue 28's merge test is on `test/crossed-moves` (`cad87b7f`, worktree
   `../macha-crossed`): `metadata_merge` 22/22 on venus, format and tidy clean; ships in 0.98.0.
3. **Then the config reader and 0.98.0** (below). `feature/stack-config` has `develop` (0.97.2) merged
   (`f2e80813`). The repin to Dagda 0.6.1 on Dannan 0.13.1 (CHANGELOG read: nothing breaking) is uncommitted, its
   release build and suite running on venus against the debs; commit when green, then start step 1.
4. **`ci/stack-packages`** (worktree `../macha-ci`, from `develop`, pushed, no PR): CI and CodeQL install
   `libdannan-dev` and `libdagda-dev` from the apt repository (`687873e5`, `8f8de29e`); only the sanitizer step
   still clones and builds both, instrumented, until sanitizer packages exist. Reaches `main` with the next release.

**Who waits on what:**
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
  found-issue 0; the 0.98.0 GitHub release page at its tag (0.97.1 and 0.97.2's made 2026-12-08). `main`'s CI stays red until the next release.

## Open items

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
  later"; 26 left to Ath); coverage (82.8% at 0.95.5) measured at 0.98.0's gate.
- **Owed:** the 0.97.0 notice to the web and phone clients (`CLIENT-CONTRACTS.md`); where the Dagda 0.3.3 debs go;
  unchecked carry-overs: the media-kind import hint, truncated pack records, `*.pre-migration.*` archives, the
  replica journal reader with no writer, the metadata `journal.log` reader with no writer (legacy to drop).
- **Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
  corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Decisions that govern work

- Found-issue 28 (crossed directory moves) is left to Ath (the maintainer, 2026-12-07), as 26 is: Ath's merged
  engine defines it and replaces Macha's merge at the cutover. Macha adds only a merge test documenting today's result.
- Found-issue 29: `fsync` is fixed to make a handle's create or rename durable (the maintainer, 2026-12-07), on its
  own branch for 0.98.0; the 25 ms write-acknowledgement batching stays, as fsync is the durability promise.
- Dannan 0.13.1 comes as a deb (2026-12-07), not a prefix built on a Pi: the branch builds against what nodes will
  install. 0.98.0 pins Dagda 0.6.1 (the maintainer, 2026-12-07): there is no Dagda 0.5.1, and 0.6.1 is the Dagda
  built on Dannan 0.13.
- 0.98.0 is on Dannan 0.14.1 / Dagda 0.8.1 with the dannan-libtorrent swap (the maintainer, 2026-12-07, overriding
  the audit's case for 0.13.1 / 0.6.1): every project up to date on the stack first.
- Dagda 0.8.2, not 0.8.1 (the maintainer, 2026-12-08): 0.8.1 was never packaged; 0.8.2 is its library with a test fix.
- GitHub release pages for 0.97.1, 0.97.2 and 0.98.0, notes from CHANGELOG, no binaries (the maintainer, 2026-12-08).
- No hosted CI: `.github/workflows` removed on `feature/stack-0.14` (the coordinator, 2026-12-07, under the arm64-only
  ruling; the repin broke the amd64 build). The Pi gate with `tools/ci.sh` is the gate.
- Dependencies are linked, never built from their sources (the maintainer, 2026-12-07): CI links the -dev packages.
  The one exception, recorded: the sanitizer build compiles Dannan and Dagda instrumented until their owners ship
  sanitizer packages (the maintainer chose to ask them). Nothing is vendored in the tree.
- Releases (the maintainer, 2026-12-07, relayed): a minor or patch is tagged as soon as its full gate passes,
  without his word; a major is his. Report the tag to the coordinator and stage the debs to `tomcully-apt/incoming`.
  arm64 only until he says otherwise; no hosted CI for amd64.
- Dagda runs the collector, always; no client runs its own (the maintainer, relayed by Dagda 2026-12-07). Macha's
  owner pass through `Node::collector()` moves into Dagda's maintenance, its `ReachabilityProvider` kept, when
  Dagda sends the shape.
- Macha's ad-hoc command-line flags are dropped (2026-12-07): only settings declared to Dannan's reader carry
  flags; Macha's sections are file or `MACHA_<KEY>` only. `docs/quickstart.md` and `run-io-pressure.py` move to a
  config file in step 1.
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
- Ath's hooks are settled (Ath `d8d60e7`, `TODO/2026-12-07-hooks.md`, from Macha's review 2026-12-07): read observer
  (coalesced per handle, order kept, no purpose field; Macha keeps its playback tag); tree-diff feed by
  acknowledgement with a stored resume token; one idle clock, libath's, Macha notes HTTP playback reads via
  `note_activity`; liveness from the application root, with `stage(ObjectId)` pins replacing Macha's staging and GC
  root epoch for uncommitted artwork; the root is Macha's catalogue pointer and dot plus conflict alternatives
  (64 KiB ample), committable alone; Macha's pure merge takes the changed side, else a deterministic pick with
  alternatives, refusing only an unknown version; its reconciler resolves them by an ordinary commit.
- `hosts_extents: auto` behaviour (found-issue 22) waits (the maintainer, 2026-11-24: "revisit later").
