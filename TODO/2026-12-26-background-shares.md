# Law 2's background shares, for 0.98.0

Ruled by the maintainer (relayed 2026-12-25): "On by default, in next minor". The list of what is asked for is in `ACTIVE.md`. This file is the design.
Read in the code on 2026-12-26; slice 1 is written in the working tree on top of the recording layer, not built. "What is there
now" is the code before slice 1; with it, `collect_garbage` is true and `busy_bandwidth_fraction` 0.05.

**What is there now**
- `src/config.hpp`, `MaintenanceConfig`: `collect_garbage` false, `busy_bandwidth_fraction` 0.0 (rebalance and scrub only), `idle_bandwidth_fraction`
  0.10, `foreground_weight` 95, `repair_weight` 5, `cpu_target` 0.10. Bounds in `src/config_base.cpp` (~205, ~564): the weights refuse zero, the fractions do not.
- `src/cluster/store_node.cpp` (~109 to 131) hands them to Dagda when the node is built; `store_node_reload()` (~139) is what can change later.

**Slice 1: the defaults and the refusal of zero**
- `collect_garbage` true. Off stays possible and the start says so with a WARN.
- `busy_bandwidth_fraction` above 0; `busy_` and `idle_bandwidth_fraction` of 0 are refused by name. The default is 0.05: the same twentieth
  that `repair_weight` 5 to `foreground_weight` 95 gives repair, so all background work has one share while a viewer is there. `scrub_fraction` of 0 stops scrub for good, and an unscrubbed copy is owed progress (law 4), but it is scrub's only off switch and the trace tests use it, so it stays legal and the start says so with a WARN, like collection off.
- **Before any deploy:** a configuration file that says `busy_bandwidth_fraction: 0.0` makes the new build refuse to start. The two node fixtures in
  `tests/fixtures/node-configs/` say it, so a live node's file may. Read each live node's file, change it before the new build is put there, and name it in the
  deploy question. A file that says `collect_garbage: false` keeps it off: name that too.
- Red first: the default of each, each zero refused, the WARN. Then the fixtures, `docs/configuration.md`, `docs/{catalogue,durability,operations,storage}.md`,
  `macha.yaml.example`, CHANGELOG. Tests that build a `Config` in code now get collection: look at each that sets `garbage_grace` to 0 without `collect_garbage`.

**Slice 2: repair's share rises with its backlog, to a bound.** Macha cannot do it alone: `dagda::NodeReload`
carries only backends and cache (`store_node_reload()`), and `Repair` takes its weight when it is built (`dagda/store/repair.cpp:63`, read in Dagda's present
tree, not in 0.6.1's). So it hangs on the Dagda choice at the release, and goes to the maintainer with it: Dagda's 0.9.0 work has the shares.

**Slice 1b: sweeps run on a busy node too (written 2026-12-26, unbuilt).** `src/service/maintenance.cpp` set `garbage_due` and `gc_due`
only while `!busy`, so a node that is always busy never collects, however the option is set: a share of zero under another name. What was read:
- Dagda 0.6.1's gates (`dagda/contract/gates.cpp`) look at `garbage_due` and `gc_due`; `busy` only words the reason. So Macha alone decides, and nothing in
  Dagda has to change. Each sweep has a budget of its own (64 objects of DATA, 32 of CONTROL, 64 releases).
- Two things besides `!busy` stop it. `should_yield` (:481) is true at once on a busy node, so the DATA sweep would examine nothing. And every event
  moves `gc_quiescent_until` on by `foreground_quiet`, so a node that ingests without a pause never reaches the end of its quiet window.
As written:
- `BusyTurns` (`src/service/busy_turns.hpp`), on the pass's clock: a turn sweeps for at most `busy_bandwidth_fraction` of `interval` (50 ms by default),
  asked between objects, so each examines at least one. The rest after it is `(1 - f) / f` of what the turn took, never less than `interval`. What it
  took counts the inventory's rebuild, the dear part on a large library, as well as the sweeps and history truncation.
- An event puts collection off by one quiet window, a stream of them by at most five. What the window guards (bytes that arrived before the claim that
  makes them reachable) Dagda also guards by the grace and, at a grace of zero, its retry window.
- A busy node whose sweep is unfinished wakes for its next turn; a finished sweep, or one its gate refused, waits as on a quiet node.
- **Open:** the gates also want an inventory not rebuilt in this pass and not behind the generation known. Where commits come faster than passes both fail
  for ever. Measure how often a real ingest commits before adding anything for it.
Tests: `test_a_node_that_is_always_busy_still_collects` (red before: nothing goes), watching only and with a write between steps; and
`test_busy_turns_stay_within_their_share`. A deleted file's object takes two graces to go, one for its tombstone and one from when the node first saw it
unreferenced. Rebalance, retention compaction, pack compaction and scrub take `busy` through Dagda's `LocalTurnOptions`; that slice 1 is enough for them
at 0.6.1 is still to be confirmed.
Slices 1 and 1b are frozen as layer 11: `build/scratch/shares-tree`, red in `red/shares/`, `shares-go.sh` and `shares-run.log` (`shares bad=`).

**Slice 3: a repair turn that found nothing rests by the share (written 2026-12-26, unbuilt, frozen with layer 11).** The backlog's two patterns ("The
maintenance thread's CPU has no bound") both begin in Dagda, which mends them in its next line: the survey and inventory builds under the share, and the walk
through the list once per page of claims. Macha's own part is that `Maintenance::run` repeated the whole pass every `interval` on `more_work`. At 0.6.1
`Repair::settle` answers `more_work` for an unfinished claim walk alone, and a page of that walk is 16 claims. So:
- A turn found nothing when it settled `more_work` with its list complete, nothing in flight, no byte moved and no claim restored. Only that case rests.
- The rest is `rest_after` (`src/service/busy_turns.hpp`), which `BusyTurns` uses too: in proportion to what the walk and the transfer step took, at
  `busy_bandwidth_fraction` or `idle_bandwidth_fraction` as the pass was, never under `interval`. The idle share on an idle node, because the cost is
  time: a lap over 27,220 claims is about 1,700 turns, so at 0.6 s a turn (an estimate from the measured pattern, not a measurement) about three hours
  idle and nearly six busy, where it was under one. The walk finds claimed copies lost here that no list names. Measure both on a node before release.
- New lists from the survey end the rest at once; a plain event does not.
- Red first, on the stepped clock: `test_repair_turns_that_find_nothing_stay_within_their_share` (ten pages of claims, 600 ms a turn). Watch at the run
  whether the trace fixtures move, as an event inside a rest no longer starts a repair turn.
- **It does not bound the whole thread.** The survey's and the inventory's own CPU stay Dagda's until the repin; the test counts repair turns only.
- **The backlog figure for operators waits on Dagda** (read 2026-12-26). What a node should still copy is known only while the store plans a step (rank, room,
  what each peer holds: `repair_step` in Dagda's `store/distributed_store.cpp`); `missing_here()` counts everything not held here, owner or not, and
  the push lists count settled objects too. Neither 0.6.1 nor Dagda's head `da2dbe748` reports it, and working it out in Macha would be a second definition of
  placement. Dagda agreed (2026-12-26) and plans it for its 0.9.0, nothing for 0.6: objects and bytes, as the latest walk found them less what has landed since; partial, and said so, during a first pass, so 0 means quiet only beside a completed pass. So 0.98.0 on 0.6.1 ships without it. When it comes, the new status field is announced to Core and every client first.
