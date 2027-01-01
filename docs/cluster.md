# Cluster and recovery

## Membership

The transport, roster, telemetry and inbound reachability are Dannan's, and the object store beneath the namespace is Dagda's; their own documentation covers their internals. Run the same Macha release on every node: a release whose nodes cannot talk to the one before it says so in the [CHANGELOG](../CHANGELOG.md), and is an upgrade of the whole cluster together.

Each node has a persistent random node ID, an advertised endpoint, a failure domain and DATA capacity. Its node key is held in key custody (see [Configuration](configuration.md#key-custody)). Bootstrap endpoints are discovery seeds, not masters. Peers keep separate CONTROL and DATA lanes to each other.

Each node's record carries two self-declared bits, `inbound_capable` and `hosts_extents` (see `network.inbound_capable` and `storage.hosts_extents`). A peer that accepts no inbound connections is never dialled: it is reached over the sessions it opened, and asked over the CONTROL session to open a lane it has not. Extents are placed only on nodes that host them.

A node not heard of for `maintenance.garbage_grace_ms`, and never sooner than twice `network.dead_after_ms`, is dropped from the roster, on each node independently. Gossip that old does not teach it back; its own connection does. An identity reset (see [Management](management.md)) removes a node sooner.

### What Macha sets in Dannan

`dannan_node_config` (`src/cluster/dannan_bridge.cpp`) passes:

- the state path, cluster key, node name, `network.listen`, `network.advertise` and `network.port` (7437), and the bootstrap endpoints;
- `network.failure_domain`, or the advertised host when it is unset;
- `network.inbound_capable` (`auto`), with the dial-back, UPnP, external IP and connectivity-check settings;
- `network.heartbeat_ms` (5000), `dead_after_ms` (30000), `telemetry_interval_ms` (10000), `connect_timeout_ms` and `max_frame_size` (256 KiB);
- the forget interval above;
- the retained-memory budget and its reserves from `runtime` (768 MiB; control 64 MiB, viewer 192 MiB, loader 64 MiB, reassembly 32 MiB), with a third of the budget as the bound on transfer buffers.

A founding node nobody can dial is refused at start (`refuse_unreachable_cluster`). No no-progress watch or stall notice is applied node-wide: each cluster call names its own deadline (`src/cluster/call_deadline.hpp`: control 2 minutes, metadata 5 minutes, object transfer 30 minutes, presence probe 2 minutes) and is ended sooner by its own no-progress watch.

Macha registers its own messages (metadata, ingest and torrent jobs, session and user sync, unmatched hints) on the CONTROL lane; the store's messages are Dagda's.

## Metadata replicas and write copies

Every node is a metadata replica, and every replica has the same standing: any active node can store commits, accept writes and serve metadata.

A namespace commit is made on the committing node alone: it is accepted, and the write returns, once that node durably holds the commit, its acceptance certificate and its claims on the objects it refers to. No peer is asked first. The commit is then offered to every node present, in order, by a replicator the caller does not wait for; a node that is away, slow or stalled receives it from repair. A read on the committing node sees the commit at once. A read on another node sees it when it arrives there. Nothing is refused for lack of peers, so a single node, or the survivor of any number of losses, keeps reading and writing. Two nodes that change the namespace before either has the other's commit each keep their own head, and the two merge.

Commit storage is intentionally independent of a receiving node's current head. A replica can retain several accepted maximal heads when partitions have produced independent histories. The certificate records which nodes held the commit when it was accepted and does not vanish when one of them later goes offline.

This availability model permits separated nodes to advance different valid histories. When they reconnect, accepted heads are exchanged. Ancestor heads collapse; divergent heads are reconciled through immutable multi-parent commits, each computed from the two heads alone, with no common ancestor and no history needed (see [Metadata replication and reconciliation](metadata.md)). Non-conflicting namespace changes merge automatically and concurrent alternatives are preserved as first-class conflicts rather than silently discarded. A head whose namespace cannot be fetched from any node present is set aside until the membership changes: reads serve the node's own head and writes extend it. It is kept however long that takes.

Catalogue control objects and namespace tree nodes are valid on the committing node in the same way, then converge to the other active nodes.

## DATA placement and failure domains

DATA placement is Dagda's: stable and capacity-weighted over the nodes that host extents, with deterministic fall-through when a preferred node is full, offline or stalled, so heterogeneous capacities add up. `dht.write_copies` copies are sought before a write returns and repair converges the object to `dht.replicas` later (see [Storage](storage.md)).

`network.failure_domain` names nodes that share a physical or site failure boundary; Dagda places copies in distinct domains when enough are available. It defaults to the node's advertised host, so every node is its own domain unless told otherwise.

## Recommended policy

Run at least three nodes in places unlikely to fail together. The nodes are equal peers: when one fails, the others carry on as they are, with nothing to promote. Use this policy on every node:

```yaml
dht:
  replicas: 2
  write_copies: 2
  metadata_write_copies: 2

network:
  advertise: 192.0.2.11      # this node's reachable address
  failure_domain: site-a     # what could fail together

bootstrap:
  - 192.0.2.12:7437
  - 192.0.2.13:7437
```

Change `advertise` and `failure_domain` for each node. Keep the `dht` policy and cluster key the same everywhere. Key custody is per node and is never copied between them.

- `replicas: 2` keeps two authoritative copies of each DATA object. It does not copy the whole library onto every node.
- `write_copies: 2` means new file data is on two nodes when the write returns, whenever two nodes are present to take it.
- `metadata_write_copies: 2` is the copies a merge, a reconfiguration or the genesis commit seeks before it is accepted.
- `failure_domain`: nodes on the same power supply, disk shelf, host or site should normally share a value.

With three nodes in three failure domains, one node can normally disappear without taking the library offline or stopping new writes. Clients may use any reachable node; it fetches DATA from another replica when it does not hold the object.

Give each node two or more bootstrap addresses. A returning node can reconnect through any reachable peer, and a new empty node adopts the established cluster state before doing useful work. Do not point an empty node at an unrelated cluster.

- Copies are placed on nodes, not disks: two backends on one node hold one copy between them. Two nodes on one machine protect against a disk failure, not a machine or site failure.
- A cache is not an authoritative replica.
- Enough free capacity must remain in at least two suitable domains for repair and continued writes.
- After adding or returning a node, leave the cluster online long enough for placement repair to settle before deliberately removing another node.

## Recovery

Recovery is layered rather than global:

1. **key custody**: open the node's custody with its credential, or refuse to start saying which part is missing;
2. **mount preflight**: before services start, verify the configured mountpoint; optionally remove only a stale Macha mount;
3. **store**: Dagda opens its layout and backends, refusing any it did not mark, and a v18 layout with a reason naming `dagda-migrate` (see [Storage](storage.md#fresh-storage-boundary));
4. **namespace metadata**: reopen the replica's history and accepted heads, then discover and reconcile other accepted heads from peers;
5. **FUSE journal**: reconstruct accepted local mutations and resume publication;
6. **catalogue and tree control**: fetch missing control objects from metadata peers;
7. **DATA repair**: Dagda's repair, driven by the maintenance loop, restores the replica count for what accepted metadata references;
8. **cache**: discarded or rebuilt by Dagda.

No external catalogue provider is required for correctness recovery.

## Joining and rejoining nodes

A joining node starts with its own empty DATA and control stores and learns current membership and the accepted metadata heads. It may store an accepted head regardless of which local head it previously exposed. DATA objects are pulled only by Dagda's placement and repair. Catalogue control objects are converged to active metadata replicas. Artwork remains ordinary DATA and is not pulled merely because a node stores metadata.

A returning node's immutable objects and accepted metadata branches are reusable after validation. Its head is merged with the cluster's from what the two heads hold, however long it was away; Dagda's placement and repair decide which objects remain useful. The returning node removes an object no longer referenced only once it has itself seen it unreferenced for `maintenance.garbage_grace_ms`, so it deletes nothing on the strength of what happened while it was away.
