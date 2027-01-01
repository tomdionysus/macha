# Metadata replication and reconciliation

## Contract

Every Macha node is a metadata replica, and every replica has the same standing.

A namespace commit is made on the committing node alone: it is accepted, and the write returns, once that node durably holds the commit, its acceptance certificate and its claims on the objects it refers to. No peer is asked first. The commit is then offered to every node present, in order, by a replicator the caller does not wait for; a node that is away, slow or stalled receives it from repair. A read on the committing node sees the commit at once. A read on another node sees it when it arrives there. A catalogue write is made the same way: its shards and manifest are stored on the committing node and sent to the others afterwards. `dht.metadata_write_copies` (2) is the number of copies a merge, a reconfiguration or the genesis commit seeks on the nearest nodes before it is accepted; it is not a condition of acceptance and not a majority derived from cluster membership. Metadata copies are independent of DATA `dht.replicas` and `dht.write_copies`.

Until a second node holds it, a commit exists on one node: the loss of that node's state disk in that interval loses it. In `GET /api/v1/status/diagnostics`, `diagnostics.metadata.head_holders` is how many of the nodes present held the current head at the last repair pass, and `head_holders_present` how many nodes were present at it.

For example, with twelve known nodes and:

```yaml
dht:
  metadata_write_copies: 2
```

any node may continue publishing metadata while the other eleven are unavailable, and any connected pair holds each commit on two nodes. Nodes configured with different values share one namespace.

## Commit, acceptance and heads are separate concepts

A live metadata write is two steps over immutable objects on the committing node: store the commit, then record its acceptance. The replicas present receive both afterwards.

A `MetadataCommit` is an immutable DAG node: it contains a complete state or deterministic delta (ordinary linear commits may use compact deltas in the history store; full records remain valid recovery material), its primary parent, and any additional merge parents. A replica may durably store a valid commit regardless of which accepted head it currently exposes. Storing a commit therefore never means "replace your current head".

A commit becomes accepted once the writer has durably stored that exact immutable commit itself and persisted an acceptance certificate naming itself. The replicator then sends each node present the history it lacks and the certificate, so a peer never holds an accepted commit its author lacks. A merge commit, which is made in the background, is offered to the nearest nodes present until `metadata_write_copies` hold it before it is accepted, and its certificate names those nodes. The certificate records where the commit was held when it was accepted; acceptance does **not** disappear merely because one of those nodes later goes offline.

Each replica persists a set of maximal accepted heads. Normally the set contains one commit. A partition may leave several accepted heads. Learning another accepted head adds it to the set rather than replacing an unrelated branch. Once a reconciliation commit descends from those heads, the ancestors cease to be maximal and the head set collapses naturally.

Macha assumes authenticated, non-Byzantine cluster peers. Acceptance certificates are durable cluster evidence, not public-key Byzantine quorum certificates.

## Retention claims

Before a metadata commit is accepted, a reconciliation's merge commit included, every DATA object named by the entries it changes is given a durable retention claim: on the committing node for the objects it holds, and on a node present for an object it introduces but does not hold, or the commit is refused; the other holders receive their claims after acceptance. Every CONTROL object it introduces (catalogue shards, namespace tree nodes) is given a claim that must be recorded on the committing node. A merge also claims the extents and catalogue roots of the conflict alternatives it records. Its claims carry a fresh sequence of the reconciling node that the merge's clock does not include, so every reconciler still mints the same commit; they become releasable once a head carrying that node's next mutation no longer references the object.

One refusal remains. A commit that brings new bytes into the namespace is refused if no node present holds those bytes (`DATA object is held by no node present before metadata publication`); the writer still has them and puts them again. Bytes the parent head already named are not checked, so a rename, a chmod or an append to a file whose older extents live on an absent node commits.

The claims are Dagda's, made through its claims interface by `NodeServices::retain_metadata_publication` (`src/service/node_services.cpp`). `replicas` can be larger than the copies a write returned on; the missing copies are repair debt that Dagda's repair, driven by maintenance, converges, and it restores a claimed copy that is missing or corrupt.

## Catalogue control durability

