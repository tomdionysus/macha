# Contributing

Everyone taking part follows the [code of conduct](CODE_OF_CONDUCT.md).

## Read first

The [governing laws and self-healing disciplines](docs/principles-and-laws.md)
come before everything else in this file, with
[how they apply in the node](ARCHITECTURE.md#governing-laws). They are shared
by every Macha project with the same numbering and cited by number in the
source and in review, so a comment reading "governing law 1" or "discipline 1"
refers to them.

A change that touches scheduling, admission, priority, retry or recovery is not
complete until it says which law it serves and which discipline it follows. In
practice that means answering:

- **Which class of work does this make wait?** If the answer is a viewer, and
  the cause is another class of work, the change is wrong regardless of what it
  improves.
- **What happens when it fails repeatedly?** A new retry needs backoff, a
  failure budget, a parked state visible in `GET /api/v1/status`, and an
  operator action. A new RPC wait needs a deadline.
- **What happens when it starts up against inconsistent state?** A deterministic
  resolution is resolved, logged once, re-journalled and counted. Only key
  mismatch, header corruption or non-empty state without Macha's layout
  marker may refuse to start.
- **Does anything here trust bookkeeping over ground truth it could re-derive?**
  If a check can probe the content-addressed store instead, it must.
- **If this goes wrong on the node furthest away, does it come back without
  me?** Law 4. If the honest answer is no, it does not ship in that form,
  whatever it does for throughput.
- **Is every bound here larger than one unit of the work it bounds?**
  Discipline 5. A cache that cannot hold one entry, or a budget that cannot
  admit one item, fails superlinearly and silently rather than degrading.

Memory-owning changes must additionally follow the repository's
[ownership and lifecycle contract](docs/ownership.md). Long-lived state is not
complete without an explicit owner, bound, release paths, diagnostics and a
repeat-cycle lifecycle test.

Macha is intentionally small. Prefer a direct fix over another layer.

## Branches and releases

There are exactly two long-lived branches. `main` is the last stable release;
`develop` is where work happens. No other branch is kept, and a branch is never
named after a version.

A release is a tag on `main` named exactly `x.y.z` - a bare semantic version,
with no `v` prefix, no suffix and no other decoration. The version bump belongs
in the release commit itself. New tags are annotated; the older lightweight tags
are left alone rather than rewritten.

## Build and test

```sh
cmake --preset default
cmake --build --preset default --parallel
./run-tests.sh build
```

The presets are `default` (release with debug info, warnings as errors, in
`build`), `asan` (a Debug build under ASan and UBSan, in `build-asan`) and
`coverage` (a Debug build in `build-coverage`, with a `coverage` target that
needs GCC and lcov and writes `coverage/coverage.info`). `-DMACHA_SANITIZE=thread` builds the tree
under TSan; see `tests/TESTING.md`. Changes to threading, lock ordering or
ownership should be run under ASan and TSan before submitting.

`-DMACHA_BUILD_FUZZ=ON` (Clang only, with `-DMACHA_SANITIZE=address,undefined`)
builds libFuzzer targets in `fuzz/` for the parsers that read what a peer, a
client or an imported file sends: JSON, URL decoding and Range headers, the
session and user records, catalogue snapshots, and EPUB and MOBI when books
are built. Run each with
`build/fuzz_<name> -max_total_time=600 corpus/<name>`; a change to one of those
parsers should run its target before submitting.

`tools/ci.sh` is the merge gate GitHub Actions runs: the format and SPDX
checks, the default build with every test binary, clang-tidy 19 over `src` and
`tools` with every warning an error (skipped when `run-clang-tidy-19` is not
installed), the ASan and UBSan suites, and coverage. The sanitizer step rebuilds
Dannan and Dagda instrumented from the source trees named by `MACHA_DANNAN_SRC`
and `MACHA_DAGDA_SRC`, which it requires. Run it before pushing; `--remote HOST`
(or `MACHA_CI_HOST`) runs it on a Linux host over SSH. GitHub CI runs it with
`--local` on `main` and `develop`, in a Debian trixie container with Dannan
0.13.1 and Dagda 0.6.1 built from their tags, and sends coverage to Codecov.

Changes to cluster, metadata, storage, crypto, transport or MachaDFS semantics need a regression or fault-injection test. Do not weaken the metadata write floor, object integrity, crash durability or foreground I/O behaviour to simplify an error path.

## Style

- C++20.
- Prefer clear standard/POSIX interfaces.
- Keep ownership and thread boundaries explicit.
- Avoid frameworks, DI containers and new dependencies without a concrete reason.
- A class receives what it depends on through its constructor and creates none
  of it: no singletons, service locators or static mutable state. The node's
  composition root (`src/service/node_services.hpp`) builds and wires the
  concrete objects by hand, and whoever constructs a thing stops it.
- Build with `MACHA_WARNINGS_AS_ERRORS=ON` before submitting changes.
- Format with clang-format 19 and `.clang-format`; `tools/check-format.sh` checks the tree.
- Every source file starts with an SPDX licence line; `tools/check-spdx.sh` checks it.
- clang-tidy reports nothing under `.clang-tidy`. A suppression is a
  `NOLINTNEXTLINE(check)` with the reason beside it.
- Version and document public, wire and on-disk format changes.

## Dependencies

The core and test set (`macha_core`, `macha-tests`) needs a C++20 compiler, OpenSSL, libcurl, zlib, ICU (i18n and uc, for catalogue collation), libxml2 (for the live HTTP plugin), the Boost Asio headers, Dannan 0.13.1 (the cluster transport; a later 0.13 patch is accepted) and Dagda 0.6.1 (the store, built on Dannan; exactly this release). The server and the runtime-adapter tests also need yaml-cpp and the FFmpeg 6 or later libavformat, libavcodec, libavutil, libswscale and libswresample development libraries; configure fails without them unless `-DMACHA_BUILD_SERVER=OFF`. FUSE3 or macFUSE builds the mount plugin. libtorrent-rasterbar 2.0 or later builds the optional BitTorrent acquisition plugin and `macha-tests-torrent`; filesystem ingest works without it. `MACHA_ENABLE_BOOKS` (on by default) builds EPUB and MOBI reading, Open Library lookups and MOBI to EPUB conversion, with their tests and fuzz targets. UPnP port mapping is Dannan's. Macha never runs the FFmpeg command-line tools.

## Security

Do not put real cluster keys, private media or private host/address information in public issues. See `SECURITY.md`.
