# Installing Macha on Linux

On Debian 13 the simplest install is the `macha` package from the tomcully.com
apt repository, which brings Dannan and Dagda with it; [Packaging](packaging.md)
says how, and how a node set up by hand moves to it. The configuration and key
custody below apply to it the same way.

This guide builds the Macha server, FUSE filesystem, media support and
BitTorrent acquisition from source, then installs the supplied
systemd service.

## Requirements

Macha requires:

- CMake 3.24 or later (Dannan's and Dagda's floor; Macha's own is 3.20) and a
  C++20 compiler
- OpenSSL, libcurl, zlib and yaml-cpp development files
- FFmpeg 6 or later development libraries (`libavformat` and `libavcodec`
  60, `libavutil` 58, `libswscale` 7 and `libswresample` 4, or later)
- pkg-config and POSIX threads
- [Dannan](https://github.com/tomdionysus/dannan) 0.14.1, the cluster transport,
  with the stack's Boost 1.92.0, and [Dagda](https://github.com/tomdionysus/dagda)
  0.8.2, the store, installed first (below)

FUSE 3 is required for the mounted filesystem. libtorrent-rasterbar is
optional at build time, but is needed for BitTorrent acquisition.
UPnP port mapping is Dannan's and needs nothing extra. CMake reports clearly
when any optional feature is unavailable.

Book support (EPUB and MOBI metadata, Open Library, MOBI to EPUB conversion)
is built unless `-DMACHA_ENABLE_BOOKS=OFF` is given; it needs nothing extra
to build. Converting MOBI and AZW3 books to EPUB needs libmobi's `mobitool`
on the node at run time (Debian: `apt install libmobi-tools`), and nothing
at build time.

libtorrent's API carries Boost.Asio types, so the BitTorrent plugin links
only a libtorrent built on Dannan's Boost 1.92.0: the stack's
`dannan-libtorrent2.0-boost1.92-dev` (libtorrent 2.0.11, under
`/opt/dannan/libtorrent-2.0.11-boost1.92`). A distribution's libtorrent, built
on its own Boost, is never used; without the stack's package the plugin is not
built. Its prefix can be moved with `-DLibtorrentRasterbar_ROOT=<prefix>`.

### Debian 13 (Trixie) and later

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config \
  libssl-dev libcurl4-openssl-dev libyaml-cpp-dev zlib1g-dev \
  fuse3 libfuse3-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  libswscale-dev libswresample-dev
```

Debian 12's standard repository contains FFmpeg 5, which is too old for
Macha. Use Debian 13 or a later release, or provide a complete FFmpeg 6+
development installation from a trusted repository.

### Ubuntu 24.04 LTS and later

Enable `universe` if it is not already enabled, then install:

```bash
sudo add-apt-repository universe
sudo apt update
sudo apt install build-essential cmake pkg-config \
  libssl-dev libcurl4-openssl-dev libyaml-cpp-dev zlib1g-dev \
  fuse3 libfuse3-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  libswscale-dev libswresample-dev
```

Ubuntu 22.04's standard FFmpeg 4.4 packages do not meet Macha's requirement.

### Fedora

```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config \
  openssl-devel libcurl-devel yaml-cpp-devel zlib-devel \
  fuse3 fuse3-devel ffmpeg-free-devel
```

### Arch Linux and Manjaro

Arch packages include their development files:

```bash
sudo pacman -Syu --needed base-devel cmake pkgconf \
  openssl curl zlib yaml-cpp fuse3 ffmpeg
```

Package names and available versions can change between distribution
releases. Before building, this command verifies the FFmpeg API floor that
Macha uses:

```bash
pkg-config --exists 'libavformat >= 60' 'libavcodec >= 60' 'libavutil >= 58' \
  'libswscale >= 7' 'libswresample >= 4' && echo "FFmpeg API is suitable"
```

## Install Dannan, Dagda and the stack's libtorrent

Macha links Dannan 0.14.1 and Dagda 0.8.2 as installed packages. On Debian 13
they are in the tomcully.com apt repository, with Boost 1.92.0 and libtorrent:

```bash
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install libdannan-dev libdagda-dev dannan-tools dagda-tools \
  dannan-libtorrent2.0-boost1.92-dev
```

`dannan-tools` brings `dannan-custody`, which makes every node's key custody
(below); `dagda-tools` brings `dagda-migrate`, which converts a store in an
earlier layout. See
[Dannan's README](https://github.com/tomdionysus/dannan#install-and-link).

## Build and test

Run configure and compilation as your normal user. Do not use `sudo` for
either step. Where Dannan or Dagda is not under a default prefix, add
`-DCMAKE_PREFIX_PATH=<its prefix>`:

```bash
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`ctest` runs `macha-tests`, plus `macha-tests-runtime` and
`macha-tests-torrent` when their dependencies were found; `./run-tests.sh
build` runs the same executables directly.

Review the configure output. A full build reports `FUSE mount plugin
enabled`, `UPnP port mapping enabled`, `BitTorrent acquisition plugin
enabled` and `Book support enabled`.

## Install and configure

Only installation requires root privileges:

```bash
sudo cmake --install build
```

With the `/usr` prefix, this installs:

- `/usr/bin/macha`
- `/usr/bin/macha-users`, `macha-metadata-dump` and `macha-metadata-repair`
  (administration tools), and `macha-recover`, which
  prints the procedure for resetting root's password
- `/usr/lib/macha/libmacha_core.so`
- `/usr/lib/macha/plugins/libmacha-fuse.so` (when FUSE 3 was found)
- `/usr/lib/macha/plugins/libmacha-torrent.so` (when libtorrent was found)
- `/usr/lib/systemd/system/macha.service`
- `/usr/lib/sysusers.d/macha.conf` (the `macha` service user)
- `/etc/macha/macha.yaml.example`
- `/etc/macha/config.yaml` (copied from the example only if absent)
- documentation under `/usr/share/doc/macha`

`libmacha_core` and the plugin directory are part of the deployment, not
optional extras: an upgrade that copies only the executable leaves the node
running against the old core, or without the capabilities whose plugins were
not copied. See [Subsystem plugins](operations.md#subsystem-plugins).

The installer prints the actual configuration and service paths. An existing
`config.yaml` is always preserved during reinstall or upgrade.

Edit `/etc/macha/config.yaml` for this node. In particular, set its advertised
address, storage paths, capacities and bootstrap peers; on the first node of
a new cluster, remove the sample `bootstrap` list, since only a node with no
bootstrap peers founds the cluster. Keep node-local paths and addresses
local.

Every node uses the same secret cluster-key file; the sample configuration
reads `/etc/macha.key`. Create it once, on the first node, and copy that file
to every other node:

```bash
sudo sh -c 'umask 077 && openssl rand -hex 32 > /etc/macha.key'
```

Create `state_path` as an empty directory. Create nothing inside it but key
custody (below); Macha creates the metadata store, cache, spool and mount
directories itself, and a state directory holding a store without its layout
marker is refused.

Every node needs its own key custody, made once with the node stopped, before
its first start. Make it, seal its root as a systemd credential, and check it:

```bash
sudo mkdir -p /etc/credstore.encrypted
sudo dannan-custody init --state /var/lib/macha --credential macha-custody \
  | sudo systemd-creds encrypt --name=macha-custody - /etc/credstore.encrypted/macha-custody
sudo systemd-run --wait --pipe -p LoadCredentialEncrypted=macha-custody \
  dannan-custody show --state /var/lib/macha --credential macha-custody
```

Name the credential in `config.yaml`:

```yaml
custody:
  credential: macha-custody
```

The shipped unit loads `macha-custody` from `/etc/credstore.encrypted/`; a
credential of another name needs a `LoadCredentialEncrypted=` drop-in
([Key custody](configuration.md#key-custody)). A node without custody does not start. Back up the custody file
(`<state_path>/identity/custody`) and the sealed root off the node; see
[Key custody](configuration.md#key-custody).

Create each DATA backend `path` as an empty directory, normally a subdirectory
of the disk's mount point such as `/mnt/disk1/data`. A disk's root is refused,
because it is not empty (an ext4 root holds `lost+found`), and the backend
stays offline. Storage directories are deliberately not auto-created: a disk
that failed to mount must not silently become a directory on the root
filesystem. See [Configuration](configuration.md) for the complete schema.

**The service runs as the `macha` user**, never root. The install puts its
definition in `/usr/lib/sysusers.d/macha.conf` (the user, in the `fuse` group);
make it once, then give it what it uses. The Debian package does the first step
itself.

```bash
sudo systemd-sysusers macha.conf
sudo chown -R macha:macha /var/lib/macha        # state_path, after custody is made
sudo chown macha:macha /mnt/disk1/data          # each DATA backend path
sudo chown macha:macha /srv/media               # fuse.mount_path
sudo chgrp macha /etc/macha.key && sudo chmod 640 /etc/macha.key
```

Give it the ingest `source_roots` and staging path the same way. The unit makes
`/var/lib/macha` (its `StateDirectory`) and grants Macha one privilege,
`CAP_LINUX_IMMUTABLE`, for the mount point below. With `fuse.allow_other: true`
(other users may read the mount), add `user_allow_other` to `/etc/fuse.conf`:
Macha does not edit that file, and without the line it refuses to mount, naming
it, while the rest of the node keeps serving.

On start Macha makes `fuse.mount_path` immutable (`chattr +i`) while no mount
is present, and the flag stays set after it stops. Anything that writes into
the mount must wait until it is mounted, for example with
`until mountpoint -q /srv/media; do sleep 2; done`; `After=macha.service` is
not enough, since the service starts before the mount is up. Run `chattr -i`
on the directory before removing it.

## Start the service

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now macha.service
systemctl status macha.service
```

Follow startup and runtime logs with:

```bash
journalctl -u macha.service -f
```

Check that the node is serving (the sample configuration binds the API to
`127.0.0.1:7438`):

```bash
curl http://127.0.0.1:7438/api/v1/health
```

The first node of a new cluster, the one with no `bootstrap` peers, creates
the `root` and `anonymous` accounts on first start and writes root's
generated password to `<state_path>/initial-root-password` (with the sample
configuration, `/var/lib/macha/initial-root-password`), mode 0600. Read it,
sign in, change the password and delete the file. Nodes that join through
`bootstrap` receive the accounts by replication. See
[Management](management.md#bootstrapping-and-recovery).

If `systemctl` cannot find the unit, confirm that the configured installation
prefix was `/usr`, then inspect the path printed by `cmake --install`. The
normal unit location is `/usr/lib/systemd/system/macha.service`.

## Upgrade

Build the new source as your ordinary user, then reinstall and restart:

```bash
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
ctest --test-dir build --output-on-failure
sudo cmake --install build
sudo systemctl restart macha.service
```

When a release moves to a new Dannan or Dagda version, install those first,
as above. A release that changes the on-disk layout or the cluster protocol
says so in the [CHANGELOG](../CHANGELOG.md), with what to run before the
node's next start; a store in an earlier layout is refused until
`dagda-migrate` has converted it (Dagda's
[migration guide](https://github.com/tomdionysus/dagda/blob/main/docs/migration.md)).

## Uninstall

```bash
sudo systemctl disable --now macha.service
sudo cmake --build build --target uninstall
sudo systemctl daemon-reload
```

Uninstall removes the installed programs, libraries, plugins, systemd unit,
`macha.yaml.example` and documentation, but deliberately preserves
`config.yaml`, keys, state,
cache, spool, mounts and media data.

## Distribution package references

- [Debian packages](https://packages.debian.org/)
- [Ubuntu packages](https://packages.ubuntu.com/)
- [Fedora packages](https://packages.fedoraproject.org/)
- [Arch Linux packages](https://archlinux.org/packages/)