Catalogue manifest and shard objects are CONTROL, as are the nodes of a tree-backed namespace: a new namespace root may be referenced only once the committing node durably holds every tree node it introduces, exactly as a manifest may not name a shard the node does not hold. Before namespace metadata can point at a new catalogue manifest:

1. newly referenced artwork DATA must be readable through the normal DATA store;
2. changed catalogue shards must be durable on the committing node; the other nodes are sent them after the commit;
3. the successor manifest must be durable on the committing node, sent to the other nodes likewise;
4. namespace metadata acceptance publishes the new manifest root.

After publication, maintenance converges the current manifest and shards to all active metadata replicas. A joining or returning node with missing control objects fetches them from another replica. This convergence does not make artwork universal.

Transient metadata or control unavailability (a node with no usable namespace yet) causes catalogue scanner work to defer. It does not consume the hint's provider or content failure attempts.

## Consequence: history may branch

A node cannot distinguish a failed remote node from a network partition, and it accepts writes on its own either way. There is therefore no guarantee of one globally linear history. Macha treats this as an availability property rather than corruption.

When disconnected branches meet, replicas exchange accepted heads and merge them from what the two heads themselves hold (see [Merging two heads](#merging-two-heads)). Non-conflicting namespace changes merge automatically. Identical changes are idempotent. Concurrent changes to one entry become durable first-class conflicts; neither alternative is destroyed until resolution. Resolving a conflict creates another metadata commit. The rest of the namespace remains usable while conflicts exist.

Reconciliation itself is an ordinary immutable commit with multiple parents, accepted like any other. Values changed on both branches that are not namespace entries (policy scalars, conflict records) join deterministically, so they never fail a merge.

A second accepted head whose namespace cannot be fetched from any node present is set aside until the membership changes. Meanwhile reads serve the node's own head and writes extend it; no claim is released and no object deleted, since what only the other head names is in no inventory. A head set aside is never dropped by age: it stays an accepted head until its content arrives, and history is compacted to it and the node's own head. `diagnostics.metadata.heads_set_aside` in `GET /api/v1/status/diagnostics` counts the heads set aside, and `heads_set_aside_since_ms` says when the oldest was first set aside; the times are kept in `<state_path>/metadata/set-aside.meta`, so a restart does not reset them.

## Authors and provenance

A node writes its mutations under an author id, which is its node id to begin with, and a sequence that starts at 1. The pair (author id, sequence) is a mutation's *dot*. One author's mutations form a chain, so a clock entry for an author means every mutation of that author up to that sequence.

A node keeps its author id, the sequences it has reserved and the highest it has had accepted in `<state_path>/metadata/author.meta`. It takes a new author id and starts again at 1 whenever it cannot show that its chain continues:

- the head it is about to extend lacks a mutation it had accepted;
- its head set was replaced by a recovery from the cache seed;
- its author record is gone while a head shows that it authored before.

Each head carries a clock, the highest sequence it has incorporated per author, and a legacy clock, the clock as it stood when the head's lineage first recorded provenance.

Each namespace entry carries a provenance:

- an identity, set when the file or directory is created and carried by a rename;
- the dot of its last change of content or attributes;
- the dot of when it came to be at its path, by creation or by rename.

An entry written before provenance was recorded has none until it is next changed. The catalogue root has a dot of its own, that of the mutation that last set or cleared it.

## Merging two heads

A merge reads the two heads and nothing else. No common ancestor is located, and no history is needed. A head has *seen* a mutation when its clock covers that mutation's dot.

- **An entry on one head only** is removed if the other head has seen both the mutation that put it at its path and the one that last changed it; otherwise it is kept. So an entry changed on one side and removed on the other keeps the change.
- **An entry that differs between the heads**: the value the other head has already seen loses. If neither head has seen the other's value the change is concurrent: the one with the later modification time is installed and both are kept in a conflict record. The same content written twice is no conflict.
- **A file renamed on one side and changed on the other** is one file, at the new name, with the change. Two renames of one file keep the later name.
- **A directory removed on one side** returns for an entry the other side put under it. A directory with entries under it wins a clash with a file at its path; the file is kept as the other alternative of a conflict record.
- **An entry without provenance** is judged by the legacy clock: it is removed only when the other head has seen every mutation that could have written it. A node that was away with writes no other node saw therefore loses none of them, and files removed elsewhere in that time can reappear from it.
- **The catalogue root** follows its own dot in the same way. Two concurrent roots leave one in place and record the other in a conflict; the catalogue merges the other in while this node's history still holds the two heads' common ancestor, and otherwise the root left in place stands.

A merge mints no dots: the merged clock is the join of the two clocks, and the record is a pure function of the two heads. Every reconciler therefore computes the same record.

## Implementation

The commit-store/acceptance model is implemented directly:

- every active node is eligible to store metadata commits and acceptance evidence;
- live publication uses `put_metadata_commit` followed by `accept_metadata_commit`;
- a receiver validates and stores an immutable commit without comparing it with its current head;
- an accepted commit carries durable evidence of the replicas which stored it at publication time;
- each replica persists encrypted accepted-head certificates separately from its materialised checkpoint;
- each replica keeps an encrypted history of the commits behind its heads, from which a head is replayed and served to a peer;
- each node truncates its own history: once it holds one accepted head and the history has passed 256 records or 64 MiB, that head becomes the root of its history. It asks no other node;
- a head a peer still holds from before a truncation is recognised by its clock: a head whose mutation clock covers another's and goes beyond it has incorporated every mutation the other holds, so the older head collapses without a merge. A head with an empty clock is never recognised this way;
- replicas exchange accepted heads, and a head that is an ancestor of another collapses;
- divergent maximal heads are folded deterministically through two-parent reconciliation commits; this permits an arbitrary number of heads to converge without choosing one branch as authoritative;
- non-conflicting namespace changes merge automatically; concurrent namespace or catalogue-root changes become durable first-class conflicts while the later value remains visible;
- same-generation sibling discovery invalidates metadata caches through an observation epoch rather than relying solely on numeric generation advancement;
- virgin founders construct the same deterministic generation-2 root; the founder with the lowest node id among those present publishes it through the ordinary commit path, and the others wait for its metadata notice;
- non-destructive DATA repair can continue from an accepted local branch while reconciliation is pending;
- accepted metadata references install Dagda retention claims (see [Retention claims](#retention-claims));
- GC remains active during partitions, but a node deletes and releases nothing unless it has exactly one accepted head and can read it (see [Garbage collection](storage.md#garbage-collection)). Each node releases only locally-held claims for objects absent from its sole accepted head, and only claim dots dominated by that head's causal mutation clock. An unseen/concurrent branch which touched the object carries a newer/incomparable claim dot and therefore remains protected without any global branch survey. An object's bytes go only once this node has itself seen it unreferenced and unclaimed for `maintenance.garbage_grace_ms`.

Validated historical materializations are shared and bounded. An uncached
delta chain is reconstructed once outside the replica-state critical section,
then installed through a short validated cache step; concurrent readers share
that computation. Current, committed, and accepted heads are protected from
eviction, but cache presence is never acceptance authority.

Metadata messages are Macha's registrations on Dannan's control lane.
`put_metadata_commit`, `accept_metadata_commit` and
`put_metadata_history_entry` are ordered, so a peer applies them in the order
sent; `metadata_notice` is read on the session as it arrives, ahead of every
queue, and its handler never waits (`build_registrations`,
`src/cluster/dannan_bridge.cpp`). The replicator sends each peer present the
commits it lacks in order, then the newest accepted head to every active node.
A metadata call names a five-minute deadline (`call_deadline::metadata`).
History transfer is dependency-first and windowed rather than stop-and-wait.

Two concurrent catalogue roots are merged item by item against the root their common ancestor held, while this node's history still holds that ancestor; genuine collisions are retained as first-class conflicts.

## What a snapshot carries, and what leaves it

A snapshot's size is a function of the live namespace. That sentence is
[discipline 4](principles-and-laws.md#self-healing-disciplines), and it is a
requirement rather than an observation: read, merge, replay and transfer cost
must scale with the library, not with how long the cluster has been running.

The overwhelming majority of a snapshot is the namespace entries themselves,
and most of that is their extent tables; everything else is meant to be a
rounding error. Three rules keep it that way:

- **Tombstones** are held outside the head: each mutation that
  retires objects writes one tombstone batch, an immutable control object
  holding every object it retired (sorted) at one retirement time, and the
  head names its batches (SM19: id, retirement time and count, 44 bytes a
  batch; DLT11 names and drops them). A batch is claimed, replicated and kept
  alive like the tree's nodes. Maintenance reads every tombstone from the
  batches (the latest retirement per object wins), and drops a batch whole
  once `maintenance.garbage_grace_ms` has passed since its retirement, as its
  tombstones retire together. A tombstone made stale by its content being
  written again drops its batch at once, and the rest of the batch is written
  again at its own retirement time.
- **Conflicts** leave the snapshot when decided: a later write to (or
  removal of) the conflicted path, or a later catalogue root, supersedes the
  record at the next commit and at every merge; an operator can also resolve
  one explicitly through `GET/POST /api/v1/manage/metadata/conflicts` (see
  the management guide). A decision is itself a change of the subject, so a
  head that has not seen it does not bring the conflict back. The standing
  count is in `diagnostics.metadata.conflicts`, and the counts decided by
  resolution and by supersession in `.conflicts_resolved` and
  `.conflicts_superseded`.
- **Merge deltas carry only what changed.** DLT7 gives `merge_parents` and
  `conflicts` independent presence flags, so a conflict-free reconciliation
  is a few hundred bytes of history on each replica.

`macha-metadata-dump <key> history.log heads.meta --stats` prints the
composition of each accepted head's record and, given `--objects <path>`, the
tree's shape.

Metadata mutation must not scale by retaining several complete namespace representations. `MetadataRecord` payloads share immutable backing, record hashes are streamed, compact deltas are applied in place, and ordinary mutation paths avoid building full duplicate garbage indexes. This is a tested invariant; see [Validation](../VALIDATION.md).

## The namespace tree

A namespace is a content-addressed Merkle tree keyed by path from its first
commit: the metadata record carries a 32-byte `namespace_root` and no entry
map, so no record, replay or checkpoint grows with the library.

- Tree nodes live in the control object store and follow the CONTROL rules:
  a commit may reference a new root once this node holds every tree node it
  wrote, and only the nodes a commit wrote are replicated, sending each peer
  present just the objects it reports missing.
- Node boundaries depend on keys only, so the same entry set yields the same
  root however it was reached, and a value change rewrites one leaf and the
  branches above it. Large extent lists live in their own spine, so a stat
  reads at most the tree's depth and fetches no extent node.
- "Has the namespace changed" is a root comparison.
- History replay rebuilds a head locally without asking a peer.
- Reconciliation merges what differs between the two trees.
- An entry with provenance sets a bit in its type byte and is followed by
  the provenance.
- Genesis is a fixed constant holding no tree, and reads as an empty root
  directory until the first commit. A founder builds the root directory itself,
  and the first commit carries the first root.

## Torrent requests

A snapshot also carries `torrent_requests`: the torrents the cluster has been asked to download, one record per request, with who has claimed it, what the operator wants and how far it has got (see the acquisition guide). SM16 is SM14 followed by the requests; DLT9 is DLT8 followed by the requests a mutation rewrote and the tombstones it erased. SM16 and DLT9 are written only by a head with torrent requests and no legacy clock; a head with a legacy clock writes SM17, and DLT10 where a mutation carries a dot. A head that names tombstone batches is written as SM19 whatever its clock, and its deltas as DLT11.

Reconciliation joins the collection per request instead of recording conflicts: every field has a deterministic merge (cancel is final; a later claim epoch wins; within one epoch a request never moves backwards; removal wins), so the merge is commutative, associative and idempotent and never needs an operator. Removed requests stay as tombstones for seven days so a branch that has not seen the removal cannot bring one back.

Every node in the cluster must read SM17, SM19, DLT10 and DLT11.

## Clocks and dots in the encodings

SM17 is SM16 followed by the legacy clock and the catalogue root's dot. DLT10 is DLT9 with the dot of each append, the legacy clock when a mutation first sets it, and the catalogue root's dot when a mutation moves the root. A head that carries a legacy clock is written as SM17, with or without torrent requests, unless it names tombstone batches (SM19); a delta is written as DLT10 only when it carries one of those values. A conflict record notes which alternative is in place.
