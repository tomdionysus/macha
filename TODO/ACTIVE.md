# Active tasks

Last updated: 2027-01-01, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

Build cluster (the maintainer, 2026-12-07): priority Dannan, Ilmarinen, Dagda, Manannan; another project keeps 1 core per Pi;
yield a claim when the scheduler asks.
After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.
**In progress, 2027-01-01 (0.98.0 layers; the maintainer via LDC: "Resume, fixes first"):**
- **Now first: the intro scanner as 0.97.4** (Tom 01-01 "Now, and live early"). Worktree `build/wt-scanner`, branch
  `feature/intro-scanner` off tag 0.97.3, local only: 9110413c, f04c9eb3, 6b5084fe cherry-picked cleanly.
  - Done: release build + suite of the three on build-6, green 01-01 22:30Z (3/3 suites, 265 s; Dannan 0.12.4 and
    Dagda 0.5.0 built into `/root/macha-scanner/prefix` there; script `build/scratch/scanner/build.sh`).
  - Review found: the catalogue shard format goes 0023 -> 0024, unreadable by 0.97.3 (their catalogue writes fail while
    mixed, their GC holds via Reachability.complete, a restarted 0.97.3 node has no catalogue); every node swept every
    season in the same order (4x reads). A failed fingerprint is not retried until restart (left as is).
  - Done: the stagger (`season_walk_order` in skip_segments; node_services passes
    the node id to MediaInformationService) and `test_each_node_sweeps_the_seasons_in_its_own_order`. 01-02: red
    (the order ignoring the key: 3 rank checks and `firsts.size() > 1` failed) and green with `macha-tests --serial
    --filter <case>` on build-6, suite 3/3 (285 s); committed `021ba6d3`. Bump `78591675` (0.97.4: CHANGELOG names
    MCAT0024 and the rolling pass; libchromaprint-dev added to debian/control, both CI workflows and the quickstart,
    since the package built without it); branch pushed to origin. Deb `macha_0.97.4+git.g78591675_arm64.deb` built in a
    trixie container on build-6 (`build/scratch/scanner/deb.sh`; lintian clean; depends libchromaprint1) in
    `build/debs/0.97.4/`. **Rolling pass done 01-02 on Tom's yes** (`build/cutover/stage-0.97.4/node.sh`): live-a
    11:15Z, live-b 11:17Z, live-c 11:18Z, node-e 11:20Z; each health ok at 0.97.4, config kept (client_io_timeout_ms
    300000), web 200, all peers connected. After: all four 12800 catalogue items, no open conflicts; a burst of
    resolved `catalogue_root` merge conflicts while all four swept at start (11 on live-b in 15 min, then about 1),
    none open. The 0.97.3 deb is marked DO-NOT-INSTALL (no way back: MCAT0024).
    **Suspected loss, being checked (LDC 01-02):** merge_catalogue_snapshots returns {} when both sides changed one
    media_skip entry (catalogue.cpp:892-911); the root conflict is then pruned as superseded by the next ordinary
    catalogue write (prune_superseded_conflicts, metadata.cpp:691, via mutate_delta), dropping everything the losing
    side wrote since the ancestor, not only skip entries. fingerprint_media marks attempted before it fingerprints.
    Journals since 11:15Z: 69 catalogue_root conflicts recorded, 3 reconciled (against 3 and 1 in the day before).
    Items gone since the 01-01 13:20Z listing: 2 movies (Judex episode 10, Color Me Bad); their files are gone from
    the filesystem and no hint names them. Tom 01-02: "Files were deleted": both removals are correct, not losses.
    Owed: fingerprints made and now absent, dunfaire's journal, a losing root diffed against the live one, the
    setting that stops the sweep; then to Tom with a recommendation (a patch release now if loss is real). The fix
    (LDC's acceptance): reds for different items on two heads plus an upsert before repair, and for a skip entry on
    both sides; a write never discards a standing catalogue conflict; derived data merges by a fixed rule; attempted
    only for a lasting outcome.
    **Tom 01-02: "0.97.5 now", import paused at the job boundary (driver stopped 11:29Z, no ingest running; resume
    line in driver.log), and "You must also discover and fix all lost data on the live cluster."** LDC's order: (1)
    reds, fix, 0.97.5 (no stored-format change, so it can be undone; same root on every node; a one-item clash holds
    back nothing else; -Werror, platform check, suite once; diff and reds to LDC before the install request); (2) read
    one stopped node's control store (not live-a) during the install's own stop, read-only, tried first on a test store,
    its length in the install request; (3) a report of what differs, sorted into on-purpose / regenerated / really
    lost, with people's edits listed for Tom; (4) restore only the really lost, through the ordinary write path, on Tom's
    yes. Evidence: `build/scratch/merge-evidence/` (history copies every 3 min by keep.sh; 54 conflicts, 32 losing
    roots in losing-roots.txt; decoder catalogue_conflicts.cpp). Grace 30 days on all four (shards kept to about
    2027-02-01). Stores: live-a 7.3G, live-b 6.9G, node-e 628M, live-c 1.7G. LDC later: copy each node's control
    store during its own install stop (after the service is down; all four, live-a included, minutes in the request),
    keep the copies on the nodes, read them at leisure, union; remove after the restore. Fix design must say what
    happens when the merge's ancestor is compacted away (reconcile `continue`s, catalogue.cpp:1436-1439; once writes
    stop pruning such a conflict stands for ever): a third red for that. Design in a few lines plus the reds to LDC
    before the mend is written in full.
    **0.97.5 state (01-02, 13:05Z):** worktree `build/wt-merge`, branch `fix/catalogue-merge-loss` off 78591675,
    local only, nothing committed (Tom's rule: commit once the layer is green; LDC agreed). **Reds done and accepted by
    LDC** (log and patch in `build/scratch/reds-0975/`): R2 `test_a_skip_entry_changed_on_both_sides_merges_the_same_either_way`
    red at REQUIRE one.has_value(); R1 `test_a_catalogue_write_after_a_head_merge_keeps_both_sides` red at
    conflicts == 1; R1b `test_another_nodes_catalogue_write_after_a_head_merge_keeps_both_sides` same; R3
    `test_history_keeps_a_standing_catalogue_conflicts_ancestor` red at the ancestor after compaction; (5)
    `test_a_fingerprint_that_failed_once_is_tried_again` red at its 20s wait; R4a
    `test_a_returning_reconciled_conflict_leaves_the_catalogue_as_it_is` and R4b `..._keeps_a_later_change` red at
    REQUIRE conflicts == 1 (the union step). The deletion case `test_a_returning_reconciled_conflict_keeps_a_later_deletion`
    is an unregistered [[maybe_unused]] function (the framework has no DISABLED_). Red runs on mars `/root/macha-scanner`
    (b-macha, prefix; rsync the worktree there, build `--target macha-tests` -j1, run `--serial --filter <name>`).
    **LDC's order for the mend, commits made once all green, in this order:** (1) the reds; (2) the union: merge never
    fails, writes and head merges keep catalogue conflicts, history held for a standing conflict's ancestor, reconcile
    still one-stage: R4a and R4b must then fail at their LAST assertion (new root/dot; 60 s value back); if either
    passes, stop and tell LDC; this commit must never ship alone; (3) two-stage reconcile M = merge(ancestor, left,
    right), live' = merge(installed, live, M) with live winning unrevised values, and a reconcile equal to live writes
    nothing but removes the conflict: all green; (4) the sweep retry for (5): the delay through the scheduler or clock
    the service already has (no sleep, no new thread), growing to a cap on repeated failure, one failing episode not
    stopping the others (name the test that shows it, add it red first if none), at most one retry pending, stop
    cancels it; plus fingerprint attempted only for a lasting outcome. Then -Werror build, platform check, the whole
    suite once on the final head, the diff with counts to LDC, then the install request to Tom. If a red test's code
    changes after its red run, run it again without the mend and say so in the commit.
    **Progress (15:55Z):** all three mend steps written in the worktree. Full versions set aside in
    `build/scratch/reds-0975/full/` and `all-steps.patch`; the worktree holds step (2) only (`step1.patch`).
    - Step (2), the union, built and run on mars: R4a failed at its LAST check (line 964, the dot), R4b at its LAST
      (line 1009, 60 s back over 120 s), as LDC required. The old tests brought to the rules passed
      (three-way merge, root-follows-dot, storage_metadata 59/59). merge.cpp had been written against stack-config:
      `added_ns` and `articles` do not exist at 78591675 and were removed (carry them into 0.98.0).
    - R1's red was for the wrong reason: accept_commit merges the heads about 1 s later, so R1 wrote before any
      conflict existed. fork_catalogue now waits for the merge's conflict. That changes every red's code: all eight
      reds are being rerun at 78591675 from `build/scratch/reds-0975/tree-reds` (log `reds-rerun.log`). Say so in
      the reds commit.
    - R1b still red after (2): the one-stage reconcile drops the later write; step (3) fixes it.
    - Step (3) written: reconcile merges M over the ancestor, then M into live over the installed root (installed =
      left for a head-merge conflict, base otherwise) with live winning unrevised values; a result equal to live only
      removes the conflict (CatalogueManager::remove_conflict, root and dot untouched); old_artwork is live's.
    - Step (4) written: a thrown fingerprint is retried per file (1 s doubling to 10 min) while the season goes on;
      a thrown sweep is retried the same way; one pending retry time (skip_sweep_retry_at_) in the worker's existing
      wait; attempted only for a lasting answer. New red for the third property:
      `test_a_file_that_keeps_failing_to_fingerprint_does_not_hold_up_its_season` (red on the step (2) tree).
    - Docs in the worktree: docs/metadata.md (catalogue conflicts stand until reconciled; the two-stage merge),
      docs/catalogue.md (the fingerprint retry). They go in with the commits they describe.
    - Reds rerun at 78591675 with the fixed helper (`reds-rerun.log`): all eight red, R1 at 843/844 conflicts == 1,
      R1b 873-875 and its 60 s timeout, R2 387, R3 911-917, R4a 963, R4b 1007, (5) 1388, the new test 1434.
    - Full mend (steps 2-4) green on mars (`full-run.log`, `r1b-fix-run.log`): all eight reds, hydration_catalogue
      75/75, metadata_merge 21/21, storage_metadata 59/59, media_playback 27/27, service_root 19/19. R1b's 60 s was a
      test fault (nodes stopped by hand while the repair gates were shut); the stops are removed, R1b rerun red at
      873-875 without the mend.
    - Commits on `fix/catalogue-merge-loss` (local, unpushed): 109828dc the reds. The final file states are in
      `build/scratch/reds-0975/final/`; the worktree's catalogue.cpp/hpp hold the union step (from step1.patch).
    - Next: commit the union (catalogue.cpp/hpp step 2, metadata.cpp/hpp, the three adapted old tests from final/),
      build it and run R4a/R4b (last assertions) and the adapted tests once; commit two-stage (final catalogue.cpp/hpp,
      docs/metadata.md); commit the retry (media_information.cpp/hpp, docs/catalogue.md); -Werror build, platform
      check, suite once on the head; report to LDC with both test faults; the install request to Tom.
    **Install request must say:** until 0.98.0 something a person deletes from the catalogue during heavy writing can
    occasionally reappear, and deleting it again removes it (agreed known limit); no person-edit marker exists on items,
    so a person's edit can lose to a later automatic one at a higher revision (known limit for 0.98.0); it can be undone
    (no format change); the store-copy stop minutes; the mixed 0.97.4/0.97.5 roll stated from the code. keep.sh runs
    until all four are on 0.97.5. Chernobyl had no segments on any node at 12:00Z (5 catalogue_root lines in 25 min).
    **0.98.0 list, by name:** the conflict records the alternative root's dot, and
    test_a_returning_reconciled_conflict_keeps_a_later_deletion is registered with it.
    **Tom 01-02, into 0.98.0:** media marked segment-scanned or not, and a reset that queues a rescan; with the web
    client's per-source scan state (chapter, fingerprint: not attempted, in progress, done, failed, when; chapter count;
    post-credits as a kind). Contract to web client and Core before building. Next: watch the conflict rate
    settle; Chernobyl (season `tmdb:season:87108:1`) had no segments yet at 11:25Z, recheck with
    `build/cutover/stage-0.97.4/segs.py` on live-a; report to Tom (including that the yes was asked without saying
    there is no way back); tag and merge on his word; sanitizers on CI once it reaches develop (CI runs on develop and main only); carry into 0.98.0.
  - Web client skip button: committed, pushed, live deploy relayed (that session's). Phone client building press-only.
- Backup plan, the maintainer's answers: daily copies of state and `/etc/macha` on each node's diskB, 7 daily plus 4 weekly, the lock first, no media copy. The draft is `build/2026-12-29-backup-plan.md`, untracked. Losing every node loses `cluster.key` and the backups with it; told plainly, accepted.
- **Dropouts: fixed in `30257890`, pushed; combo 804/804, runtime 54/54; closed.** **Stopgap live** (Tom's yes,
  12-31 22:02-22:05Z): all four nodes `client_io_timeout_ms: 300000` in `/etc/macha/config.yaml` (old copy
  `config.yaml.before-stall-stopgap`). **0.98.0 install step:** back to 30000 (needs Tom's yes).
- **Now: recording (the tenth layer) on `30257890`.** Tree `build/scratch/rec2-tree` (three-way merge; one conflict kept
  committed plus a `recordings` CHECK).
  - Done: (1) the 10 changed or new cases in existing test files red once on `build/scratch/rec-red` (STEP=recred,
    log `build/scratch/recred-run.log`): all 10 red at their new checks, dannan_bridge's widened bound green, bad=0.
    Not yet reported to LDC. (2) The 137 new cases read (`build/scratch/rec-review-{A,B,C}.md`); list sent to LDC; LDC ruled.
  - Next: make the mends in `build/scratch/rec-mends.md` (the ruling, case by case), then the whole green once,
    layer-commit.sh (CHANGELOG by hand), push, combo once.
- **Docs: done, `e423401b` (pushed 01-01).** The recording layer takes its five doc files from
  `build/scratch/docs-merge`; LLMS.yaml gets version and checked_against 0.98.0 at release.
  Code findings from the audit, for Tom (report, not fixed): `debian/control` asks libdagda-dev 0.5.1..0.5.2 while
  CMake needs 0.6.1; profile API answers schema 3, stored 4; a recovery-key path used only by tests
  (`users.hpp:52-78`); a function-static in `macha_registrations()` (`dannan_bridge.cpp:394`, IoC); `network.*_no_progress`
  and `*_stall_notice` parsed but never passed to Dannan; `macos/macha.plist.example` names `macha.yaml`, logs to /tmp;
  `tools/gated-install.sh` of the tarball era; `device_reserve=false` leaves control's own state writes unreserved
  where state and DATA share a disk.
- **From the old roadmap (ROADMAP.md deleted 01-01):** distributed cache locality (rank sources for an extent by
  predicted delivery time from locality, bandwidth, latency and load; cache-only nodes as non-owning participants); a relay between two nodes that both accept no inbound connections, and local UDP
  server discovery for media clients; skip segments (intro, credits) from content; checkpoint-rooted journal-range
  catch-up for a replica far behind. None is scheduled.
- **Import from build-3's drive (Tom 01-01), in progress:** 1721 files, 1.16 TB, on build-3's `/mnt/sda` (ext4, rw),
  missing from the library (`build/scratch/lib-compare/`: `missing.txt`, `import-files.txt`, `drive.tsv`). Decisions
  (Tom 01-01): Macha ingest, not a raw copy into the mount (a copy would add release-name show folders beside the
  library's `TV/<Show>/Season NN/` and a case twin of `The Last of Us`); keys copied; extras, featurettes and Last of
  Us S00 stay out; one film first. Setup: live-a's new Ed25519 key is on build-3, restricted to `from=` live-a's four
  addresses (it sends from 192.0.2.5) and `nice 19 ionice -c3 rrsync -ro /mnt/sda`; the old file is
  `authorized_keys.before-macha-import`, restored at the end (LDC's scope: one direction only). live-a stages files
  in `/mnt/diskB/import`, bind-mounted at `/mnt/import` (a source root; the bind does not persist across a reboot).
  Trial done: Idiocracy (2006), rsync 1.05 GB in 62 s (about 17 MB/s), ingest job completed to
  `/Movies/Idiocracy (2006)/`, SHA-256 equal to the source, catalogued as `tmdb:movie:7512`, its profile probes, and
  live-b reads it. Running as unit `macha-import` on live-a: `build/scratch/import-driver.py` with
  `import-jobs.tsv` (875 jobs, films first: 45 folder jobs where a whole folder is wanted, 830 single-file jobs
  otherwise). It stages the next job while the current one ingests, retries a failed copy of the same job every
  5 min (rsync `--timeout=120`; never skips on), deletes a staged copy once its job completes, waits under 300 GiB
  free, resumes from `done.tsv`; log `/mnt/diskB/import/driver.log`. 48 done, none failed, at 18:52Z 01-01
  (restarted then at job 48). Rate about 12 MB/s (ingest is the slower step). build-3's wifi dropped 18:01-18:12Z and
  19:11-19:31Z (the scheduler cleared the claim then; retaken 19:32Z, the driver's retry resumed job 48); live-a reaches build-3 only at its wlan0 address. Stalled 01-01 23:49Z to 01-02 10:12Z at 56 done (build-3's wlan0 associated but reaching nothing; LDC reconnected it 10:09Z, cause unknown, may recur); moving again on Grey's Anatomy (job 57). LDC asks to be told after two failed retries in a row; a watcher on live-a wakes me then. Claim import on build-3 is 0 cores (Tom's order, below) until
  01-04 23:04Z (moved with LDC's word; an estimate). At the end: restore build-3's `authorized_keys.before-macha-import`, release the claim, rerun
  `compare.py`, check failures. Check: a file job's subtitles; the second replica reaching another site;
  `catalogue/hints?state=` seemed to ignore its filter (report, not fix).
- **Skip intro/credits "completely failed" (Tom 01-01), open, no cause found yet:** the server's `/segments` route
  comes only from chapters whose titles name a part (`skip_segments.cpp`); fingerprint intros
  (`feature/skip-segments-fingerprints` `6b5084fe`) and the container-clock fix (`feature/segment-clock` `add94cb1`)
  were never merged or tagged. Live: Black Doves answers credits; Cowboy Bebop, Andor, Ahsoka, Breaking Bad,
  3 Body Problem and BoJack answer none (no named chapters). live-b's haproxy shows clients calling the route
  every day since 12-02, and answers with segments on 12-30 (7), 12-31 (7) and 01-01 (1): the server answers
  as it did. Tom: web or phone, Chernobyl, "should skip by now". Chernobyl answers none (no named chapters);
  only the unmerged fingerprint work would find its intro. Neither the web client (source, dist, and live-a's
  /etc/macha/web) nor the phone client's source has any segments or skip code. Reported to Tom 01-01.
  Tom 01-01: fingerprint intros go into 0.98.0 (after the recording layer: rebase 6b5084fe, with
  `feature/segment-clock` `add94cb1` weighed alongside, red then green, a run on one node to scan the library);
  web and phone client sessions told to add a skip button on the same route.
- **Video corruption (Tom 01-01 ~18:48Z, first ever), open:** the one playback then was on live-a, media
  `macha:122be241...`, an existing library file (not imported), HEVC Main 10 1920x960, 2421711002 bytes, direct copy
  from 17:55Z, switched to transcode 18:47Z. No integrity, I/O or USB errors logged anywhere. live-a under-voltage
  warnings rose from about 3-8/h to about 200/h while the import ran (14:30Z on); `get_throttled` 0x50005 at
  18:50Z. Hypothesis (unproved): load-driven under-voltage on live-a. Waiting on Tom: title, client, moment; then
  verify live-a's stored copy and replay with live-a idle. Tom then ordered the import restarted; it runs.
- **Dannan 0.16.0 (information, Dannan 01-01, Tom's ruling):** a node refuses to join or restart unless its UTC clock
  is within the cluster's drift (2 s default) of a majority of the roster. When Macha repins to 0.16.0: every live
  node runs a synced chrony or systemd-timesyncd, and the deploy steps check sync before a start or restart. The
  refusal's evidence and the setting's key come with Dannan's design (`TODO/clock-at-join.md` in Dannan). The wait
  ends (the maintainer, Dannan `403f7fb7`): with no majority measured within `cluster.clock_join_wait_ms` (30 s), a
  node judges against those that answered, itself counted, or runs unchecked if none did. At the repin: Macha's
  tests of a node whose peers are away wait up to that bound for readiness, past their 10 s waits, so the test
  rigs set `NodeConfig::clock_join_wait` (or the key) to a few hundred ms.
- Docs commit `e423401b` pushed (docs, TODO, LLMS.yaml). Tom 01-01: a docs-only commit gets no build or tests.
- The dump tool's lock fix (`fix/metadata-dump-locks`, `2e214c4c`, `964563b2`; in `COMPLETED.md`) is held for 0.98.0
  (the maintainer, 2026-12-29): bring the two commits into 0.98.0; develop gets nothing now.
- Backups wait on Dagda (the maintainer chose "Ask Dagda for a live snapshot" over a daily rolling stop). Dagda took the request: an async `snapshot(target, deadline, executor, done)` on the running node, not in 0.9.0, placed by LDC and the maintainer. No live backups until it ships; then the backup step on it, and a restore drill on a build Pi copy.
- Dagda 0.6.1's source, for reading only: `build/scratch/dagda-0.6.1`. The node locks state, control and backends there (`dagda/node.cpp:233`).

**Standing rule (LDC, 2026-12-28): never give `macha-metadata-dump` `--objects` with a live node's store.** It opens a Dagda
`LocalStore` with no lock, whose start-up removes `.tmp` files and truncates an incomplete pack tail, which on a running node
may be a write in progress. Only on a stopped node or a copy. The read-only checks of 2026-12-28 and 29 are in `COMPLETED.md`.

**Then: finish and release 0.98.0** (the maintainer, relayed by LDC, 2026-12-26: "0.98.0 first"). It carries the live crash
fix: a JSON text nested more than 64 deep is refused (`8d775f06`). It is built on Dannan 0.13.1 and Dagda 0.6.1. Its later layers
are frozen in `build/scratch/*-tree` (this Mac only); each run script proves its layer red then green, and
a layer is committed from its frozen tree only when green, one after another ("0.98.0: the layers", below). A run starts
only when no priority session waits for that machine, and still yields when asked (the maintainer, relayed by LDC,
2026-12-26: "Start only when clear"; `build/scratch/clear.sh` checks it at the top of each run script; a run that exits 75
was refused by it and is queued again). In order:
1. The first layers. **Committed and pushed 12-30 (LDC's yes), in the frozen order:** step 1 and the small rule
   (`feature/cluster-model` `f354abcb`, `5357635c`; on `feature/stack-config` as `72ec78da`, `44c5f2ae`), then window
   `01e33d57`, sessions `c01b475d`, config `3d3e2c58`, inputs `6dc95116`. Counts in `COMPLETED.md`. The head `6dc95116`
   built whole and passed whole on build-1: macha-tests 749 of 749, macha-tests-runtime 48 of 48 (`combo-run.log`).
   - **ts committed** (`22a80a42`, pushed, LDC's yes). Its clean whole-tree run on build-1 is green and accepted by LDC:
     build 0, macha-tests 752 of 752, runtime 51 of 51 (`combo-ts-run.log`). The six new tests: libav_ingest
     test_both_containers_come_from_one_connection, test_a_container_wanted_later_starts_at_a_keyframe,
     test_a_refused_container_leaves_the_stream_to_the_other (runtime); live_session test_a_container_is_given_once_
     somebody_asks_for_it, test_a_container_that_does_not_fit_is_refused_alone; live_sessions
     test_a_refused_container_leaves_the_channel_open_in_the_other (macha-tests).
   - **api committed: e1973a82**, ACCEPTED by LDC (combo on build-3: build 0, macha-tests 759 of 759, runtime 51 of
     51, `combo-api.log`).
   - **playback ACCEPTED by LDC 12-31: e054a49a, 39896f98 (CHANGELOG restore), bf9a905e (the late-sound remux test
     restored under the new promise, renamed test_a_remux_whose_sound_begins_late_puts_the_time_before_it_in_its_first_
     segment; red at 911 with pb-search).** Combo on 39896f98: build 0, macha-tests 759, runtime 52; runtime whole on
     bf9a905e 53 of 53 (`pbkeep-run.log`). Logs: `pb-run3.log`, `combo-playback.log`.
   - **Places committed 12-31 (LDC's yes): `4853b679`**, pushed. All 21 reds accounted for (pl-run 11, close-wake hung,
     pl2 6, pl3 3, pl4 2; logs `build/scratch/pl*-run.log`). Seams: `LiveSessionMoments`, `LiveApiMoments`; `AtScopeEnd`
     in `tests/live_fakes.hpp`. No CHANGELOG entry, like the earlier live layers. Combo on `4853b679` (`combo-places.log`):
     build 0, runtime 53 of 53, macha-tests 769 of 770: `dannan_host/test_status_reads_the_nodes_threads_and_canonical_routes`
     failed at `test_dannan_host.cpp:391` (`REQUIRE(named("cluster-runtime"))`). Read, not yet proved: the name is
     entered from its own thread (`supervised.cpp:102`) and the test waits only for the two Dannan names before it, a
     start-order race in the test, not from places. Also seen: the supervised registry is a process-global (`registry()`),
     against the IoC rule. LDC ruled 12-31: (1) the test waits for all three names; (2) a forced red through a
     `before_runtime_body` moment handed to NodeRuntime by its ctor (no default; `[] {}` at the root), the test
     holding the runtime thread until Dannan's two names are in; (3) a commit of its own before channels, then the
     combo once on that head (770 of 770, runtime 53). The thread starter and the supervised registry are one IoC item
     after 0.98.0. **Committed `142553ba`** (pushed): the `before_runtime_body` moment, `tests/at_scope_end.hpp`; reds
     rt-mend at :411, rt-seam at :418 (`rt-run.log`). Combo on `142553ba` (`combo-runtime.log`): build 0, macha-tests
     770 of 770, runtime 53 of 53.
   - **Channels: committed `bcdaa05d`, pushed** (LDC accepted 12-31 after its review). Checks designed from the
     definition, each red once by its own hand-written break (17 of 17: `gap-pairs-15.txt`, `gap-pairs.txt`, logs
     `gaps-run.log`, `gaps2-run.log`), then green (macha-tests 14 suites, runtime 2, server). CHANGELOG merged by hand
     (one of the 18). **Combo green** on `bcdaa05d`: 803 of 803, runtime 53 of 53; reported to LDC.
   - `layer-commit.sh` now refuses a changed file among the 18 before staging (merge it by hand); red on a scratch clone
     (`build/scratch/lc-red`), accepted. `LC_REPO`, `LC_SCRATCH` point it and `treecmp.py` at a copy.
   - Later layers: make reds as patches the same way; copy the committed `test_libav_ingest.cpp` and
     `test_live_api.cpp` into each tree first (channels, places, recording and shares change libav_ingest: merge).
   - The mends (LDC's yes, 12-30): `copy_containers` in `libav_ingest.cpp` and `find('/')` in `live_api.cpp:163`, in
     every later tree and the main tree's working copy. `keep-run.sh` names each test in full in its binary and fails a
     name that matches nothing. Causes on the audit list (`build/scratch/audit-2026-12-29.md`).
2. `playback-go.sh` (the two playback faults), then `places-go.sh`, `channels-go.sh`, `recording-go.sh` (then the
   recording's adapter and wiring), `shares-go.sh`: each only when the one before is green and committed, as they share one
   directory on a Pi.
3. The release steps: the full matrix once (a minor); `LLMS.yaml` brought up to date; the notice to Core and every client;
   send LDC the gate counts and the diff. The tag, the merges to `develop` and `main` and the release need the
   maintainer's fresh yes; a deploy is a yes of its own. Push to GitHub only. Feature branches are committed and pushed
   freely.
4. After the release: GitHub CI and CodeQL read when they end (CodeQL #2 closes when the mend reaches `develop`); tell the
   phone client (session "Macha Phone Client") as each node reaches 0.98.0; tell Core when a node runs it, to run its
   contract cases.

**Releases:** the 4f line replaces Dannan 0.16.0 and Dagda 0.9.0 (relayed by LDC, 2026-12-26 16:00Z). Read every "0.16.0" and "0.9.0" below as that line.

**Next minor: conforming to the cluster model, drafts 4f and 4g** (4g answered up to entry 134 on 2026-12-26: no objection; Macha's conditions on 110, 124 and 128 are taken as entries 126, 128 and 132. Dannan's hold stands: build no engine change over several keys or sets) (`TODO/2026-12-26-cluster-model.md`). Step 2, the standing port, is written and
parked, unbuilt, in `../macha-cluster` and as `refs/scratch/standing` (local, never pushed).

**Open questions for the maintainer:**
- The 2026-12-11 plan for 0.98.0 on `feature/stack-0.14` is held in `2026-12-11-stack-0.14-plan.md`: none of its mends is
  on `feature/stack-config`. Among them, ruled or relayed into 0.98.0 at the time: the starting node (found-issue 25, "goes
  into 0.98.0", the maintainer, 2026-12-11, relayed), the author-change fix, the writer (30) and the sibling head (31). Port
  them into 0.98.0, take them with the next minor, or drop them?
- Which release takes the node-equality gaps (Owed, below).
- Whose `gfx/macha_logo.png` is (the coordinator asks).

**Who waits on what:**
- LDC: the review of the dump tool's lock fix; the backup plan's draft; the live nodes' firewall, which LDC applies.
- The maintainer: a fresh yes for 0.98.0's tag, merges and release, and for each deploy; the open questions above; which
  device on site-a's LAN retries with TLS 1.2 and older (the maintainer will find it).
- Dagda: repair's rising share and the backlog figure for operators (its 0.9.0), slice 2 of the background shares.
- Taliesin: the artwork resizer; its session waits for the maintainer to open it.
- Core: carries the live contract to web and Android TV when their sessions start.
- Dannan: its hold on the cluster model stands (no engine change over several keys or sets). The rest, from before 0.98.0
  was redefined, is under "After 0.98.0", "Waiting on the stack".

## 0.98.0: the layers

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
     `bash build/scratch/recording-go.sh` runs it (log `recording-run.log`, which prints `recording bad=`), only after the channels run has ended. Before it runs: its red is one overlay of five hand edits run
     together; split it into one hand-written break per new check, each run alone by full name (LDC's form, 12-31).
     **Rebased 01-01** onto `30257890` as `build/scratch/rec2-tree` (three-way merge per file: 68 copied, 9 merged, one
     conflict in test_live_channels_api's since-reset case, kept committed and given a `recordings` CHECK). 137 new cases
     in 12 new files. **LDC ruled 01-01:** no red run for the 137 (that would be a mutation run); they are proved by a
     reading review, with weak cases listed to LDC as findings to mend before the green. The 10 changed or new cases in
     existing files go red once on `rec-red` (30257890, the tests, bare declarations; STEP=recred). dannan_bridge's
     widened bound cannot be red there and is expected to pass. Then the whole green once, commit, combo. From now on a
     layer's tests are written and seen failing before its code.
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
- Dagda 0.9.0 (told 01-01, not yet written): `Control::ensure_local` gains `settle_absence`, asking every node twice;
  `settled` is proof that every copy is gone only when both rounds ran. Additive to contract 10; Dagda says when it lands.
- Dagda 0.9.0 (contract version 9), at its repin: a lease answer says how it settled (`lease::Settled`) and carries `proposed`; after
  `may_land` or `short_of_majority` ask `standing()` with it, and stop parsing `why`. Guide: its `docs/guide/leases.md`.
- CodeQL #2 (cleartext root password) is mended on this branch and stays open until it reaches `develop`.
- Remove `/home/maintainer/macha-rootpw` from every build node once the live plugins no longer build in it.
- The web and Android TV clients take the catalogue contract through Core, and no session of theirs is known (Core,
  2026-12-24): they do not compile against Core's develop until they take its title-articles change. `LLMS.yaml` at the release.
- The MCAT0023 reader goes once every shard has been rewritten. A rescan that gives a file a new item id dates it as newly
  added.

**Live nodes' firewall** (LDC applies it; the maintainer chose "Default-deny, per node", relayed 2026-12-25). Macha's answer is given:
missing from its first draft were UPnP replies (udp source port 1900 to random ports), IGMP and DHCP; 7437
open to any address; 7438 (plain HTTP behind the proxy) from the local subnet only, as a television uses it there; no router forwards it.
The phone client makes a typed bare name `http://name:7438`; https for DNS names is ruled (below). A new listening port in Macha is named to LDC before it is deployed.

**The forge is decommissioned and gone** (LDC, 2026-12-28): push to GitHub only; every "both servers" and "forge" in `TODO/` is
history. GitHub held every branch and tag on 2026-12-26. The maintainer had the redundant branches removed that day: `feature/book-converter`
(`910e21ba`, its one unmerged commit puts book conversion behind an interface) and `feature/catalogue-envelope` (`a2a6cb10`, its work is in 0.97.0). Both are in
`build/2026-12-26-removed-branches.bundle`, on this Mac only. The four other older branches were scanned whole, nothing new private found, and pushed.

## After 0.98.0

**Thread starter and supervised registry, one IoC item (LDC, 2026-12-31).** NodeRuntime starts its own jthread and
`supervised.cpp`'s `registry()` is a process-global holder. Both go together: an injected thread starter (the real
port) and a registry owned by the root; the `before_runtime_body` test moment then moves onto the starter's fake.
Beside them (LDC, 2026-12-31): `steady_time_source()` is a function-static, used by node_services and as a default
argument in `playback.hpp`; the root makes the TimeSource and passes it.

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
only holders; forced tests for the outbound-only owner and for the inbound flip not draining. After 0.98.0. It takes up
found-issue 22.

**Found on node-e, 2026-12-19, at one restart (the maintainer agreed they join the TODO).** After 0.98.0:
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

1. **Paused: P0, post-quantum cryptography** (`2026-12-06-pqc.md`, step 4's "Resume here" is the live list). HAProxy
   groups are deployed; the hybrid-only trial on live-a is done and relaxed again. Next: repin to Dannan 0.15.0 when tagged, then replace
   `src/crypto.*` with Dannan's adapters and `ClusterKey`.
2. **Paused, for the minor after 0.98.0:** `fix/fsync-metadata` (found-issue 29, `775cf661`, worktree
   `../macha-fsync`, green on build-5); issue 28's merge test on `test/crossed-moves` (`cad87b7f`, `../macha-crossed`);
   `ci/stack-packages` was taken up by the GitHub CI work of the held 2026-12-11 plan.
3. **CORS** (the maintainer, 2026-12-11: "Every API needs to do CORS"), after 0.98.0: Macha answers it itself today
   (`src/http/http.cpp`, any origin, preflight included). Take Dannan's, in its HTTP core from 0.16.0, and drop ours with
   that repin; write nothing new here. Each API is to require its own scope in the token: plan it with the same work.

(Written for the 2026-12-11 plan. 0.98.0 is built on Dannan 0.13.1 and Dagda 0.6.1: check which of their amd64 packages apt
serves before its amd64 run.) **apt serves the amd64 packages of Dagda 0.8.2, Dannan 0.14.1 and dannan-libtorrent 2.0.11-1** (checked 2026-12-11 00:40Z),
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

**Waiting on the stack** (as of 2026-12-11; read again at each repin):
- Dannan 0.15.0's partition counts votes (its `docs/guide/membership.md`, "Votes", "Partitions"): `membership::Partition`
  gains `reading`, `voting`, `departed`, `draining`; `majority` stays. A peer that stops on purpose reads whole, not minority,
  so a test that expects a minority after a stop changes. `stop()` may wait `NodeConfig::leave_notice` (1 s). `silent_vote_timeout`
  stays off. The stored roster becomes DNNAGR02 and reads DNNAGR01: an upgrade and rollback question for that repin.
- Later, Dannan 0.15.0 (`b4f9240`): `steady_time_source()` and `system_wall_clock()` go, clocks come through
  constructors; `237b3f2`: a cleanly stopped peer reads as whole. Ath's cutover notes: the Macha row of
  the coordinator's `TODO/ACTIVE.md`, to read in full then.
- dannan-tools was 0.14.1 on the live nodes on 2026-12-11, beside libdannan0.12 0.12.4: prove it reads 0.12.4's custody files
  before any hand-run command there.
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
- **The defects the 2026-12-11 plan found are held with it** (`2026-12-11-stack-0.14-plan.md`, "Open items of that plan"),
  among them the restore-from-copy fault (a node started from a copy of its state can lose acknowledged changes in
  silence, by reading; "first in the release after 0.98.0", the coordinator, 2026-12-11) and the build trees' stale
  `LibtorrentRasterbar_DIR`.
- **Exact-start remux, timeline shift** (the maintainer: "Try a timeline shift first"): an `elst` in the init with
  `media_time` = `seek_offset_ms`, behind a per-session switch. The probe (`build/exact-start/elst_probe.py`) showed
  ffmpeg starting at the request. Waits on Tizen playing the probe on the Samsung; the probe server has stopped, so
  serve it again on Tizen's word. Build into Macha only on a pass.
- **Later, in order:** the classifier and matcher (`BACKLOG.md`, "Import"); the catalogue error envelope
  (`../macha-envelope`, uncommitted, ships after web, Android TV and phone are told); Dagda's caught-up signal (read `peers_compared`); GoogleTest on its own
  branch; the stack audits and deferred API intents (on the maintainer's word); found-issues in order (22 is taken up by the outbound-only
  ruling of 2026-12-19 above; 26 left to Ath).
- **Owed:** the 0.97.0 notice to the web and phone clients (`CLIENT-CONTRACTS.md`); where the Dagda 0.3.3 debs go;
  unchecked carry-overs: the media-kind import hint, truncated pack records, `*.pre-migration.*` archives, the
  replica journal reader with no writer, the metadata `journal.log` reader with no writer (legacy to drop).
- **Dependency updates** (the maintainer via the coordinator, 2026-12-23: "At a low priority, update common packages and
  dependencies to their latest versions"): Macha's own third-party dependencies and GitHub Actions versions, audit
  before and after, on a branch with the usual gate; not Dannan, Dagda or the hosts' OS packages; report to the
  coordinator; a reachable fixed CVE goes to the coordinator at once. Its wait for the 0.97.3 deploy is over:
  all four nodes run 0.97.3 (2026-12-28).
- **Live streams** (the maintainer, 2026-12-20/21): live channels are built (inputs, window, sessions, channels, guide;
  `bcdaa05d`); recording is the layer in hand (Resume here). Later: tuners and scheduled recordings, cross-site fan-out
  and failover (the outbound-only rule), LL-HLS. Sources only without DRM and lawfully received.
- **Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
  corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Decisions that govern work
- **Fingerprint skip intros go live early (Tom 01-01, "Now, and live early"), superseding "Into 0.98.0".** Ported now onto
  0.97.3 as a patch release (branch `feature/intro-scanner`), then carried into 0.98.0; each deploy on his yes. Earlier: Chernobyl "should skip by now"; the chapter-only route cannot
  find its intro. He chose "Into 0.98.0" over after it. Web and phone clients are to add a skip button.
- **0.97.4 goes live in one rolling pass (Tom 01-02)**, no long one-node trial: the 0024 catalogue format is unreadable
  by 0.97.3, so a mixed cluster lasts only the minutes of the pass.
- **No way back from a stored-format change; mend forward (LDC 01-02, after the 0.97.4 pass):** once a node writes
  MCAT0024, 0.97.3 cannot read it, so a fault is fixed forward and 0.97.3 is never reinstalled. A stored-format change
  that rules out going back is named in the request for the yes, and belongs in a minor version, not a patch.
- **0.97.5 now, for the catalogue merge loss (Tom 01-02, "0.97.5 now"):** reds first, no stored-format change so it can
  be undone, nothing else in it; release build and suite on the cluster, rolling pass on his yes. The import pauses at
  the job boundary until it is live ("Pause at next job"). All lost data on the live cluster is found and restored
  (Tom: "You must also discover and fix all lost data"), by LDC's plan: store copies taken in each node's install stop.
- **Catalogue merge rules (LDC 01-02, accepted in shape):** the same inputs give the same root on every node; a
  one-item clash holds back nothing else; deleted-vs-edited keeps the item with a WARN; a conflict with no ancestor
  anywhere waits and is decided by the restore through resolve_conflict.
- **Catalogue conflicts stand until reconciled (LDC R4 ruling 01-02):** the head union always keeps them; a later
  root does not supersede one, since it still lacks the other side. A returning conflict costs an unwanted change
  (a deletion can come back until 0.98.0 records the alternative dot), never a lost write.
- **0.97.5 commit order (LDC 01-02, under Tom's commit-when-green rule):** reds, union, two-stage reconcile, sweep
  retry, as separate commits made once all are green; the red runs' logs kept; a red re-run without the mend if its
  code changes.
- **The intro sweep is staggered by node (Tom 01-02):** each node orders seasons by the hash of its node id and the
  season, so four nodes do not read and decode the same episode at once.
- **Import over cluster rules (Tom 01-01 18:52Z):** "This is not a core displacement thing. For this task, the
  cluster rules just have to deal." The import runs under a 0-core claim and does not yield or queue for cores.
- **Docs commits get no tests (Tom 01-01):** a docs-only commit gets no build or test run; unrelated work never
  waits on a job.
- **Import route (Tom 01-01):** Macha ingest from a staged copy, not a raw copy into the mount; extras,
  featurettes and Last of Us S00 stay out; one film first, then the rest without asking again.
- **Recording mends (LDC 01-01):** mends to weak cases are proved by reading, one sentence each in the commit naming
  the wrong code caught; no break runs. New cases that guard existing code (decider turns, cover) get one hand break
  each, run once. Timing cases use the design's bounds, never sleeps or retries; order is forced with a gate. Where
  code and design disagree the design governs (result_beats: lower object id), red first. Reason: Tom's
  red-green-refactor without mutation runs; single breaks are allowed (Tom, via LDC).
- **Dropout fix is the server's (Tom 12-31):** "Long body-stall limit" in 0.98.0; "No, server only": the web
  client's same-URL retry is not made now. Reason: Macha cut healthy streams; the client stays as it is.

- **New code's tests are proved by reading, not by breaks (LDC 01-01, recording):** cases written with their code get
  no red run (that is a mutation run, which Tom forbade); each is read against its promise, and any that could not
  fail on wrong code is mended. Reason: a red staged after the code proves nothing; in new work the test fails first.
- **A check red without a break takes none (LDC 12-31, stall layer):** a check that is red on today's code with no
  break needs no break of its own. Only a guard that passes on today's code gets one hand break. Reason: those
  breaks go beyond Tom's red-green-refactor.
- **Live stopgap for the dropouts (Tom 12-31):** `client_io_timeout_ms: 300000` on all four nodes until 0.98.0 ships
  `client_stall_timeout_ms`, then back to 30000 in the same install. Reason: the cuts hit viewers every few minutes
  and the fix waits for the release.
- No mutation runs, in any form or size (Tom, 12-31, relayed by LDC: "Mutation runs are brute force programming. It's
  stupid and wasteful. Don't do it."). Checks are designed from the definition and each is seen red once by its own break.
- LDC 12-31 (places): a race guard is never left without a red; force the order with an injected observation seam,
  never a log line (a reword breaks it). A timeout by the framework's 30 s case limit is a red only when said to have
  hung.

- **2026-12-31, LDC: a test is never deleted.** Reason: its input is a case someone found. When a promise changes, the
  input stays and its assertions move to the new promise, under a name that says so, with its own red.
- **2026-12-31, LDC: a pushed commit is never amended; a force push needs the maintainer's fresh yes.** Reason: others may
  have it; a fault in a pushed commit is put right by a commit of its own.
- **2026-12-30, LDC: two mutations failing at the same line are not told apart by the test.** Reason: the test then
  shows only that something broke, not which promise. Where it happens, an assertion that separates them goes in before
  the mend, and the test's reds run again.
- **2026-12-30, LDC (on Macha's objection): the MPEG-TS tables check is `opens_with_tables`, one definition, in
  `tests/synthesized_media.hpp`.** Reason: "the first two packets are PAT and PMT" fails on correct output, as libav writes
  the SDT first (mpegtsenc.c:1327, :1334 in 7.1.6); the ts layer's check allows that and nothing else before the tables.
- **2026-12-30, LDC: each red is a one-mutation patch, never a full-file overlay.** Reason: an overlay silently undoes
  every later change to the tree, so a red can fail or pass for another reason. The script runs `git apply --check` first;
  a patch that no longer applies is a hard failure, never a skip. The api reds are in `build/scratch/red-patches/`
  (one hunk each, checked); `mend-run.sh` moves to them after the current chain, and each later layer's reds
  (`red/playback` and the rest) are made patches before its run.
- **2026-12-30, LDC: an audit mend undone, the `id.find('/')` clause at `live_api.cpp:163`.** Reason: its red
  (`api-slash`) passed. The id taken from the path is used only as an exact key into the in-memory `std::map`
  (`viewers_.find(id)`, `live_api.cpp:249`; the map at `live_api.hpp:63`); ids are `hex(entropy_)` (`:189`), so one
  holding '/' never matches and gets 404 anyway. It reaches no store key, file path, log line or forwarded URL, so it was
  a dead guard. Removed in api-tree, every later tree and the main copy; `test_live_api.cpp:235-236` still hold the 404.
  Not in CHANGELOG: the clause was never released.
- **2026-12-30, LDC: every new check gets its own red; the flag stays.** Reason: a check never seen to fail proves
  nothing; ts-flag failed the cuts without a keyframe, and libav 7.1.6 forces the tables only before a video keyframe.
- **2026-12-30, LDC: the committed head is built and run whole, and a test changed after its red is run red again.**
  Reason: the live layers were frozen before step 1 and the small rule, so the combination had never been built; a
  test changed after its red has no red. Also: one mutation per red, each test named in full in its own binary.
- **2026-12-30, LDC: commit the six green layers; ts and api wait.** Step 1, the small rule, window, sessions, config
  and inputs, each red having failed on its own checks. MPEG-TS's test is written from the layer's promise, never from
  the flag. Reason: one ts red passed, so that layer is not proved.
- **2026-12-30, LDC: the three mends, on conditions.** The small rule's tests are settled from the rule's text, never from
  what the code does, the founder case kept as its own assertion, and each red fails on the rule's own check; every test
  name runs in the binary that holds it, and a name that matches nothing fails the run; `find` for `contains`. Reason:
  the tests and the run script were written in the Opus 5.6 window and had never been run.

- **2026-12-30, LDC: keep the frozen-tree order: commit nothing until the small rule is settled, step 1 included.**
  Diagnose the small rule, ts and api and report the causes before any mend. On the api layer the code changes, not the
  standard (C++20). Reason: the layers are frozen trees in order; a later commit over an unsettled one changes what it holds.

- **2026-12-29, the maintainer, through LDC: "Resume, fixes first"; the Opus 5.6 audit is accepted.** Work starts again after
  the stand-down of 2026-12-26, fixes before new work. Reason: the audit found damage on the live nodes (`build/scratch/audit-2026-12-29.md`), mended first.
- **2026-12-29, the maintainer: "Ask Dagda for a live snapshot"** for the backups' consistent moment, over a daily rolling
  stop of each node. Reason: the lock-first rule means a copy needs the running node's locks; a snapshot inside the node
  avoids downtime. Until Dagda ships it, no live backups.
- **2026-12-29, the maintainer: "Hold for 0.98.0"** for the dump tool's lock fix. Reason: the branch was cut from
  `feature/stack-config`, so a merge to develop would carry 398 unreleased commits and the new pins.
- **2026-12-29, the maintainer: daily backups of state and `/etc/macha` on each node's diskB**, 7 daily and 4 weekly, the lock
  first, no media copy (draft `build/2026-12-29-backup-plan.md`, untracked). Losing every node loses `cluster.key` and the
  backups with it: told plainly, accepted.
- **2026-12-28, LDC: `macha-metadata-dump --objects` only on a stopped node or a copy.** Reason: it opens the store with no lock,
  and its start-up can cut a write in progress on a running node.
- **2026-12-28, LDC: the forge is decommissioned; push to GitHub only.** GitHub held every branch and tag on 2026-12-26.
- **2026-12-26, the maintainer, relayed by LDC: "0.98.0 first".** The cluster-model work goes in the next minor, on its own
  branch. Reason: 0.98.0 carries the live crash fix. And: "Start only when clear": a run starts only when no priority session
  waits for that machine, and still yields when asked.
- **2026-12-25, the maintainer, relayed: "Default-deny, per node"** for the live nodes' firewall, which LDC applies. A new
  listening port in Macha is named to LDC before it is deployed.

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
  it asked for; a deterministic boundary keeps a resumed send byte-identical. (Since 0.97.3 the boundary comes from the
  injected entropy source, so it cannot be foreseen.)
- Mirror macha and dannan-libtorrent to the forge with every push, all branches and tags, no force, no
  `--mirror` (the maintainer): a copy off GitHub. (Superseded: the forge is decommissioned, LDC, 2026-12-28; push
  to GitHub only. The same holds for the standing order above wherever it names the forge or both servers.)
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
