# Active tasks

Last updated: 2026-12-10, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

Build cluster (the maintainer, 2026-12-07): priority Dannan, Ilmarinen, Dagda, Manannan; Tir ML keeps 1 core per Pi;
yield a claim when the scheduler asks.
After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.

0. **Now: the 0.98.0 gate**, on Dannan 0.14.1 / Dagda 0.8.2 (resumed 2026-12-10, the maintainer via the coordinator).
   Branch `feature/stack-0.14` from `develop` (worktree `../macha-stack`), pushed. Release build and
   suite green against the installed debs: 605 + 32 + 21. Steps run one claim each, `-j2`, nice 19, with
   `build/gate-098/gate.sh`, copied with the sources to `/home/tom/gate-098` on build-1, build-2 and build-5 (logs
   in `logs/` there). Not on build-3 until its Dagda is 0.8.2. In order:
   1. **The TSan report, to prove** (queued, `build/wait-probe.txt`; 1 core, any machine; then queue build-1
      alone, 2 cores, for item 2). `media_playback/test_playback_probes_once_and_replays_idempotent_creates`: the
      owner frees a failed creation's exception at the end of its handler (`playback.cpp:4563`); the joiner read it
      in `rethrow_copy` (`:259`). By reading it is false: the joiner reads only while holding a reference, and the
      count that orders the free is inside uninstrumented libstdc++, whose frames TSan does not show, so
      `tests/tsan.supp` cannot match. Probe written, not run: `build/gate-098/eptr_probe.cpp` (`shared`,
      `annotated`, `separate`; build with `g++ -std=c++20 -O1 -g -fsanitize=thread`, run each mode, then again
      without TSan under ASan). Expected if false: `shared` reports, the other two do not, no violations in any. Candidate
      fix at the cause, no suppression: store a distinct copy in `IdempotentCreation::error` (`Impl::create`,
      `:3466`), so its last release is through the `shared_ptr`, which TSan sees.
   2. TSan again in full (520 cases passed before build-1 went down; its sanitized Dannan and Dagda are in
      `deps-tsan` there), then ASan+UBSan, lint, tidy, fuzz, coverage, package with lintian.
   3. **GitHub CI repaired** (the maintainer, 2026-12-10: "you need to fix Github CI so it works properly"; order:
      `lir-develop-cluster/build/github-ci-order.md`). Causes of the 2026-12-06 failures, from the logs: a
      clang-format violation in `media_engine.cpp` (`main` `30cfa293` and develop), then a clang-tidy finding in
      `http.cpp` (develop). Both were fixed on develop, whose latest run passed; `main` gets the fix with 0.98.0.
      Both workflows are restored on `feature/stack-0.14`, arm64 runner, packages from apt, `develop` and
      `main` only; CodeQL supports Linux arm64 since 2.27.0. **Left:** run both jobs' own commands in a
      debian:trixie container on a claimed Pi before develop is pushed; then watch the first run on each branch
      and report both to the coordinator. `ci/stack-packages` is superseded.
   4. **`LLMS.yaml` being written** in the root of `feature/stack-0.14`, by
      `lir-develop-cluster/build/llms-yaml-order.md` (model: `lir/LLMS.yaml`; check with check-jsonschema in a venv
      under `build/`, link from README, do not install). Facts checked for it: the HTTP API is plain HTTP on
      loopback by default and Macha serves no TLS (a proxy does); the node protocol is X25519, classical; the
      package is arm64 only; providers are TMDB, MusicBrainz, Cover Art Archive, Discogs and Open Library. Its
      path to the coordinator before the tag, and the three answers to the LLMS.yaml session.
   5. **The history rewrite** (the maintainer, relayed: "Rewrite all three"), after the gate, before the tag: live host
      names and private addresses out of history. The coordinator measured 8 commits in `TODO/` files, oldest
      `22ed1fab`, and 60 tags, 0.47.0 to 0.97.2. Search too for other public and private addresses, build node
      names, private domains and repository names, in every file version and message. Method from Ilmarinen; a
      separate clone; a local bundle of the old history, never pushed; prove every tip and tag identical outside
      the intended files. Ask the maintainer here before the force push, listing refs, tags, releases and pull
      request refs, with the command to switch the workflows off for the push.
   6. Tag 0.98.0, push to origin and the forge, the release page (notes only), stage the arm64 debs and send the
      coordinator their sha256s.
1. **Paused: P0, post-quantum cryptography** (`2026-12-06-pqc.md`, step 4's "Resume here" is the live list). HAProxy
   groups are deployed; the hybrid-only trial on live-a is done and relaxed again. Next: repin to Dannan 0.15.0 when tagged, then replace
   `src/crypto.*` with Dannan's adapters and `ClusterKey`.
2. **Paused, for the minor after 0.98.0:** `fix/fsync-metadata` (found-issue 29, `775cf661`, worktree
   `../macha-fsync`, green on build-5); issue 28's merge test on `test/crossed-moves` (`cad87b7f`, `../macha-crossed`);
   the config reader on `feature/stack-config` (its uncommitted 0.6.1 repin edits are superseded by 0.98.0's and
   are held untouched); `ci/stack-packages` is taken up by item 0.3.

**Who waits on what:**
- Later, Dannan 0.15.0 (`b4f9240`): `steady_time_source()` and `system_wall_clock()` go, clocks come through
  constructors; `237b3f2`: a cleanly stopped peer reads as whole. Ath's cutover notes: the Macha row of
  `lir-develop-cluster/TODO/ACTIVE.md`, to read in full then.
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
- 0.98.0 is on Dannan 0.14.1 / Dagda 0.8.2 with the dannan-libtorrent swap (the maintainer, 2026-12-07 and -08).
  Dagda 0.8.1 was never packaged; 0.8.2 is its library with a test fix.
- GitHub release pages for 0.97.1, 0.97.2 and 0.98.0, notes from CHANGELOG, no binaries (the maintainer, 2026-12-08).
- Hosted CI exists, on `develop` and `main` only, and passes (the maintainer, 2026-12-10: "There absolutely should be
  Github CI. But it should work properly."), replacing its removal. It is never the gate: the gate is on the Pis.
- Standing: LLMS.yaml in every release, changed with what it describes; it points, it does not contain (the
  maintainer, relayed 2026-12-10). Useful schema gaps go to the LLMS.yaml session by message.
- The stack on Dannan and Dagda is named the Tir stack (the maintainer, relayed by Dannan, 2026-12-10).
- No restart of Mimir, no node reboot and no package work that could restart it on a live node until its fix (the
  coordinator, 2026-12-10). Macha's own restarts are allowed.
- Dependencies are linked, never built from their sources (the maintainer, 2026-12-07): CI links the -dev packages.
  The one exception, recorded: the sanitizer build compiles Dannan and Dagda instrumented until their owners ship
  sanitizer packages (the maintainer chose to ask them). Nothing is vendored in the tree.
- Releases (the maintainer, 2026-12-07, relayed): a minor or patch is tagged as soon as its full gate passes,
  without his word; a major is his. Report the tag to the coordinator and stage the debs to `tomcully-apt/incoming`.
  arm64 only until he says otherwise.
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
