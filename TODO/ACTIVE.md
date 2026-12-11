# Active tasks

Last updated: 2026-12-11, on `feature/stack-config`. **State a branch's content from its diff and a node's state
from its files, never from a prior note.** Alongside: `REFERENCE.md` (live nodes, builds, standing rules),
`BACKLOG.md`, `2026-11-08-found-issues.md` (Macha's defects), `COMPLETED.md`, `CLIENT-CONTRACTS.md`, the dated
plans, `archive/` (a record, not requirements). Hashes in `TODO/` from before 2026-11-25 05:00Z name pre-rewrite
commits; the maintainer's backups hold the maps.

## Resume here

Build cluster (the maintainer, 2026-12-07): priority Dannan, Ilmarinen, Dagda, Manannan; another project keeps 1 core per Pi;
yield a claim when the scheduler asks.
After a compaction, resume from this plan unprompted. Peer messages are not the maintainer's approval.

**In hand, in this order (2026-12-11 14:00Z).** Everything in a and b is written in `../macha-stack` and **not committed**.
- **No proof by repetition** (the maintainer, 2026-12-11; see the Decisions). Each mend has one test that forces its order, red
  without the mend and green with it, run once. Standing of the three:
  - *Starting node:* forced (the recovery held at its `metadata` stage by a `TestGate`). Nothing to do.
  - *Sibling head:* forced (the second head is accepted between two inventories; the mid-sweep case uses the trace's hook). Red
    seen on the old source. First green run (build-5, 13:58Z, 0 warnings): the revision, same-generation, behind, catalogue
    (15), unreconstructable (3) and unlink cases passed. Two findings, one cause: a commit moved the number **twice** (40
    commits, 80 moves, still 40 inventories; seven trace fixtures differed in that number alone, no decision of the collector
    changed). `accept_commit` dropped the replaced head and added the new one as two steps. Now it finds what is replaced
    first and changes the set once, so a read that fails halfway changes nothing. The fixtures' 33 inventory lines are N + 1
    (the number starts at 1 and the first head moves it). **Written, not yet built.**
  - *Writer:* **to rewrite in `tests/test_filesystem_fuse.cpp`**, no new seam needed:
    - `test_a_failed_writer_leaves_no_put_running` (now 100 rounds): this node's storage full, 2 commit workers, a
      `StandInPeer` whose put handler knows each put by the extent's id in its payload. The first extent's put is refused
      once its gate opens, the second is held at another gate. When one put is left active, the handle is let go: the old
      destructor stopped draining at the first failure and left that put running; the mended one leaves none.
    - `test_an_abandoned_writer_cancels_no_other_publication` (now 20 rounds and a race): the same peer, one extent in each of
      two handles with the same bytes, both held; the first handle let go, the second still has its put active; the gate opens
      with a put taken, and the second drains without an error. The reply's form is in `../dagda/dagda/store/messages.h` (from
      line 106) and `storage_server.cpp` (369 to 394, 492). One plain round without a thread keeps the read back.
    - Red runs, once each, in a private copy: the first case with the old destructor (`build/gate-098/put-red.py` must replace
      **both** loops, the cancel and the wait, by the old drain); the second with the destructor's cancel reaching every put
      (asked by the coordinator, 2026-12-11; or say why the old code cannot fail it).
    - The peer's answer to a put it takes is `MessageType::ok` with an encoded ticket; a handler that throws answers 500. Its
      host has 8 data workers, so a held put does not stop the next.
  - *Case 2* (a test's setup, no mend): waits on the counts of owed claims, a state and not a time. No repeats.
- **What the repeats had shown when the order came** (they had ended by themselves; not to be run again, and not evidence):
  two-handle case 10 of 10, case 2 45 of 45 with the longest wait 91 ms, `test_publication_writer_failure_stays_invisible`
  40 of 40.
- **Green on build-5 (13:16Z), on the source with a and the writer's mend:** 618 + 32 + 21, none failed (case 2 with its old
  setup). With the destructor's cancel taken out the silent-peer case hangs until the script's 60 s limit, as intended.
- **Nothing is running and no claim is held** (14:10Z). Next build: the writer's cases and the one-step head change, in
  `/home/maintainer/gate-098/heads-green` on build-5 or any free Pi; then the concerned cases once, the two collector cases
  included. The case both cases' files differ in is `build/gate-098/mid/test_maintenance_trace.cpp`.
- **The coordinator has accepted** (2026-12-11) the two writer cases' shape, under their present names. Nothing is owed for
  fuzz. Next to send it: the sibling head's green run, the writer's cases red and green, then the ordinary gate once.
- a. **The starting node** (found-issues 25): red on the old source, green with the fix, with the 409 case and both route
  cases; docs and CHANGELOG written. The answer is 503 `node_unreachable`, reason `node_starting`, `Retry-After: 5`: the
  published core charges any other 503 to the healthy relaying node. Two other cases failed in that suite run:
  - **Case 1, the failed writer** (found-issues 30; into 0.98.0 by the coordinator's word). The destructor cancels its own puts
    and waits for them. Red on the old destructor: 5 of 5 (four at `puts.active == 0`, one by signal 11). The coordinator's
    conditions are answered, by reading, and accepted or sent: the wait ends (a queued put never starts, a running one stops
    within 20 ms, the local disk's write of one extent is what is left); no handle outlives the store's stop; no other loop of
    the kind in `src/`; the cancel touches only the handle's own pending puts, of which a commit leaves none; a cancelled put
    leaves at most an unclaimed object for the ordinary sweep. Owed: the third case, and the cases under ASan and TSan.
  - **Case 2, `test_the_control_collector_keeps_an_unclaimed_namespace`** (5 of 45 alone): **answered by Dagda** (2026-12-11, by
    reading). The test's failure is its own setup's: the store pays the claims still owed for live tree nodes, rightly. The
    setup now waits until neither node owes a CONTROL claim (`store().control_owed_count()`) before it wipes the claims; it
    deletes no ledger file. The bound is 60 s, as the store
    retries its debts every 30 s; the case prints both counts and the wait, and fails there if a debt is left. Separately, two nodes **can** hand a swept object
    back to each other while a third is away (space and traffic, no loss, ends when the third returns or is forgotten).
    Dagda mends it in 0.8.6, test first; "Please do not build round it".
- **The sibling head and the collector (found-issues 31): into 0.98.0** (the coordinator, 2026-12-11), red test first, before
  step d. **Dagda's answer is in (2026-12-11, by reading): S is sound for both numbers.** Next: the red tests, then the mend.
  The coordinator's conditions:
  1. The number moves with the accepted set, under the same lock, only on a real change; nobody can read the new set with
     the old number. The inventory and the index of `maintenance_objects_cached` carry the number read before the walk.
  2. Keep what the numbers say today: a node that knows of a higher generation it has not accepted deletes nothing.
  3. A counter that starts again at 1 must never match something stored, nor look older.
  4. Tests: a second head accepted during a sweep, the object's claim withheld; one that replaces the first at the same
     generation between two sweeps; a node that is behind deletes nothing; the same head accepted again moves nothing. Say
     which can be green only on 0.8.5, and do not mark them passed on 0.8.2.
  5. A busy library must still finish a sweep: a case or a count showing that steady writes do not restart the inventory for
     ever. If they can, the figure goes to the coordinator before a remedy is chosen.
  Dagda's answer: deletion compares `inventory >= known` (gates) and stops a sweep at `known > inventory`; the rebuild and the
  union compare for equality, the union also takes `known > generation()` as behind; nothing is stored. Its conditions: read S
  before the heads the walk uses; move it at every head added, replaced, merged away or dropped, under the lock that makes
  the new set visible; `known_generation()` is called between deletes, outside `within_control_epoch()`, so it must be cheap
  and never hold the epoch's lock while waiting for the head set's if another path takes them the other way; start S at 1.
  Each move costs one rebuild, and a pass that rebuilds deletes nothing (as each new generation does today). The tombstone gate
  compares neither number, so `collect_garbage()` must commit against the state as it is then (it does: `mutate_delta`).
  **On 0.8.2 neither sweep asks again between deletes:** the mid-sweep case is tested on 0.8.5 only. Not covered by S + 1: a
  peer's head at our generation or lower that we have heard of and not accepted; claims and the grace protect there.
  **Written whole in `../macha-stack` (2026-12-11); nothing compiled or run yet.** S replaces `heads_revision_`'s old bump:
  - `MetadataReplica::note_heads_locked` moves S under `m_` when a head's hash, its set-aside state or its unreconstructable flag
    differs from what it last saw. It is called beside every change of those, since a throw between them would leave S behind.
    The states count because a repaired or taken-up head opens the sole-head gate again.
  - `generation()` is S. `known_generation()` is S, or S + 1 while a peer's generation is above ours ("behind" is read first).
  - `maintenance_objects_cached` reads S, then `local()` (`converged()` caches by generation alone), and is used again only at the
    same S. The catalogue's half takes its root from the same index; `maintenance_head()` is gone.
  - Both of Dagda's gates want a sole head, so several heads keep them shut; S moves when the set shrinks to one.
  - Red on the old source (2026-12-11, build-5): a sibling at the same generation leaves the inventory standing and unprotected;
    the old number moves when the same head is accepted again. Green there, as they guard what exists: a node that is behind,
    and the steady writes (40 commits, 40 moves, 40 inventories: one each, no restart without end).
  - Written, not yet compiled: `test_a_node_that_is_behind_deletes_nothing` (`tests/test_maintenance_trace.cpp`, through the
    collector), and `test_a_head_accepted_during_a_sweep_keeps_what_it_names`, which can be green only on Dagda 0.8.5, since
    0.8.2 does not ask again between deletes. That one is kept out of the release tree until the repin, in
    `build/gate-098/mid-sweep-case.cpp` (local); run on 0.8.2 once to see it red. `accept_sibling_head` is in
    `tests/test_support.hpp`.
  - Next: green on the mended tree, then the three suites, then the report to the coordinator.
  - To tell the coordinator, not mended here: a head set aside or not reconstructable leaves the release gate open, and only
    claims and the grace protect its objects. It is so today.
  0.98.0's notes: mended, with the versions that have it. The maintainer is to be told in the next summary.
- **Pushes to the forge are held** (the coordinator, 2026-12-11, from 13:18Z, until it says so): push to GitHub only, then
  bring the forge level. Both were level at `224b642c` (this branch) and `89d7203e` (`feature/stack-0.14`).
- **Signed `char` in Dannan 0.9.0 to 0.14.2** (the coordinator, 2026-12-11; `caspaxos.cpp` 902): where `char` is signed (x86-64,
  any Mac), a slot moved between replica sets commits names with a byte of 0x80 or more as absent. arm64 Linux is not affected.
  - Asked, by reading, after the mends: can our names hold such bytes; does anything of ours run as a node on x86-64 or a Mac;
    the same mistake in our own code. Answered to the coordinator 2026-12-11.
  - Found: neither Macha's `src/` nor Dagda (checked at `21b07b62`, not at 0.8.5's tag) names Dannan's agreement. Every node on
    record is an arm64 Pi (from records, not looked at). Dannan's `node.cpp` builds an `Agreement` in every node, ours with no
    genesis set and nobody proposing, so no name of ours is in it. The coordinator read Dagda's
    0.8.5 branch (`a6081514`): it does not use the agreement either, nor do its head spaces. The same mistake was not found in
    `src/`; `tests/` and `tools/` were not searched.
  - The hold on our amd64 packages is lifted (the coordinator, 2026-12-11): they wait only for their usual conditions.
  - Owed to the gate from now on: one run with `-fsigned-char` on a Pi, or a hosted x86-64 job whose failures are read.
    0.98.0's sanitizer round is not repeated for it.
- **The generation announcement, read, nothing run** (asked by the coordinator, 2026-12-11; report it with the mends, change
  nothing first):
  - It never comes before its state: `MetadataServer::accept_commit` announces after the replica has changed and written its
    heads under its lock, and a peer reads them under the same lock (`metadata_server.cpp` 94, `metadata.cpp` 3857).
  - Put right with no further write, for a higher generation: every heartbeat advertises it, reads refuse an older cache, and the
    collector counts as behind, so it deletes nothing.
  - Not put right by the maintenance pass alone, for a sibling at the same generation: the notice is sent once, to the peers
    connected then, and the advert does not differ. Also when the notice arrives and the peer cannot be read in that run:
    `discover_accepted_heads` logs the failure, the run counts as complete and its demand is spent. The next converging read
    (the cache lasts 250 ms), membership change or commit asks every peer again; a node nobody reads from waits for one.
  - Can it lose data: not by itself, by this reading. Until then the sibling's objects stand on claims and the grace alone,
    which is the gap already known for a head heard of and not accepted. So not for 0.98.0; a defect for the next release.
- The head set's number moves at most twice for a membership change (set-aside heads cleared, then set aside again), and not
  when a head that cannot be rebuilt is found so again: it compares states (`metadata.cpp` 3000). Read, not counted.
- b. **The workflows' package pins:** an apt preferences file in `ci.yml`, `codeql.yml` and `gate.sh package`, the exact
  dependencies in `deb.yml`; the install steps of all three pass in clean trixie containers with 0.14.2 on apt.
- c. **Suite green:** commit by named paths (starting node; writer; pins; the upgrade test's library log and the refused-store
  test's `unread` case with `docs/packaging.md`; case 2), push to both. File list and counts to the coordinator, with a (why
  `node_unreachable`; ask it to announce the reason to the clients) and b. Name the added mend to the maintainer again.
- d. New `macha.bundle` and `gate.sh` to all four Pis, then once each on the final source, a claim per step: tidy, lint, ASan
  and UBSan, TSan. Then delete `test/author-rotation` and `fix/author-change` on both servers, and the author worktree.

0. **Now: the 0.98.0 gate**, on Dannan 0.14.1 / Dagda 0.8.2 (resumed 2026-12-10, the maintainer via the coordinator).
   Branch `feature/stack-0.14` from `develop` (worktree `../macha-stack`), pushed. Release build and
   suite green against the installed debs: 605 + 32 + 21. Steps run one claim each, `-j2`, nice 19, with
   `build/gate-098/gate.sh`, copied with the sources to `/home/maintainer/gate-098` on build-1, build-2 and build-5 (logs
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
      workflow's steps too, which nothing has run: `hosted/run.sh ci|codeql|deb` in the gate directory on build-1,
      build-2 and build-5, made from the workflow files by `build/gate-098/hosted/make.rb` (`deb` on the 0.97.2 tag;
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
  (build-2 or build-5, which hold `deps-asan`), `gate.sh tsan` (build-1, `deps-tsan`). `macha.bundle` and `gate.sh` are
  on all four Pis. Not fuzz (no target reads a changed file), not coverage. Then delete `fix/author-change` and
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
      system's error, the file is unchanged, and the next open finds everything. **Written 2026-12-11, not committed, not run:** case `unread` of `tools/refusal-test.py`, stage 5. One start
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
- **Reopen on sight:** `credit wait abandoned`; `metadata merge recorded a conflict`; `RPC stalled (control)`; heap
  corruption; a Macha restart on any live node; a USB disconnect on live-c.

## Decisions that govern work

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
  Kept: `feature/catalogue-envelope` `a2a6cb10`, whose worktree `../macha-envelope` holds a staged, unfinished revert of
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
