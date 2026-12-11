# Packaging

Macha ships as one Debian package, `macha`, for Debian trixie (arm64), built by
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

It depends on `libdannan0.14` (0.14.1 or later, below 0.15) and `libdagda0.8.2` through
`${shlibs:Depends}`, on `dannan-libtorrent2.0-boost1.92` (2.0.11-1, the stack's libtorrent on Boost 1.92.0, under
`/opt/dannan` and found by the plugin's RUNPATH), on `fuse3`, and on systemd's sysusers; it recommends `dannan-tools` for
`dannan-custody`.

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

## Upgrading a node

One node at a time. Do not script a way back: whether one is safe depends on why the upgrade stopped.

Before the first node is stopped, check three things on every node: the libraries apt would install, the disk that
holds the state, and the conflicts that stand.

```bash
sudo apt-get update && apt-cache policy libdannan0.14 | sed -n 's/^  Candidate: //p'
df -h /var/lib/macha
sudo journalctl -u macha --no-pager | grep -i 'no space left'
```

**Stop and ask before going further if** apt's candidate for `libdannan0.14` is newer than 0.14.2, which no upgrade test
has run with; if the state disk lacks room for a second copy of the state directory and the copy is to go there; or if
the log has a `no space left` line: a store whose disk once filled up can lose a claim at its next start. The journal may
not reach back to the whole life of the store, so no line found is not a proof. If `storage.metadata.path` lies on
another disk, check that one too.

Then list the [metadata conflicts](management.md#metadata-conflicts) that stand on each
node, and keep the answer. It changes no metadata; any account with `media_viewer` may ask, and the password stays off
the command line (write a `"` or `\` in it as `\"` or `\\`):

```bash
api=http://127.0.0.1:7438/api/v1
read -rp 'user: ' user; read -rsp 'password: ' password; echo
token=$(printf '{"credentials":{"username":"%s","password":"%s"}}' "$user" "$password" |
  curl -sS --json @- $api/session | sed -n 's/.*"token":"\([^"]*\)".*/\1/p')
printf 'header = "Authorization: Bearer %s"' "$token" | curl -sS -K - $api/manage/metadata/conflicts; echo
```

`"conflicts":[]` means none. **If any conflict is listed, stop and ask before going further.** Keep the list, and
compare it with a new one on every node after each node's upgrade: the same `id`s, each with the same side
`installed`. A conflict that is new after a node's upgrade always stops the next node.

Keep the cluster free of writes from before the first node is stopped until every node is upgraded and the nodes agree on
one metadata head. This is a precaution: files still being written are what a change of node can disturb. Playback and
other reads may go on. On every node:

- let copies into the mount finish, then start no more: people's, and those of scripts and timers (a backup, a package
  repository or a website kept on the mount);
- pause every download and ingest job that has not ended (`POST /api/v1/torrents/jobs/{id}/pause`, `POST
  /api/v1/ingest/jobs/{id}/pause`; [Acquisition](acquisition.md)), and submit none.

The nodes agree when, on every node and with nothing writing, the list of conflicts shows the same `generation`, and
`diagnostics.metadata` shows `head_holders` and `head_holders_present` both equal to the number of nodes, and
`heads_set_aside` at 0:

```bash
printf 'header = "Authorization: Bearer %s"' "$token" | curl -sS -K - $api/status/diagnostics |
  grep -oE '"(head_holders|head_holders_present|heads_set_aside)": *[0-9]+'
```

Read them on all nodes twice, a minute apart: a difference that stays is a reason to stop and ask. Check this before the
first node is stopped, after each node's upgrade, and once more before writes are allowed again; then resume the jobs.

1. `sudo apt-get install --download-only macha`, then `sudo systemctl stop macha`.
2. Copy the whole state directory (`state_path`, `/var/lib/macha`), `retention/` included, while the service is
   stopped. If `storage.metadata.path` lies outside it, copy and check that directory in the same way.
   `sudo du -sh /var/lib/macha` says how much space the copy needs. It holds the node's keys: keep it as private as the
   original.
   ```bash
   sudo cp -a /var/lib/macha /path/with/space/macha-state
   sudo sh -c 'cd /var/lib/macha && find . -type f -printf "%s %p\n" | sort' > before.sizes
   sudo sh -c 'cd /path/with/space/macha-state && find . -type f -printf "%s %p\n" | sort' | diff before.sizes -
   sudo sh -c 'cd /var/lib/macha && find . -type f -print0 | sort -z | xargs -0 sha256sum' > before.sha256
   sudo sh -c 'cd /path/with/space/macha-state && sha256sum --quiet -c -' < before.sha256
   ```
   The copy is good when neither `diff` nor `sha256sum` prints anything. Do not go on otherwise.
3. `sudo apt install macha`, then `sudo systemctl start macha`. Wait for `"status":"ok"`, then for
   the nodes to agree, before the next node.

If the new version refuses the store (its log says a journal `holds a frame at offset N this version cannot
read`), run `sudo systemctl stop macha` at once, and keep the state directory and its journal as they are. The
service does not stop by itself: it stays in the cluster, answers status and sign-ins, and still takes account
changes. **Do not start an older version on it:** an older one may cut the journal at that frame, lose every claim after it, and
then collect what those claims kept. Do not put the copy back while other nodes of the cluster are alive, as
[Starting a node from a copy of its store](operations.md#starting-a-node-from-a-copy-of-its-store) explains: leave the
node stopped, and ask before going further.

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

On Debian trixie, with the stack's packages installed (`libdannan-dev`, `libdagda-dev`):

```bash
sudo apt install dpkg-dev devscripts equivs
sudo mk-build-deps -i -r debian/control
tools/build-deb.sh
lintian build-deb/*.changes
```

Build a release in a clean `debian:trixie` container. On Raspberry Pi OS the package would depend on Raspberry
Pi's own ffmpeg, whose versions Debian never reaches, and could not be installed on Debian.

The version comes from `git describe`: the tag `0.97.0` gives `0.97.0`; a build three commits later
`0.97.0+git3.gabc1234`. A tag must match `project(macha VERSION ...)` in `CMakeLists.txt`. The tests
are not run by the package build (`nocheck` by default): they run at the release gate on the build
machines, under sanitizers too.

The amd64 packages are built on GitHub's x86-64 runner by the `deb` workflow
(`.github/workflows/deb.yml`), started by hand with the version. It builds that release's tag, runs the
tests and lintian, and keeps the packages as the run's artifact.

### The upgrade test

`tools/upgrade-test.py` runs before a release is tagged. It starts three nodes in Docker containers from
the last released package, upgrades them one at a time to the new package while files change, and takes
them back again. It removes every store it made. The package it installs is the very file that is published:
it prints that file's SHA-256. Name the stack's packages that are not in the apt repository yet with `--new-libs`.

```bash
tools/upgrade-test.py --old 0.97.2 --old-libs "dannan-tools=0.12.4" \
    --new build-deb/macha_0.98.0_arm64.deb --cpu 3
```

Garbage collection is on, with a grace of a minute. After each stage every file is compared with its
SHA-256, and at the stages' ends each node reads all of them with its peers stopped and its cache emptied.
While it waits for the collector it writes and removes a small file at each look, because a sweep takes 64
objects and on a quiet cluster the next begins only at another event: a pass does not show that the collector
finishes by itself. Every start fails the test if the node cut its claims journal or changed its key custody
file. Each change of release, and each stage's end, names the Dannan and Dagda packages the running macha has loaded. The last stage goes back to the old release with a node missing. Each stage ends with every node's count
of warnings and errors, and each node's whole log is left in the current directory, pass or fail. It needs Docker,
`/dev/fuse` and the apt source the packages come from.

Both tests also count, by node and stage, the writes a mount dropped because their file's name was gone
(`fuse_writes_retired_unlinked`), and fail on any: neither removes a file before its contents are published.

Each stage also ends with the metadata conflicts every node lists. Before the first upgrade the test makes two on
purpose: two parts of the cluster write the same two files without seeing each other. Every node must go on listing
them unchanged, under both releases, and must list no other. One is settled on the new release and one on the old,
each to the version that was not being served, which must then read back whole.

### The refused-store test

`tools/refusal-test.py` takes the same arguments and runs beside the upgrade test. One node of three is stopped for its
upgrade and the new release refuses its store, in four ways: the layout marker is unknown, the claims journal ends in a
frame that cannot be read, the same again with the process killed while it starts, and the disk fails to read the second
half of the journal (the refusal must then name the file, the offset and the system's error; Dagda before 0.8.5 cuts the
journal instead and fails this case). After each the store is compared with a copy taken before, object by object, and
the old release is started on it while both peers, still on the old release, take writes. Then the first node is upgraded, the second is refused in the second way, and goes on under the old
release beside one peer on each. A refusal on the last node, with both peers on the new release, is not run: the part of
that case in which the third node is stopped leaves the returned node with a peer on the new release alone.
