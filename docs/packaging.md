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
| `/usr/lib/systemd/system/macha.service` | the unit, installed disabled |
| `/usr/lib/sysusers.d/macha.conf` | the `macha` system user, in the `fuse` group |
| `/etc/macha/config.yaml` | the configuration, a conffile: the example until the operator edits it |
| `/etc/macha/macha.yaml.example` | the example, kept for comparison |
| `/usr/share/doc/macha/` | the documentation |

It depends on `libdannan0.12` (0.12.4 or later, below 0.13) and `libdagda0.5.0` through
`${shlibs:Depends}`, on `fuse3`, and on systemd's sysusers; it recommends `dannan-tools` for
`dannan-custody`.

## Installing

```bash
sudo apt install ./macha_0.97.0_arm64.deb
```

The postinst makes the `macha` user and leaves the service disabled. Before enabling it: set the
node up in `/etc/macha/config.yaml`, give `macha` its DATA, ingest and mount paths, and seal its key
custody ([Install on Linux](install-linux.md)). Then `sudo systemctl enable --now macha`.

The web client is served from `/usr/share/macha/dashboard` when `web.root` is not set and that
directory exists; the client's own package puts it there.

## Moving a node from a tarball install

A node installed before the package keeps its configuration in `/etc/macha/macha.yaml` and runs as
root under `/usr/local`. The package moves `macha.yaml` to `config.yaml` once (the packaged example is
left as `config.yaml.dpkg-dist`). The rest is the operator's, one node at a time:

1. Stop `macha`; remove the old `/usr/local` install by its manifest only.
2. Install the package; `systemd-sysusers` has made `macha`.
3. `chown -R macha:macha` the state path, each DATA backend path, the mount point, the ingest paths
   and the crash directory; make the cluster key readable by group `macha`.
4. If the node's custody credential is not named `macha-custody`, keep its `LoadCredentialEncrypted=`
   drop-in ([Key custody](configuration.md#key-custody)).
5. Add `user_allow_other` to `/etc/fuse.conf` when `fuse.allow_other` is on.
6. Start it, and wait for `"status":"ok"` before the next node.

Removing the package keeps `/etc/macha`; purging it deletes `/etc/macha`. State in `/var/lib/macha`
and DATA are never deleted by the package.

## Building the package

On Debian trixie, with the stack's packages installed (`libdannan-dev`, `libdagda-dev`):

```bash
sudo apt install dpkg-dev devscripts equivs
sudo mk-build-deps -i -r debian/control
tools/build-deb.sh
lintian build-deb/*.changes
```

The version comes from `git describe`: the tag `0.97.0` gives `0.97.0`; a build three commits later
`0.97.0+git3.gabc1234`. A tag must match `project(macha VERSION ...)` in `CMakeLists.txt`. The tests
are not run by the package build (`nocheck` by default): they run at the release gate on the build
machines, under sanitizers too.
