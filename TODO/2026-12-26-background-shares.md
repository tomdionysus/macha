# Law 2's background shares, for 0.98.0

Ruled by the maintainer (relayed 2026-12-25): "On by default, in next minor". The list of what is asked for is in `ACTIVE.md`. This file is the design.
Read in the code on 2026-12-26; slice 1 is written in the working tree on top of the recording layer, not built.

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

**Slice 1b: sweeps run on a busy node too (designed 2026-12-26, not written).** `src/service/maintenance.cpp` (:414) sets `garbage_due` and `gc_due`
only while `!busy`, so a node that is always busy never collects, however the option is set: a share of zero under another name. What was read:
- Dagda 0.6.1's gates (`dagda/contract/gates.cpp`) look at `garbage_due` and `gc_due`; `busy` only words the reason. So Macha alone decides, and nothing in
  Dagda has to change. Each sweep has a budget of its own (64 objects of DATA, 32 of CONTROL, 64 releases).
- Two things besides `!busy` stop it. `should_yield` (:481) is true at once on a busy node, so the DATA sweep would examine nothing. And every event
  moves `gc_quiescent_until` on by `foreground_quiet`, so a node that ingests without a pause never reaches the end of its quiet window.
The design:
- One small value, on the pass's clock and tested by itself: may a busy turn start, how long may it last, when is the next. A turn lasts at most
  `busy_bandwidth_fraction` of `interval` (50 ms by default), asked between objects, so each turn examines at least one. The rest after it is
  `(1 - f) / f` of what it took, and never less than `interval`: a clock that has not moved would otherwise make the pass spin. What it took counts the
  inventory's rebuild as well as the sweeps, as that is the dear part on a large library.
- `garbage_due` and `gc_due` become "not busy, or a busy turn may start". A turn begun with nobody busy still yields as soon as somebody is.
- The end of a rest joins the pass's deadlines; a finished sweep (`time_point::max()`) still waits for an event.
- The quiet window: the first event of a stream starts it and a later one may put it off, but not without end. What it guards (bytes that arrived
  before the claim that makes them reachable) Dagda also guards by the grace and, at a grace of zero, its retry window. Use one bound, named in the code.
- **Open:** the gates also want an inventory not rebuilt in this pass and not behind the generation known. Where commits come faster than passes both fail
  for ever. Measure how often a real ingest commits before adding anything for it.
Red first, in `tests/test_maintenance_trace.cpp` on its stepped clock: a file deleted, `note_foreground_activity` before every step so no pass is ever
quiet, the grace passed: the object goes (red: it stays held). Then the same with an unrelated write at every step. And the value's own test: the share over a
long busy stretch is at most `f`. Rebalance, retention compaction, pack compaction and scrub take `busy` through Dagda's
`LocalTurnOptions` and earn `busy_bandwidth_fraction` there, so slice 1 is enough for them, to be confirmed at 0.6.1; `truncate_history()` (:535) is
`!busy` too and takes the same turn.

**Slice 3: the maintenance thread's CPU is bounded by the share**, counted on a stepped clock; no repeat of a whole pass that has nothing due; the backlog figure
an operator can see (`BACKLOG.md`, "The maintenance thread's CPU has no bound").
