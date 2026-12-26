# Law 2's background shares, for 0.98.0

Ruled by the maintainer (relayed 2026-12-25): "On by default, in next minor". The list of what is asked for is in `ACTIVE.md`. This file is the design.
Read in the code on 2026-12-26; nothing is written yet.

**What is there now**
- `src/config.hpp`, `MaintenanceConfig`: `collect_garbage` false, `busy_bandwidth_fraction` 0.0 (rebalance and scrub only), `idle_bandwidth_fraction`
  0.10, `foreground_weight` 95, `repair_weight` 5, `cpu_target` 0.10. Bounds in `src/config_base.cpp` (~205, ~564): the weights refuse zero, the fractions do not.
- `src/cluster/store_node.cpp` (~109 to 131) hands them to Dagda when the node is built; `store_node_reload()` (~139) is what can change later.

**Slice 1: the defaults and the refusal of zero**
- `collect_garbage` true. Off stays possible and the start says so with a WARN.
- `busy_bandwidth_fraction` above 0; `busy_` and `idle_bandwidth_fraction` of 0 are refused by name. The default is 0.05: the same twentieth
  that `repair_weight` 5 to `foreground_weight` 95 gives repair, so all background work has one share while a viewer is there. `scrub_fraction` of 0 stops scrub for good, and an unscrubbed copy is owed progress (law 4), so it is refused too unless a reason against it turns up.
- **Before any deploy:** a configuration file that says `busy_bandwidth_fraction: 0.0` makes the new build refuse to start. The two node fixtures in
  `tests/fixtures/node-configs/` say it, so a live node's file may. Read each live node's file, change it before the new build is put there, and name it in the
  deploy question. A file that says `collect_garbage: false` keeps it off: name that too.
- Red first: the default of each, each zero refused, the WARN. Then the fixtures, `docs/configuration.md`, `docs/{catalogue,durability,operations,storage}.md`,
  `macha.yaml.example`, CHANGELOG. Tests that build a `Config` in code now get collection: look at each that sets `garbage_grace` to 0 without `collect_garbage`.

**Slice 2: repair's share rises with its backlog, to a bound.** Macha cannot do it alone: `dagda::NodeReload`
carries only backends and cache (`store_node_reload()`), and `Repair` takes its weight when it is built (`dagda/store/repair.cpp:63`, read in Dagda's present
tree, not in 0.6.1's). So it hangs on the Dagda choice at the release, and goes to the maintainer with it: Dagda's 0.9.0 work has the shares.

**Slice 1b: sweeps run on a busy node too.** `src/service/maintenance.cpp` (~414) sets `garbage_due` and `gc_due` only while `!busy`, so a node that is always
busy never collects, however the option is set: a share of zero under another name. They take the busy share instead. Red first: a node kept busy on a stepped
clock still sweeps. Read what else in that loop hangs on `!busy` (rebalance, scrub, the local stages) in the same slice.

**Slice 3: the maintenance thread's CPU is bounded by the share**, counted on a stepped clock; no repeat of a whole pass that has nothing due; the backlog figure
an operator can see (`BACKLOG.md`, "The maintenance thread's CPU has no bound").
