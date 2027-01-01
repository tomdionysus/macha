# Packaging

Macha ships as one Debian package, `macha`, for Debian trixie (arm64 and x86-64), built by
`tools/build-deb.sh`. Dannan and Dagda come from their own packages and are never bundled.

## What the package installs

| Path | What |
|---|---|
| `/usr/bin/macha` | the node |
| `/usr/bin/macha-users`, `macha-metadata-dump`, `macha-metadata-repair`, `macha-recover` | administration tools |
| `/usr/lib/macha/libmacha_core.so` | Macha's private library, found by the binaries' RUNPATH; no `-dev` package |
| `/usr/lib/macha/plugins/` | the FUSE and torrent subsystem plugins |
| `/usr/lib/macha/live/` | the live plugins and the runner that starts them; only their units run these |
| `/usr/lib/systemd/system/macha.service` | the unit, installed disabled |
| `/usr/lib/systemd/system/macha-live-http.socket`, `macha-live-http@.service` | the sandbox of the live plugin for HTTP sources, installed disabled; enable the socket on a node with `live.sources` |
| `/usr/lib/sysusers.d/macha.conf` | the `macha` system user, in the `fuse` group |
| `/etc/macha/config.yaml` | the configuration, a conffile: the example until the operator edits it |
| `/etc/macha/macha.yaml.example` | the example, kept for comparison |
| `/usr/share/doc/macha/` | the documentation |

It depends on the Dannan and Dagda runtime libraries it was linked against (through
`${shlibs:Depends}`), on `fuse3`, and on systemd's sysusers; it recommends `systemd` and
`dannan-tools` for `dannan-custody`.

## Installing

From the tomcully.com apt repository, which also carries Dannan's and Dagda's packages:

```bash
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install macha
```

A package built here installs the same way: `sudo apt install ./macha_<version>_arm64.deb`.

The postinst makes the `macha` user and leaves the service disabled. Before enabling it: set the
node up in `/etc/macha/config.yaml`, give `macha` its DATA, ingest and mount paths, and seal its key
custody ([Install on Linux](install-linux.md)). Then `sudo systemctl enable --now macha`.

The web client is served from `/usr/share/macha/dashboard` when `web.root` is not set and that
directory exists; the client's own package puts it there.

### Services that use the mount

Each start of `macha.service` mounts a new FUSE connection, and the old one ends with the process.
A sandboxed service that names a path under the mount (`ReadWritePaths=`, `ReadOnlyPaths=`,
`BindPaths=` and the like) binds the mount into its own namespace when it starts, and keeps that
connection: after a Macha restart it reads `Transport endpoint is not connected`. Give such a
service a drop-in so it restarts with Macha:

```ini
# /etc/systemd/system/<service>.service.d/restart-with-macha.conf
[Unit]
PartOf=macha.service
After=macha.service
```

## Moving a node from a tarball install

A node installed before the package keeps its configuration in `/etc/macha/macha.yaml` and runs as
root under `/usr/local`. The package moves `macha.yaml` to `config.yaml` once (the packaged example is
left as `config.yaml.dpkg-dist`). The rest is the operator's, one node at a time:

1. Stop `macha`; remove the old `/usr/local` install by its manifest only (for a tarball install,
   the tarball's own file list). Fetch the package first (`apt-get install --download-only macha`)
   to keep the node's downtime short.
2. Install the package; `systemd-sysusers` has made `macha`. If the old unit was enabled, the
   package starts the new one at once; it fails until step 3 is done, harmlessly.
3. `chown -R macha:macha` the state path, the cache path, each DATA backend path, the FUSE spool, the
   mount point, the ingest staging path and the crash directory, and give `macha` the directory
   holding `fuse.operation_journal_path` (the journal is created and replaced there). Make every
   secret the configuration names (`key_file`, a provider's `token_file`) readable by group `macha`
   (`chgrp macha`, mode `0640`). Ingest source roots only need to be readable.
4. If the node's custody credential is not named `macha-custody`, keep its `LoadCredentialEncrypted=`
   drop-in ([Key custody](configuration.md#key-custody)).
5. Add `user_allow_other` to `/etc/fuse.conf` when `fuse.allow_other` is on.
6. Start it, and wait for `"status":"ok"` before the next node.

Removing the package keeps `/etc/macha`; purging it deletes `/etc/macha`. State in `/var/lib/macha`
and DATA are never deleted by the package.

## Building the package

On Debian trixie, from the top of the source tree, with the stack's `-dev` packages
(`libdannan-dev`, `libdagda-dev`) available from the apt repository:

```bash
sudo apt install dpkg-dev
sudo apt build-dep ./
tools/build-deb.sh
lintian build-deb/*.changes
```

Extra arguments to `tools/build-deb.sh` go to `dpkg-buildpackage`. The `macha` and `macha-dbgsym`
packages, the `.buildinfo` and the `.changes` land in `build-deb/`.

The version comes from `git describe`: the tag `0.97.0` gives `0.97.0`; a build three commits later
`0.97.0+git3.gabc1234`; a tree with uncommitted changes adds `.dirty`. A tag must match `project(macha VERSION ...)` in `CMakeLists.txt`. The tests
are not run by the package build (`nocheck` by default): they run at the release gate and in CI
(`tools/ci.sh`, `.github/workflows/ci.yml`).
