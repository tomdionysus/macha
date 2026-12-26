# Conforming to the cluster model (draft 4f)

The design is Dannan's: `dannan/build/cluster-design-draft4f-2026-12-26.md`, with its record of rulings in
`dannan/build/wt-develop/TODO/2026-12-25-cluster-model.md`, which wins where they differ. This file holds only what Macha does
about it. "Rn" is a round of the maintainer's rulings, relayed by the coordinator (LDC); section numbers are the draft's.

**Status, 2026-12-26: the plan is sent to LDC; no code is written.** The maintainer, relayed by LDC, 14:41Z: "build stop is lifted for
everyone - BUT the focus is on building out and integrating with the new Dannan/Dagda structure. All Tir projects must conform
to it ASAP. Everything comes through you. All questions are posed to me, here." So this work goes first, questions go to LDC, and
everything else in `ACTIVE.md` waits behind it. Nothing on the several-keys rule (4.7) is built until its model passes (R31).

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
1. **A head set aside is never dropped by age** (R13). Today `MetadataManager::truncate_history`
   (`src/metadata/metadata_manager.cpp:955`) calls `MetadataReplica::expire_set_aside` (`src/metadata/metadata.cpp:3053`), which
   erases it from the accepted heads after `garbage_grace`; `test_a_head_set_aside_for_the_horizon_is_dropped`
   (`tests/test_storage_metadata.cpp:1523`) asserts the loss. It becomes: kept until its content arrives or an operator ends it,
   and status says since when (the times are already in `metadata/set-aside.meta`). To check: `compact_history_if_safe` wants
   one head, so history may grow for as long as a head stands; and the reachability hold ("The small rule" in `ACTIVE.md`) must
   protect what the kept head names. Docs that state the drop: `cluster.md:31`, `metadata.md:38`, `operations.md:34`.
2. **A port for the cluster's standing** (founding id, list, member states and times), with a fake. It replaces "no bootstrap
   peers means I found": `src/cluster/local_state.cpp:20`, `MetadataReplica::adopt_committed_head_locked`
   (`metadata.cpp:2900`), `MetadataManager::discover_or_form` (`metadata_manager.cpp:1392`), `src/auth/accounts.cpp:43`,
   `virgin_follower` (`src/service/maintenance.cpp:292`), and `docs/install-linux.md` and `docs/configuration.md`. A new node
   waits and says which command founds. A node with old stores serves merged reads and writes, alone (R27, 4.4). This also settles
   node-equality gap 10 (`BACKLOG.md`).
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

- To the maintainer, through LDC: does this go into 0.98.0, or a later minor with 0.98.0 released first? Sent 2026-12-26. Until
  answered it is built on a branch of its own.

## Decisions

- Macha's answers on the drafts: 4b conditions (all taken), 4c two, 4d two (all taken), 4e and 4f no objection, no conditions.
- R9, R23 on file calls: O_EXCL, RENAME_NOREPLACE, XATTR_CREATE and XATTR_REPLACE are the node's own guard. EEXIST comes from its
  own view; the write is merged; two names made apart are both kept and reported.
- R24 to R26: a node never founds by itself, there is no "may found" flag, and there are no forks. Founding is an explicit,
  one-time act.
- R17, R27: a merged space needs no founding to be served from stores a node holds.
- R31: "Build stable parts, model 4.7"; "Hosts' agreement is enough".
- Admin interfaces are containers for that system's Tir Admin plugin and use the common component library. Macha has none;
  making one is new scope that needs the maintainer's direct word.
