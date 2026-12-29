# Reference: live nodes, builds, standing rules

Current facts, not a plan; `ACTIVE.md` holds the work. Real names and addresses are in the untracked
`CLAUDE.local.md`. Last checked: nodes 2026-12-28, builds 2026-12-29.

## The live nodes

Never build on a live node.

- **live-a** (root@192.0.2.50, Pi 5, 8 GB, site-a, API 192.0.2.50:7438 behind haproxy for https, `bootstrap: []`).
  Undervoltage logged through its boots; power losses reset it (the known supply problem; never recommend another
  supply). Its import sources and hand-run scripts are in `/root/diska-import/`.
- **live-b** (Pi 5, 16 GB, site-b, API on its LAN address, inbound at :7437, bootstrap live-a, haproxy for https,
  its journal logging every request with timings). Undervoltage since 2026-11-27; it did not cause the 2026-11-28
  stutters. Reachable directly as `root@` its public name (2026-12-07).
- **live-c** (Pi 5, 4 GB, site-c): bootstrap live-a and live-b; memory sized for 4 GB (retained 512M, reserves 128M
  viewer, 48M loader, 48M control); `hosts_extents: true` (by hand, found-issue 22). State on the NVMe; DATA on a
  10 TB USB disk (JMicron 152d:0580 under UAS; on a repeat drop the remedy is `usb-storage.quirks=152d:0580:u`), ext4
  `diskB` at `/mnt/diskB`, `nofail`, the unit requiring the mount. Its own DNS updater (Manannan 0.4.0, one record)
  and haproxy with a Let's Encrypt certificate (certbot http-01 on 127.0.0.1:8888). Install kit in the untracked
  `build/cutover/`.
- **node-e** (Pi, site-e): haproxy for https; applies system updates itself, as every live node does (`COMPLETED.md`,
  2026-12-24).
- **All four:** Macha 0.97.3 from the maintainer's apt repository, with Dannan 0.12.4 and Dagda 0.5.0 (read 2026-12-28), running as
  `macha`, FUSE mounted (`allow_other` off); tarball-install backups in `/root/pre-0.97.x/`; live-b keeps its
  `dannan-root` custody drop-in; custody sealed by systemd-creds; DATA `/mnt/diskB/data`, cores to
  `/mnt/diskB/crash`. dht replicas 2, write_copies 1, metadata_write_copies 1, extent 4M; control store 8G;
  `collect_garbage: true`. Observations once a minute in `/var/lib/macha/observation/observations.jsonl`.
  Playback diagnosis: `build/stutter/repro.py` (untracked) checks every fragment's fMP4 timing against the playlist.
- **Deploying:** `apt install macha` from the published package, one node at a time, health before the next
  (`docs/packaging.md`).
- **Access:** anonymous sessions are off: `POST /api/v1/session` with `{"credentials": {"username", "password"}}`.
  The test account's credentials are on live-a only (never print them); a session minted there works on the other
  nodes' https endpoints.

## Builds

- **No preferred node (the maintainer, 2026-11-23):** whichever Pi has the cores now; rsync the tree there with
  `rsync -rlp --checksum --exclude '/build*' --exclude /.git --exclude CLAUDE.md --exclude CLAUDE.local.md` (no
  `-t`, no `--delete`); install a missing -dev package at 1 core, nice 19, with a board note. Wait only when none
  has the cores, with `claim-board wait`. Claim per step, only the cores used, release when it ends. No builds on
  the Mac (but the macOS package for 0.98.0).
- build-1 `root@192.0.2.169`, build-2 `.170`, build-3 `.202` (Pi 5, 16 GB, Debian 13 arm64). build-5 (`.227`) left the
  build cluster for good in 2026-12: its hardware is node-e. Never use `.227`. build-6 `.247` (Pi, 8 GB, Docker).
