# Backend testing

Macha separates the portable behavioural suite from the few tests that need a
concrete runtime adapter.

- `macha-tests` is the main suite. It exercises storage, metadata, the cluster
  bridge, MachaDFS and FUSE ordering and recovery, hydration, the catalogue,
  playback planning, the HTTP server, users and sessions, live channels, ingest,
  GC and other core behaviour without yaml-cpp or FFmpeg. No kernel FUSE mount
  is needed: the FUSE tests drive the adapter-independent filesystem contract.
- `macha-tests-runtime` is built when yaml-cpp and the FFmpeg libraries are
  present. It holds concrete YAML parsing, the libav adapters (log bridge, media,
  tag and artwork extraction, live ingest), the lifecycle record, and the A/V
  timeline harness that drives the real transcode pipeline end to end.
- `macha-tests-torrent` is built when libtorrent-rasterbar is present and holds
  the torrent disk backend's tests.

All three use the in-house runner in `test_framework.hpp`. Cases register
themselves with `MACHA_TEST(group, name)`, `MACHA_FAST_TEST` or
`MACHA_HEAVY_TEST`, check with `CHECK` and `REQUIRE`, and are named
`test_<what_is_true>`. Cross-component regressions are ordinary cases in
`test_invariants.cpp`, or in the owning subsystem's file where the invariant is
narrower.

## Where a test belongs

Test files follow the subsystem that owns the invariant; `CMakeLists.txt` lists
them per binary. The main groups:

- `test_foundations.cpp`: codecs, configuration policy, diagnostics, placement
  and small pure policies;
- `test_storage_metadata.cpp`, `test_storage_v18.cpp`, `test_metadata_merge.cpp`,
  `test_namespace_*.cpp`: local storage, cache, metadata durability and merge,
  the namespace tree;
- `test_rpc_cluster.cpp`, `test_dannan_bridge.cpp`, `test_dannan_host.cpp`,
  `test_availability.cpp`: transport, admission, membership and repair;
- `test_filesystem_fuse.cpp`, `test_fuse_subsystem.cpp`: MachaDFS semantics,
  FUSE ordering, durability and recovery;
- `test_hydration_catalogue.cpp`, `test_catalogue_*.cpp`: hydration, replica
  selection, media recognition, catalogue state, order and search;
- `test_media_playback.cpp`, `test_http_*.cpp`, `test_web_api.cpp`: HTTP
  streaming and the API, VOD planning, timestamps and playback negotiation with
  an injected media engine;
- `test_users.cpp`, `test_session.cpp`: accounts, roles and sessions;
- `test_live_*.cpp`, `test_m3u_channels.cpp`, `test_xmltv_guide.cpp`,
  `test_*_plugin_process.cpp`: live channels, guides, windows, sessions and the
  plugin protocol;
- `test_node_services.cpp`, `test_service_root.cpp`: the composition root;
- `test_models.cpp`: state and property coverage over production algorithms
  and durable formats;
- `test_invariants.cpp`: regressions that need a real topology or lifecycle.

A test belongs in `macha-tests-runtime` only when its assertion needs yaml-cpp
or a concrete libav API. Policy and state-machine behaviour stays in
`macha-tests`, with injected or test adapters.

Shared infrastructure is in `test_support.hpp` and `test_backend_support.hpp`.
Use `TestService`, `TestNode`, `TestCluster`, `TestGate`, case tables and
boundary loops rather than building keys, ports, state directories or sleeps in
each test.

A component that decides by elapsed time takes a `TimeSource`
(`src/contract/time_source.hpp`) at construction. Hand it a `SteppedTime`
(`stepped_time.hpp`) and advance it rather than sleeping past an interval;
`SteppedTime::reads()` tells a test that another thread has taken its reading.

Sleeps do not make concurrency deterministic. Use an observable production
state or a `TestGate`, so the test proves the competing operation has entered
the state under test.

## Build and run

A server build needs yaml-cpp and FFmpeg. On a host without them, build only
the core and tests:

```sh
cmake -S . -B build-light -DMACHA_BUILD_SERVER=OFF -DMACHA_BUILD_TESTS=ON
cmake --build build-light --parallel
./run-tests.sh build-light
```

On a fully provisioned host the default preset builds every test binary, and
`./run-tests.sh [build_dir] [args]` runs `macha-tests` and each `macha-tests-*`
in that directory, passing the arguments to each:

```sh
cmake --preset default
cmake --build --preset default --parallel
./run-tests.sh build --filter catalogue
```

## Runtime model

