<img src="gfx/macha_logo.svg" alt="Macha Logo" width="418">

# Macha

*v0.97.3*

[![Release](https://img.shields.io/github/v/tag/tomdionysus/macha?sort=semver&label=release)](https://github.com/tomdionysus/macha/tags)
[![CI](https://github.com/tomdionysus/macha/actions/workflows/ci.yml/badge.svg)](https://github.com/tomdionysus/macha/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/tomdionysus/macha/graph/badge.svg)](https://codecov.io/gh/tomdionysus/macha)
[![CodeQL](https://github.com/tomdionysus/macha/actions/workflows/codeql.yml/badge.svg)](https://github.com/tomdionysus/macha/actions/workflows/codeql.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

*Macha - Old Irish /ˈmˠaxə/ - approximately “MAKH-uh”*

Macha is a C++20 distributed filesystem (MachaDFS) and media server for large,
mostly immutable video, music and book libraries. Files are split into encrypted
content-addressed extents, placed across ordinary machines, exposed through
FUSE, indexed in a distributed catalogue, and served directly or through
in-process FFmpeg remux/transcode pipelines. Live channels (HLS and other
network streams, with XMLTV guides) are copied into a live HLS window shared by
every viewer of the channel.

Every node is an equal peer. Nodes share a cluster key, discover peers through
bootstrap endpoints, and converge data placement and replicas in the
background. Accounts and their roles live in a user table that every node
holds in full.

## This repository, and what sits around it

This repository is **the node** - the daemon that stores, replicates and serves
media. The `macha` binary is the server: DFS, catalogue, HTTP API and playback
engine. The FUSE mount and BitTorrent acquisition are
[subsystem plugins](docs/operations.md#subsystem-plugins) it loads at start,
so a node without a plugin file simply lacks that capability. Live channels
come from live-input plugins, separate programs that Macha runs and does not
trust: `macha-live-http` reads M3U channel lists and XMLTV guides over HTTP,
and on Linux each plugin runs under `macha-live-runner` in a systemd unit of
its own. Alongside the server sit offline tools: `macha-users` for accounts,
`macha-recover`, which prints the root-password reset procedure,
`macha-metadata-dump` and `macha-metadata-repair` for forensics. A cluster is
several nodes sharing a key.

Players are separate projects and are not in this tree. They reach a node over
its HTTP API, and the division of responsibility between them is deliberate and
worth understanding before changing either side:

> **The server reports what a file is and performs what it is asked for; it
> does not choose.** A client reads the media facts, decides what to do with
> them against its own decoder, and instructs.

So the node works from media facts and the client's instruction alone, and
refuses only what is impossible or misdescribed - never what a client said
it could not play. Whether a device can decode what it asked for is the
client's business. [Streaming](docs/streaming.md) is the normative statement of
that contract, including the error codes and the reasoning behind them; treat
it as the interface document when working on either side.

Because clients decide, they carry real logic, and a shared TypeScript core
(`@machafoundation/core`) implements the parts every player needs - node discovery and
ranking, session lifecycle, playback negotiation. Phone and TV players build on
that core. A change to the wire shape, an error code or a default is a change
to those projects too, and is worth saying out loud rather than leaving to be
discovered.

The other Macha repositories:

| Repository | What it is |
| --- | --- |
| [macha-core-npm](https://github.com/tomdionysus/macha-core-npm) | `@machafoundation/core`, the platform-independent client library every player is built on: the node's REST API families and session lifecycle, cluster endpoint routing and health, playback resolution and failover, and persisted client state such as Continue Watching. |
| [macha-client](https://github.com/tomdionysus/macha-client) | The React/TypeScript web and TV client. Browses the catalogue and plays, and carries catalogue editing, ingest and cluster administration. |
| [macha-client-tizen-tv](https://github.com/tomdionysus/macha-client-tizen-tv) | The Samsung Tizen TV client: a signed .wgt on Chromium 47, matching the Android TV client. It shares core, not a UI. |
| [macha-client-rn](https://github.com/tomdionysus/macha-client-rn) | The React Native phone client for iOS and Android: a viewer, playing through AVPlayer and ExoPlayer. |
| [macha-client-rn-android-tv](https://github.com/tomdionysus/macha-client-rn-android-tv) | The React Native Android TV client: leanback, D-pad only. |

## Governing laws

Four laws govern Macha, and they are the first thing to understand about why
the node is built the way it is. They are shared by the server, the client
core and every client, with the same numbering, and cited by number in the
source. The first three order every scheduling, admission and priority
decision; the fourth is a veto over all of them rather than a rank among them:

1. **Thou Shalt Not Make Control Wait.**
2. **Thou Shalt Not Make The Viewer Wait.** And no viewer may be allowed to
   make another viewer wait.
3. **Thou Shalt Not Make The Ingester/Loader Wait, Unless It Would Make The
   Viewer Wait.**
4. **Thou Shalt Not Shoot Thyself In The Foot** - no operation, code path or
   subsystem may leave the node in a state it cannot recover from on its own.
   The test: if this goes wrong on the node furthest away, does it come back
   without me?

Alongside them sit five self-healing disciplines governing behaviour when
something is wrong: re-derive rather than assert, give every retried work item
a backoff and a parked state, recover by resolving rather than refusing, keep
snapshot size a function of the live namespace rather than of history, and
never set a bound smaller than one unit of the work it bounds.

[Principles and laws](docs/principles-and-laws.md) states all nine, with the
conceptual principles they come from; [Architecture](ARCHITECTURE.md#governing-laws)
says how each one applies in the node.

## Storage model

Three explicit storage classes, with separate durability rules:

- **DATA** - media extents, artwork, subtitles and other immutable payload.
  Placed by the DHT across eligible node/backend capacity; a full preferred
  owner falls through to the next deterministic candidate.
- **CONTROL/METADATA** - namespace metadata and catalogue manifests/shards.
  Dedicated priority storage, and any node accepts a write on its own, so
  ordinary DATA quota can never block them.
- **CACHE** - opportunistic, non-authoritative copies. Cache contents never
  satisfy DATA or metadata durability.

Every known node is metadata-capable and any node accepts a write on its own:
a single node, or the survivor of any number of losses, keeps reading and
writing. `dht.replicas` is the DATA copy count repair converges to.
A namespace change is made on the node that receives it: the write returns
once that node durably holds it, a read on that node sees it at once, and
every node present is sent it straight afterwards. A catalogue change is made the same way. `dht.write_copies` is the number of
copies of a DATA object sought before its write returns: with that many nodes
present and answering, the object is on that many when it returns; with
fewer, it returns on the copies it has and repair delivers the rest. Divergent metadata
heads are reconciled
automatically, non-conflicting namespace changes are merged, and incompatible
alternatives are preserved as durable conflicts rather than silently picking a
winner.

[Storage](docs/storage.md), [Durability](docs/durability.md) and [Metadata](docs/metadata.md) are the precise
contract.

## Installing

Full instructions, including distribution dependencies, supported FFmpeg
versions, systemd setup, upgrades and removal:
[Linux](docs/install-linux.md) and
[Quick start](docs/quickstart.md).

On Debian 13 (arm64 or x86-64), from the tomcully.com apt repository, which
brings Dannan and Dagda with it:

```bash
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install macha
```

The service is installed disabled, running as the `macha` user; set the node up
and enable it as [Packaging](docs/packaging.md) says.

Elsewhere, from source. Macha runs on two shared libraries,
[Dannan](https://github.com/tomdionysus/dannan) 0.13.1 (the cluster transport;
a later 0.13 patch is accepted) and [Dagda](https://github.com/tomdionysus/dagda)
0.6.1 (the object store; exactly this release). Build and install them first,
under `/usr/local`, then Macha ([Contributing](CONTRIBUTING.md) lists the other
build dependencies):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
sudo cmake --install build
```

On Linux this installs the executables, the private `libmacha_core` library
and plugins under `lib/macha` (the live-input programs under `lib/macha/live`),
the `macha.service` unit, the `macha-live-http.socket` and
`macha-live-http@.service` units, a sysusers file, the documentation and an
initial `/etc/macha/config.yaml` - copied from
[`macha.yaml.example`](macha.yaml.example) only when no configuration exists,
so upgrades never overwrite operator changes. Edit it, create the cluster
key, an empty `state_path`, the node's key custody (`dannan-custody`, sealed
as a systemd credential) and an empty directory for each DATA backend, then
start the service ([Linux](docs/install-linux.md) has the details). Uninstall
(`sudo cmake --build build --target uninstall`) deliberately preserves
`config.yaml`, keys, state, cache, spool, mounts and media data.

## Documentation

| | |
|---|---|
| [Principles and laws](docs/principles-and-laws.md) | [Quick start](docs/quickstart.md) |
| [Install on Linux](docs/install-linux.md) | [Packaging](docs/packaging.md) |
| [Configuration](docs/configuration.md) | [Acquisition and ingest API](docs/acquisition.md) |
| [Storage](docs/storage.md) | [Durability](docs/durability.md) |
| [Metadata replication](docs/metadata.md) | [Cluster and recovery](docs/cluster.md) |
| [Catalogue](docs/catalogue.md) | [Streaming](docs/streaming.md) |
| [Operations](docs/operations.md) | [Management API](docs/management.md) |
| [High availability](docs/cluster.md#recommended-policy) | [Ownership and GC](docs/ownership.md) |
| [Files and availability](docs/files.md) | [HTTP API](docs/api.md) |
| [Architecture](ARCHITECTURE.md) | [Security](SECURITY.md) |
| [Release notes](CHANGELOG.md) | |
| [Validation](VALIDATION.md) | [Contributing](CONTRIBUTING.md) |
| [Code of conduct](CODE_OF_CONDUCT.md) | |

Developed with substantial use of AI-assisted implementation. If this troubles you
greatly, there are [many alternatives](https://pinggy.io/blog/best_self_hosted_media_servers).

GPL-3.0-or-later. See [`LICENSE`](LICENSE).
