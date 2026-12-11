# Operations

## Starting a fresh cluster

Create the configured state, DATA backend, cache and FUSE spool parent directories on the intended filesystems. Do not point Macha at a populated state or backend it did not create: the store refuses it. A store in an older layout is converted in place, with the node stopped, by Dagda's `dagda-migrate` ([Dagda's migration guide](https://github.com/tomdionysus/dagda/blob/main/docs/migration.md)).

Copy the same cluster key to every node, and make each node's key custody before its first start ([Key custody](configuration.md#key-custody)): a node without it does not open its store. Configure reachable advertised addresses and consistent DHT policy. The founding node commits namespace/catalogue mutations as soon as it is up; a joining node does so once it has the namespace from a peer.

## Capacity

DATA capacity is a cluster property derived from eligible node capacities and the desired replica count. For R=1, heterogeneous node capacities aggregate; a small node does not define the whole cluster's capacity. For larger R, the same bytes must fit on multiple distinct owners/failure domains, so logical capacity is necessarily lower.

The mount reports that logical figure to `statfs` (what `df` shows): the largest amount that can be stored `dht.replicas` times across distinct failure domains (distinct nodes when there are fewer domains than replicas), counting only extent-hosting nodes, with used space shown as physical usage divided by the replica count.

Each local backend also has two independent admission limits:

- configured DATA `limit`;
- physical `reserve_free` that must remain available on the underlying filesystem.

CONTROL/METADATA uses a separate store/quota and must be monitored independently.

## When a DATA backend fills

A full backend stops admitting new DATA. The store tries another of the node's backends if configured. Distributed placement tries another ranked node when necessary. Existing objects remain readable.

Do not increase metadata/control quota merely to work around a full DATA disk; those are intentionally different resources.

## A node on its own

A node whose peers are all absent, for a minute or for good, keeps reading and writing. Namespace commits, merges, catalogue edits, ingest and deletion are accepted on the node itself. A namespace or catalogue commit never waits for a peer; `dht.write_copies` is the copies sought of a DATA object, and with no peer present a write returns on the one copy it has. `cluster.metadata_availability` stays `writable`. What the node writes alone exists on that node only until a peer is present, when repair delivers it: `diagnostics.metadata.head_holders` counts the nodes present that held the current head at the last repair pass (`head_holders_present` is how many were present), and `diagnostics.prompt_replication.queued` the objects still waiting for their second copy.

Media is readable where a node present holds its extents; the availability survey reports the rest (see [Files and availability](files.md)). A rename, a chmod or an append to a file whose older extents live on an absent node commits. The one refusal is a commit that brings new bytes into the namespace when no node present holds those bytes (`DATA object is held by no node present before metadata publication`); the writer still has them and puts them again.

If the absent nodes wrote too, there are two accepted heads when they return, and they are merged. The merge reads the two heads only, so it does not matter how long the nodes were apart or what history either still holds. A second head whose namespace cannot be fetched from any node present is set aside until the membership changes: reads serve the node's own head and writes extend it. `diagnostics.metadata.heads_set_aside` counts them, and each is logged once as `metadata head set aside until membership changes`. A head set aside for `maintenance.garbage_grace_ms` is dropped and logged as `metadata: dropped N head(s) set aside for the absence horizon; their content never arrived`; the times are kept in `<state_path>/metadata/set-aside.meta`.

A node not heard of for `maintenance.garbage_grace_ms` (never sooner than twice `network.dead_after_ms`) is dropped from each node's known-node roster and logged as `membership: forgot N node(s) not heard of for the absence horizon`. Gossip that old does not teach it back; if it returns, its own connection does, and its namespace is merged like any other. An identity reset (see [Management](management.md)) removes a node sooner.

`metadata_unavailable` remains for a node with no usable namespace yet, for example one still waiting for its bootstrap peer. Catalogue scanner work meeting it is deferred rather than counted as a semantic provider failure, and an ingest job goes to `blocked` with `error_code` `metadata_unavailable` and is retried every `ingest.blocked_retry_ms` rather than failing.

## Maintenance

Maintenance is bounded and low priority. One pass drives Macha's own upkeep and the store's steps in Macha's order:

- metadata convergence and catalogue control-object convergence;
- missing DATA replica repair and the availability survey;
- tombstone collection and CONTROL and DATA reachability GC, only on a node with `maintenance.collect_garbage` set;
- the store's local stages: backend rebalance toward preferred placement, retention compaction, pack compaction, scheduled integrity scrub and ledger verification;
- repair of an accepted metadata head this node cannot replay, and metadata history truncation.

The store's steps are [Dagda's](https://github.com/tomdionysus/dagda); Macha sets their pacing from its configuration. A pass with nothing to do parks until an event or the earliest real deadline (a retry, the GC quiet window, a busy class going quiet, repair's next turn or credit, a local stage or survey falling due, a tombstone or garbage batch maturing) instead of scanning a settled store. Foreground playback, mounted MachaDFS activity and loader (ingest) activity pace speculative work according to policy.

## Garbage collection

Nothing is reclaimed unless `maintenance.collect_garbage` is set (default false); repair and the availability survey run regardless.

Reachability from committed metadata is authority. The three destructive gates (tombstones, CONTROL, DATA) read this node's own state only: collection is due, the inventory was not rebuilt in this pass, the catalogue's inventory is complete and, for CONTROL and DATA, the node has a sole usable accepted head and an inventory at or past the metadata generation it knows of. No gate waits for another node.

What protects another node's references is time. An object's bytes go only once this node has itself seen the object unreferenced and unclaimed for `maintenance.garbage_grace_ms` (the absence horizon, 30 days by default), measured on its own clock from its own first sighting. The sightings are kept in `<state_path>/retention/unreferenced-data.bin` and `unreferenced-control.bin`, so a restart does not restart the wait, and a node back from a long absence removes nothing before its own grace has run. The same wait protects failed publications and convergence lag.

The cost is stated: if an object is deleted on one side of a separation and still used on the other, and the separation outlasts the horizon, the merged file may have extents nobody holds. The availability survey reports it incomplete.

Namespace deletion and physical reclamation are deliberately separate. Once a
namespace batch is durably accepted and its operation journal is confirmed, the
FUSE operation can complete without waiting for DATA objects to be unlinked.
Physical GC later walks a persistent local-store cursor in bounded slices.
A slice yields as soon as playback, mounted-filesystem or loader
activity appears; destructive work is also fenced on a sole usable accepted
head, catalogue liveness, retention claims, and the configured grace period. A completed no-progress sweep parks until a real event or an exact grace
deadline rather than polling the settled object store.

DATA and CONTROL live sets are separate. Packed dead records become reclaimable bytes and are removed by pack compaction.

### Clocks

Keep every node's clock right, with NTP for example. Macha refuses no write over a clock that is wrong, and changes to files are ordered by mutation clocks, which count changes and do not read the time (see [Metadata](metadata.md)). These do read it:

- a session expires by the clock of the node it is presented to;
- of two changes to one torrent request made on separated nodes, the one with the later time is kept, except that a cancel always stands;
- a retired object's tombstone carries the time of the node that retired it, so a clock ahead of the others makes the rest wait longer before they prune it, and one behind makes them prune it sooner.

The wait before an object's bytes are removed uses only the removing node's own clock.

## Pack recovery

Packs are the store's, and so is their recovery: pack indexes are not authoritative, startup rebuilds them from the pack records, and a torn final record is truncated. `diagnostics.data_store` counts what recovery truncated and skipped (`pack_recovery_truncated_tails`, `pack_recovery_skipped_regions`, `pack_recovery_skipped_bytes`).

Unexpected authenticated-record corruption is an integrity fault and should be investigated rather than skipped.

## FUSE restart recovery

The local spool and operation journal are the authority for FUSE mutations that were acknowledged locally but not yet observed committed.

If the previous process died while mounted, the OS may retain a stale FUSE mount. With:

```yaml
fuse:
  unmount_if_mounted: true
```

startup removes only a mount identified as Macha before any service startup, verifies it disappeared, then proceeds. A different filesystem mounted at that path is never automatically removed.

Preserve the FUSE spool/journal when diagnosing recovery errors. A missing journal-referenced byte range is a data-safety fault.

### What recovery resolves on its own

This is
[discipline 3, recover by resolving](principles-and-laws.md#self-healing-disciplines).
Recovery never refuses to start over the *contents* of the journal; only a
missing or unreadable journal header is fatal. Everything else has a
deterministic resolution, is applied once, journaled so the next start does
not see it again, logged at `WARN` with one line per situation, and counted
under `diagnostics.filesystem` in `GET /api/v1/status/diagnostics`:

| situation | resolution | counter |
|---|---|---|
| a frame that does not fit the state so far (duplicated marker, marker whose operation is gone, non-monotonic sequence, unknown record type, undecodable payload) | skipped | `journal_recovery_skipped_frames` |
| a checksum failure before EOF (middle-of-journal corruption) | the tail from that frame is copied to `<journal>.corrupt.<ts>.<pid>` and truncated; the prefix is recovered; spools for operations in the tail are preserved as orphans | `journal_recovery_quarantined_bytes` |
| an incomplete or checksum-invalid final frame (torn append) | trimmed | - |
| an operation whose inode has no descriptor | retired with journaled `done`/`abandoned` markers; its spool is preserved as an orphan | `recovery_dropped_operations` |
| a spool shorter than its journal, or missing | that generation is abandoned; the file keeps its last published content | - (`dropped FUSE spool generation` line) |
| a publication whose file is no longer in the accepted namespace | abandoned (journaled, spool retired) - live or recovered | `publications_abandoned` |
| two inodes resolving to one path | the newer keeps the path; the other is re-journaled without it | - |

A non-zero counter after a restart is worth a look at the `WARN` lines it
came with, but it is not an outage: the node is up and the rest of the
backlog is publishing. The quarantined tail and `*.orphan.*` spool files are
kept (within `fuse.max_orphan_bytes`) for diagnosis and can be deleted once
understood.

The metadata journal follows the same rule: a frame that fails
authentication or does not fit the CAS chain ends the replayable prefix -
that tail is quarantined and truncated like a torn append, and the replica
starts from the state before it. A metadata history frame that cannot be
authenticated or decoded is skipped (`metadata history skipped frames`) and
any accepted head that needed it is repaired live from peers.

FUSE spool pressure is normal backpressure, not a capacity fault. Below half of
`fuse.max_spool_bytes` a copy may burst at local disk speed. Above that point
the frontend publishes durable prefixes and progressively paces new admission
against measured end-to-end publication throughput; at the configured bound it
waits for a real publication/retirement notification. Inspect
`diagnostics.filesystem.spool_bytes`, `spool_limit_bytes`,
`spool_publish_rate_bytes_per_second`, `spool_throttle_waits`, and
`spool_throttle_wait_ms`. The rate is aggregate physically retired spool bytes
over one continuously pressured wall-clock window; its current numerator and
elapsed time are exposed as `spool_publish_rate_window_bytes` and
`spool_publish_rate_window_ms`. If publishing is stalled, writers intentionally stay
blocked and consume no polling loop; physical `spool_reserve_free` exhaustion
remains an `ENOSPC` safety condition.

Large-file publication is resumable rather than an indivisible worker job.
Inspect `data_publication_quanta`, `data_publication_yields`, and
`data_publication_peak_inflight_bytes` under `diagnostics.filesystem`. The
configured per-file bound and observed high-water mark are exposed as
`data_publication_pipeline_limit_bytes` and
`data_publication_peak_pipeline_extents`. A healthy
bulk import normally has more quanta than completed generations, useful-byte
counters that do not repeatedly read the same prefixes, and a peak no greater
than `fuse.publication_inflight_bytes`. Metadata visibility remains whole-file:
a yielded provisional generation is not visible to viewers.

The mount keeps an inode for every file in the namespace, but a file's extent
list only while the file is in use: open, read, written, or with a publication
not yet confirmed. An idle inode keeps the file's attributes and a fingerprint
of its extents; an open or a read loads the list from the namespace view, and
the inode drops it when it goes idle again. A library of a million files
therefore costs inodes, not their extent lists. `extent_lists_loaded` and
`extent_lists_released` under `diagnostics.filesystem` count the two: on an
idle mount they stay close together.

Recovery publication is event-driven. The worker drains compatible operations
in bounded ordered batches (by default at most 256 operations and 256 KiB of
encoded operation data), publishes the largest valid prefix, and groups journal
durability markers. It does not need a periodic maintenance scan. Rename and
unsafe mixed-operation dependency chains remain singleton boundaries until
their durable batch identity is defined and crash-tested.

## Memory monitoring

Metadata mutation is designed to avoid namespace-sized copy amplification, but memory is still an operational signal. On Linux, a useful sampler is:

```bash
while PID=$(pgrep -xo macha); do
  printf '%s ' "$(date '+%H:%M:%S')"
  awk '
    /^VmSize:/  {printf "vmsize=%s%s ",$2,$3}
    /^VmRSS:/   {printf "rss=%s%s ",$2,$3}
    /^RssAnon:/ {printf "anon=%s%s ",$2,$3}
    /^VmSwap:/  {printf "swap=%s%s ",$2,$3}
    END {print ""}
  ' /proc/$PID/status
  sleep 1
done
```

Repeated recovery/catalogue mutation should not produce monotonic namespace-sized growth.

## Diagnostics

`DEBUG` logs show placement, metadata commit, catalogue and maintenance state without the per-object volume of `ALL`. `ALL` is intended for targeted tracing and can be expensive on active systems.

A DATA failure should be diagnosed as placement/admission/durability; a metadata failure as metadata/control durability. Keeping those failure domains distinct is intentional and should be preserved in logs and tooling.

`GET /api/v1/status/diagnostics` returns local, process-lifetime aggregate
diagnostics under `diagnostics` (`GET /api/v1/status` names this route in
`diagnostics_endpoint`):

- `metadata` reports historical reconstruction/cache totals and accepted-head
  persistence writes, encoded bytes, and failures; `head_holders` (how many of
  the nodes present held the current head at the last repair pass),
  `head_holders_present` (how many nodes were present at it) and
  `heads_set_aside` (accepted heads whose namespace no node present can
  supply, waiting for the membership to change);
- `rpc_server` reports current metadata queue jobs/bytes, active and rejected
  jobs, plus request count, total/max queue wait, and total/max handler time in
  microseconds, grouped by wire message and frame class;
- `filesystem` reports lock-free FUSE operation, publication, DATA durability,
  and operation-journal append/barrier totals when this process owns a mounted
  frontend;
- `convergence` reports semantic events, scheduled/completed runs, requested and
  completed epochs, the diagnostic generation high-water mark, and whether a
  run is currently scheduled;
- `data_resources` reports the store's DATA admission by class (viewer,
  loader, speculative), the background lease ceiling and its use, and the
  disk pressure monitor (below); its figures read zero until the store is
  open;
- `repair` reports objects repair could not source from any peer and local
  copies that could not be read, and how repair stood at the latest
  maintenance pass; `available` is false until the node's services are
  ready. `paced_by` lists the higher classes active then:
  `viewer` (playback, the mount), `loader`, `peer_viewer` (a viewer on
  another node, whose links repair shares). While any is, repair takes
  turns on its share and `pace` is `paced`. With none, `pace` is `running`,
  `settling` (the quiet period after such activity), `awaiting_credit` (its
  transfer credit does not yet cover an extent) or `unknown` (no pass yet).
  These are this node's own; each node answers for itself;
- `prompt_replication` counts the quick second copy of each new object
  (`queued`, `copies`, `failures`, `skipped_no_room`, `dropped`); and
- `data_store` reports the local store's presence-index, loose-object
  reaffirmation and pack-recovery counters, with `available` false until the
  store is open.

`rpc_transport`, `retained_memory`, `http` and `auth` sit beside them.

These are bounded counters, not a request history. Reading them does not start
a sampler, publish metadata, or add gossip traffic. Derive an interval rate or
average from differences between two status samples; a process restart resets
the totals. The filesystem snapshot reads only atomics in O(1); it does not call
the fuller frontend status path which can inspect live inode state. A rejected
metadata request increments the rejection counter but is not counted as
executed handler work.

`filesystem.available` is false on a process without the mounted frontend and
during mount startup/teardown. `convergence.available` is true once the
maintenance pass exists. An equal
`runs_scheduled`/`runs_completed`, equal requested/completed epoch, and
`scheduled: false` describe a drained edge-triggered scheduler.

Operation-journal barrier totals describe successful journal appends, not every
filesystem barrier in the process. A new live inode normally records its inode
descriptor and operation admission before returning, then `published` and
`done`: four journal append barriers. Restart recovery begins after admission is
already durable, so a one-operation recovered publication records only the
grouped `published` and `done` barriers.

### DATA device pressure

Every DATA store operation, including the torrent disk backend's reads, writes
and hashes when staging shares the DATA device, is timed against what an
operation of its size should cost (`dht.io_pressure_*`; see
[configuration](configuration.md)). Under pressure speculative work stands
aside and loader work is held to `io_pressure_min_background` leases only
while a viewer is present; a viewer is never gated. Each transition is logged
once at `INFO`:

```
DATA device pressure onset slowdown_percent=… last_percent=… last_us=… last_bytes=…
DATA device pressure released slowdown_percent=… last_percent=… last_us=… last_bytes=…
```

`diagnostics.data_resources` carries `device_pressured`, `device_service_us`,
`device_worst_us`, `device_slowdown_percent`, `device_pressure_onsets` and
`pressure_refusals`, so a throttled node can be told apart from an unwell one.

## RPC execution isolation

This is how [governing law 1](principles-and-laws.md#scheduling-laws) is enforced on
the RPC path: control traffic stays answerable whatever else the node is doing,
because it is how the cluster and the operator find out anything at all. A node
that cannot answer `ping` under load is indistinguishable from a dead one.

The transport and its executors are Dannan's
([Dannan](https://github.com/tomdionysus/dannan)): its own liveness and
membership exchanges run on a fast-control path that no Macha work can queue
behind, and every pair of nodes has separate CONTROL and DATA lanes. Macha's
metadata mutations (`put_metadata_history_entry`, `put_metadata_commit` and
`accept_metadata_commit`) run on the bounded, ordered executor counted as
`metadata_*` under `diagnostics.rpc_server`; `metadata_notice` is read on the
session as it arrives; all other Macha CONTROL messages use the ordinary
control executor. Object work is the store's, on the priority-aware DATA
executors.

DATA execution priority is viewer foreground, viewer read-ahead, user loader,
then speculative maintenance - laws 2 and 3 as an execution order. Durable FUSE
spool publication uses the loader class even when its journal records were
reconstructed after restart. Recovery provenance affects replay validation and
cache policy, not scheduling priority: work the user asked for does not become
speculative merely because the process restarted before finishing it.

## Subsystem plugins

Optional subsystems ship as `dlopen`'d modules rather than being compiled into
the server: BitTorrent acquisition
(`<prefix>/lib/macha/plugins/libmacha-torrent.so`) and the FUSE mount
(`<prefix>/lib/macha/plugins/libmacha-fuse.so`). The directory scanned is
`plugin_path`, which defaults to this build's private plugin directory, and
every module is checked against the running core's build stamp (project
version plus git commit) before it is called - a plugin from a different
build is refused and logged rather than loaded.

Only the libfuse adapter is in the FUSE plugin. The frontend that owns the
mount's durable spool and journal is core's own code and stays in
`libmacha_core`, so the plugin file decides whether this node can *mount*,
not whether it has a filesystem.

The practical consequences for an operator:

- **Deploy the plugins with the binary.** A node that receives only a new
  `macha` and `libmacha_core` silently loses every capability whose plugin was
  not copied across, and a node that receives only a new plugin refuses to
  load it on the build stamp. Copy `bin/macha`, `lib/macha/libmacha_core.*`
  and `lib/macha/plugins/` together, and verify hashes across nodes for all
  of them, not just the executable.
- **Read the state from `GET /api/v1/status`**, in the always-present
  `subsystems` block. Each entry is named for the plugin file it came from
  (`libmacha-torrent`), so the name says which file to look for on disk, and
  carries `state` (`unavailable`, `starting`, `running`, `faulted`,
  `restarting`, `disabled`), `restart_count` and `last_fault`.
  `unavailable` and `disabled` are different facts and matter:

  | state | meaning | action |
  |---|---|---|
  | `unavailable` | No plugin file, or the plugin declined to start because this node is configured not to run it (`torrent.enabled: false`, no `fuse.mount_path`). | None; this is the configured outcome. Install the plugin or turn the setting on if it was meant to run. Enabling a capability whose plugin is missing is not a configuration error: the node starts, reports the subsystem `unavailable`, and serves everything else. |
  | `starting` | The first attempt to construct and start it has not finished; every subsystem begins here. | None; it settles into another state. |
  | `restarting` | Being rebuilt after a fault. | None unless it repeats; see `faulted`. |
  | `running` | Loaded and started. | None. |
  | `faulted` | The last construct/start attempt threw; it is being retried with backoff. | Read `last_fault`; if it persists it becomes `disabled`. |
  | `disabled` | Too many failures in the window, or refused at load (build-stamp mismatch, unreadable file). | Needs an operator: fix the cause and restart the process. Nothing retries automatically. |

- **A faulted subsystem does not take the node down.** Metadata, RPC, the HTTP
  API and playback keep running; the capability itself is withdrawn while it
  is not running, so `/api/v1/torrents/*` answers 503 rather than failing in
  an unhelpful way. `/api/v1/torrents/search` is served by core and keeps
  working regardless. The FUSE manage endpoints
  (`/api/v1/manage/filesystem/blocked-namespace-operation`,
  `parked-publications`) answer "nothing to report" while the mount is
  faulted rather than erroring.
- **A thread that faults is on record, and runs again when it is a service
  loop.** Every thread Macha starts runs under one of three
  supervisions, chosen per thread (`src/supervised.hpp`): a *service loop*
  (ingest, hydration, the cluster I/O threads, maintenance, ...) that throws is run
  again after a backoff of 1 s doubling to 60 s; a *task* (a connection, a
  transcode, a start-up phase, a storage scan) that throws ends, and its
  owner decides what that means; a thread of a plugin subsystem (the torrent
  worker) hands its fault to the subsystem's supervisor, which rebuilds the
  subsystem from its durable state, so it shows in `subsystems` as
  `restarting` with `last_fault`. Every fault is logged at ERROR as `thread
  '<name>' faulted (<code>): ...` and counted in the always-present
  `threads` block of `GET /api/v1/status`, one entry per thread name:
  `running` and `restarting` (threads of that name in their body, and waiting
  out a backoff), `faults`, `last_fault_code` (`exception`,
  `unknown_exception`), `last_fault` and `last_fault_unix_ms`.
- **A lost mount is a `faulted` subsystem, not a process exit.** A FUSE mount
  that disappears under a running node (`umount -l`, a kernel module reload)
  is remounted in place, with `restart_count` climbing and `last_fault` naming
  the cause; the node never stops serving. A mount that keeps failing walks
  into `disabled` like any other subsystem rather than remounting forever, and
  the covered mountpoint stays non-writable throughout.
- **`SIGHUP` configuration reload works on a mounted node**, because the mount
  runs on its own thread rather than owning the process's signal handling.

## Durability tokens and restarts

This section is
[discipline 1, re-derive don't assert](principles-and-laws.md#self-healing-disciplines),
in its most load-bearing form: the durability contract treats "present after a
restart" as durable, justified by the store's pack validation on open plus an
explicit flush inside the probe.

A publication proves that its extents are durably held with the store's
placement tokens, each checkable only by the process incarnation that issued
it. A token that outlived its incarnation is not a failure: the writer's
barrier sends the object ids to the peer, the peer answers from its disk and
hands out fresh tokens. Journal evidence on the writer:
`object durability re-derived after incarnation change reasserted=N absent=M
peers=P`; on the peer: `object durability re-derived after epoch change
present=N/M`. Only `absent` objects cost anything: they are put again from a
local copy if one exists, otherwise the generation is published again from the
FUSE spool. Restarting a node therefore does not strand publications in flight
on other nodes. The tokens and the barrier are
[Dagda's](https://github.com/tomdionysus/dagda).

## Nodes behind CGNAT, and edge nodes

A node can declare, or discover, that it cannot be connected to
(`network.inbound_capable`), and that it stores no extents
(`storage.hosts_extents`). Both are gossiped with the node, so every peer
dials and places the same way.

What works on a node that accepts no inbound connections: everything. It
mounts the namespace, plays media, ingests, and hosts extents if configured
to. It opens a CONTROL and a DATA session to every capable peer and keeps
them open; peers answer over those sessions and never dial it. If a peer
needs a lane the node has not opened, it sends a `dial_request` over the
CONTROL session and the node dials. Every transport socket keeps TCP keepalive
probing at 60 s (15 s apart, four probes), and the health probe covers the
DATA lane as well as CONTROL, so a NAT mapping that expires underneath an idle
lane is noticed and redialled before a viewer needs it. The sessions, the dial
request, the dial-back and the keepalives are
[Dannan's](https://github.com/tomdionysus/dannan); Macha runs no relay.

The shape rules:

- Extents live only where they can be fetched from. A node with
  `inbound_capable: false` and `hosts_extents: auto` hosts nothing; its
  writes go to the owners over its own DATA sessions. Forcing
  `hosts_extents: true` on it is allowed (a hub plus one hidden storage site
  is a legitimate cluster) with a warning: those extents are reachable from
  inbound-capable peers only.
- Two nodes that both accept no inbound connections never need a path to
  each other. Metadata reaches both through the capable replicas, and such a
  pair is not counted as a fault.
- Nodes exchange traffic only over direct connections, so a cluster needs
  an inbound-capable storage node. One without is refused: a founding node
  with `inbound_capable: false`, or a joining node whose every bootstrap peer
  is known to be incapable, exits at start-up.
- `dht.replicas` must be satisfiable from extent-hosting nodes alone.

How to read Status: `nodes[]` carries `inbound_capable`, `hosts_extents` and
`dialable` for every node, plus `inbound_capable_mode` / `hosts_extents_mode`
(the configured values) on the local node. `connectivity` carries the local
resolution (`inbound_capable`, `inbound_capable_source` -- `configured`,
`persisted`, `default` or `probe:<peer>` -- and the last dial-back result under
`dial_back`). `cluster.conditions` reports `N node accepts` / `N nodes accept
no inbound connections` (information), `no inbound-capable node hosts extents`
(critical) and `replication N requires N extent-hosting nodes; M known`
(degraded). A `DEBUG` line is logged for every dial request sent.

Every node in a cluster must run a Macha release that can talk to the others;
the changelog names the releases that cannot.

An `auto` resolution is sticky: it is persisted under
`state_path/connectivity/inbound.bin`, changes only after two consecutive
failed dial-backs (or one success), and a change logs at `INFO` naming the
peer that decided it. The reprobe cadence is 10 minutes while incapable and
one hour while capable, so an added or removed port forward is picked up
without a restart.

## Cluster status and telemetry

`GET /api/v1/status` merges two deliberately different telemetry planes:

- authoritative in-memory cluster membership for node identity, liveness, endpoint and durable storage state;
- optional ephemeral authenticated peer telemetry for runtime/load/cache detail;
- a bounded coalesced last-known telemetry cache persisted independently on each node.

Telemetry never defines cluster membership or metadata durability. Ephemeral
telemetry is gossiped with boot-incarnation and sequence ordering and is not
journalled as a metrics history. An authenticated peer connection triggers a
coalesced telemetry dissemination event; periodic local metrics sampling also
provides bounded eventual retry. Delivery is best-effort and may be dropped
under useful load. The last-known cache is periodically replaced only after a long
interactive-idle interval and never mutates the MachaDFS namespace or enters
metadata publication. Each node's `telemetry_freshness` is `live`, `stale`,
`last_known` or `unavailable`, so an online node cannot disappear merely
because optional telemetry was dropped.

The telemetry record is Dannan's: every field tagged, Macha's own figures
(storage, cache, metadata generation, API endpoint, playback budgets, the
library versions) carried as hosted fields, and a zero or empty value not
written. A record with a field that cannot be read is dropped alone, never the
set it came in.

`nodes[].version` is the Macha release a node runs. `nodes[].dannan_version` and
`nodes[].dagda_version` are the Dannan and Dagda libraries it runs, each in
full (`0.14.1`) as the loaded library reports itself. They come from the node's
telemetry alone: `null` when the node has sent none or does not report them.

`nodes[].control_storage` is that node's control store (metadata objects,
`storage.metadata`) against its limit: `{available, capacity_bytes, used_bytes,
free_bytes}`, from fresh telemetry only (`available` false and the figures
`null` otherwise). A full control store refuses every metadata write on its
node, so a node within 5% of its limit adds the condition `N node's control
storage is nearly full` (or `nodes'`) and makes the cluster `degraded`. Room
comes back as maintenance collects garbage (`maintenance.collect_garbage`) or
when the limit is raised.

`nodes[].traffic` is each node's own cluster traffic by frame class:
`{as_of_unix_ms, window_ms, classes}`, where `classes` has one entry per class
with `class` (`control`, `foreground`, `read_ahead`, `speculative`, `loader`;
the set may grow), `in_bytes` and `out_bytes` since that node started, and
`in_bytes_per_s` and `out_bytes_per_s` over `window_ms`, the interval between
that node's last two samples (`network.telemetry_interval_ms`, 10 s by
default). `as_of_unix_ms` is when the sample was taken. On a node's first
sample after start `window_ms` and the rates are `null`: there is no interval
yet.
`foreground` is playback, `read_ahead` mounted reads and prefetch, `loader`
imports, torrents and publication, `speculative` repair, prompt replication
and other background work, `control` everything else. Every sealed frame is
counted, overhead included. It is Macha's traffic between nodes only: HTTP to
clients and anything else using the link are not in it. `null` when the node
did not report it.

Storage and cache byte objects include an `available` boolean. When coherent
telemetry is unavailable, Status may still report membership-known storage
capacity, but `used_bytes` and `free_bytes` are `null`; cache byte fields and
`storage_backends_online` are also `null`. Cluster storage/cache aggregates are
unavailable if any included node lacks a measurement, rather than treating the
missing node as zero usage. A genuinely empty measured disk is distinct:
`available` is true and `used_bytes` is the numeric value `0`.

Cluster capacity distinguishes known durable/cache capacity from the portion
currently online. One Status endpoint reports every known node from local
membership plus the telemetry already disseminated over authenticated cluster
connections; the HTTP request never calls peers, and clients do not need to
fan out. Per-node status reports authoritative membership endpoint/storage
fields and enriches them with telemetry when available. Metadata availability
(`cluster.metadata_availability`) is `writable` whenever the node has a head,
whatever peers are present; `read-only` while a committed snapshot can be read
but the node has no usable head to write on; and `unavailable` otherwise.
`cluster.metadata_min_write_replicas` and `cluster.metadata_quorum_required`
carry the configured `dht.metadata_write_copies`.

A telemetry sample only feeds `storage`/`cache`/`runtime` figures once it is
both fresh (within the freshness window) and self-reported `ready`; a stale
sample, or a fresh one whose sender reports itself `starting`/`recovering`,
falls back to the durable last-known figures exactly as if no telemetry
existed. `state` (`online`/`offline`/`retired`) reflects membership/control-plane
reachability, which is not itself a lie during a node's own local recovery;
the separate `phase` field (`starting`, `recovering`, `ready`, or `unknown`
without trustworthy telemetry) is the truthful signal for whether an online
peer's numbers can be trusted yet. This is what stops a node's own in-progress
recovery - which legitimately reports zero capacity/usage before its local
storage is ready - from briefly looking like real data loss in the cluster
aggregate; `cluster.conditions` reports "one or more online nodes are still
recovering" for that window instead.

Metadata availability logging is transition-only and canonical, for example `metadata availability changed state=writable previous=unavailable reason="local metadata state ready"`.

`POST /api/v1/status/connectivity/check` and the node-specific equivalent perform diagnostic connectivity checks without changing cluster configuration. State-changing administrative operations belong under `/api/v1/manage`.

## Unreconstructable accepted metadata heads

An accepted head whose record cannot be replayed from local `history.log`
(missing ancestry, an unreadable frame, a chain that does not reproduce the
record hash) is not a restart-and-quarantine event. The replica keeps the
durable acceptance certificate, excludes that head from reads for a 30-second
cooldown at a time, and logs one line naming the exact break:

```
WARN metadata accepted head cannot be reconstructed locally; excluded from reads pending live repair hash=… generation=… during=… reason=…
ERROR metadata accepted head is not reconstructible locally; keeping it for live repair from peers hash=… generation=… reason=…   (at startup)
```

Maintenance then repairs it live: each reachable peer is asked for the record
as a self-contained full body (`get_metadata_history_record`) and the head is
re-anchored in place (`INFO metadata history re-anchored … ` followed by
`INFO metadata accepted head repaired from peer …`). No operator action is
needed unless no peer can materialize the record either, in which case the
`WARN`/`DEBUG metadata head repair:` lines say so on every maintenance cycle.

`macha-metadata-dump KEY_FILE HISTORY_LOG [HEADS_META] [--all] [--stats]
[--tree] [--objects PATH]` is a read-only forensic decoder for a stopped
node's or a quarantined (`*.corrupt.<timestamp>`) metadata directory. It never
constructs a replica, so it cannot trigger recovery. It decodes every history
frame, reports anomalies, and for each accepted head walks the delta chain with
the production succession rule and states where materialization would fail.
`--stats` prints what each reconstructible head is made of. A head carries only
its root; `--objects` names the control object store so the tree
can be walked, the delta chain actually replayed (naming the first frame that
diverges), and a stat timed against it.

## Starting a node from a copy of its store

**While other nodes of the cluster are alive, do not start a node from a copy of its store.** A disk or virtual machine
snapshot put back counts as a copy. The node can reuse numbers its peers have already seen from it, and the merge then
takes files for deleted: new files and directories can vanish from every node, including ones that were safe on the
peers, with nothing in the log. An ordinary restart or upgrade does not do this.

- **One node lost.** It can join again as a new node, with an empty state directory and empty DATA. The test
  `rpc_cluster/test_replacement_node_recovers_namespace_and_replication` shows one directory and one file coming back in
  full that way, with two nodes and two copies. No test shows that everything does (accounts, the catalogue and artwork
  are not checked), so this is not yet recommended as a complete restore.
- **Every node lost, and all the copies were taken with the whole cluster stopped.** Start every node from its own copy,
  all of them and none empty. No peer has then seen newer numbers, and every object is where it was. Untested.
- **Every node lost, and the copies were taken at different times or while the cluster ran.** There is no recommended
  way. Keep every copy untouched, start no node, and ask. Starting the newest copy and letting the others join empty
  loses whatever only the other nodes held.
- **Last resort, with other nodes alive.** Untested. Stop all writes to the node from outside first: no mount, no
  users, no imports. Mark its metadata author as broken before the first start:
  ```bash
  sudo touch /var/lib/macha/metadata/author-chain-broken
  ```
  Start it, wait until it has caught up with its peers, and restart it once more before allowing any write. The marker
  alone is not enough: the mount numbers its batches separately, and works out the next number only at start.

The marker makes the node take a new author id and start again at 1, as it must, since no sequence of an author may be
used twice. It logs `metadata author chain cannot be continued (...); authoring as a new author`. A node also does this
by itself when the head it is about to extend lacks a mutation it had accepted, or when its head set was replaced by a
recovery from the cache seed; it cannot yet tell by itself that its whole state is an older copy.

The warning reports the change of author, not a loss. On a node running on its own store, where merging its peers' heads
can bring it about, nothing is lost and nothing needs doing. On a node started from a copy of its store, follow the
steps above: the warning does not say whether the copy has cost any files.

## Inspecting a replica's heads offline

`macha-metadata-repair STATE_PATH KEY_FILE` reads a stopped node's metadata
replica and reports its committed record, each accepted head with its
certificate, and for each pair of heads which one's mutation clock covers the
other's and how many entries differ. `--diff-heads` lists the differences.
`--export-acceptance` and `--import-acceptance` carry one accepted head's
certificate to a replica that already holds the record. Run it with no
arguments for the full usage.

Nothing here is needed to bring heads together: a running node merges any
two heads it holds from what the heads themselves record.

