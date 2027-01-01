# Durability

## Rule

Macha may publish a logical reference only after the storage class responsible for that reference has satisfied its durability contract.

For DATA, the contract is a durable authoritative copy on a node present. `dht.write_copies` is the number of copies of a DATA object sought before its write returns: with that many nodes present and answering, the object is on that many when it returns; with fewer, it returns on the copies it has and repair delivers the rest. For namespace and control metadata, it is a durable copy on the committing node; commit acceptance, retention claims and catalogue control ordering are in [Metadata replication and reconciliation](metadata.md). Nothing is refused for lack of peers.

Cache never counts.

## DATA

A DATA write's durability is Dagda's: a write returns only once the copies it reports are durable on their nodes, and Dagda's batching of physical barriers (`storage.data` backends on one filesystem share one) changes scheduling, not correctness. Macha sets the batching window (`durability_batch_window`) in `store_node_options`. Dagda's byte accounting, pack recovery and deferred deletion are its own; a lost deletion only leaves garbage for a later sweep.

## Publication

A file's extents are written through Dagda, which returns on the copies that landed (up to `dht.write_copies`; a peer that stalls past `dht.write_stall_ms` is not waited for once one copy has landed). Only then may namespace metadata reference them, and the commit that does so first claims them (see [Retention claims](metadata.md#retention-claims)).

## FUSE durability

FUSE success is separated into local admission durability and later distributed publication.

For an accepted file write:

```text
write bytes to inode spool
      |
fsync local spool state
      |
append + fsync ordered operation descriptor
      |
return local success to kernel
      |
asynchronous publication builds DATA extents
      |
wait for DATA copies to be durable
      |
commit namespace metadata
      |
record operation completion / retire spool
```

Namespace mutations similarly journal their local intent before exposing the optimistic local result.

This allows an unclean process restart to replay acknowledged local operations without inventing state from partially written files.

Recovery and sustained namespace backlogs are drained as bounded ordered
batches, bounded by both operation count (`namespace_batch_operations`) and
encoded delta bytes (`namespace_batch_bytes`). A
compatible batch is applied to one mutable snapshot and published as one
metadata commit. If an operation fails, only the largest valid prefix may be
published; later operations remain behind the failing journal entry. A batch
which is already fully reflected in committed metadata advances journal state
without inventing another metadata generation.

The durable operation journal remains per operation. Its `published` markers
are written as one durability group after the accepted metadata commit, and its
`done` markers as a second group before spool retirement. This preserves replay
proof while avoiding one filesystem barrier per marker. Rename and operation
families whose individual effects cannot be proved from the final snapshot
remain singleton batch boundaries.

## Deletion

Namespace deletion completion is not physical deletion completion. The accepted
metadata mutation and grouped FUSE journal markers establish the namespace
result; physical DATA reclamation occurs later (see
[Garbage collection](storage.md#garbage-collection)), and viewer or loader
activity makes collection wait. This affects reclamation latency, not namespace
publication latency.

## Crash matrix

| Crash point | Required recovery result |
| --- | --- |
| Before local FUSE admission is durable | operation was not acknowledged |
| Durable FUSE spool/journal, no DATA placement | replay from local durable intent |
| DATA write not returned | replay; metadata must not reference it |
| DATA write returned, metadata commit not accepted | durable unreferenced DATA; replay can reuse it |
| Metadata committed, local FUSE completion not recorded | replay observes committed state and completes idempotently |
| Catalogue control object missing from one replica | fetch/converge from another replica without invalidating committed root |
| Cache missing or corrupt | Dagda discards and rebuilds it |

For a recovered batch, a crash before the grouped `published` markers causes
idempotent comparison with the accepted namespace; a crash after only a valid
prefix of a marker group preserves the remaining operations for replay. No
operation is reported done merely because another member of its batch was
accepted.
