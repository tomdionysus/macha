# Conforming to the cluster model (drafts 4f, 4g)

The design is Dannan's: `dannan/build/cluster-design-draft4g-2026-12-26.md` (4f before it), with its record of rulings in
`dannan/build/wt-develop/TODO/2026-12-25-cluster-model.md`, which wins where they differ. This file holds only what Macha does
about it. "Rn" is a round of the maintainer's rulings, relayed by the coordinator (LDC); section numbers are the draft's.

**Status, 2026-12-26: the plan is sent to LDC; step 1 is written, not proved.** The maintainer, relayed by LDC, 14:41Z: "build stop is lifted for
everyone - BUT the focus is on building out and integrating with the new Dannan/Dagda structure. All Tir projects must conform
to it ASAP. Everything comes through you. All questions are posed to me, here." So this work goes first, questions go to LDC, and
everything else in `ACTIVE.md` waits behind it. Nothing on the several-keys rule (4.7) is built until its model passes (R31).

**Status, 2026-12-29:** that order is superseded. The maintainer, relayed by LDC, 2026-12-26: "0.98.0 first"; this work is the
next minor's, after 0.98.0, and it replaces Dannan 0.16.0 and Dagda 0.9.0 there. Only step 1 and the small rule go into 0.98.0
(`ACTIVE.md`, "Resume here").

## How Macha maps onto it

- Macha's folder tree and catalogue history stay its own merged data: no Dagda space, no decided keys that are known of.
- One Dagda domain, fixed, never ended, keeping the identity its stores have. Two object classes in it (R29): film data at the
  configured count, and control objects on every node. `hosts_extents: false` is a capability of the member's list record that
  the film class needs (4.1, 4.11).
- The domain's first object settings are named in the founding, or read from the nodes; the founding is refused where they
  differ (4.1).
- A write short of the copies asked for is taken and reported, never refused (3.4).

## Steps (each red first)

Needing nothing from Dannan or Dagda:
1. **A head set aside is never dropped by age** (R13). Written, not yet proved. `expire_set_aside` is gone; the head stays
   accepted until its content arrives, and `heads_set_aside_since_ms` in status says since when. History would then have grown for
   as long as one stood, so `compact_history_if_safe` now roots it at the working head and each head set aside. Still owed:
   - an operator's explicit act that ends such a head (R13), with its API and a word to the clients;
   - the small rule: written in the same worktree, on top of step 1, **unstaged and not built yet**. Nothing is deleted and no claim
     released unless exactly one head is accepted and it can be read (`MetadataReplica::collection_held()`, worked out under `m_`
     when asked; one WARN when a set-aside or unreadable head begins to hold and one when it stops). Asked in
     `src/ledger/macha_reachability.cpp`: `known_generation` answers the highest number, `release_head` none, `release` an
     incomplete answer, `within_control_epoch` false. `diagnostics.metadata.collection_held` is the answer at the last repair
     pass, since Status takes no lock. Tests: `test_a_head_set_aside_holds_claims_and_objects` (at the node; red with the old
     `macha_reachability.cpp`) and `test_collection_is_held_unless_one_head_is_accepted` (at the replica). Docs and CHANGELOG done.
   - then the operator's explicit act that ends a head set aside for good (an API change: Core and every client told first).
2. **A port for the cluster's standing** (founding id, list, member states and times), with a fake. It replaces "no bootstrap
   peers means I found": `src/cluster/local_state.cpp:20`, `MetadataReplica::adopt_committed_head_locked`
   (`metadata.cpp:2900`), `MetadataManager::discover_or_form` (`metadata_manager.cpp:1392`), `src/auth/accounts.cpp:43`,
   `virgin_follower` (`src/service/maintenance.cpp:292`), and `docs/install-linux.md` and `docs/configuration.md`. A new node
   waits and says which command founds. A node with old stores serves merged reads and writes, alone (R27, 4.4). This also settles
   node-equality gap 10 (`BACKLOG.md`).
   **Written, not built, parked for the next minor**: `refs/scratch/standing` in `../macha-cluster` (local; step 1 and the small rule
   are under it). `src/cluster/cluster_standing.hpp`: `ClusterStanding::place()` answers `waiting`, `member` or `founder`;
   `ConfiguredStanding` answers from the configuration, as now, until Dannan has the founded state (D1). It is handed to `Accounts`,
   `LocalState`, `LocalServices`, `MetadataManager`, `NodeServices` and `Service` (test instrument `standing`); `FakeStanding` and
   `tests/test_cluster_standing.cpp` test it. To do: clang-format; red (the old configuration tests put back) then green; docs
   (`metadata.md`, `cluster.md`, `TODO/2026-12-06-ath-map.md`; the install guide changes only with the founding act, D2). Not in it:
   `virgin_follower`, which needs no change; the list with its times (step 3); what wakes a waiting node when it is founded
   (now the repair retry).
