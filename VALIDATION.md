# Validation

Storage, durability and metadata behaviour is specified by invariants in
[`ARCHITECTURE.md`](ARCHITECTURE.md), [`docs/storage.md`](docs/storage.md),
[`docs/durability.md`](docs/durability.md) and [`docs/metadata.md`](docs/metadata.md). The ordinary regression suite
enforces them; there is no separate certification run. The gate before any
deployment is a clean run of every test binary on a host with the documented
dependencies:

```sh
cmake --preset default
cmake --build --preset default --parallel
./run-tests.sh build
```

The merge gate, `tools/ci.sh`, adds the format, SPDX and clang-tidy checks, the
ASan and UBSan suites and coverage ([Contributing](CONTRIBUTING.md)).
[`tests/TESTING.md`](tests/TESTING.md) covers the runner's options, the
sanitizer builds and how to run a single case.

## What the suite pins down

Each of these is a test failure rather than a production incident:

**Placement and class separation** (`tests/test_storage_v18.cpp`). A full
preferred node spills DATA (artwork included) to the next deterministic
candidate while CONTROL objects stay writable; the artwork stays readable from
the full node; catalogue CONTROL objects recover onto another replica.

**Capacity placement** (`test_capacity_placement` and its model in
`tests/test_models.cpp`). Placement follows eligible capacity across nodes and
backends.

**Metadata write floor and repair** (`tests/test_rpc_cluster.cpp`). Two nodes
bootstrapping each other keep the metadata write floor; a lagging replica
catches up in bounded runs; an accepted head that cannot be reconstructed is
repaired from a peer; a replacement node recovers the namespace and its
replication.

**Availability** (`tests/test_availability.cpp`). What only an unreachable host
holds reads as unavailable, and a disk coming back is surveyed without a
namespace change.

**Mountpoint preflight** (`tests/test_foundations.cpp`). Stray entries are
counted, the immutable flag is set and cleared, and an unrelated mounted
filesystem is refused and never unmounted.

The object store's own physical representation and crash behaviour are Dagda's,
and Dagda's suite tests them.

## Dependencies for a complete run

`run-tests.sh` runs every test binary the build produced and nothing else, so a
complete run needs all three: `macha-tests` (links only `macha_core`),
`macha-tests-runtime` (built when yaml-cpp and the FFmpeg development libraries
are found) and `macha-tests-torrent` (built with libtorrent-rasterbar 2.0 or
later). With the default `MACHA_BUILD_SERVER=ON`, configure fails when yaml-cpp
or FFmpeg is missing. The FUSE and torrent plugin cases in `macha-tests` need
those plugins built too. Compiling single translation units is a smoke check
while developing; it is not a suite run and is never reported as one.