Each case runs after `fork()` in its own process and leaves through `_Exit()`,
so loggers, environment, signal state, temporary files and background threads
cannot reach another case. Cases run concurrently within a slot budget:
`min(12, hardware threads)`, or 2 on a host with two cores or fewer. A fast case
takes one slot with a 30 s deadline, an integration case (`MACHA_TEST`) two
slots and 60 s, a heavy case three slots and 120 s. `free_port()` gives each
case its own 32-port loopback block between 10000 and 32751, below the
ephemeral range.

Runner options:

```text
macha-tests --list
macha-tests --filter TEXT
macha-tests --jobs N
macha-tests --serial
macha-tests --verbose
macha-tests --timeout-scale N
macha-tests --repeat N
```

Environment: `MACHA_TEST_JOBS` sets the slot budget, `MACHA_TEST_TIMEOUT_SCALE`
scales every deadline, `MACHA_TEST_LOG_LEVEL=DEBUG` raises the log level inside
each case (the output is shown only for a failing case), and
`MACHA_TEST_PORT_SALT`, which the runner otherwise picks at random, reproduces a
run's exact ports and keys. Every result prints its elapsed time; the last line gives the wall time
and the sum of case times.

## Sanitizer builds

`MACHA_SANITIZE` builds the whole tree (`macha_core`, the executables, every
plugin and every test binary) under one sanitizer. It has to be the whole tree:
core is a shared library that the executables link and the plugins `dlopen`,
and a partly instrumented process has an allocator and shadow memory that
disagree across that boundary.

```sh
cmake --preset asan
cmake --build --preset asan --parallel
./run-tests.sh build-asan
```

The `asan` preset is a Debug build under `address,undefined`. `thread` is run
separately: TSan cannot share a process with ASan, and configure refuses the
combination.

A TSan run uses `tests/tsan.supp` joined with the suppressions Dannan installs
(TSan reads a single file):

```sh
cat "$(find "$DANNAN_PREFIX" -name '*tsan*supp*' | head -1)" tests/tsan.supp > build-tsan/tsan.supp
TSAN_OPTIONS="halt_on_error=1:suppressions=$PWD/build-tsan/tsan.supp" ./run-tests.sh build-tsan
```

`tests/tsan.supp` covers only system libraries not built with TSan (FFmpeg,
libtorrent, libstdc++'s `exception_ptr`), whose synchronization TSan cannot
see. A race with Macha code on both sides is fixed, not suppressed.

Deadlines scale by themselves in a sanitizer build (3x under ASan, 10x under
TSan); `--timeout-scale N` or `MACHA_TEST_TIMEOUT_SCALE` overrides it.

Leak checking works despite `_Exit()`: each case calls
`__lsan_do_recoverable_leak_check()` after its local owners have unwound. See
the sanitizer section of `docs/ownership.md`.

## Coverage

`./run-coverage.sh [build_dir] [-- test args]` builds the tests instrumented
(in `build-coverage` by default), runs them and prints a per-file report:

```sh
./run-coverage.sh
./run-coverage.sh build-cov -- --filter catalogue
```

It picks the machinery by compiler. Clang and AppleClang write a profile per
process, read back with `llvm-profdata` and `llvm-cov`; GCC writes `.gcda`
counters beside the objects, summarised from plain `gcov` output. The
`coverage` preset's `coverage` target, used by `tools/ci.sh`, needs GCC and
lcov and writes `coverage/coverage.info`.

Handled for you:

- Each forked case writes its own profile, named with its pid (`%p` alone
  expands once, in the parent). Every image carries its own copy of the profile
  runtime, so `macha_core` names, resets and writes its own counters
  (`src/coverage.hpp`, `<pid>-core.profraw`) beside the test binary's.
- Counters are atomic (`-fprofile-update=atomic`): in-process cluster tests run
  several nodes' threads through the same code, and plain increments lose
  counts.
- The build is Debug, since at `-O3` inlining makes the report describe the
  optimiser's view; `MACHA_COVERAGE_BUILD_TYPE` overrides it.
- Deadlines scale 3x (`MACHA_TEST_TIMEOUT_SCALE`), as instrumented code is
  slower.

`MACHA_TEST_COVERAGE=ON` is the underlying CMake option. It instruments
`macha_core` and the test binaries only, not the plugins.

Branch coverage is the comparison when cases are consolidated. A consolidation
keeps every situation it replaces as an owning invariant or case-table row,
does not lower branch coverage, and keeps the process-shaped restart and network
tests wherever a pure state test cannot reproduce the lifecycle.