3. **Collection asks that port** (R16): an unreferenced object goes only when every member has answered or was retired. After a
   founding again objects are kept 30 days (R28), with a notice before the first removal.
4. **Lateness in Macha's own history** (4.9): judged from the silent and retired times; an explicit "finished merging" answer to
   Dagda for a returning node, also when nothing was handed over.
5. **Accounts** (R13, R20): two accounts of one name made apart are both kept and reported; a retried creation carries the same
   identity; administrators and the sign-in method are cluster data from the founding, a node's setting seeding once.
6. Status, log text, install guide, configuration and upgrade notes, with each step. The upgrade notes say there is no way back
   after the first write on the new build.

Waiting for Dannan and Dagda, asked of LDC under these names:
- Dannan: D1 founded state and id with its events; D2 the founding acts; D3 the list with silent and retired times, and its
  subscription; D4 `former_member_joined`, `member_retired`, `member_gone`, `objects_due`; D5 a member's fields and capability;
  D6 whether `forget_after` and identity resets (both used in `src/cluster/dannan_bridge.cpp`) go.
- Dagda: G1 classes on write, reference and settings, read from an existing store; G2 the domain's identity kept at founding over;
  G3 collection held for every member, and the keep time; G4 a returning node's copies protected until the host answers; G5 the
  header to write fakes against.

## Live nodes

Nothing now, and nothing without the maintainer's own yes. Later, once (R14): all four nodes stop, the new build goes on all, all
wait, one operator act founds over the old stores; proved on a copy first. This is the one exception to rolling restarts. Before
the first write the old package is the way back; after it only a copy of each node's state, which loses what was written since and
needs the maintainer's word. What the new build does in place to the film stores is a question for Dagda.

## Open

