# Quick start: two-node fresh cluster

This creates a disposable two-node cluster on one machine. It is intended to demonstrate configuration and storage semantics, not benchmark performance.

## Build

Install CMake, a C++20 compiler, OpenSSL, curl, zlib, yaml-cpp, FUSE/macFUSE and the FFmpeg 6+ development libraries. Pick the line for your system:

```bash
# Debian 13+ / Ubuntu 24.04+ (on Ubuntu, enable universe first)
sudo apt update && sudo apt install build-essential cmake pkg-config \
  libssl-dev libcurl4-openssl-dev libyaml-cpp-dev zlib1g-dev \
  fuse3 libfuse3-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  libswscale-dev libswresample-dev

# Fedora
sudo dnf install gcc-c++ cmake pkgconf-pkg-config \
  openssl-devel libcurl-devel yaml-cpp-devel zlib-devel \
  fuse3 fuse3-devel ffmpeg-free-devel

# macOS (Homebrew)
xcode-select --install
brew update && brew install cmake pkgconf openssl@3 curl yaml-cpp \
  boost ffmpeg@7 libtorrent-rasterbar
brew install --cask macfuse
```

libtorrent-rasterbar is optional: without it the BitTorrent acquisition plugin is simply not built. On Linux the plugin links only the stack's libtorrent on Dannan's Boost 1.92.0 (`dannan-libtorrent2.0-boost1.92-dev`, below), never a distribution's. FUSE 3 or macFUSE builds the mount plugin; without it the node runs with no mount. Everything else is required. Debian 12 and Ubuntu 22.04 ship FFmpeg versions that are too old. For Arch, MacPorts, the FFmpeg version check and the full installation procedure, see [install-linux.md](install-linux.md) and [install-macos.md](install-macos.md).

Then install [Dannan](https://github.com/tomdionysus/dannan) 0.14.1, the cluster transport (UPnP port mapping and `dannan-custody` come with it), and [Dagda](https://github.com/tomdionysus/dagda) 0.8.1, the store, and build Macha against them. On Debian 13 they come from the tomcully.com apt repository:

```bash
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update && sudo apt install libdannan-dev libdagda-dev dannan-tools dagda-tools \
  dannan-libtorrent2.0-boost1.92-dev
```

On macOS build both from their tags, installed under `/usr/local`:

```bash
git clone --branch 0.14.1 https://github.com/tomdionysus/dannan.git
cmake -S dannan -B dannan/build -DCMAKE_BUILD_TYPE=Release
cmake --build dannan/build --parallel
sudo cmake --install dannan/build --prefix /usr/local

git clone --branch 0.8.1 https://github.com/tomdionysus/dagda.git
cmake -S dagda -B dagda/build -DCMAKE_BUILD_TYPE=Release
cmake --build dagda/build --parallel
sudo cmake --install dagda/build --prefix /usr/local

cmake -S . -B build
cmake --build build --parallel
./run-tests.sh build
```

`run-tests.sh` runs every test executable the build produced: `macha-tests`, plus `macha-tests-runtime` and `macha-tests-torrent` when their dependencies were found.

## Create a cluster key

```bash
mkdir -p demo
printf 'replace this with a random cluster secret\n' > demo/cluster.key
chmod 600 demo/cluster.key
```

## Node 1

Create `demo/node1.yaml`:

```yaml
state_path: demo/node1/state
key_file: demo/cluster.key

custody:
  credential: macha-custody
  credentials_directory: demo/node1/credentials

storage:
  data:
    backends:
      - path: demo/node1/data
        limit: 2G
        reserve_free: 64M
    packing:
      threshold: 1M
      target_size: 64M
  metadata:
    path: demo/node1/control
    limit: 256M
    packing:
      threshold: 1M
      target_size: 32M

cache:
  path: demo/node1/cache
  max_blocks: 128

network:
  listen: 127.0.0.1
  advertise: 127.0.0.1
  port: 7437
  failure_domain: node1

dht:
  replicas: 1
  metadata_write_copies: 2
  write_copies: 1
  extent_size: 4M

fuse:
  mount_path: demo/node1/mount
  unmount_if_mounted: true

catalogue:
  scanner:
    enabled: false
  api:
    enabled: true
    listen: 127.0.0.1
    port: 7438
```

## Node 2

Create `demo/node2.yaml`:

```yaml
state_path: demo/node2/state
key_file: demo/cluster.key

custody:
  credential: macha-custody
  credentials_directory: demo/node2/credentials

storage:
  data:
    backends:
      - path: demo/node2/data
        limit: 8G
        reserve_free: 64M
    packing:
      threshold: 1M
      target_size: 64M
  metadata:
    path: demo/node2/control
    limit: 256M
    packing:
      threshold: 1M
      target_size: 32M

cache:
  path: demo/node2/cache
  max_blocks: 128

network:
  listen: 127.0.0.1
  advertise: 127.0.0.1
  port: 7439
  failure_domain: node2

dht:
  replicas: 1
  metadata_write_copies: 2
  write_copies: 1
  extent_size: 4M

bootstrap:
  - 127.0.0.1:7437

fuse:
  mount_path: demo/node2/mount
  unmount_if_mounted: true

catalogue:
  scanner:
    enabled: false
  api:
    enabled: true
    listen: 127.0.0.1
    port: 7440
```

Create the paths explicitly:

```bash
mkdir -p demo/node{1,2}/{state,data,control,cache,mount}
mkdir -p -m 700 demo/node{1,2}/credentials
```

Each node needs its own key custody before its first start. A production
node seals the root as a systemd credential (see
[Key custody](configuration.md#key-custody)); this demo keeps it in a plain
file instead, which `custody.credentials_directory` names:

```bash
for n in 1 2; do
  (umask 077 && dannan-custody init --state demo/node$n/state \
    --credential macha-custody > demo/node$n/credentials/macha-custody)
done
```

Start node 1, then node 2 in separate terminals:

```bash
sudo ./build/macha --config demo/node1.yaml --plugin-path build/plugins
sudo ./build/macha --config demo/node2.yaml --plugin-path build/plugins
```

`--plugin-path` points an uninstalled build at its own subsystem plugins (the FUSE mount and BitTorrent acquisition). Without it the server scans the install prefix's plugin directory, and the mount is missing or refused.

Check that each node is serving:

```bash
curl http://127.0.0.1:7438/api/v1/health
curl http://127.0.0.1:7440/api/v1/health
```

Node 1 has no bootstrap peers, so it founds the cluster and creates the `root` and `anonymous` accounts on first start. Root's generated password is written to `demo/node1/state/initial-root-password` (mode 0600, owned by the user that started the node). Read it, sign in, change the password and delete the file. Node 2 joins and receives the accounts by replication. See [Management](management.md#bootstrapping-and-recovery).

With `replicas: 1`, the 2 GiB node does not cap the 8 GiB node. DATA objects have one desired authoritative owner and may fall through to the other node when their preferred owner cannot admit them. A metadata commit is accepted on the node that takes it and sent to the other at once; with one node stopped, the other keeps reading and writing, and repair delivers what the stopped node missed when it returns.

For a production cluster, choose replica/failure-domain policy according to the failures you intend to survive; do not infer production durability from this R=1 example.

To remove the demo, stop both nodes, then `rm -rf demo`. A node run as root on Linux leaves its mount directory immutable (`chattr +i`) after it stops; clear that first with `sudo chattr -i demo/node1/mount demo/node2/mount`.
