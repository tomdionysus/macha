# Configuration

Macha uses one YAML configuration file per node. Node-local paths, endpoints and capacities may differ. Cluster policy and the cluster key must agree across participating nodes.

Every key in the file must be one Macha reads. A node refuses to start on a file carrying any other key, and names each one with its full path, for example `storage.data.backends[0].reserve`. A `SIGHUP` reload of such a file is refused and the running configuration is kept. Invalid values are refused the same way.

`storage` is a mapping of storage classes.

The file is named with `--config FILE`. A few keys can also be given on the command line, where they override the file: `--bootstrap` (repeatable), `--listen`, `--advertise`, `--port`, `--failure-domain`, `--connect-timeout`, `--max-frame-size`, `--control-stall-notice`, `--data-stall-notice`, `--metadata-cache`, `--replicas`, `--metadata-write-copies`, `--write-copies`, `--write-stall`, `--extent-size`, `--read-ahead`, `--mount`, `--state-path`, `--cache-path`, `--cache-blocks`, `--plugin-path`, `--log-level` and `--ffmpeg-log-level`. `macha --help` lists them.

`plugin_path` is the directory subsystem plugins are loaded from. It defaults to the directory the package installs them to (`lib/macha/plugins` under the install prefix).

## Required identity and paths

```yaml
state_path: /var/lib/macha
key_file: /etc/macha.key
fuse:
  mount_path: /srv/media
```

`state_path` contains node identity, namespace metadata state, maintenance state and, unless `metadata_store.path` overrides it, the metadata control-object store (`<state_path>/metadata-objects`). `key_file` must contain the same secret material on every node in a cluster. `fuse.mount_path` is optional; omit it to run without a FUSE mount.

`state_path` is the node's one state directory: Macha's, Dannan's and the store's. A `state_path` holding a store with no layout marker is refused, and one in Macha's layout v18 is refused naming `dagda-migrate` (see [Storage](storage.md#fresh-storage-boundary)); start from an empty directory, in which only key custody is made before the first start.

```yaml
service_startup_no_progress_ms: 120000
service_startup_timeout_ms: 0
```

Startup is gated on **progress**, not elapsed time. Journal replay, metadata
materialisation and storage accounting each tick a process-wide progress
counter as they work; the process is terminated for its supervisor (systemd
`Restart=on-failure`) only when that counter has not moved for
`service_startup_no_progress_ms`. `service_startup_timeout_ms` is an optional
absolute ceiling on top and is off by default, so a five-minute replay on a
small node never turns into a crash loop.

## Node name

```yaml
node_name: node-f
```

An optional display name for the node, at most 64 printable characters. It
travels in telemetry, so every node's `GET /api/v1/status` shows it for every
node as `nodes[].node_name` (`null` when unset), beside `host` and never in
place of it: `host` stays the address peers and tools connect to. Nothing
routes, ranks or authenticates on the name.

## Key custody

```yaml
custody:
  credential: macha-custody
  credentials_directory: /run/macha-credentials   # optional
```

The node's key custody: its node key and the root its node-local keys are derived
from, sealed in `<state_path>/identity/custody`. `credential` names the systemd
credential holding the root that file is sealed under; the unit loads it with
`LoadCredentialEncrypted=` and the node reads it from `$CREDENTIALS_DIRECTORY` at
each start, so a node restarts unattended after a power cut. `credentials_directory`
reads it from another directory instead (a node run outside systemd). The store
keeps its ledgers under a key custody derives, so a node without `custody` does not
open its store and fails its start saying so.

Custody is made once per node, with the node stopped, before the first start that
names it, by Dannan's `dannan-custody(1)`:

```sh
dannan-custody init --state <state_path> --credential macha-custody \
  | systemd-creds encrypt --name=macha-custody - /etc/credstore.encrypted/macha-custody
systemd-run --wait --pipe -p LoadCredentialEncrypted=macha-custody \
  dannan-custody show --state <state_path> --credential macha-custody
```

`init` writes the custody file and prints the new root straight into
`systemd-creds encrypt`, so it is never kept in clear; `show` proves the sealed
credential opens custody as the unit will read it. The shipped `macha.service`
loads `macha-custody` with `LoadCredentialEncrypted=`, searching systemd's
credstore directories. To use another name, set it in `custody.credential` and
load it in a drop-in (`sudo systemctl edit macha.service`):

```ini
[Service]
LoadCredentialEncrypted=<name>
```

Without systemd (macOS, or a node run by hand), `credentials_directory` names a
directory holding a file called after the credential, containing the root as
`init` prints it. That keeps the root on disk in clear: make the directory
readable by the node's user alone. Custody is never replaced; a node
whose custody or credential is missing, or whose root does not open it, refuses to
start and says which. Back up the custody file and the sealed root off the node.
Changing `custody` needs a restart.

## Runtime memory bound

```yaml
runtime:
  glibc_arena_max: 4
  memory_bytes: 0        # the node's memory limit; 0 is none
  retained_memory_bytes: 768M
  control_memory_reserve_bytes: 64M
  viewer_memory_reserve_bytes: 192M
  loader_memory_reserve_bytes: 64M
  reassembly_memory_reserve_bytes: 32M
```