- Founding over old stores, proposed by Dagda (relayed by LDC, 2026-12-26): object bytes, identities and keys are never touched; the
  act first runs read-only as the proof; at the act the old metadata is set aside whole and kept 30 days, nothing it names being
  collected; the way back is the old build over it, without what was written since. The maintainer accepts a revert that
  keeps the newer metadata aside ("Decisions"). Macha sets aside its own files (accounts, catalogue shards) in the same act. Still open: whether Dannan at the
  live nodes' pin opens over a binding file. Dannan says yes for 0.14.1 and 0.15.0 (relayed by LDC, 2026-12-26), read from its present tree; Macha's old build is
  on 0.12.4 (live) or 0.13.1 (0.98.0), so LDC is asked to have those two confirmed, and the proof on a copy (step 2's tests) must run the version live then.
  Two rules hold the new build to it: what the founding writes are files of their own, under names no released build opens; and until the layout move it never
  rewrites, renames or removes a file the old build owns. A node put back finds its state as at the act and joins as one that was away. A store is not read by
  the old build after its first write on the new one. Draft 4g's text that counts is Dannan's `6cbc000e`. The metadata's size on each live node was sent to LDC on 2026-12-26.

## Decisions

- A revert after founding over keeps the newer metadata aside, and that is acceptable (the maintainer, relayed by LDC, 2026-12-26 16:00Z).
  How, as Dagda now has it (relayed 2026-12-26; by reading only, nothing run): a rename is not enough, since the upgrade rewrites custody and appends to the
  journal, ledgers, heads' history and packs in forms 0.5.0 cannot read. So at the act, the node stopped, each node keeps a whole copy of its metadata, not of
  its objects; a revert moves the newer metadata aside whole, puts the copy back and holds collection until the operator has the report. Macha's
  conditions, sent to LDC: nothing the old metadata names is collected by the new build either while the copy stands, as the objects are not copied; the copy
  is flushed and read back before the new build opens the store, and the act is refused by name where there is no room; a restored writer never issues a
  write number twice, by a way that needs nothing of the old build. Dagda accepts all three (LDC, 2026-12-26; by reading only): while the copy stands a
  node frees nothing its old ledgers name, and nothing at all if they cannot be read; status shows the bytes held; an operator ends the copy; Macha names its own files to the act;
  and an empty file `author-chain-broken` in each directory under `heads/`, put there before the old build first starts, makes the node take a new writer
  identity numbered from one (read at 0.5.0 and 0.6.1). **That covers Dagda's commit numbers only. Macha's own counters (inode numbers, for example) go
  back with its files and are Macha's to answer: listed under "Macha's own files at a revert" below.** If
  the revert cannot be proved without the old build, it goes to the maintainer before any live act. To prove on a copy at the version live then, before any live act: the packs (the old
  build finds objects its ledgers do not name) and the writer counters. The binding and the store mark lie only at the top of the
  state and storage directories, which Dagda 0.5.0 does not list. The later move to layout v20 is a step of its own, taken when the operator says there is no
  going back: 0.5.0 refuses that layout, so no revert is offered after it. Every node or none.
- **Hold (Dannan, by LDC, 2026-12-26): build nothing that changes several keys or several sets** until LDC says it is over; the model broke section 4.7, and
  one break brings a removed value back. Macha builds nothing of the kind.
- Draft 4g, entries 120 to 125: Macha has no objection, with one condition on 124: a seeded administrator's id must not rest on the entry's place in the
  seed, as an edited file would give a removed id to another person, who could then never be seeded. Either the founding record carries the seed as read, or the
  id comes from the entry's own content. Dannan took Macha's condition on 110 (now entry 126); its wording in 4.7 was read (sha256 `ded9142444be5229`) and is what was asked for, but for its one exception, a store carried whole as 4.7's close states it, not checked. Dannan read
  0.12.4 and 0.13.1: neither sweeps the state directory, so the way back stands.
- Entries 126 and 127: no objection (sent 2026-12-26). Entry 128 meets the condition on 124: the id comes from the founding's id and the sign-in name.
- Entries 128 to 131 (text `f3dba9e4e561105e`): no objection, with a reading of 128, which Dannan took as entry 132: Macha's own users table counts as the old
  state's administrators, so an upgraded cluster seeds nothing from a file and carries the table over. The hold covers only the engine's own decided
  change over several keys or sets.
- **Break-glass (the maintainer, relayed by LDC, 2026-12-26 19:15Z: "Removal stops it"):** a node's settings never let in a token, credential or
  administrator its copy of the cluster data shows as removed. Macha keeps none in its settings (accounts are in the users table only; recovery is
  `macha-users` on a stopped node), so nothing changes here. It binds any such setting added later.
- Dagda, 2026-12-26: always name a register space's rule for concurrent writes. A space founded by a release up to 0.8.6 is opened as `later_write_wins`,
  from `Registers::defaults()` with only `concurrent` set; left unnamed on 0.9.0, an old cluster and a new one would follow different rules. A put against
  a removal: `dagda/build/dagda-put-vs-removal-1905.txt`, not read yet.
- The 4f line replaces Dannan 0.16.0 and Dagda 0.9.0 as releases (the same relay): the next minor repins to that line, and what other plan files
  expect of 0.16.0 and 0.9.0 is to be looked for there.
- 0.98.0 is released first, without this work, which goes in the next minor on its own branch (the maintainer, relayed by LDC, 2026-12-26).
  Step 1 and the small rule go in 0.98.0: both mend Macha as it stands and need nothing from Dannan or Dagda.
- D3, D4 and D6 are answered (LDC, 2026-12-26), declarations only. Dannan contract 2, `feature/contract-2` `ce92a524`,
  `build/wt-contract2/dannan/cluster/`: `list.h` has Retired with its silent and retired times, and Reach with last heard; `cluster.h`
  has the states, events and operator acts. Dagda version 10, `feature/cluster-contract` `6ed22b571`,
  `build/wt-contract/dagda/context_v10.h`. D6: `forget_after` and identity resets work until Dannan's step 7; then a member leaves only
  by the list (silent then retired, or an operator's word), so Macha stops deciding by its own timer, and an identity reset is the
  operator's "make this node new".
- The port answers one of three places and no more until step 3 needs the list. It is passed to each constructor that asks it,
  not hung on the node. A member alone never forms a namespace, whatever the port says: only the founder may take its own lack
  of history for the cluster's.
- The small rule's hold is worked out when asked, not kept as a flag settled at each change of the heads: the collector already
  takes the replica's lock for the generation, and one place then decides.
- It holds for any second accepted head, not only one set aside or unreadable: an inventory covers one head, so a head waiting to
  be merged is as unknown to it. This also covers a restart, with no change to what `set-aside.meta` does.
- History is compacted around a head set aside, not only when one head is held, since the head may now stand for ever. Two heads
  that may still merge keep their history as before.
- The work is on `feature/cluster-model`, from `feature/stack-config`, so either answer about the release stays possible.
- Macha's answers on the drafts: 4b conditions (all taken), 4c two, 4d two (all taken), 4e, 4f and 4g no objection, no conditions.
  With 4g (read at sha256 `6cbc000e`) went two remarks: the draft calls `timed_out` the one fault after which a write may yet land, while
  Dannan's `reason.h` says the same of `cancelled`; and the arrival of a fixed domain's identity should be told by an event, so that
  Macha opens the domain then and does not retry on a timer. Both are taken (entries 106 and 112): `cancelled` means nothing was sent,
  and any end after sending is `timed_out` with `not_known`.
- Entries 89 to 114 of 4g (sha256 `bfea9e73`): no objection, one condition on 110: a restored member's old store is silent for the
  set's registers only; its objects and merged items are still offered, and a register value the opening did not take is kept aside and
  told. Asked because Macha must not lose data where that member was the last holder. Dagda agrees; it is with Dannan.
- Entries 115 to 119 (sha256 `cbe832b1`): no objection. What an opening does not take from an adopter's state is handed over and told.
- "Older by stamp" is never proof that a write is earlier (lagging clocks, late writes kept as written): Macha uses `BroughtStanding`'s answer
  for each writer, "cannot be told" included (Dagda, 2026-12-26).
- A fixed domain that has not reached this node answers 503 by name, never 404 (Louhi's finding): the thing may exist. For step 3 on;
  Macha has no fixed domain today.
- Macha does not use the admin kit's `UserStore`: its accounts are its own, in its metadata.
- R9, R23 on file calls: O_EXCL, RENAME_NOREPLACE, XATTR_CREATE and XATTR_REPLACE are the node's own guard. EEXIST comes from its
  own view; the write is merged; two names made apart are both kept and reported.
- R24 to R26: a node never founds by itself, there is no "may found" flag, and there are no forks. Founding is an explicit,
  one-time act.
- R17, R27: a merged space needs no founding to be served from stores a node holds.
- R31: "Build stable parts, model 4.7"; "Hosts' agreement is enough".
- Admin interfaces are containers for that system's Tir Admin plugin and use the common component library. Macha has none;
  making one is new scope that needs the maintainer's direct word.

## Macha's own files at a revert

Read in this tree (0.98.0, unreleased) on 2026-12-26, from code only; each point is to be read again at the version live then and proved on the copy.
All lie under the node's state directory unless a setting moves them (`fuse.spool_path`, `fuse.operation_journal_path`, `ingest.staging_path`,
`streaming.temp_path`, the book conversions' cache, `metadata_store.path`): a copy of the state directory alone misses a moved one, so the act reads the configuration first.

| Files | What going back does | What the act must do |
|---|---|---|
| `metadata/` (checkpoint, journal, history, heads, set-aside, markers) | the metadata itself | moved aside whole and put back whole, on every node or none |
| `metadata/author.meta` | the author's sequence goes back with it, so new changes take numbers the newer metadata has used for other changes; if the two ever meet, one passes for the other and a write is lost | the node must author under a new id. The act leaves the marker file `metadata/author-chain-broken` with the copy put back: at its next change the node takes a new id, records it durably and then removes the marker (`reserve_mutation_dot`). Removing `author.meta` is not enough: a new id is then taken only where the head shows the node id as an author. Check that the version live then has the marker |
| `metadata.seed` | the last record, kept beside `metadata/` and not in it: left behind, it holds the newer record where a node recovers from it | moved aside with `metadata/` |
| `fuse-spool/`, `operations.log` | the journal says what was published; beside older metadata it would call changes done that are not there. The namespace sequence starts above both the journal's and the metadata's, so it needs nothing | drain it before the act; then it goes back with the metadata, never alone |
| inode numbers | given out afresh at each mount from the journal's highest; nothing keeps them past the mount | nothing |
| `users/users.bin`, `sessions/sessions.bin` | a removed account, an old password or a session signed out since the copy comes back | keep the newer files if the old build reads them; else end all sessions and tell the operator which accounts changed |
| `torrent/` (jobs, intents, resume), `ingest/jobs.json`, `tmp/ingest` | finished or cleared jobs come back, their sources perhaps gone | to read: what each does with a job whose source is missing |
| `catalogue/` (hints, scanner state), `media-information`, `availability/`, `playback/transcode-rates.json`, `book-conversions`, `observation/` | work repeated, or a cache rebuilt | nothing; `scanner.state` is best left out, so the library is scanned |
