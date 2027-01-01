# Macha architecture

## Governing laws

Four laws govern every Macha project, and five self-healing disciplines go
with them. Every project numbers them the same way; the server's statement of
them is [Principles and laws](docs/principles-and-laws.md). Read that first. The source
and reviews cite them by number: "law 2", "discipline 5".

1. **Thou Shalt Not Make Control Wait.**
2. **Thou Shalt Not Make The Viewer Wait.** And no viewer may be allowed to
   make another viewer wait.
3. **Thou Shalt Not Make The Ingester/Loader Wait, Unless It Would Make The
   Viewer Wait.**
4. **Thou Shalt Not Shoot Thyself In The Foot.**

This section is how they apply in the node.

**Resolution order.** Law 1's reservation is set aside first, law 2 takes
priority within what remains, and law 3 governs everything left. Law 4 takes
no part in that contention; it is a veto over all three.

**Where each law lives in the node.** The laws are why the node has class
memory reserves rather than one budget (`runtime.control_memory_reserve_bytes`,
`viewer_memory_reserve_bytes`, `loader_memory_reserve_bytes`, beside
`reassembly_memory_reserve_bytes`, the headroom inbound RPC frame reassembly
needs so a peer's confirmation can always be received), why work
is ranked control, viewer foreground (with read-ahead behind it), loader, then
speculative (Dannan's `WorkClass`, the one definition, read through
`work_class()`), why the HTTP server runs separate control and data lanes, and
why Macha's cluster messages ride Dannan's control lane, with the metadata
notice read on the session ahead of every queue. Each of
those is one law expressed in a different resource. A change to any of them is
a change to a law and should be argued as one.

**Law 3's share.** While a viewer and loader publication are both runnable,
FUSE service is weighted `fuse.viewer_weight: 95` to `fuse.loader_weight: 5`
by default: the loader keeps a non-zero share and is never stopped, and either
class takes everything while the other is idle. Maintenance repair is paced the
same way (`maintenance.foreground_weight: 95`, `repair_weight: 5`).

**Disk I/O by class.** Macha turns off Dagda's device I/O reserve
(`admission.device_reserve = false` in `store_node_options`), so no share of
device I/O is set aside for control work. Control work that Macha runs (health,
membership, metadata notices) travels on Dannan's control lane and reads no
DATA device. DATA device I/O is protected by class through Dagda's admission:
`dht.data_inflight_bytes` bounds DATA in flight, of which
`dht.data_viewer_reserve_bytes` only viewers may take; a device-pressure gate
(`dht.io_pressure_*`) holds loader and speculative work to
`io_pressure_min_background` leases while the device is slow and never gates
viewers; and the FUSE and repair weights above.

**Law 2's second clause, in the node.** A resource that is rationed against
background work but unrationed *per account* is a law-2 violation waiting for
a rogue or merely enthusiastic client, and the node cannot tell those apart.
Every per-viewer resource has a per-account bound as well as a node-wide one,
and a session cheap enough to be exempt from one limit is not thereby exempt
from being counted against the others.

**Law 2's two sanctioned waits.** Law 2 is not absolute in the sense that a
viewer never blocks on anything; it is absolute in the sense that no *other
class of work* may be the reason a viewer blocks. Where a viewer genuinely
waits (a request beyond the produced frontier, a held segment), the wait is on
production that viewer itself demanded, it is bounded by configuration, and the
bound is published to the client. Those two cases are documented as such in
[Streaming](docs/streaming.md); they are the exceptions, and they are not
precedent for a third.

**Why law 4 exists.** Every kind of non-recoverable state it names can
occur on the hardware Macha runs on: a replica that cannot rejoin because a
cache is smaller than its own unit of work, a process that cannot be stopped
without `SIGKILL` because a loop never checks its stop token, and a board that
browns out under sustained load with no remote power control. Any one of those
is law 4; together they are why it is a law rather than a preference.

### The disciplines in the node

1. **Re-derive, don't assert.** A durability, placement or confirmation check
   that fails against recorded evidence probes the content-addressed truth.
   Content addressing makes ground truth one `has(id)` away.
2. **One work-item policy.** The parked state is visible in Status, and no RPC
   waits without a deadline.
3. **Recover by resolving.** The outcome is re-journalled and counted in
   Status. Recovery may refuse to start only on key mismatch or header
   corruption. A configuration the node cannot work with (unknown keys,
   unmarked storage, an `inbound_capable` setting that contradicts the
   network) is refused at startup as a separate matter: it is the
   operator's to correct, not state to recover. This is also an operational
   rule: a node is expected to settle bad input and stay
   online, and repairing state by hand on a node is not the remedy for a
   recovery path that refuses.
4. **Compact history out of the hot path.** A metadata snapshot's size is a
   function of the live namespace.
5. **A bound smaller than one unit of its own work is not a bound.** A cache
   or budget that cannot hold one unit of the work it serves does not slow that
   work down, it stops it: the work runs with no usable capacity and makes
   almost no progress while consuming a core. A bound is checked against its
   unit of work, and a bound that cannot hold one is detected and reported,
   not left for an operator to find.

## Layers

MachaDFS (Macha Distributed File System) is a distributed media filesystem, not a general-purpose distributed POSIX filesystem. Its model is immutable content-addressed objects plus replicated, branch-reconciling namespace and control metadata.

```text
Macha   FUSE frontend, HTTP API, catalogue, media, playback, live TV,
        acquisition, metadata replica and merge, namespace tree,
        availability survey, maintenance loop
          |
Dagda   object store: DATA backends, control store, cache, placement,
        replication, repair, retention claims, garbage collection, packing,
        durability, scrub
          |
Dannan  transport, roster and membership, telemetry, inbound reachability,
        retained-memory ledger, work classes
```

Macha builds Dagda's options in `store_node_options` (`src/cluster/store_node.cpp`) and Dannan's in `dannan_node_config` (`src/cluster/dannan_bridge.cpp`). [Storage](docs/storage.md) and [Cluster](docs/cluster.md) list what it sets.

## Object identity

A logical object is identified by SHA-256 of its plaintext bytes. Encryption and physical representation are Dagda's and never change the `ObjectId`.

Files are namespace metadata and ordered extent references (`dht.extent_size`, 16 MiB by default). Holes remain metadata. Completed extents are published incrementally; a media file need not be held in memory.

## DATA

DATA objects (extents, artwork, subtitles, blobs) are Dagda's to place, replicate, repair and collect. Macha sets the targets: `dht.replicas` (3) copies sought in the end, `dht.write_copies` (1) before a write returns, and `dht.write_stall_ms` (2500) before a stalled peer is passed over. A node with `storage.hosts_extents` false stores no extents and writes to the nodes that do. Cache copies never count.

## CONTROL and metadata

Namespace metadata is Macha's: an encrypted immutable DAG that every node replicates. An ordinary commit is accepted on the committing node alone once it durably holds the commit; it is then offered to every node present, and convergence delivers it to nodes that were away. A merge, a reconfiguration and the genesis commit seek `dht.metadata_write_copies` (2) copies on the nearest nodes before acceptance. Accepted heads are a set, so separated nodes may create valid branches; replicas reconcile divergent heads by a deterministic merge and materialise incompatible alternatives as durable conflicts (see [Metadata](docs/metadata.md)).

A commit's record carries the root of a content-addressed Merkle tree over the namespace, keyed by path. An ordinary commit rewrites the leaf holding the changed path and the branches above it; the new tree nodes are held by the committing node before a commit names its root.

Tree nodes, catalogue shards and tombstone batches are CONTROL objects, kept in Dagda's control store (`storage.metadata`), whose quota is separate from DATA, so DATA exhaustion cannot block a metadata commit.

## Catalogue

The catalogue is 64 content-addressed shards plus a manifest root referenced by namespace metadata. A mutation builds only the affected shards and a successor manifest, stores the changed control objects on the committing node, commits, then sends them to the other nodes; a node not reached is convergence debt that maintenance repays. Artwork is ordinary DATA: the catalogue stores its `ObjectId`, MIME type and role.

## Retention

Before a commit is accepted, the committing node claims, through Dagda, every object it references: DATA held here is claimed here; DATA it introduces and does not hold is claimed on a node present, or the commit fails; CONTROL objects must be claimed here. The other holders are claimed after acceptance. Claimed copies are not collected. See [Retention claims](docs/metadata.md#retention-claims).

## FUSE admission and publication

FUSE is a bounded local frontend. Accepted write bytes are first durable in per-inode spool state and an ordered operation journal; namespace operations are journalled before their local result is exposed. Publication workers turn that intent into extents and metadata commits. A crash replays the spool and journal; publication is idempotent because DATA is content-addressed and commits are content-identified with per-origin mutation sequencing.

Before startup the daemon inspects the mountpoint. With `fuse.unmount_if_mounted: true`, a stale Macha mount is unmounted and its disappearance verified. An unrelated filesystem is never unmounted.

## Recovery

Recovery boundaries are independent:

- the metadata replica reopens its accepted heads and committed records;
- FUSE replays durable local operations not yet seen committed;
- Dagda reopens its own layout and refuses a state or backend it did not mark;
- catalogue and tree control objects are fetched from another replica;
- Dagda's repair converges missing DATA copies;
- the cache may be discarded.

External metadata providers are enrichment inputs, not recovery dependencies.

## Maintenance

`Maintenance::run` (`src/service/maintenance.cpp`) is Macha's loop; Dagda's own scheduler is off (`maintenance.automatic = false`) and the loop drives its steps. Each pass runs metadata convergence, catalogue repair, a paced Dagda repair turn, the inventory and availability survey, garbage collection when `maintenance.collect_garbage` is true, and Dagda's local stages (rebalance, retention compaction, pack compaction, scrub, ledger verification) beside Macha's head repair and history truncation. While viewers or loaders are active, or for `maintenance.foreground_quiet_ms` after, collection waits, repair is paced and never off, and history truncation is skipped.

## Network model

Dannan carries every cluster message, on separate CONTROL and DATA lanes. Object payloads travel on DATA; health, membership, metadata and the other Macha messages on CONTROL. A node that accepts no inbound connections (`network.inbound_capable: no`) dials every capable peer itself and is never dialled. Protocol negotiation is Dannan's.

## Correctness gates

[`VALIDATION.md`](VALIDATION.md) names the regression cases and how to run them. The storage invariants (placement fall-through, write copies, repair convergence, pack recovery, refusal of unmarked storage) are Dagda's and tested there. Macha's own include:

- a commit never names an object no node present has claimed;
- DATA exhaustion cannot block a metadata commit;
- artwork stays readable from a node whose DATA is full;
- metadata mutation memory stays bounded rather than multiplying whole namespace buffers.

## Source layout

`src/` holds only what every subsystem uses: value types, codecs, crypto, JSON, logging, configuration, durable file replacement, diagnostics, the supervised-thread guard, the retry policy, the retained-memory view and the process allocator. Everything else lives in a folder for its subsystem, and includes are written relative to `src/` (`#include "cluster/net.hpp"`).

| Folder | Contents |
| --- | --- |
| `subsystem/` | Subsystem interface, plugin ABI, registry and supervisor |
| `contract/` | Interfaces between subsystems: the metadata view, work contexts, retention classes, publication, walks, thread safety |
| `ledger/` | Macha's reachability source for Dagda's collector |
| `cluster/` | Node runtime, the Dannan bridge and host, the Dagda store node, membership, telemetry, message routes, call deadlines, inbound resolution |
| `metadata/` | Metadata snapshots and history, manager, merge, seed, server, namespace tree and its control store |
| `auth/` | Users, roles, sessions and password work |
| `http/` | HTTP server and response compression |
| `api/` | HTTP API endpoints (status, manage, catalogue, files and availability, acquisition, session, users, web) |
| `filesystem/` | Filesystem model, hydration, macOS name normalisation |
| `fuse/` | FUSE frontend, journal, mount adapter and plugin |
| `media/` | Media engine, containers, segments, timestamps, VOD, subtitles, FFmpeg logging and tag probing |
| `playback/` | Playback sessions and segment holds |
| `live/` | Live TV: inputs, channels, guide, sessions, windows and source plugins |
| `catalogue/` | Catalogue, hints, order, search, media catalogue, media information, books |
| `acquisition/` | Ingest and the cluster-wide job view |
| `torrent/` | Torrent requests and coordinator (core) and the libtorrent plugin |
| `service/` | Service wiring, node services, maintenance, availability, server configuration and `main` |

Put new code in the folder of the subsystem that owns it. Something moves into the root only when it has no subsystem of its own and several subsystems depend on it.