`memory_bytes` is the node's memory limit; 0 (the default) is none. It caps
the parts that are configured in bytes: the metadata materialisation cache
(`dht.metadata_materialization_cache_bytes`), the ledger caches
(`storage.ledger_cache`) and the in-flight admission budget
(`retained_memory_bytes`, below). When they total more than the limit, the
node still starts: each shrinks by the same fraction, the in-flight reserves
with their budget, and a `MEMORY OVER LIMIT` WARN names every part's
configured and shrunk size. The observation log reports each part once a
minute: `memory_limit_bytes`, `memory_budget_bytes` (the parts' total),
`memory_in_flight_capacity_bytes` and `memory_in_flight_bytes`,
`memory_metadata_cache_bytes`, `memory_ledger_caches_bytes`,
`memory_catalogue_bytes`, beside `rss_bytes`. Under glibc's allocator it also
reports the allocator's own account, summed over every arena:
`allocator_heap_bytes` (taken from the system for its heaps),
`allocator_mapped_bytes` (blocks held as their own mappings),
`allocator_in_use_bytes` (allocated) and `allocator_free_bytes` (freed, but
still held by the allocator rather than returned to the system).

`retained_memory_bytes` is the process-wide admission budget for heap objects
which survive an asynchronous boundary, including FUSE write/operation state,
RPC queues and active playback fragment stores. Dannan's transport draws on the
same budget and reserves; its pool of large transfer buffers, reused rather than
freed, is bounded at a third of it (256 MiB at the default), and repair's window
is an eighth of it, under that bound (see [Maintenance](#maintenance)).

The reserves are headroom within that total: each must be non-zero, and together they must fit in `retained_memory_bytes`, or the node refuses to start. The control, viewer and loader reserves are the
[governing laws](principles-and-laws.md#scheduling-laws) expressed as memory: durable
loader work cannot consume viewer or control headroom (laws 1 and 2), and
speculative work preserves a loader floor beneath it (law 3). Reconstructible
caches may borrow otherwise idle capacity only when they can be shed before
higher-priority admission. Sizing a reserve is therefore a policy decision about
which class of work is allowed to fail first, not a tuning knob: shrinking
`viewer_memory_reserve_bytes` to give publication more room is a decision to let
playback fail under load. `reassembly_memory_reserve_bytes` (32M) is headroom only inbound RPC frame reassembly may use: publication holds bytes until a peer confirms, and the confirmation is reassembled into the same budget, so without it publication could wait on itself. These limits govern owned allocations, not the
allocator's RSS bookkeeping or the on-disk FUSE spool.

On Linux/glibc, Macha applies this process-wide allocator arena limit before it
creates service or codec threads. It prevents successive short-lived transcode
threads from creating an ever-growing set of retained arenas. The default is
four and the accepted range is 1–64. Increasing it may reduce allocator
contention on large machines at the cost of a larger retained-memory ceiling.
The setting is accepted but has no effect with non-glibc allocators, including
macOS. Changing it requires a process restart; live reload rejects a different
value rather than claiming to apply a limit after worker arenas already exist.

## Authoritative storage

```yaml
storage:
  hosts_extents: auto    # true | false | auto
  ledger_cache: 64M
  data:
    backends:
      - path: /mnt/media-a/macha-data
        limit: 10T
        reserve_free: 4G
      - path: /mnt/media-b/macha-data
        limit: 10T
        reserve_free: 4G
    packing:
      threshold: 1M
      target_size: 64M

  metadata:
    # Omit path to use <state_path>/metadata-objects.
    path: /var/lib/macha/metadata-objects
    limit: 4G
    packing:
      threshold: 1M
      target_size: 64M
```

`hosts_extents` says whether this node is ever a DATA placement owner or
fallback holder. `false` is the edge node: it serves the API and media to its
own network from its block cache, publishes writes to the owners, and stores
no extents at all, so `storage.data` may be omitted entirely. `auto` (the
default) resolves to `false` when no data backends are configured or the node
turns out to accept no inbound connections (see `network.inbound_capable`),
and to `true` otherwise. The resolved value is gossiped, so every peer makes
the same placement decision. A node that stops hosting drains its existing
copies to the owners through ordinary repair.

`storage.data.backends` must be a sequence when present, and is required when
`hosts_extents` is `true`. Each backend requires `path` and non-zero `limit`.
`hosts_extents: false` with backends configured is accepted with a warning:
they will drain and stay empty. The metadata store remains required on every
node.

`reserve_free` is physical free-space protection, not part of logical DHT capacity. DATA admission stops before crossing it.

Packing may be disabled by setting both `threshold` and `target_size` to zero. Otherwise `target_size` must be at least `threshold`.

The metadata store has an independent limit and never consumes DATA quota.

Each store keeps a held ledger under `<state_path>/ledger/`: which objects it
holds, loose or packed, journaled before they change and checkpointed into a
trie on disk, so a restart knows what it holds without walking its disk (`data-<disk token>`
per DATA backend, named by the disk's own identity, and `control`). A store
whose ledger is not yet seeded walks itself once to seed it, in the
background; every later start reads it, and lists any packed object it
does not yet (packs are replayed at every start). Maintenance checks each held
ledger against its disk a pass a day, `objects/xx/yy` directories at four a
second (one every four seconds while viewers or loaders are active): a file
the ledger does not list is recorded held, and a listed object whose file is
gone is recorded lost, so repair puts it back. The retention claims are kept
the same way, one trie a class under `<state_path>/retention/ledger-data`
and `ledger-control`, with `claims.log` as their journal. `ledger_cache`
(default `64M`) is the page cache the ledgers share: three eighths to the
claims, a quarter to the namespace's reference counts, a sixteenth to the
control store's held ledger, the rest to the DATA backends'. A ledger's
memory is its share of this, whatever the number of objects.

What the namespace refers to (its DATA extents, counted per reference, and
its tree's own nodes) is kept the same way under
`<state_path>/ledger/referenced`, at the namespace root it was last brought
to. Each maintenance horizon is a frozen view of those counts, not a copy,
and a start carries on from the saved root by tree diff instead of walking
the namespace. Keep `state_path` on the fastest device, never on a DATA disk.

## DHT policy

```yaml
dht:
  replicas: 3
  metadata_write_copies: 2
  write_copies: 1
  write_stall_ms: 2500
  extent_size: 4M
  data_inflight_bytes: 128M
  data_viewer_reserve_bytes: 32M
  read_ahead: 3
  metadata_cache_ms: 250
  metadata_materialization_cache_bytes: 128M
  retention_check_batch_size: 2000
  retention_check_concurrency: 8
  data_credit_no_progress_deadline_ms: 120000
```

- `replicas`: desired converged authoritative DATA copies (default 3, at most 31). Changing it requires a restart.
- `write_copies`: durable DATA copies sought before a write returns (default 1); must be `<= replicas`. With that many nodes present and answering, the write is on that many when it returns; with fewer, or once no further node can take a copy promptly, it returns on the copies it has and repair delivers the rest.
- `metadata_write_copies`: copies of a merge commit sought before it is accepted (default 2), on the same terms. A namespace or catalogue write seeks none before it returns: it is made on the committing node and sent to every node present afterwards. Every node is metadata-capable and any node accepts a write on its own: nothing is refused for lack of peers, and a single node keeps reading and writing. It is not a convergence target; every commit is delivered to every node. Changing it requires a restart.
- `write_stall_ms`: how long a stalled preferred DATA placement may block before deterministic fallback is attempted. A peer that stalls past it is not waited for once one copy has landed.
- `extent_size`: maximum ordinary file extent size, `1M`..`64M`, default `16M` (the examples here use `4M`). It is fixed once a namespace exists; live reload refuses a change. It is unrelated to small-object pack allocation.
- `data_inflight_bytes`: node-wide byte budget for blocking DATA object reads, writes, and transfers.
- `data_viewer_reserve_bytes`: non-borrowable headroom inside that budget for viewer work (playback and its read-ahead, and DATA work a person's API request does). Loader and speculative work remain work-conserving within the rest of the budget, but cannot consume this reserve. It must be smaller than `data_inflight_bytes`, and the difference must fit at least one `extent_size` object.
- `metadata_materialization_cache_bytes`: bounded process-memory budget for decoded metadata snapshots and their immutable records. Historical payloads remain in `history.log` and are read on demand. `8M`..`4G`, default `128M`.
- `retention_check_batch_size`: extent IDs per `have_objects` presence-check RPC issued while planning a DATA retention claim (e.g. accepting a metadata publication). Must fit within `network.max_frame_size` (32 bytes/id plus a small header).
- `retention_check_concurrency`: maximum `have_objects` batches in flight at once, across all peers combined, from a single retention claim. Bounds fan-out against any one peer for an arbitrarily large publication.
- `data_credit_no_progress_deadline_ms`: how long a DATA credit wait may see no lease released anywhere in the arbiter before it fails instead of waiting for ever. Under real load releases happen constantly, so this fires only when the arbiter is wedged. `0` waits without a bound.
- `read_ahead`: extents of read-ahead, at most 64 (default 3).
- `metadata_cache_ms`: at most 5000 (default 250).

### Disk I/O pressure

```yaml
dht:
  io_pressure_overhead_ms: 25
  io_pressure_per_mib_ms: 120
  io_pressure_slowdown_percent: 300
  io_pressure_release_percent: 150
  io_pressure_outlier_percent: 1000
  io_pressure_min_background: 1
```

The DATA backends defend measured device service *time*, which the byte
budgets above do not bound. Each operation is judged against what it should
cost on a coping device, `io_pressure_overhead_ms` plus `io_pressure_per_mib_ms`
per MiB, and pressure is the moving average of actual/expected as a
percentage. Above `io_pressure_slowdown_percent` the device is pressured until
the average falls below `io_pressure_release_percent`; a single operation more
than `io_pressure_outlier_percent` of its own expectation trips pressure at
once (`0` disables that trip). While pressured, speculative work stands aside,
and loader work is held to `io_pressure_min_background` leases only when a
viewer is present, meaning a viewer read within
`maintenance.foreground_quiet_ms` (law 3). A viewer is never gated.

`io_pressure_slowdown_percent: 0` disables the mechanism. Otherwise the release
percentage must be below the slowdown percentage, the two expectation budgets
cannot both be zero, and `io_pressure_min_background` must be at least 1.

`metadata_write_copies: 2` means any two nodes present, not two preselected nodes. Nodes configured with different `write_copies` or `metadata_write_copies` share one namespace.

## Network

```yaml
network:
  listen: 0.0.0.0
  advertise: node-b.example.net
  port: 7437
  inbound_capable: auto    # true | false | auto
  failure_domain: site-a
  heartbeat_ms: 5000
  telemetry_interval_ms: 10000
  dead_after_ms: 30000
  connect_timeout_ms: 2500
  max_frame_size: 256K
  control_no_progress_deadline_ms: 30000
  data_no_progress_deadline_ms: 0
  control_stall_notice_ms: 5000
  data_stall_notice_ms: 120000
  upnp:
    enabled: false
    external_port: 0
    discovery_timeout_ms: 2000
    lease_seconds: 0
  external_ip:
    enabled: false
    timeout_ms: 3000
  connectivity_check:
    enabled: false
    timeout_ms: 3000
```

`advertise` must be reachable by peers, unless the node accepts no inbound
connections at all.

`inbound_capable` says whether peers can connect *to* this node. `false` is
the node behind CGNAT, a corporate NAT, or any network where exposing a port
is not permitted: it connects out to its peers, they answer over the sessions
it opened, and they never dial its advertised endpoint (which is then only a
routing key; `advertise`, `upnp`, `external_ip` and `connectivity_check` are
irrelevant and warned about). When such a peer needs a lane the node has not
opened, it asks over the CONTROL session and the node dials it. `auto` (the
default) is decided by asking a peer to dial back: two consecutive failures
resolve `false`, one success resolves `true`; the answer is persisted under
`state_path/connectivity/` so a restart is not a placement event, and it is
re-checked every 10 minutes while `false` and every hour while `true`. A
founding node (no `bootstrap`) with `inbound_capable: false` is refused at
start-up: nothing could ever join it. Every transport socket also keeps TCP
keepalive probing at 60 s, which keeps NAT mappings warm for any NAT'd node.

`telemetry_interval_ms` is how often a node gossips its telemetry set to its
peers, and therefore how stale another node's view of it can be in
`/api/v1/status` (`nodes[].live_age_ms` reports the actual age). Lowering it
makes peer figures track a busy cluster more closely at proportionally more
control-lane traffic. A set carries at most 64 nodes.

`control_no_progress_deadline_ms` bounds how long a synchronous control-lane
call may sit with no bytes moving in either direction before it is cancelled
and fails with a transient `RPC made no progress ...; cancelled for retry`
error. Callers retry under their own retry policy, so a peer that accepted a
request and then wedged costs one deadline per attempt rather than an
indefinite wait. `data_no_progress_deadline_ms` does the same for object
transfers and is off (`0`) by default because those already have their own
stall/spill handling. `failure_domain` should be identical for nodes that share the same physical/site failure boundary.

`control_stall_notice_ms` and `data_stall_notice_ms` are observability only:
a request outstanding that long logs a `DEBUG` line and is never cancelled.
`0` disables the line. `max_frame_size` must be `4K`..`4M`, and
`connect_timeout_ms` at least 100.

`upnp` asks the gateway for a mapping of `network.port` (or `external_port`
when non-zero; `lease_seconds: 0` requests a permanent mapping) and advertises
the external address it gets. `external_ip` is the fallback when UPnP cannot
supply one: it asks `https://icanhazip.com/` and assumes any port
forwarding is already in place. `connectivity_check` probes the effective
advertised endpoint from this node after startup; a failure can mean the port
is closed or that the gateway lacks NAT hairpin. All three timeouts must be
100..30000 ms.

Bootstrap entries are discovery seeds:

```yaml
bootstrap:
  - node-a.example.net:7437
```

A configured joining node does not invent a separate namespace merely because its bootstrap peer is temporarily unreachable.

## FUSE

```yaml
fuse:
  allow_other: false
  spool_path: /var/spool/macha/fuse
  operation_journal_path: /var/lib/macha/fuse-operations.log
  publication_quantum_bytes: 32M
  publication_no_progress_deadline_ms: 30000
  publication_inflight_bytes: 256M
  publication_pipeline_bytes: 8M
  publication_max_open_writers: 0
  viewer_weight: 95
  loader_weight: 5
  max_spool_bytes: 16G
  spool_reserve_free: 2G
  unmount_if_mounted: false
  fail_closed_mountpoint: true
  watchdog_interval_ms: 1000
  initial_namespace_timeout_ms: 600000
```

`spool_path` defaults to `<state_path>/fuse-spool` and `operation_journal_path` to `<spool_path>/operations.log`.

`allow_other`, `entry_timeout_ms`, `attr_timeout_ms` and `negative_timeout_ms` are also accepted under `filesystem`; the same keys under `fuse` take precedence. `filesystem` also takes `root_uid` (0), `root_gid` (0) and `root_mode` (`"0755"`), the owner and mode of the namespace root, applied only when a new metadata group forms.

The remaining `fuse` keys, with their defaults and bounds:

| Key | Default | Bound |
|---|---|---|
| `entry_timeout_ms`, `attr_timeout_ms` | 1000 | at most 5000 |
| `negative_timeout_ms` | 500 | at most 5000 |
| `absolute_request_timeout_ms` | 15000 | 1..30000 |
| `timeouts.lookup_ms`, `namespace_ms`, `read_ms`, `write_ms`, `sync_ms`, `lifecycle_ms` | 1000, 3000, 10000, 5000, 5000, 2000 | each above 0 and at most `absolute_request_timeout_ms` |
| `request_workers` | 24 | 6..256 |
| `max_pending_requests` | 4096 | 1..65536 |
| `max_pending_operations` | 4096 | 1..65536 |
| `max_pending_write_bytes` | 32M | 1..4G |
| `commit_workers` | 8 | 1..64 |
| `publication_quiet_ms` | 5000 | 0..30000 |
| `max_operation_metadata_bytes` | 64M | 512..4G |
| `namespace_batch_operations` | 256 | 1..`max_pending_operations` |
| `namespace_batch_bytes` | 256K | 1..64M |
| `max_orphan_bytes` | 1G | |
| `max_operation_journal_bytes` | 256M | at least 4096 |
| `hydration_priority` | 2000 | |
| `read_ahead_extents` | 2 | at most 64 |
| `hint_lifetime_ms` | 5000 | |
| `write_through_cache` | true | |
| `watchdog_interval_ms` | 1000 | at least 50 |
| `initial_namespace_timeout_ms` | 600000 | |

`unmount_if_mounted` (default false) controls startup recovery from an unclean daemon exit. When true, Macha inspects the mount table before starting cluster/storage services and removes a mount only if it is identified as Macha/FUSE. An unrelated filesystem at the configured mount path is a hard startup error.

When false, any existing Macha mount is a hard startup error.

`fail_closed_mountpoint` guards the host directory the mount covers during the
20 to 40 s between services starting and the mount coming up. On Linux Macha sets
`chattr +i` on that directory, so nothing, root included, can write into it
while no mount is present; otherwise anything writing to the mount path in that
window fills the host's own disk with files the mount then hides.

The flag stays set after Macha stops: run `chattr -i` if the directory must be
removed. On filesystems without the flag the mode bits are cleared instead,
which does not stop root. Pre-existing entries are logged as an error at
startup and counted as `filesystem.mountpoint_stray_entries`;
`filesystem.mountpoint_immutable` reports whether the flag is set. To inspect
stray entries while mounted, bind-mount the host root elsewhere
(`mount --bind / /mnt/rootview`).

`spool_path` can contain the full accepted-but-not-yet-published write backlog and must be sized accordingly. `operation_journal_path` contains the ordered durable descriptors needed to interpret that spool. `max_spool_bytes` is configurable and defaults to 16 GiB. It is a bounded backlog budget rather than a logical `ENOSPC` point: writes burst at local-spool speed below 50% occupancy, pressure starts publication, and admission is progressively paced from measured completed-publication throughput until it matches that throughput by 90% occupancy. At the bound, writers sleep on publication/retirement events instead of polling or failing. A single write larger than the complete bound is rejected, and `spool_reserve_free` can still return `ENOSPC` to protect physical free space.

`max_pending_write_bytes` bounds copied FUSE write payloads before they enter
the disk spool (32 MiB by default). Admission waits before copying when this
budget is occupied, so the request-count limit cannot translate into an
unbounded heap commitment during a slow or saturated spool.

`max_operation_metadata_bytes` (64 MiB by default) bounds the conservative
heap charge for durable write/truncate descriptors, their checksum vectors,
and a simultaneously active publication snapshot. When full, new mutations
wake publication and wait for a real retirement event; acknowledged work is
never dropped.

Data publication is fairly time-sliced by bytes. A generation retains its
provisional writer and exact spool cursor after each
`publication_quantum_bytes` (32 MiB by default), returns to the loader queue,
and becomes visible only after its final metadata commit. The quantum must be
a multiple of 256 KiB and of the extent size, from one extent to 1 GiB. `publication_inflight_bytes` (256 MiB by default) is
a quantum multiple, up to 16 GiB, and bounds aggregate concurrently admitted publication
work. `publication_pipeline_bytes` bounds provisional extent puts concurrently
started for one file. When omitted it is two extents, capped at one quantum
(8 MiB with the documented 4 MiB extent configuration). An explicit value must
be an extent-size multiple no larger than a quantum or eight extents; lowering
it reduces the loader I/O which may already be in flight when viewer demand
arrives, while raising it can improve bulk-import throughput on higher-latency
storage. These byte bounds work independently of `commit_workers`.

`publication_no_progress_deadline_ms` bounds a publication worker blocked on
retained-memory admission. It is a no-progress budget rather than a time limit
on publishing: any worker in the pipeline completing a quantum re-arms it, so a
slow node is never failed for being slow, while a pipeline where nothing at all
advances fails with `EAGAIN` and enters the ordinary publication retry/park
path instead of waiting forever. `0` waits without a bound.

`publication_max_open_writers` bounds how many files may hold a provisional
writer at once. A writer is retained across clean yields and retryable failures
so a resumed publication never replays spool bytes, and it keeps its
retained-memory extent leases (one filling buffer plus the pipeline) for as
long as it is retained. Publication scheduling is otherwise breadth-first, so
without this bound the number of writers holding partial state is simply the
width of the backlog. A wide enough backlog exhausts the whole loader budget in
leases, after which every writer needs one more extent and none can release
one. No byte budget fixes that, because any budget fills the same way. When
omitted the bound is derived so that the open set's worst case fits
`runtime.loader_memory_reserve_bytes`: `loader_memory_reserve_bytes /
(extent_size + publication_pipeline_bytes)`, never fewer than `commit_workers`.
The bound is soft: the scheduler tests the count before selecting an inode and
the worker opens the writer afterwards, so concurrent workers can overshoot it
by up to `commit_workers - 1`. Size the reserve with that headroom in mind, and
read `peak_open_publications` rather than assuming the configured value was
never exceeded.
Past the bound the scheduler is depth-first over the already-open set, which is
what drains a backlog anyway. Status reports `open_publications`,
`peak_open_publications`, `publication_max_open_writers` and
`data_publication_selections_under_writer_cap`;
`data_publication_progress_events` counts what actually releases publication
memory (extent retirements and commits) and is the field to read when asking
whether a pipeline is moving at all. All FUSE reads and writes are loader/convenience traffic and
do not manufacture viewer demand. Genuine streaming reads receive relative
`viewer_weight` service while publication receives `loader_weight` service
(95:5 by default). The weights are positive relative values, not a static
bandwidth cap: either class borrows all unused capacity while the other is idle.
Under simultaneous demand, bounded loader bursts yield at 256 KiB spool chunk
boundaries and receive a proportional event-driven cooldown; loader progress is
never stopped indefinitely.

These two weights are the [governing laws](principles-and-laws.md#scheduling-laws)
made configurable, and the configuration is wider than the laws are. Each is
validated only as 1..10000 independently, so a pair such as `viewer_weight: 5`
with `loader_weight: 95` is accepted and inverts law 2: a bulk import would
then outrank playback on the same node. Keep `viewer_weight` well above
`loader_weight`. Raising `loader_weight` is the right move for a node doing a
large one-off import with nobody watching, and it should be put back afterwards;
it is not a way to make imports finish faster on a node that is also serving
viewers, because that is precisely what law 2 forbids.

FUSE spool policy is fixed when the frontend starts; changing these values
requires a server restart. Status exposes current bytes, configured limit,
measured publication rate, its aggregate retirement window, cumulative throttle
waits, quantum/yield counts, and peak admitted publication bytes beneath
`diagnostics.filesystem`.
The same object reports pending/peak write-request bytes and fixed extent
executor worker, queue, active and peak counts.

### Retry budgets and parking

These settings are
[discipline 2, one work-item policy](principles-and-laws.md#self-healing-disciplines):
every retried unit of work gets backoff, a failure budget, a parked state
visible in Status, and an operator action, so that "not yet" cannot silently
become "forever".

```yaml
fuse:
  publication_retry_max_failures: 100
  publication_retry_window_ms: 1800000
  publication_retry_initial_backoff_ms: 250
  publication_retry_max_backoff_ms: 30000
  namespace_retry_max_failures: 200
  namespace_retry_window_ms: 1800000
  namespace_retry_initial_backoff_ms: 50
  namespace_retry_max_backoff_ms: 5000
  publication_retry_max_failing_ms: 3600000
  namespace_retry_max_failing_ms: 3600000
```

A data publication that fails with a transient error is re-queued after an
exponential backoff (`initial_backoff` doubling up to `max_backoff`); the
backoff is per inode, so other files keep publishing at full speed. When one
inode has failed more than `max_failures` times inside `window_ms`, or has not
succeeded once for `max_failing_ms` (a backstop for failures too sparse for the
window to catch; `0` disables it), it is **parked**: its
bytes stay in the spool and journal, it leaves the loader queue, the daemon
logs one `WARN` line, `diagnostics.filesystem.parked_publications` counts it,
and `GET /api/v1/manage/filesystem/parked-publications` lists it with the
last error, attempt count and how long it has been failing. A parked file is
tried again, with a fresh budget, whenever cluster membership changes or a
storage backend comes or goes. An operator can also resolve it with
`POST .../parked-publications/<inode>/retry` (fresh budget)
or `POST .../parked-publications/<inode>/abandon` (drops the unpublished
generation, exactly as a corrupt spool record would be dropped). Parking is
never applied to definitive failures (those are handled at once), nor to the
namespace queue, which is ordered and therefore cannot skip an entry: on
budget exhaustion it reports the blocking operation as `EAGAIN` in
`namespace_blocked_op` and keeps retrying at the ceiling backoff.

The remaining FUSE worker/timeout fields bound local kernel-facing work. They do not turn `fsync()` into a promise of cluster-wide convergence; accepted local state is made crash-recoverable first and distributed publication continues asynchronously.

## Streaming

```yaml
streaming:
  enabled: true
  max_sessions: 64
  max_sessions_per_account: 32
  max_transcodes_per_account: 2
  max_video_transcodes: 1
  max_audio_transcodes: 4
  video_decoder_threads: 2
  video_encoder_threads: 0
  pipeline_idle_ms: 60000
  session_idle_ms: 1800000
  session_unused_idle_ms: 120000
  segment_duration_ms: 4000
  max_ahead_segments: 8
  segment_hold_window: 8
  segment_memory_bytes: 67108864
  max_session_holds: 2
  max_concurrent_holds: 64
  segment_timeout_ms: 6000
  transcode_entitlement_idle_ms: 300000
  startup_timeout_ms: 15000
  startup_no_progress_ms: 15000
  start_wait_max_ms: 25000
  start_failed_retention_ms: 60000
  probe_bytes: 8M
  probe_analyze_duration_ms: 5000
  probe_timeout_ms: 20000
  # temp_path: /var/lib/macha/tmp/playback
```

`streaming.enabled` requires `catalogue.api.enabled`. `max_sessions` is
1..1024. Keep it above `max_sessions_per_account` (`0` disables the
per-account bound): otherwise the node-wide limit refuses first and the
account cap is never reached. This is not checked. Neither transcode limit may exceed `max_sessions`.
`max_transcodes_per_account` (2) bounds how many of one account's sessions on
this node may hold a transcode entitlement at once, so one account cannot take
every transcode slot; `0` disables it.

`startup_no_progress_ms` (15000, 1000..120000), `start_wait_max_ms` (25000,
1000..300000) and `start_failed_retention_ms` (60000, 1000..1800000) govern a
`start=async` request: it fails only when its progress has not moved for
`startup_no_progress_ms`; a start long-poll waits at most `start_wait_max_ms`;
a failed async start stays readable for `start_failed_retention_ms`. All three
are published per node in `GET /api/v1/status` (see docs/streaming.md).

`max_ahead_segments` (8) is how far beyond the highest fragment index a client
has actually requested the producer is allowed to run before it parks on a
condition variable, and `segment_duration_ms` (4000) is the target length of
one fragment. Their product is the node's look-ahead: the distance past the
last fragment a client asked for at which a viewer may arrive and still find
media already produced. Arriving beyond it is not an error, but the fragment
does not exist yet and production is sequential, so the node has to encode its
way there at roughly real time while the viewer waits.

`segment_hold_window` (8) is deliberately the same distance. A request inside
it is one production is authorised to reach, so it is held; a request outside
it is one nothing is working toward, so it is refused at once with a retryable
`500 segment_not_ready` and `Retry-After: 1` rather than occupying a hold.
A held request that reaches `segment_timeout` without the fragment arriving is
refused the same way, with `reason=hold_timed_out` in the node log.

**A client must not hardcode these two numbers.** `stream.look_ahead_ms` on
the playback session payload reports their product for that session, so a
client bounds itself against the node it is actually talking to; see
`docs/streaming.md`. A client that assumed the defaults against a node
configured with `max_ahead_segments: 4` would believe it had 32 seconds of
authorised production ahead of the frontier when it had 16.

`segment_memory_bytes` (64 MiB) bounds resident generated fragments; older
consumed fragments spill below `temp_path` rather than stalling production.
`max_session_holds` (2, one in flight plus one prefetch) and
`max_concurrent_holds` (64) bound held requests per session and node-wide.
`segment_timeout_ms` (6000, range 1000..20000) is how long a held request may
wait; it must stay under the tightest client time-to-first-byte deadline,
because a held request sends no bytes.

`transcode_entitlement_idle_ms` (5 minutes) releases a session's transcode
entitlement after that long with no stream activity at all; a viewer paused
longer reacquires it on resume, which may be refused with a `429`. It is
meaningful only between `pipeline_idle_ms` and `session_idle_ms`.

`probe_bytes` (`256K`..`64M`), `probe_analyze_duration_ms` (250..30000) and
`probe_timeout_ms` (2000..120000) bound source inspection. `temp_path`
defaults to `<state_path>/tmp/playback`. Changing `enabled`, `temp_path`,
`segment_memory_bytes`, `video_decoder_threads` or the probe bounds requires a
restart; the other limits apply on live reload.

`pipeline_idle_ms` releases an abandoned physical remux/transcode encoder after
valid current-generation stream requests stop (60 seconds by default). The
logical session remains reconcilable until `session_idle_ms`; invalid or stale
generation retries do not renew the physical lease. This bounds leaked
transcode capacity after a client disappears on an unreliable network without
shortening the logical session lifetime.

`session_unused_idle_ms` (120 s) applies only to a session that has **never**
served a stream object: no playlist, fragment, subtitle or Direct Play body.
The condition is "never used", not "not used recently": one stream request of
any kind earns the full `session_idle_ms` permanently, so a paused or seeking
player is never evicted by this clock. Both clocks run from the session's last
interaction, so a client still polling or PATCHing is safe either way.

It exists because the transcode entitlement belongs to the session, not the
pipeline: reclaiming an idle encoder does not release the slot, so with
`max_video_transcodes: 1` a session created and abandoned would close the node
to transcoding for the whole of `session_idle_ms`. A client that crashed or
lost power cannot send its `DELETE`, so the bound has to be here.

The effective value is the lesser of this and `session_idle_ms`.
`GET /api/v1/playback/status` reports it alongside
`unused_sessions_reclaimed`.

`video_encoder_threads` sets the x264 frame-thread count per video transcode; `0` (the default) uses every hardware thread.

`startup_timeout_ms` and `segment_timeout_ms` are reported to clients on the
per-node entries of `GET /api/v1/status`, in a `playback` object beside
`runtime`, so a client can bound its own attempt against the node it is talking
to instead of hardcoding a guess. A node with `streaming.enabled` false omits
them rather than reporting zero. See "The budgets a node enforces, and where a
client reads them" in `docs/streaming.md`.

A seek is never moved to suit the node's configuration. A transcode generation
begins exactly where the client asked; a remux generation begins at the last
indexed keyframe at or before the request and publishes the remainder as
`seek_offset_ms`, so `segment_duration_ms` and the source's GOP change how much
pre-roll a client fetches but never which content a generation contains. See
"Where a seek actually starts" in `docs/streaming.md` for the invariant.

`video_decoder_threads` bounds decoder parallelism per transformed video in the
range 1–16. It defaults to two so viewer work can use otherwise-idle CPU without
allowing libav to choose an unbounded automatic value. Together with
`max_video_transcodes`, it also bounds the process-wide requested decoder thread
count. Changing it requires a process restart.

## Cache

```yaml
cache:
  path: /var/cache/macha
  max_blocks: 4096
  prefer_metadata: true
```

Cache is best-effort and never satisfies DATA or metadata durability.

## Maintenance

```yaml
maintenance:
  interval_ms: 1000
  foreground_quiet_ms: 2000
  busy_bandwidth_fraction: 0.0
  idle_bandwidth_fraction: 0.10
  foreground_weight: 95
  repair_weight: 5
  cpu_target: 0.10
  background_concurrency: 0
  initial_bandwidth: 32M
  max_bandwidth: 0B
  scrub_fraction: 0.02
  scrub_interval_ms: 2592000000
  no_progress_backoff_ms: 300000
  convergence_settle_ms: 1000
  convergence_max_delay_ms: 10000
  garbage_grace_ms: 2592000000
  collect_garbage: false
```

**Maintenance reclaims nothing unless `collect_garbage` is true.** It turns on the destructive half of maintenance: retiring tombstones, releasing retention claims, and the CONTROL and DATA sweeps. Off (the default), the pass sweeps nothing; deleting a file still removes the copies no claim holds and the namespace no longer names, and repair, the availability survey, rebalance, scrub, compaction and the ledger's verify run either way.

**A failed metadata convergence run retries once things settle.** Its retry backs off from 30 s (`no_progress_backoff_ms` clamped to 5..30 s), doubling to `no_progress_backoff_ms`. A peer joining or leaving, a new head from a peer, or a local commit brings the retry forward: it runs `convergence_settle_ms` after the last such event, so a burst of them costs one run, and never later than `convergence_max_delay_ms` after the first, so a steady stream cannot hold it off. A run that has not failed is not delayed: the first event runs it at once, and the events during it become one follow-up. `convergence_settle_ms` is 0..300000 (0 retries on the first event); `convergence_max_delay_ms` is from `convergence_settle_ms` to 3600000.

`background_concurrency` is the node's background effort ceiling: how many loader or speculative DATA operations (publication and repair, one extent each) may hold an admission lease at once. `0` means half the hardware threads, minimum 1. It counts work on this node's own disk: sending an extent to a peer or fetching one from it holds no slot here, and the peer admits it against its own ceiling. Viewer work is never counted, so playback, its read-ahead and a person's API requests are unaffected; what it bounds is how much CPU (hashing, encryption) and I/O the node spends on its own import and repair traffic at once. The status API reports the ceiling and its use as `data_resources.background_limit` / `background_active` / `peak_background_active`.

`cpu_target` is the share of one core that other work may use before background work slows: above it, repair, rebalance and scrub earn byte credit at `cpu_target` over that load. The maintenance thread's own CPU is not counted, so background work does not slow itself.

`interval_ms` is at least 50, `cpu_target` above 0 and at most 1, and the three fractions 0..1. `no_progress_backoff_ms` (500..3600000) is also the interval between garbage-collection passes. `scrub_interval_ms` is 60000..31536000000.

Maintenance performs DATA repair/rebalance/GC/scrub and catalogue control convergence/GC. Foreground media and mounted MachaDFS activity take priority.

`garbage_grace_ms` is the absence horizon (30 days by default). A node removes an object's bytes only once it has itself seen the object unreferenced and unclaimed for this long, on its own clock, so a node may be away this long and still find what its branch refers to. A node not heard of for this long (and never sooner than twice `network.dead_after_ms`) is dropped from the known-node roster. Retirement tombstones are pruned after it.

**A new object's second copy is sent at once, but only where there is room.** Each object written to a single node is pushed straight to another placement owner by prompt replication, ahead of repair. It skips an owner whose gossiped storage has less than an extent free, and gives up on an object after five refused sends (30 s doubling to 4 min), leaving it to repair. `diagnostics.prompt_replication` in `GET /api/v1/status/diagnostics` counts `copies`, `failures`, `skipped_no_room` and `dropped`; `queued` is the number of objects still waiting for their second copy.

**Replica repair is paced, never stopped.** While any higher class is busy (a viewer, mounted reads, or the loader: ingest, torrents, FUSE publication), repair runs in bounded turns followed by a proportional cooldown, receiving `repair_weight` time for every `foreground_weight` of theirs (95:5 by default, the same duty-cycle form as `fuse.viewer_weight`/`loader_weight`). When nothing of a higher class is present, here or at a peer, it runs unrestricted at the whole measured link. Its turns end between operations: an extent already in flight completes and is kept. Both weights must be 1..10000; zero is refused, because a repair that stops while the node is busy never restores a copy on a node that is always busy, and a lost copy is lost data (law 4).

`busy_bandwidth_fraction` governs rebalance and scrub only. Repair earns credit at `idle_bandwidth_fraction` of the link only while a higher class is present, here or at a peer, and shares time by the weights; with none present it earns at the whole link, bounded by `max_bandwidth`.

**Credit pays for transfers, not for finding them.** A repair step runs whenever its share allows. It works from what the availability survey learns, by difference, of what each peer holds: an object a preferred owner lacks is offered to that owner before it is sent, so each copy moves once, and an object this node should hold and lacks is pulled from a node that has it. A copy found corrupt, by scrub or a read, is removed and then repaired as missing. A step stops at the first transfer its credit or its window cannot yet cover and resumes there when the credit is due. A pass whose lists change under it is followed by another. Repair is Dagda's; see its [documentation](https://github.com/tomdionysus/dagda) for the mechanism.

The credit rate is the node's measured throughput to its peers, or `idle_bandwidth_fraction` of it while a higher class is present. Only transfers of at least half an extent are measured: a smaller one is mostly a round trip and the far end's write, and counting it would put the estimate at a few percent of the real link.

**Repair's memory follows the node's budget, not the link.** The bytes repair has in flight are at most an eighth of `runtime.retained_memory_bytes`, never less than one extent, however fast the link is measured to be. Resident, that is the window queued to send plus about one extent being read.

**A peer's viewers pace repair too.** When another node reports foreground or read-ahead cluster traffic (`nodes[].traffic` in Status) in its latest telemetry, repair takes its weighted turns exactly as it does for this node's own viewers: its transfers share those viewers' links. It is paced, never stopped. A node is usually serving someone, and a copy not restored now makes a later viewer wait.

`diagnostics.repair.pass_gates` counts steps that `ran`, passes turned away by `share` or a `quiescent` wait, and steps that stopped for `credit`.

## Catalogue

Catalogue scanner/API configuration is optional. Scanner roots are provider-specific:

```yaml
catalogue:
  scanner:
    enabled: true
    providers:
      movies:
        enabled: true
        roots: [/Movies]
        tmdb:
          enabled: true
          token_file: /etc/macha-tmdb.token
      tv:
        enabled: true
        roots: [/TV]
        tmdb:
          enabled: true
          token_file: /etc/macha-tmdb.token
      music:
        enabled: true
        roots: [/Music]
        musicbrainz:
          enabled: true
          contact: https://example.invalid/macha
      books:
        roots: [/Books]
        openlibrary:
          enabled: true
          contact: https://example.invalid/macha
          cover_size: L
```

The scanner is off by default. Its other keys, with defaults and bounds:
`interval_ms` (21600000, at least 10000), `rescan_debounce_ms` (10000,
1000..600000), `rescan_max_delay_ms` (600000, at least 1000 and at least the
debounce), `max_provider_requests_per_scan` (32, 1..10000),
`provider_batch_delay_ms` (30000, 1000..3600000) and `max_artwork_bytes`
(16M, 64K..128M). An enabled provider needs at least one root, and every root
is absolute. A `tmdb` block takes `enabled`, `token_file` (required when the
movies or tv provider is enabled with the scanner on), `language` (default
`en-GB`) and `image_size` (default `w500`). `musicbrainz` takes `enabled`,
`contact` and `cover_size` (default 500). `music` also takes a `discogs`
block, off by default, whose `token_file` is required when it is enabled.

The `books` provider runs when `books.enabled` is set (below) and its own
block does not say `enabled: false`; it never runs without it. Make the root
before turning it on: a configured root that does not exist makes every scan
partial, and a partial scan prunes nothing.

It catalogues `.epub`, `.pdf`, `.mobi`, `.azw`, `.azw3`, `.prc`, `.fb2` and
`.cbz` files.
For each it reads, in order: the file's own record (an EPUB's package, a
MOBI or AZW3 header: title, authors, ISBN, publisher, date, description,
cover); Calibre's `metadata.opf` beside it, for what the file lacks (often
the series); the folders and file name; and a cover image beside it
(`cover.jpg`, `cover.png`, `folder.jpg`, or an image named after the book)
when the file has none. A file name `Title - Author` whose two halves are
both folders above it is read that way round, whichever folder is the
title (`Title/Author/` or Calibre's `Author/Title (id)/`). Open Library (no
key; `cover_size` is `S`, `M` or `L`) is then asked by ISBN, else by title
and author, trying both readings of a path that could be either; a book it
does not know is catalogued from the file. Open Library is asked at most
once a second, like MusicBrainz.

An author credit is read as a reader would: `Pembrooke, Tessa` is Tessa
Pembrooke, a comma list of full names is several authors, and `Unknown` is
no author. A title that is only the file's internal database name is no
title, so the folders and file name give it. Store clutter is taken off a
file's title and names the series: `Rising Smoke: (Fenmoor novel 40)` is
Rising Smoke in Fenmoor at 40. An Open Library edition's series is used
when the file gives none and the entry says it is a series. `published` is
a plain date when the file holds a timestamp, the nearest day to it.

Each book the scanner makes records the version of these rules
(`external_ids.macha_book_rules`). When the rules change, the scanner reads
every book it made under older rules again and replaces it, with any author
or series only it named; a book edited by hand is left alone.

### Books

```yaml
books:
  enabled: true
  conversion:
    enabled: true
    mobitool: /usr/bin/mobitool
    cache_path: /var/cache/macha/book-conversions   # default <state_path>/book-conversions
    cache_limit: 10G
    timeout_ms: 60000
    max_concurrent: 1
    max_source_bytes: 512M
```

`books.enabled` (default `false`) is the one switch for book support on a
node: the books scan provider and conversion. A binary built with
`-DMACHA_ENABLE_BOOKS=OFF` refuses it at start. Without it a node still
reads a catalogue holding books, lists them and serves their files; it does
not scan for them or convert them.

`books.conversion` (default off, needs `books.enabled`) converts a MOBI or
AZW3 book to EPUB on request with libmobi's `mobitool`, installed separately
(Debian: `apt install libmobi-tools`). Each conversion runs as a child
process at low priority, at most `max_concurrent` (1..16) at once, and is killed at
`timeout_ms` (10 s to 2 h; a novel takes well under a second). An encrypted
book is refused. Converted copies stay on the node under
`cache_path` until it passes `cache_limit` (at least 64M), when the least
recently served go first. A source larger than `max_source_bytes` is
refused. The routes are in [the catalogue](catalogue.md#conversion).

`ignore_terms` (default `[sample]`) keeps files out of the catalogue: a file
is not catalogued when a word of its path below the scanner root equals one of
the terms, ignoring case. Words are the runs of letters and digits, so
`sample` matches `Sample/film.mkv` and `film-sample.mkv` but not
`Samples of Joy.mkv`. An empty list catalogues everything. An ingest hint for
such a file ends `no_match` with result `ignored_term`.

```yaml
catalogue:
  scanner:
    ignore_terms: [sample, trailer]
```

Artwork fetched by providers is ordinary DATA. Catalogue manifest/shards are CONTROL.

### API server

```yaml
catalogue:
  api:
    enabled: true
    listen: 127.0.0.1
    port: 7438
    workers: 16
    control_workers: 4
    max_connections: 1024
    max_queued_requests: 256
    client_io_timeout_ms: 30000
    client_stall_timeout_ms: 300000
    stream_chunk_bytes: 256K
    staging_chunks: 2
    keep_alive_max_requests: 100
    keep_alive_idle_timeout_ms: 15000
    slow_request_threshold_ms: 1000
    reactor_stall_threshold_ms: 50
    compression: true
    compression_min_bytes: 1K
    compression_level: 6
    compression_max_asset_bytes: 4M
    max_request_bytes: 8M
    artwork_capability_ttl_ms: 2592000000
    # advertised_endpoint: https://node-b.example.net:443
    # token_file: /etc/macha-api.token
```

`advertised_endpoint` is the URL clients are told to use for this node
(`nodes[].api_endpoint` in Status), stated because the outer address behind a
TLS-terminating proxy or port forward cannot be derived from `listen`/`port`.
It must be `http://` or `https://` plus a host and optional port: a path,
query, fragment or userinfo is rejected at startup, and an IPv6 literal must be
bracketed. Empty means `http://` this node's resolved `network.advertise` and
`port`.

`artwork_capability_ttl_ms` (30 days) is the lifetime of the signed artwork
URLs in catalogue responses, which let a client load artwork with a plain
`<img src>`. It is also the response's `max-age` and the interval at which
every artwork URL changes, so a short value makes every client re-download
every poster. An expired URL is recovered by re-fetching the catalogue item.

Validated ranges: `workers` 1..256, `control_workers` 1..64,
`max_connections` and `max_queued_requests` 1..65536, `staging_chunks` 1..64,
`stream_chunk_bytes` `16K`..`4M`, `client_io_timeout_ms` 1000..300000,
`client_stall_timeout_ms` 1000..600000 and at least `client_io_timeout_ms`,
`max_request_bytes` at least `1K`.

The server is one reactor thread that owns every socket, plus two pools of threads that only compute (see `docs/streaming.md`, "Public HTTP behaviour"). `workers` is the data lane: catalogue, playback, web assets, and every body read that can block on a disk or a replica. `control_workers` is the control lane: status, session and account routes, so they are answered while the data lane is saturated. `/api/v1/health` is answered by the reactor itself, never queued for a worker. Password hashing runs scrypt on the control lane: a sign-in's check, and a new or changed password on the account routes, share one limit of `session.max_concurrent_password_checks`, which must be below `control_workers` (the node refuses to start otherwise), so hashing can never take the whole lane. At 0 every sign-in and password change is answered `429`. With every slot in use the route answers `429 try_later` with `Retry-After: 1` at once, never waits. `client_io_timeout_ms` is how long a connection may go with no progress while its request is read or its status line and headers are sent; past it the connection is closed. `client_stall_timeout_ms` is how long a response body may wait, from the last byte sent, on a reader that has stopped reading: a video element stops pulling once it has buffered enough, and its stream must outlast the pause. Past it the connection is closed and logged at INFO as `HTTP stalled response closed`, with the peer, the route, the body's bytes, those sent and pending, and the milliseconds since the last send. A reader that takes a byte now and then keeps its connection; how many such connections a node holds is bounded by `max_connections`, and their memory by `staging_chunks` × `stream_chunk_bytes` each. `max_connections` bounds open connections; an idle kept-alive connection is a descriptor and a small struct, not a thread. `max_queued_requests` bounds how many requests may wait for a lane worker before the reactor answers `503 overloaded` with `Retry-After: 1`. `staging_chunks` is how many `stream_chunk_bytes` chunks a streaming response may hold ahead of a slow client, so streaming memory is at most connections × `staging_chunks` × `stream_chunk_bytes`. A handler slower than `slow_request_threshold_ms` is logged with its route; a reactor pass longer than `reactor_stall_threshold_ms` is counted in diagnostics as a stall, which should never happen.

`compression` gzips text responses on the way out: JSON from the API, and the web client's HTML, CSS and JavaScript. It applies only to complete in-memory bodies above `compression_min_bytes` (at least 64), and only for a client whose `Accept-Encoding` asks for it. Media is never compressed: it is already compressed, it is streamed rather than buffered, and the reactor sends it from resident memory without a copy. Neither are images, fonts or wasm, for the same reason. `compression_level` is the zlib level, 1 to 9; 1 gives most of the ratio for a fraction of the CPU, which is what a Pi-class node wants. Every compressible response carries `Vary: Accept-Encoding` whether or not it was compressed, so a shared cache keys the two representations apart.

For the web client, a precompressed file sitting next to the asset (`app.js.gz` beside `app.js`) is preferred and costs no CPU per request. When the client build did not produce one, an asset up to `compression_max_asset_bytes` (at most `64M`) is compressed on demand instead; larger ones are streamed unchanged. The compressed and uncompressed forms of an asset never share an entity tag, so revalidation cannot return the wrong one.

Set `compression: false` on a node that sits behind a proxy which already compresses. That is a supported deployment, not a degraded one, and the counters `responses_compressed` and `compression_bytes_saved` in the diagnostics route say what the setting is actually doing.

## Live channels

```yaml
live:
  channels: 4
  sources:
    - name: news
      enabled: true
      socket: /run/macha-live/http.sock
      settings:
        name: Example News
        channels:
          url: https://lists.example.net/news.m3u
          headers: {User-Agent: "Example/1.0"}
          refresh_seconds: 3600
```

A source is a plugin: a separate program that lists channels and names their
streams. `live.sources` holds at most 32, and none by default.

- `name`: letters a-z, digits and `-`, different for each source. It begins the
  id of each of its channels.
- `enabled` (default `true`).
- `socket` (default `/run/macha-live/http.sock`): where the plugin's systemd unit
  listens. The default is the packaged plugin for HTTP sources, which serves
  several sources, each on a connection of its own; its unit accepts 4
  (`MaxConnections` in `macha-live-http.socket`).
- `settings`: a map handed to the plugin unread. Macha does not check its keys. An
  unquoted number, `true`, `false` or `null` is given as that, and all else as
  text. A cookie or a password in it makes the configuration file a secret.

The settings of the plugin for HTTP sources: `name`, required, what it calls
itself; `channels` with the `url` of an M3U list, required, `headers` and `refresh_seconds` (default 3600); `guide` with the same
(default 21600), an XMLTV document, read from the address the list names when
it has no `url`; and `streams` with `headers`, which win over the list's own. The
headers of each go only with its own requests.

`live.channels` (1..64, default 4) is how many channels this node reads at
once, whatever the number of their viewers. Viewers are limited by
`streaming.max_sessions` and `streaming.max_sessions_per_account`, counted
apart from the films' sessions, and a request for a segment that is not there
yet is held for `streaming.segment_timeout_ms`. These three apply on a reload.
See [Watch a live channel](streaming.md#watch-a-live-channel).

## Streaming, ingest and acquisition

Streaming, ingest and BitTorrent configuration remain independent of the storage authority model. Their fields are shown, with comments, in [`../macha.yaml.example`](../macha.yaml.example).

`ingest.enabled` requires `catalogue.scanner.enabled`, and `torrent.enabled`
requires `ingest.enabled`. Both are off by default. `ingest.max_concurrent_jobs` is 1..64 (default 10)
and `torrent.max_active` 1..64 (default 4). `ingest.staging_path` defaults to
`<state_path>/tmp/ingest` and `ingest.staging_limit` to 100G (at least 1M);
`copy_chunk_bytes` is 64K..8M (default 1M), `checkpoint_bytes` from
`copy_chunk_bytes` to 4G (default 64M), and `blocked_retry_ms` 500..600000
(default 5000). `streaming.temp_path` defaults to `<state_path>/tmp/playback`.
`torrent.listen_port` (default 6881) must be non-zero when torrents are on; an
empty `listen_interfaces` binds the advertised address.

`torrent.disk_threads` (default 2, at least 1) is the number of threads doing
the torrent's file I/O. Every read, write and hash they perform is admitted by
the DATA arbiter as loader work and timed into the disk-pressure monitor above,
so a download yields to a viewer on a slow device. It takes effect at
restart; `max_active`, the rate limits and `log_level` apply on live reload.

`torrent.accept_new_jobs` (default true) set false drains a node: it
keeps the torrent jobs it has, takes no new one, and stays listed in
`GET /api/v1/torrents/nodes` with `not_accepting_reason` `draining`.
`torrent.remove_on_complete_after_ms` (absent or null = off; 0..86400000) is
how long after a torrent completes it is removed; it is reported as
`default_remove_after_ms`. Both apply on live reload.

## Sessions and accounts

```yaml
session:
  allow_anonymous: true
  anonymous_ttl_ms: 2592000000
  max_sessions: 4096
  max_users: 4096
  max_concurrent_password_checks: 2
  failed_login_attempts: 5
  failed_login_lockout_ms: 30000
```

- `allow_anonymous` (default true): `POST /api/v1/session` without credentials mints a session for the `anonymous` account, with that account's current roles. False requires a sign-in for everything.
- `anonymous_ttl_ms` (30 days, at least 60000): a session's lifetime from creation. There is no renewal; a client signs in again.
- `max_sessions` (4096, 1..1000000) and `max_users` (4096): limits on sessions and accounts.
- `max_concurrent_password_checks` (2): scrypt checks in flight on this node, below `catalogue.api.control_workers` (see API server above); 0 refuses every sign-in. It is a local brake and is not replicated.
- `failed_login_attempts` (5) and `failed_login_lockout_ms` (30000): repeated failed sign-ins lock the account out briefly.

## Cache warming

```yaml
hydration:
  enabled: true
  interval_ms: 100
  active_timeout_ms: 30000
  max_inflight: 4
  catalogue_lookahead: 1
  engines:
    read_ahead:
      enabled: true
      priority: 1000
    current_file:
      enabled: true
      priority: 700
    catalogue:
      enabled: true
      priority: 300
```

Hydration fetches DATA objects into the local cache ahead of playback. Three engines propose objects: `read_ahead` (the extents just ahead of a playing position), `current_file` (the rest of the file being played) and `catalogue` (the next `catalogue_lookahead` items, for example the next episode; 0..16). Each engine's share of the fetching is proportional to its `priority`; an enabled engine's priority must be 1..1000000, and only `enabled: false` turns an engine off. Runs stay in order, so a next episode is warmed from its start. `max_inflight` (1..64) bounds fetches in flight, `interval_ms` (at least 10) is how often the scheduler looks for work, and an engine's observation of a playback lapses after `active_timeout_ms` (at least 1000) without a new one.

## Web client

`web.root` names a directory of built web-client assets to serve at the server's root. It defaults to the packaged web-client directory when that directory exists; a node with no `web.root` answers non-API paths with `404`.

```yaml
web:
  enabled: true
  root: /var/lib/macha/web
  index: index.html
```

| field | meaning |
|---|---|
| `enabled` | `true` by default; set `false` to stop serving a client whose `root` is still configured. |
| `root` | Directory of built assets. Only this directory is served. |
| `index` | The document served for any path that is not a file under `root`. Must be a file name inside `root`, not a path. Defaults to `index.html`. |

A path that names a file under `root` is served as that file, with a content type from its extension, an `ETag`, and `Cache-Control: public, max-age=3600`. Every other path is answered with the index document under `Cache-Control: no-cache`, so a deep link like `/library/artist/x` reaches the client, which resolves the route itself once it has loaded. The index is revalidated on every load because it names the current asset bundle; without that a deploy stays invisible until the browser decides otherwise.

**The API namespace is never served from here.** Everything under `/api`, not merely `/api/v1`, remains the server's, including its `404`s: a client asking for an endpoint that does not exist is told so in JSON rather than handed an HTML page its parser will choke on. Reserving the whole prefix means a later API version cannot be silently swallowed by the client's fallback.

Client assets are served without a bearer token, since a browser has none until the client has loaded and asked for one. `root` must therefore contain only material meant to be public. Nothing outside it is reachable: request paths are checked one segment at a time and a segment that is empty, `.`, `..`, or begins with a dot is refused, so a request can neither climb out of the root nor read build leftovers such as `.env` or `.git`. A refused path falls through to the index rather than to a `404`, so probing cannot be used to learn whether a file exists.

The client is served while local services are still recovering, because it is static files and depends on none of them. That is deliberate: the client loads and shows what `/api/v1/status` reports, rather than failing to load at all during a recovery.

A node configured with a `root` that does not exist, or one with no index document, answers `503 web_client_unavailable` rather than `404`: a misconfigured node says so instead of pretending the route was never there, and starts serving as soon as the files appear, without a restart.

## Logging

`log_level` accepts `ALL`, `DEBUG`, `INFO`, `WARN`, or `ERROR`. `ffmpeg_log_level` is an independent libav threshold and can be more verbose than the Macha application threshold. Dannan's and Dagda's own lines go through the same log under `log_level`, each led by its scope (for example `dagda.gc:`).

`torrent.log_level` is the same kind of independent threshold for the libtorrent alert stream. `INFO` (the default) keeps the explicit lines (listen results, DHT bootstrap, port mapping, every warning) and drops the per-alert chatter. `DEBUG` bridges every alert the session subscribes to (tracker announces, DHT traffic, peer errors), which on a busy node is well over a thousand journal lines a minute and will evict the rest of the journal within hours. `ALL` additionally subscribes libtorrent's internal tracker, peer, session, torrent and DHT log categories. It applies live on reconfigure.
