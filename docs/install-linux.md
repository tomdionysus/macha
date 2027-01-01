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
- OpenSSL, libcurl, zlib, ICU, libxml2 and yaml-cpp development files
- FFmpeg 6 or later development libraries (`libavformat` and `libavcodec`
  60, `libavutil` 58, `libswscale` 7 and `libswresample` 4, or later)
- pkg-config and POSIX threads
- the Boost (Asio) development headers Dannan was built against
- [Dannan](https://github.com/tomdionysus/dannan) 0.13.1 (or a later 0.13.x
  patch), the cluster transport, and [Dagda](https://github.com/tomdionysus/dagda)
  0.6.1, the store, built and installed first (below)

FUSE 3 is required for the mounted filesystem. libtorrent-rasterbar 2.0 or
later is optional at build time, but is needed for BitTorrent acquisition.
UPnP port mapping is Dannan's and needs nothing extra. CMake reports clearly
when any optional feature is unavailable.

Book support (EPUB and MOBI metadata, Open Library, MOBI to EPUB conversion)
is built unless `-DMACHA_ENABLE_BOOKS=OFF` is given; it needs nothing extra
to build. Converting MOBI and AZW3 books to EPUB needs libmobi's `mobitool`
on the node at run time (Debian: `apt install libmobi-tools`), and nothing
at build time.

libtorrent is compiled against a particular Boost, and the BitTorrent plugin
must be built against the same Boost headers. Use the Boost development
package your distribution's libtorrent-rasterbar package depends on, and do
not install a different Boost version alongside it: a plugin built against
mismatched Boost headers can crash at runtime.

### Debian 13 (Trixie) and later

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config \
  libssl-dev libcurl4-openssl-dev libyaml-cpp-dev libicu-dev libxml2-dev zlib1g-dev \
  fuse3 libfuse3-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  libswscale-dev libswresample-dev \
  libboost-dev libtorrent-rasterbar-dev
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
  libssl-dev libcurl4-openssl-dev libyaml-cpp-dev libicu-dev libxml2-dev zlib1g-dev \
  fuse3 libfuse3-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  libswscale-dev libswresample-dev \
  libboost-dev libtorrent-rasterbar-dev
```

Ubuntu 22.04's standard FFmpeg 4.4 packages do not meet Macha's requirement.

### Fedora

```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config \
  openssl-devel libcurl-devel yaml-cpp-devel libicu-devel libxml2-devel zlib-devel \
  fuse3 fuse3-devel ffmpeg-free-devel \
  boost-devel rb_libtorrent-devel
```

The similarly named `libtorrent` package is not libtorrent-rasterbar. Macha
needs Fedora's `rb_libtorrent-devel` package.

### Arch Linux and Manjaro

Arch packages include their development files:

```bash
sudo pacman -Syu --needed base-devel cmake pkgconf \
  openssl curl zlib icu libxml2 yaml-cpp fuse3 ffmpeg \
  boost libtorrent-rasterbar
```

Package names and available versions can change between distribution
releases. Before building, this command verifies the FFmpeg API floor that
Macha uses:

```bash
pkg-config --exists 'libavformat >= 60' 'libavcodec >= 60' 'libavutil >= 58' \
  'libswscale >= 7' 'libswresample >= 4' && echo "FFmpeg API is suitable"
```

## Build Dannan and Dagda

Macha builds against Dannan 0.13.1 and Dagda 0.6.1, each from its tag, Dannan
first:

```bash
git clone --branch 0.13.1 https://github.com/tomdionysus/dannan.git
cmake -S dannan -B dannan/build -DCMAKE_BUILD_TYPE=Release
cmake --build dannan/build --parallel
sudo cmake --install dannan/build --prefix /usr/local
sudo ldconfig

git clone --branch 0.6.1 https://github.com/tomdionysus/dagda.git
cmake -S dagda -B dagda/build -DCMAKE_BUILD_TYPE=Release
cmake --build dagda/build --parallel
sudo cmake --install dagda/build --prefix /usr/local
sudo ldconfig
```

Both are shared libraries, so the installed Macha needs them under
`/usr/local` at run time as well as at build time. Dannan's install includes
`dannan-custody`, which makes every node's key custody (below); Dagda's
includes `dagda-migrate`, which converts a store in an earlier layout. On
Debian 13 both are packaged in the tomcully.com apt repository (`libdannan-dev`,
`libdagda-dev`, `dannan-tools`); see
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
build` runs the same executables directly. Without `-DCMAKE_BUILD_TYPE` the
build is `RelWithDebInfo`; `cmake --preset default` configures that into
`build/`.

Review the configure output. A full build reports `FUSE mount plugin
enabled`, `BitTorrent acquisition plugin enabled (...)` and `Book support
enabled`.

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
- `/usr/lib/macha/live/macha-live-http` and `macha-live-runner` (the live plugin for HTTP sources, and what starts it)
- `/usr/lib/systemd/system/macha.service`
- `/usr/lib/systemd/system/macha-live-http.socket` and `macha-live-http@.service` (that plugin's sandbox,
  started per connection on `/run/macha-live/http.sock`)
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
custody and, on the first node, root's password (below); Macha creates the metadata store, cache, spool and mount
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

**The first node of a new cluster**, the one with no `bootstrap` peers, needs
root's password before it first starts, and refuses to start without it, naming
this command. Run it as the `macha` user, which the daemon runs as, so the
table stays writable by it; it asks for the password twice, with echo off, and
stores only its hash:

```bash
sudo -u macha macha-users /var/lib/macha /etc/macha.key init
```

It creates the `root` and `anonymous` accounts. Nodes that join through
`bootstrap` receive them by replication. See
[Management](management.md#bootstrapping-and-recovery).

## Start the service

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now macha.service
systemctl status macha.service
```

A node with `live.sources` configured reaches the live plugin through its
socket; enable that too ([Live channels](configuration.md#live-channels)):

```bash
sudo systemctl enable --now macha-live-http.socket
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

It needs no sign-in and answers `{"service":"macha","status":"ok","version":...}`
with 200 once the node is ready, and 503 with `status` `starting`,
`failed` or `busy` otherwise.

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
sudo systemctl disable --now macha.service macha-live-http.socket
sudo cmake --build build --target uninstall
sudo systemctl daemon-reload
```

Uninstall removes the installed programs, libraries, plugins, systemd units,
`macha.yaml.example` and documentation, but deliberately preserves
`config.yaml`, keys, state,
cache, spool, mounts and media data.

## Distribution package references

- [Debian packages](https://packages.debian.org/)
- [Ubuntu packages](https://packages.ubuntu.com/)
- [Fedora packages](https://packages.fedoraproject.org/)
- [Arch Linux packages](https://archlinux.org/packages/)

