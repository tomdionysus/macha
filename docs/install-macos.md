# Installing Macha on macOS

Macha builds natively on Intel and Apple Silicon Macs. This guide provides
separate Homebrew and MacPorts dependency paths. Choose one package manager
for a build and do not mix their libraries in the same CMake build directory.

## Requirements

Install Apple's command-line developer tools first:

```bash
xcode-select --install
```

Macha requires CMake 3.24 or later (Dannan's and Dagda's floor), a C++20 compiler, OpenSSL, libcurl,
zlib, yaml-cpp, Boost 1.83 or later (Asio) and FFmpeg 6 or later development
libraries, [Dannan](https://github.com/tomdionysus/dannan) 0.12.4, the cluster
transport, and [Dagda](https://github.com/tomdionysus/dagda) 0.5.0, the store,
built and installed first. zlib comes with the macOS SDK.
macFUSE supplies the mounted filesystem, and libtorrent-rasterbar 2.0 or later
enables BitTorrent acquisition. UPnP port mapping is Dannan's and needs
nothing extra.

The BitTorrent plugin must be built against the same Boost headers that
libtorrent-rasterbar was built with: Homebrew's `boost` for Homebrew's
libtorrent-rasterbar, MacPorts' for MacPorts'. Do not point CMake at a
different Boost installation; a plugin built against mismatched Boost headers
can crash at runtime.

macFUSE may require approval in **System Settings > Privacy & Security** and a
restart before its system extension can load.

## Homebrew dependencies

Install [Homebrew](https://brew.sh/) if necessary, then install the build and
runtime dependencies:

```bash
brew update
brew install cmake pkgconf openssl@3 curl yaml-cpp icu4c \
  boost ffmpeg@7 libtorrent-rasterbar
brew install --cask macfuse
```

`ffmpeg@7` is keg-only. Macha's CMake configuration detects its Homebrew
prefix on both `/usr/local` Intel installations and `/opt/homebrew` Apple
Silicon installations; it does not need to be force-linked.

Build and install Dannan 0.12.4 and then Dagda 0.5.0 from their tags, then
configure and build Macha as your normal user:

```bash
git clone --branch 0.12.4 https://github.com/tomdionysus/dannan.git
cmake -S dannan -B dannan/build -DCMAKE_BUILD_TYPE=Release
cmake --build dannan/build --parallel
sudo cmake --install dannan/build --prefix /usr/local

git clone --branch 0.5.0 https://github.com/tomdionysus/dagda.git
cmake -S dagda -B dagda/build -DCMAKE_BUILD_TYPE=Release
cmake --build dagda/build --parallel
sudo cmake --install dagda/build --prefix /usr/local

cmake -S . -B build-homebrew \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr/local \
  -DMACHA_INSTALL_SYSTEMD=OFF
cmake --build build-homebrew --parallel
ctest --test-dir build-homebrew --output-on-failure
```

Review the configure output. A full build reports the Homebrew FFmpeg and
libtorrent prefixes, followed by `FUSE mount plugin enabled` and `BitTorrent
acquisition plugin enabled`.

## MacPorts dependencies

Install the appropriate [MacPorts](https://www.macports.org/install.php)
package for the installed macOS release, update the ports tree, then install:

```bash
sudo port selfupdate
sudo port install cmake pkgconfig openssl3 curl yaml-cpp \
  boost ffmpeg7 libtorrent-rasterbar
sudo port install macfuse +fs_link
```

The `+fs_link` variant makes the macFUSE framework visible at its conventional
system location. MacPorts installs FFmpeg 7's pkg-config files below its
versioned `libexec` directory, so expose that directory while configuring:

```bash
git clone --branch 0.12.4 https://github.com/tomdionysus/dannan.git
cmake -S dannan -B dannan/build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="/opt/local/libexec/boost/1.88;/opt/local"
cmake --build dannan/build --parallel
sudo cmake --install dannan/build --prefix /opt/local

git clone --branch 0.5.0 https://github.com/tomdionysus/dagda.git
cmake -S dagda -B dagda/build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="/opt/local/libexec/boost/1.88;/opt/local"
cmake --build dagda/build --parallel
sudo cmake --install dagda/build --prefix /opt/local

export PKG_CONFIG_PATH="/opt/local/libexec/ffmpeg7/lib/pkgconfig:/opt/local/lib/pkgconfig:/opt/local/share/pkgconfig"
cmake -S . -B build-macports \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/opt/local \
  -DCMAKE_PREFIX_PATH="/opt/local/libexec/boost/1.88;/opt/local" \
  -DMACHA_INSTALL_SYSTEMD=OFF
cmake --build build-macports --parallel
ctest --test-dir build-macports --output-on-failure
```

Keep `PKG_CONFIG_PATH` set when reconfiguring that build directory. If you
configured MacPorts with a non-default prefix, substitute that prefix for
`/opt/local` throughout these commands.

## Install

Never run CMake's configure or build steps with `sudo`; doing so leaves
root-owned generated files and can cause later `configure_file: Operation not
permitted` failures. Elevate only the installation step.

For the Homebrew build:

```bash
sudo cmake --install build-homebrew
```

This installs the executable at `/usr/local/bin/macha`, the administration
tools (`macha-users`, `macha-recover`, `macha-metadata-dump`,
`macha-metadata-repair`) beside it,
`libmacha_core.dylib` under `/usr/local/lib/macha`, the FUSE and BitTorrent
plugins that were built under `/usr/local/lib/macha/plugins`, and the
configuration at `/usr/local/etc/macha/config.yaml`. The library and plugin
directory are part of the installation: an upgrade that copies only the
executable leaves it running against the old core, or without its plugins.
For the MacPorts build:

```bash
sudo cmake --install build-macports
```

That installation uses the same layout under `/opt/local`, with
`/opt/local/bin/macha` and `/opt/local/etc/macha/config.yaml`. The installer
prints the exact paths and preserves an existing configuration during
reinstall or upgrade.

Edit the installed `config.yaml` for this node. Set its advertised address,
storage paths, capacities and bootstrap peers (on the first node of a new
cluster, remove the sample `bootstrap` list, since only a node with no
bootstrap peers founds the cluster). Every node uses the same secret
cluster-key file: create it once on the first node
(`umask 077 && openssl rand -hex 32 > macha.key`) and copy it to the others.
Create `state_path` as an empty directory and create nothing inside it but key
custody and, on the first node, root's password (below); Macha creates the metadata store, cache, spool and mount
directories. Create each DATA backend `path` as an empty directory, normally a
subdirectory of the disk's volume: a non-empty directory without the store's
backend marker is refused. See [Configuration](configuration.md) for the
complete schema.

Every node needs its own key custody, made once before its first start with
Dannan's `dannan-custody`. macOS has no systemd credentials, so the root is
kept in a file named after the credential, in a directory only root can read,
which `custody.credentials_directory` names. That file holds the root in
clear; keep the disk encrypted (FileVault) and back the file up off the node
with `<state_path>/identity/custody`. For the Homebrew layout:

```bash
sudo mkdir -p -m 700 /usr/local/etc/macha/credentials
sudo sh -c 'umask 077 && dannan-custody init --state /var/lib/macha \
  --credential macha-custody > /usr/local/etc/macha/credentials/macha-custody'
sudo dannan-custody show --state /var/lib/macha --credential macha-custody \
  --credentials-dir /usr/local/etc/macha/credentials
```

The first node of a new cluster, the one with no `bootstrap` peers, needs
root's password before it first starts, and refuses to start without it,
naming this command. It asks for the password twice, with echo off, stores
only its hash, and creates the `root` and `anonymous` accounts; nodes that
join through `bootstrap` receive them by replication. Give it the
configuration's `state_path` and `key_file`:

```bash
sudo macha-users /var/lib/macha /path/to/macha.key init
```

See [Management](management.md#bootstrapping-and-recovery).

```yaml
custody:
  credential: macha-custody
  credentials_directory: /usr/local/etc/macha/credentials
```

A node without custody does not start; see
[Key custody](configuration.md#key-custody).

## Run interactively

Running in the foreground is the simplest first test. A FUSE mount commonly
requires root privileges, depending on the macFUSE configuration:

Homebrew installation:

```bash
sudo /usr/local/bin/macha --config /usr/local/etc/macha/config.yaml
```

MacPorts installation:

```bash
sudo /opt/local/bin/macha --config /opt/local/etc/macha/config.yaml
```

Verify that the node is serving (the sample configuration binds the API to
`127.0.0.1:7438`), then stop it with `Ctrl-C` once it has also mounted:

```bash
curl http://127.0.0.1:7438/api/v1/health
```

## Run with launchd

The install includes `macha.plist.example` in its documentation examples.
Copy it to `/Library/LaunchDaemons/macha.plist`, then edit both the executable
and configuration paths to match the Homebrew or MacPorts installation above:

```bash
sudo cp /usr/local/share/doc/macha/examples/macha.plist.example \
  /Library/LaunchDaemons/macha.plist
sudo chown root:wheel /Library/LaunchDaemons/macha.plist
sudo chmod 644 /Library/LaunchDaemons/macha.plist
sudo plutil -lint /Library/LaunchDaemons/macha.plist
sudo launchctl bootstrap system /Library/LaunchDaemons/macha.plist
```

For a MacPorts-prefix installation, the example is under
`/opt/local/share/doc/macha/examples/` instead. To stop and unload it:

```bash
sudo launchctl bootout system /Library/LaunchDaemons/macha.plist
```

## Upgrade and uninstall

Reconfigure and rebuild as your normal user, run the tests, then repeat the
appropriate `sudo cmake --install` command. Restart the launchd service if it
is in use. When a release moves to a new Dannan or Dagda version, build and
install those first; a release that changes the on-disk layout says so in the
[CHANGELOG](../CHANGELOG.md), and a store in an earlier layout is refused
until `dagda-migrate` has converted it.

To remove the installed programs, libraries, plugins, `macha.yaml.example`
and documentation while preserving `config.yaml` and runtime data:

```bash
sudo cmake --build build-homebrew --target uninstall
```

Use `build-macports` instead when that was the selected build. Unload and
remove a launchd plist separately if you installed one. `config.yaml`, keys,
state, cache, spool, mounts and media data are intentionally retained.

## Package references

- [Homebrew ffmpeg@7](https://formulae.brew.sh/formula/ffmpeg@7)
- [Homebrew libtorrent-rasterbar](https://formulae.brew.sh/formula/libtorrent-rasterbar)
- [Homebrew macFUSE](https://formulae.brew.sh/cask/macfuse)
- [MacPorts ffmpeg7](https://ports.macports.org/port/ffmpeg7/)
- [MacPorts libtorrent-rasterbar](https://ports.macports.org/port/libtorrent-rasterbar/)
- [MacPorts macFUSE](https://ports.macports.org/port/macfuse/)
