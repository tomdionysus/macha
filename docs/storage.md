# Storage

Macha's store is Dagda's. Macha opens one Dagda node per process and sets its options in `store_node_options` (`src/cluster/store_node.cpp`). This page says what Macha asks of the store and what each setting does; how Dagda places, packs, repairs and collects is Dagda's documentation.

## Storage classes

- **DATA**: immutable payload objects (media extents, artwork, subtitles, blobs), addressed by SHA-256 of the plaintext. Placed, replicated, repaired and collected by Dagda under `dht.replicas` and `dht.write_copies`.
- **CONTROL**: content-addressed control objects: the namespace tree's nodes, catalogue shards and manifests, tombstone batches. Kept in Dagda's control store, with its own quota, on every node. Metadata commits themselves are Macha's (see [Metadata](metadata.md)).
- **Cache**: optional, non-authoritative. A cache copy can serve a read and never counts toward a replica target or metadata durability.

## DATA backends

```yaml
storage:
  hosts_extents: auto
  data:
    backends:
      - path: /mnt/disk-a/macha-data
        limit: 8T
        reserve_free: 4G
      - path: /mnt/disk-b/macha-data
        limit: 16T
        reserve_free: 4G
    packing:
      threshold: 1M
      target_size: 64M
```

- `limit` (required) caps authoritative DATA on that backend. `reserve_free` is a second gate against the real filesystem's free space.
- `packing.threshold` (1 MiB) and `target_size` (64 MiB): objects at or below the threshold are packed; larger ones are stored loose. Packing is local to Dagda and never visible to the cluster.
- `storage.hosts_extents` (`auto`): whether this node holds DATA. `auto` resolves true only when the node has a DATA backend and accepts inbound connections (`resolve_hosts_extents`). A node that does not host extents (an edge node) needs no backend, is never a placement candidate, and writes to the nodes that are.
- `storage.ledger_cache` (64 MiB): memory for Dagda's object ledger, shared between the control store and the DATA backends.

Each backend carries Dagda's identity marker. A non-empty backend without one is refused, not adopted.

## Writes and replicas

```yaml
dht:
  replicas: 3
  write_copies: 1
  write_stall_ms: 2500
  extent_size: 16M
```

- `replicas` is the converged copy count Dagda's repair works toward.
- `write_copies` is the copies sought before a write returns. A write returns on the copies that landed once no further node can take one promptly; a peer that stalls past `write_stall_ms` is not waited for once one copy has landed. A write is never refused for lack of peers.
- `extent_size` is the size of a file extent, the unit of DATA a file is cut into.

Placement is Dagda's: stable and capacity-weighted, so a small or full node falls through to the next candidate and does not cap the cluster.

## Admission

Dagda admits DATA work by class with the settings Macha gives it:

- `dht.data_inflight_bytes` (128 MiB) bounds DATA in flight on the node; `dht.data_viewer_reserve_bytes` (32 MiB) of it only viewers may take.
- `dht.data_credit_no_progress_deadline_ms` (120000): a DATA credit wait fails after this long with no lease released anywhere, that is, only when admission is wedged. Zero waits unbounded.
- `dht.io_pressure_*` drive a device-pressure gate. An operation's expected cost is `io_pressure_overhead_ms` (25) plus `io_pressure_per_mib_ms` (120) per MiB, and pressure is the moving average of actual over expected. Pressure trips at `io_pressure_slowdown_percent` (300), or at once when one operation passes `io_pressure_outlier_percent` (1000), and clears at `io_pressure_release_percent` (150). Under pressure loader and speculative work is held to `io_pressure_min_background` (1) leases; viewers are never gated. A zero slowdown turns the gate off.
- `maintenance.background_concurrency` bounds speculative DATA work (0 means half the hardware threads, at least one).

Dagda's device I/O reserve is off: Macha sets `device_reserve = false`, so no share of a device is kept for control work.

## CONTROL object storage

```yaml
storage:
  metadata:
    path: /var/lib/macha/metadata-objects
    limit: 4G
    packing:
      threshold: 1M
      target_size: 64M
```

`path` defaults to `<state_path>/metadata-objects`. Its quota is independent of DATA, so DATA exhaustion cannot block a metadata commit. `limit` (4 GiB) is a safety ceiling; size and monitor the filesystem beneath it. Where the state path and a DATA backend share a filesystem, the backend's `reserve_free` is what keeps room for control growth.

## Cache

```yaml
cache:
  path: /var/cache/macha
  max_blocks: 4096
  prefer_metadata: true
```

Macha passes `path` and `max_blocks` to Dagda's cache as given (also `--cache-path` and `--cache-blocks`); `prefer_metadata` (true) asks Dagda to seed it.

## Reads

A read asks Dagda for an `ObjectId`; Dagda tries local storage, then the cache, then remote holders. Reading a remote copy does not make the reader a holder, so a node whose DATA is full still serves remote artwork and media.

## Garbage collection

Nothing is reclaimed unless `maintenance.collect_garbage` is true (see [Configuration](configuration.md#maintenance)). Macha's maintenance loop drives Dagda's collector; Dagda's own scheduler is off.

Committed metadata is the reachability authority, and Macha supplies it (`MachaReachability`, `src/ledger/macha_reachability.cpp`). File extents and artwork make up the DATA live set; catalogue shards and manifests and every namespace tree node reachable from a tree root make up the CONTROL live set. A tree node that cannot be read leaves the inventory unbuilt, so nothing is collected against a partial set. Claims are released only against the sole accepted head, so nothing is released while a second head stands.

Collection reads this node's own state and waits for no other node. What protects another node's references is time: an object's bytes go only once this node has itself seen it unreferenced and unclaimed for `maintenance.garbage_grace_ms` (30 days by default), on its own clock, from its own first sighting. Dagda keeps the sightings under `<state_path>/retention/`, so a restart does not restart the wait. DATA and CONTROL are swept separately.

The cost: if an object is deleted on one side of a separation and still used on the other, and the separation outlasts the grace, the merged file may have extents nobody holds. The availability survey reports such a file as incomplete (see [Files and availability](files.md)).

## Fresh-storage boundary

Dagda opens its own layout. The state directory is marked `dagda-state-layout-v19` in `<state_path>/storage-layout`; each DATA backend carries a `dagda-backend-v19` marker in `.macha.backend`, mirrored under `<state_path>/backend-identities/`. A state or backend holding a store's files without its marker is refused. A state or backend in the older v18 layout is refused with a reason naming `dagda-migrate`, which converts it in place with the node stopped; see `dagda-migrate(1)` and Dagda's migration guide.