- build-2: prefixes in `/home/maintainer/deps/` (`prefix-dannan-0.13.0`, `prefix-dagda-0.5.1`, older), the stack
  tree `/home/maintainer/macha-stack` (`build-stack`, against 0.13.0). The 0.98.0 layers build against the Dannan 0.13.1
  and Dagda 0.6.1 prefix on build-6, `/home/maintainer/macha-rootpw/prefix`.
- **The deb:** from a tag, in a debian:trixie container, with `build/pi/macha_deb_container.sh` copied to
  `/home/maintainer/` and the tag pushed into `/home/maintainer/macha-deb` from the Mac (the Pis have no GitHub
  access); stack debs in `/home/maintainer/stackdebs`. Set up on build-2. Staged in
  the apt repository's `incoming/macha/<version>/`; signing and publishing are the maintainer's.
- Scripts in `build/pi/`: `macha_repin_build.sh` (`J`), `macha_package.sh`, `deps_repin.sh`, `macha_sanitize.sh`,
  `macha_coverage.sh`. Tests: `build/macha-tests --jobs N` (and `-runtime`, `-torrent`), or `--serial [--verbose]
  --filter NAME`; tee results into a log on the Pi. Format with the Pi's clang-format 19 (CI's); clang-tidy 19 with
  `-p build`.
- Node 24 (24.23.0, npm 11.21.3) on every build Pi in `/opt/node-24`, linked in `/usr/local/bin` (Debian's node 20
  stays at `/usr/bin/node`): for the JS/TS clients (macha-ts and the rest), under the usual claims.
- `python3-libtorrent` is installed on build-2 (2026-12-06) to read a torrent's metadata.

## Standing rules

- **Laws** ([Principles and laws](../docs/principles-and-laws.md)): 1. Thou Shalt Not Make Control Wait. 2. Thou
  Shalt Not Make The Viewer Wait. 3. Thou Shalt Not Make The Ingester/Loader Wait, Unless It Would Make The Viewer
  Wait. 4. Thou Shalt Not Shoot Thyself In The Foot.
- **Everything the API and the web serve is viewer work**, including the bytes still draining to a client.
- **Pace, never gate.** No subsystem waits for a higher class to go idle; a new signal feeds the existing pacer.
- **Local is always fast; the cluster converges behind.** Absent nodes never block.
- **No vacuous truths.** An empty set never satisfies "all" or "enough".
- **Three answers, HTTP numbers below as above**; refusals carry an HTTP status and a snake_case code; nothing
  matches English text.
- **Proportion.** Account for and control what matters to the user's experience.
- **Fix forward, each mechanism proved before a change.** A Dannan or Dagda cause goes to its session with the
  mechanism; a library's release is that library's and the maintainer's. A Macha defect is fixed in Macha first.
- **Sanitizers** for a minor release or to hunt a named bug; a patch's run on CI. **Testing**: once on a Pi.
- **Coverage about 100%**: every change brings tests reaching its lines; measured at a branch's pre-merge gate.
- **Report findings before fixing.** Questions go to the maintainer through the question dialog, recommendation first.
- **Every response has a snake_case code; the server sorts, pages and searches, and clients present (the maintainer, 2026-12-22); every API change is announced to
  Core and every client before it ships.**
- **One definition per concept**: a type Dannan or Dagda defines is aliased, never twinned. **Agreement is Dannan's.**
- **Builds** only on the Pis, claimed per step, nice 19. clang-tidy reports nothing.
- **Git**: features on their own branch, squashed onto `develop`; releases merged to `main` with an annotated tag;
  push to GitHub only (the forge is decommissioned, 2026-12-28); no tag, merge or PR unasked; stage named
  paths; no attribution trailers; no em dashes; versions in full x.y.z; placeholders only for hosts, addresses and
  people in tracked files; no copyrightable material.
- **Text tools**: code lookups through basemind or Read; scratch files and logs in `build/`, never `/tmp`.
- **The composition root is code**: concrete classes, constructor references, dependency order.
