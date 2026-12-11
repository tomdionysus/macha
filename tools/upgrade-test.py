#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Upgrade a three-node cluster from a released package to a new one, and go back.

Each node is a Docker container on this machine, with its state on a volume of its own. The
old release comes from the apt repository this machine uses, the new one from --new. Every
store is made by the test and removed after it.

The test keeps the name and SHA-256 of every file it expects. A file that is missing, extra
or different on any node fails it. Files are read back on one node at a time, with the other
nodes stopped and the reader's cache emptied, so the bytes come from that node's own store.

    tools/upgrade-test.py --old 0.97.2 --old-libs "dannan-tools=0.12.4" \\
        --new build-deb/macha_0.98.0_arm64.deb --cpu 3

Run it under a one-core claim on a build machine, as a user who may use Docker and /dev/fuse.
"""

import argparse
import hashlib
import io
import json
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import time

NODES = ("n1", "n2", "n3")
MOUNT = "/data/mount"
GRACE_S = 60
CHAIN = "metadata author chain cannot be continued"
# Writes dropped because the file's name was gone. The test removes no file before its contents
# are published, so here it means that writes were lost.
RETIRED = "code=fuse_writes_retired_unlinked"

CONFIG = """\
state_path: /data/state
key_file: /data/cluster.key
custody:
  credential: macha-custody
  credentials_directory: /data/credentials
log_level: DEBUG
storage:
  data:
    backends:
      - path: /data/data
        limit: 4G
        reserve_free: 64M
    packing:
      threshold: 256K
      target_size: 4M
  metadata:
    path: /data/control
    limit: 512M
    packing:
      threshold: 256K
      target_size: 4M
cache:
  path: /data/cache
  max_blocks: 64
network:
  listen: 0.0.0.0
  advertise: {host}
  port: 7437
  failure_domain: {name}
  dead_after_ms: 10000
dht:
  replicas: 3
  metadata_write_copies: 2
  write_copies: 1
  extent_size: 1M
{bootstrap}
fuse:
  mount_path: /data/mount
  unmount_if_mounted: true
maintenance:
  collect_garbage: true
  garbage_grace_ms: {grace_ms}
  # How long the collector waits before it looks again.
  no_progress_backoff_ms: 5000
catalogue:
  scanner:
    enabled: false
  api:
    enabled: true
    listen: 127.0.0.1
    port: 7438
"""

CONFLICTS = "/api/v1/manage/metadata/conflicts"
# Files with a conflict made on purpose, that no other step touches.
APART = ("apart-new.bin", "apart-old.bin")


class Failed(Exception):
    """The cluster did not do what the test expects."""


def say(text):
    print(time.strftime("%H:%M:%SZ ", time.gmtime()) + text, flush=True)


def run(*args, data=None, check=True, timeout=600):
    done = subprocess.run(args, input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          timeout=timeout)
    if check and done.returncode != 0:
        raise Failed(f"{' '.join(args)[:200]}: exit {done.returncode}: "
                     f"{done.stderr.decode(errors='replace')[-2000:]}")
    return done


def wait_for(what, seconds, probe, every=2.0):
    """Polls `probe` until it returns None (it holds), or fails with its last complaint."""
    end = time.monotonic() + seconds
    while True:
        complaint = probe()
        if complaint is None:
            return
        if time.monotonic() > end:
            raise Failed(f"{what}: not within {seconds} s: {complaint}")
        time.sleep(every)


class Node:
    """One container and the macha it runs."""

    def __init__(self, name, prefix):
        self.name = name
        self.box = f"{prefix}-{name}"
        self.volume = f"{prefix}-{name}-data"
        self.custody = None  # the custody file's SHA-256, as made

    def sh(self, script, data=None, check=True, timeout=600):
        return run("docker", "exec", "-i", self.box, "nice", "-n", "19", "sh", "-c", script,
                   data=data, check=check, timeout=timeout)

    def text(self, script, **kwargs):
        return self.sh(script, **kwargs).stdout.decode(errors="replace")

    def version(self):
        return self.text("dpkg-query -W -f '${Version}' macha").strip()

    def running(self):
        return self.sh("pgrep -x macha", check=False).returncode == 0

    def libraries(self):
        """The Dannan and Dagda packages whose files the running macha has loaded."""
        return self.text(
            "pid=$(pgrep -x macha) || { echo 'macha is not running'; exit 0; }\n"
            "sed -n 's,^[^/]*\\(/.*lib\\(dannan\\|dagda\\).*\\),\\1,p' /proc/$pid/maps"
            " | sort -u | while read -r file; do\n"
            "  owner=$(dpkg -S \"$file\" 2>/dev/null | cut -d: -f1)\n"
            "  if [ -n \"$owner\" ]; then dpkg-query -W -f '${Package} ${Version}\\n' \"$owner\"\n"
            "  else echo \"$file, of no package\"; fi\n"
            "done | sort -u | paste -sd, -").strip() or "no shared Dannan or Dagda library"

    def launch(self, environment=""):
        self.sh("echo \"== start $(dpkg-query -W -f '${Version}' macha)\" >> /data/macha.log")
        run("docker", "exec", "-d", self.box, "nice", "-n", "19", "sh", "-c",
            f"{environment} exec /usr/bin/macha --config /data/config.yaml"
            " >> /data/macha.log 2>&1")

    def start(self):
        self.launch()
        wait_for(f"{self.name} serving", 180, self.not_serving)
        # Dagda logs this when it cuts the claims journal at a frame it cannot read. The claims
        # after that frame are lost, and the collector may then remove what they kept.
        cut = [line for line in self.log_since_start().splitlines()
               if "retention journal recovered" in line]
        if cut:
            raise Failed(f"{self.name} cut its claims journal at the start: {cut[0][-300:]}")
        if self.custody_digest() != self.custody:
            raise Failed(f"{self.name} changed its key custody file")

    def not_serving(self):
        if not self.running():
            return "macha is not running: " + self.log_tail(8)
        if self.sh(f"mountpoint -q {MOUNT}", check=False).returncode != 0:
            return "not mounted"
        if self.sh("curl -fsS -m 5 http://127.0.0.1:7438/api/v1/health", check=False).returncode:
            return "the API does not answer"
        return None

    def custody_digest(self):
        return self.text("sha256sum < /data/state/identity/custody")

    def stop(self):
        if not self.running():
            return
        self.sh("pkill -TERM -x macha", check=False)
        wait_for(f"{self.name} stopped", 90, lambda: "still running" if self.running() else None,
                 every=0.5)

    def log_tail(self, lines):
        return self.text(f"tail -n {lines} /data/macha.log")

    def log_since_start(self):
        return self.text("cat /data/macha.log").rsplit("== start ", 1)[-1]

    def install(self, deb):
        self.sh(f"dpkg -i /debs/{deb}")

    def stored_bytes(self):
        """What the DATA and CONTROL stores hold on disk."""
        return int(self.text("du -sb --total /data/data /data/control | tail -1 | cut -f1"))

    def digests(self):
        """Every file under the mount, by name, with its SHA-256, and what could not be read."""
        out = self.sh(f"cd {MOUNT} && find . -type f -print0 | sort -z | "
                      "xargs -0 -r sha256sum -z", check=False, timeout=900)
        found = {}
        for record in out.stdout.split(b"\0"):
            if record:
                digest, name = record.decode().split("  ./", 1)
                found[name] = digest
        errors = out.stderr.decode(errors="replace").strip()
        return found, errors or (f"exit {out.returncode}" if out.returncode else "")


class Files:
    """The files the cluster must hold, and the changes that make them so."""

    sizes = (0, 100, 5_000, 70_000, 300_000, 1_048_577, 3_500_000)

    def __init__(self):
        self.expected = {}
        self.made = 0

    def content(self, size):
        self.made += 1
        return hashlib.shake_256(f"macha upgrade test {self.made}".encode()).digest(size)

    def write(self, node, folder, count):
        pack = io.BytesIO()
        with tarfile.open(fileobj=pack, mode="w") as tar:
            for index in range(count):
                data = self.content(self.sizes[index % len(self.sizes)])
                name = f"{folder}/{index:03d}.bin"
                entry = tarfile.TarInfo(name)
                entry.size = len(data)
                tar.addfile(entry, io.BytesIO(data))
                self.expected[name] = hashlib.sha256(data).hexdigest()
        node.sh(f"tar -x -C {MOUNT} --no-same-owner --no-same-permissions", data=pack.getvalue())

    def overwrite(self, node, name, size):
        data = self.content(size)
        node.sh(f"cat > {MOUNT}/{name}", data=data)
        self.expected[name] = hashlib.sha256(data).hexdigest()

    def rename(self, node, name, target):
        node.sh(f"mkdir -p $(dirname {MOUNT}/{target}) && mv {MOUNT}/{name} {MOUNT}/{target}")
        self.expected[target] = self.expected.pop(name)

    def delete(self, node, names):
        node.sh("rm " + " ".join(f"{MOUNT}/{name}" for name in names))
        for name in names:
            del self.expected[name]

    def change(self, node, folder, count):
        """A round of every kind of change, through one node."""
        older = sorted(name for name in self.expected
                       if not name.startswith(folder + "/") and name not in APART)
        self.write(node, folder, count)
        if len(older) >= 12:
            self.overwrite(node, older[1], 2_200_000)
            self.overwrite(node, older[4], 900)
            self.rename(node, older[6], f"{folder}/moved/{older[6].replace('/', '-')}")
            self.delete(node, older[8:12])

    def complaint(self, node):
        found, errors = node.digests()
        # A file another node has just removed may go between the listing and the read.
        other = [line for line in errors.splitlines() if "No such file" not in line]
        if other:
            say(f"  {node.name} READ ERROR: {other[0][:200]} ({len(other)} in all)")
        if found == self.expected and not errors:
            return None
        missing = sorted(set(self.expected) - set(found))
        extra = sorted(set(found) - set(self.expected))
        wrong = sorted(n for n in found if n in self.expected and found[n] != self.expected[n])
        return (f"{node.name}: {len(missing)} missing {missing[:4]}, {len(extra)} extra "
                f"{extra[:4]}, {len(wrong)} different {wrong[:4]}, errors: {errors[:200] or 'none'}")


class UpgradeTest:
    def __init__(self, args, work):
        self.args = args
        self.work = work
        self.prefix = args.prefix
        self.image = f"{args.prefix}-image"
        self.nodes = [Node(name, args.prefix) for name in NODES]
        self.files = Files()
        self.new_deb = pathlib.Path(args.new).name
        self.old_deb = None
        self.stage_name = None
        self.counted = {}  # each node's log lines already counted
        self.retired = []  # the log lines that name lost writes, with their node
        self.password = None
        self.planted = {}  # the conflicts made on purpose, by path, as first listed
        self.earlier = {}  # and the SHA-256 of the write that is not served

    def stage(self, name):
        """Begins a stage, after checking and saying what the one before left."""
        self.end_stage()
        self.stage_name = name
        say(name)

    def end_stage(self):
        if self.stage_name is not None:
            self.check_conflicts()
            self.count_log()
            self.stage_name = None
            if self.retired:
                raise Failed(f"{len(self.retired)} times writes were dropped: {self.retired[0]}")

    def count_log(self):
        """Each node's warnings and errors since the stage began, the author chain's apart."""
        if self.stage_name is None:
            return
        for node in self.nodes:
            lines = node.sh("cat /data/macha.log", check=False).stdout.decode(
                errors="replace").splitlines()
            new = lines[self.counted.get(node, 0):]
            self.counted[node] = len(lines)
            chain = sum(CHAIN in line for line in new)
            retired = [f"{node.name}: {line[-200:]}" for line in new if RETIRED in line]
            self.retired += retired
            # A line is: date, time, level, message.
            levels = [line.split(" ", 3)[2:3] for line in new if CHAIN not in line]
            say(f"   log of stage {self.stage_name.split('.')[0]}, {node.name}:"
                f" {levels.count(['WARN'])} warnings, {levels.count(['ERROR'])} errors,"
                f" {chain} author chain, {len(retired)} dropped writes, {len(new)} lines")
            say(f"   libraries loaded on {node.name} at the stage's end: {node.libraries()}")

    def save_logs(self):
        """Every node's whole log, in the current directory, before its container goes."""
        for node in self.nodes:
            log = node.sh("cat /data/macha.log", check=False).stdout
            path = pathlib.Path(f"{self.prefix}-{node.name}.log")
            path.write_bytes(log)
            say(f"   {path}: {len(log)} bytes")

    # The API, and the metadata conflicts it lists.

    def read_password(self, founder):
        self.password = founder.text(
            "sed -n 's/^  password: //p' /data/state/initial-root-password").strip()

    def api(self, node, method, path, body=None, token=None):
        """The answer's JSON. Secrets go in on standard input, never on a command line."""
        lines = [f'url = "http://127.0.0.1:7438{path}"', f'request = "{method}"']
        if token:
            lines.append(f'header = "Authorization: Bearer {token}"')
        if body is not None:
            lines.append('header = "Content-Type: application/json"')
            lines.append("data = " + json.dumps(json.dumps(body)))
        out = node.sh("curl -sS -m 20 -K -", data="\n".join(lines).encode()).stdout
        try:
            return json.loads(out)
        except ValueError:
            return {}

    def session(self, node, username, password):
        answer = self.api(node, "POST", "/api/v1/session",
                          {"credentials": {"username": username, "password": password}})
        return answer.get("token")

    def conflicts(self, node):
        """The conflicts standing at this node, by path."""
        token = self.session(node, "root", self.password)
        answer = self.api(node, "GET", CONFLICTS, token=token)
        if "conflicts" not in answer:
            raise Failed(f"{node.name} does not list its conflicts: {str(answer)[:200]}")
        return {each["key"]: each for each in answer["conflicts"]}

    def check_conflicts(self):
        """Every node lists the conflicts made on purpose, unchanged, and no other."""
        def complaint(node):
            try:
                found = self.conflicts(node)
            except Failed as error:
                return str(error)
            wrong = sorted(key for key in set(found) | set(self.planted)
                           if any(found.get(key, {}).get(part) != self.planted.get(key, {}).get(part)
                                  for part in ("id", "installed", "base", "left", "right")))
            return " | ".join(f"{key}: {found.get(key)}, not {self.planted.get(key)}"
                              for key in wrong) or None
        for node in self.nodes:
            wait_for(f"the conflicts on {node.name}", 60, lambda n=node: complaint(n))
        say(f"   standing conflicts on every node: {len(self.planted)}, all made on purpose")

    def plant_conflicts(self):
        """Two sides of the cluster write the same files without having seen each other."""
        first, second, third = self.nodes
        first.stop()
        for name in APART:
            self.files.overwrite(second, name, 70_000)
            self.earlier[name] = self.files.expected[name]
        self.agree([second, third])
        second.stop()
        third.stop()
        first.start()
        for name in APART:
            self.files.overwrite(first, name, 300_000)
        self.agree([first])
        second.start()
        third.start()
        self.agree()  # the later write is served
        keys = {f"/{name}" for name in APART}

        def probe():
            self.planted = self.conflicts(first)
            return None if set(self.planted) == keys else f"conflicts on {sorted(self.planted)}"
        wait_for("the conflicts made on purpose", 120, probe)
        for key, each in self.planted.items():
            sizes = (each["left"]["size"], each["right"]["size"])
            if each["installed"] != "left" or sizes != (300_000, 70_000):
                raise Failed(f"the later write to {key} is not the one in place: {each}")
            say(f"   conflict made on {key}: the later write is served, the earlier one kept")

    def settle_conflict(self, node, name):
        """The alternative that is not served is chosen, and must be the earlier write, whole."""
        token = self.session(node, "root", self.password)
        each = self.planted.pop(f"/{name}")
        self.api(node, "POST", f"{CONFLICTS}/{each['id']}/resolve?choice=right", token=token)
        self.files.expected[name] = self.earlier[name]
        self.agree()
        self.check_conflicts()
        say(f"   /{name} settled on {node.name}, {node.version()}: the earlier write reads whole")

    # The machines.

    def build(self):
        shutil.copy(self.args.source, self.work / "stack.sources")
        (self.work / "debs").mkdir()
        shutil.copy(self.args.new, self.work / "debs")
        say(f"{self.new_deb} sha256 "
            + hashlib.sha256(pathlib.Path(self.args.new).read_bytes()).hexdigest())
        (self.work / "libs").mkdir()
        for lib in self.args.new_libs:
            shutil.copy(lib, self.work / "libs")
        local = "/libs/*.deb " if self.args.new_libs else ""
        # The new release's dependencies are installed beside the old ones beforehand, so that
        # changing the release is one dpkg call.
        depends = run("dpkg-deb", "-f", self.args.new, "Depends").stdout.decode()
        wanted = [part.split("|")[0].split("(")[0].strip() for part in depends.split(",")]
        (self.work / "Dockerfile").write_text(
            "FROM debian:trixie\n"
            "ENV DEBIAN_FRONTEND=noninteractive\n"
            "RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates\n"
            "COPY stack.sources /etc/apt/sources.list.d/stack.sources\n"
            "COPY libs /libs\n"
            "RUN apt-get update && apt-get install -y --no-install-recommends curl fuse3 procps"
            f" {local}macha={self.args.old} {self.args.old_libs} {' '.join(wanted)}\n"
            f"RUN mkdir /old && cd /old && apt-get download macha={self.args.old}\n")
        say("building the image")
        run("docker", "build", "--cpuset-cpus", self.args.cpu, "-q", "-t", self.image,
            str(self.work), timeout=3600)
        run("docker", "network", "create", self.prefix)
        for node in self.nodes:
            run("docker", "run", "-d", "--init", "--name", node.box, "--hostname", node.name,
                "--network", self.prefix, "--network-alias", node.name,
                "--cpuset-cpus", self.args.cpu, "--cpu-shares", "128",
                "--device", "/dev/fuse", "--cap-add", "SYS_ADMIN",
                "--security-opt", "apparmor=unconfined", "-v", f"{node.volume}:/data",
                "-v", f"{self.work / 'debs'}:/new:ro", self.image, "sleep", "infinity")
            node.sh("mkdir /debs && cp /old/*.deb /new/*.deb /debs/")
        self.old_deb = self.nodes[0].text("cd /old && ls").strip()
        key = os.urandom(32).hex().encode() + b"\n"
        for node in self.nodes:
            address = run("docker", "inspect", "-f",
                          "{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}",
                          node.box).stdout.decode().strip()
            node.address = address
        for node in self.nodes:
            bootstrap = "" if node is self.nodes[0] else (
                f"bootstrap:\n  - {self.nodes[0].address}:7437\n")
            config = CONFIG.format(host=node.address, name=node.name, bootstrap=bootstrap,
                                   grace_ms=GRACE_S * 1000)
            node.sh("cd /data && mkdir state data control cache mount &&"
                    " mkdir -m 700 credentials && umask 077 && cat > cluster.key", data=key)
            node.sh("cat > /data/config.yaml", data=config.encode())
            node.sh("umask 077 && dannan-custody init --state /data/state"
                    " --credential macha-custody > /data/credentials/macha-custody")
            node.custody = node.custody_digest()

    def remove(self):
        for node in self.nodes:
            run("docker", "rm", "-f", "-v", node.box, check=False)
            run("docker", "volume", "rm", node.volume, check=False)
        run("docker", "network", "rm", self.prefix, check=False)
        run("docker", "image", "rm", self.image, check=False)

    # The stages.

    def stages(self):
        first, second, third = self.nodes
        old, new = self.args.old, None
        self.stage(f"1. three nodes on {old}")
        first.start()
        second.start()
        third.start()
        for turn, node in enumerate(self.nodes):
            self.files.change(node, f"old-{turn}", 21)
            self.agree()
        self.collects(second, "old")
        self.read_alone()
        self.read_password(first)
        self.plant_conflicts()

        new = run("dpkg-deb", "-f", self.args.new, "Version").stdout.decode().strip()
        self.stage(f"2. one node at a time to {new}, with changes between")
        for turn, node in enumerate(self.nodes):
            self.change_release(node, self.new_deb, new)
            # One change through the new release and one through a node still on the old.
            self.files.change(node, f"up-{turn}", 14)
            # Both rounds change the same older files: one after the other, or it is a conflict.
            self.agree()
            self.files.change(self.nodes[(turn + 1) % 3], f"up-{turn}-peer", 14)
            self.agree()

        self.stage("3. the collector on the new release alone")
        self.collects(third, "new")
        self.settle_conflict(second, APART[0])
        self.read_alone()
        say(f"   custody made under {old}: " + self.custody(first))

        self.stage(f"4. one node back to {old}, two on {new}")
        self.go_back(third, first, old)
        self.files.change(third, "back-old", 14)
        self.agree()
        self.files.change(first, "back-new", 14)
        self.agree()
        self.collects(second, "back")

        self.stage(f"5. all three back to {old}")
        self.go_back(first, second, old)
        self.go_back(second, third, old)
        self.files.change(first, "back-all", 14)
        self.agree()
        self.collects(first, "back-all")
        self.settle_conflict(third, APART[1])
        self.read_alone()

        self.stage(f"6. debts to a node that is gone, then back to {old}")
        # A node away past the grace leaves the roster, and is owed nothing.
        self.set_grace(3600)
        for node in self.nodes:
            self.change_release(node, self.new_deb, new)
        self.agree()
        third.stop()
        self.files.change(first, "owed", 14)
        self.agree([first, second])
        # A start names the debts the store still holds.
        first.stop()
        first.start()
        say("   on the new release: " + self.debts(first))
        first.stop()
        record = "find /data/state -name '*owed*' -type f -exec sha256sum {} +"
        before = first.text(record)
        first.install(self.old_deb)
        first.start()
        self.agree([first, second])
        self.files.change(first, "owed-old", 14)
        self.agree([first, second])
        first.stop()
        kept = "unchanged" if first.text(record) == before else "CHANGED"
        say(f"   {old} opened the store and served it; the debt record is {kept}")
        first.install(self.new_deb)
        first.start()
        say("   on the new release again: " + self.debts(first))
        third.start()
        self.agree()
        self.set_grace(GRACE_S)
        for node in self.nodes:
            node.stop()
            node.start()
        self.collects(second, "owed-paid")
        self.read_alone()

    def collects(self, node, name):
        """The collector removes the bytes of deleted files from every node's own store."""
        folder = f"collect-{name}"
        self.settle()
        before = {n: n.stored_bytes() for n in self.nodes}
        names = [f"{folder}-{index}.bin" for index in range(12)]
        for each in names:
            self.files.overwrite(node, each, 3_500_000)
        written = 12 * 3_500_000
        self.agree()
        for each in self.nodes:
            wait_for(f"{each.name} holding its own copies", 300, lambda n=each: (
                None if n.stored_bytes() - before[n] > 0.95 * written else
                f"{n.stored_bytes() - before[n]} of {written} bytes"), 5)
        held = {n: n.stored_bytes() for n in self.nodes}
        self.files.delete(node, names)
        self.agree()

        # A sweep takes 64 objects, and on a quiet cluster macha begins the next one only at
        # some other event, so each look makes one: a small file written, published and removed.
        def complaint(each):
            node.sh(f"echo wake > {MOUNT}/wake && sync {MOUNT}/wake && rm {MOUNT}/wake")
            removed = held[each] - each.stored_bytes()
            return None if removed > 0.95 * written else f"{removed} of {written} bytes removed"
        for each in self.nodes:
            wait_for(f"{each.name} collecting", GRACE_S + 600, lambda n=each: complaint(n), 5)
        self.agree()
        say("  deleted files' bytes removed from every node's store, the collector woken by a small"
            " change at each look (this does not show that it finishes by itself)")

    def set_grace(self, seconds):
        """Read by each node at its next start."""
        for node in self.nodes:
            node.sh("sed -i 's/garbage_grace_ms: .*/garbage_grace_ms: "
                    f"{seconds * 1000}/' /data/config.yaml")

    def settle(self):
        """Waits until no node's store has changed size for half a minute."""
        sizes = []

        def probe():
            sizes.append(tuple(n.stored_bytes() for n in self.nodes))
            return None if len(sizes) > 6 and len(set(sizes[-7:])) == 1 else f"sizes {sizes[-1]}"
        wait_for("the stores settling", 900, probe, 5)

    def debts(self, node):
        lines = [line for line in node.log_since_start().splitlines() if "owed copies" in line]
        return " | ".join(line[-120:] for line in lines) or "no debt reported at the start"

    def custody(self, node):
        """Whether the new release's dannan-custody reads the custody the old one made."""
        node.sh("apt-get install -y --no-install-recommends dannan-tools", timeout=900)
        node.stop()  # a running macha holds the state directory
        shown = node.sh("CREDENTIALS_DIRECTORY=/data/credentials dannan-custody show"
                        " --state /data/state --credential macha-custody", check=False)
        node.start()
        version = node.text("dpkg-query -W -f '${Version}' dannan-tools")
        return f"dannan-tools {version} " + (
            "reads it" if shown.returncode == 0 else
            "does NOT read it: " + shown.stderr.decode(errors="replace")[-300:])

    # What every stage checks.

    def agree(self, nodes=None):
        """Every running node shows exactly the expected files."""
        for node in nodes or self.nodes:
            wait_for(f"the files on {node.name}", 300, lambda n=node: self.files.complaint(n), 5)
        say(f"  {len(self.files.expected)} files right on each running node")

    def read_alone(self):
        """Each node in turn serves every file with no peer running and nothing in its cache."""
        self.settle()
        for reader in self.nodes:
            for node in self.nodes:
                node.stop()
            reader.sh("rm -rf /data/cache && mkdir /data/cache")
            reader.start()
            complaint = self.files.complaint(reader)
            if complaint:
                raise Failed("read alone: " + complaint)
            say(f"  {len(self.files.expected)} files read back on {reader.name} alone")
        for node in self.nodes:
            if not node.running():
                node.start()

    def go_back(self, node, peer, version):
        """The old release again, with writes on a peer meanwhile and on the node once it serves."""
        self.change_release(node, self.old_deb, version,
                            lambda: self.files.change(peer, f"away-{node.name}", 14))
        # New files only, and no wait first: the node may not have its peers' changes yet.
        self.files.write(node, f"returned-{node.name}", 14)
        self.agree()

    def change_release(self, node, deb, version, while_stopped=lambda: None):
        node.stop()
        while_stopped()
        node.install(deb)
        if node.version() != version:
            raise Failed(f"{node.name} has {node.version()}, not {version}")
        node.start()
        say(f"  {node.name} runs {version} with {node.libraries()}")


def main(kind=UpgradeTest, description=__doc__):
    parser = argparse.ArgumentParser(description=description,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--old", required=True, help="the released version to start from")
    parser.add_argument("--old-libs", default="", help="further packages of that time, name=version")
    parser.add_argument("--new", required=True, help="the new release's macha package, a .deb")
    parser.add_argument("--new-libs", nargs="*", default=[],
                        help="packages the new release needs that the apt source lacks, .deb files")
    parser.add_argument("--cpu", required=True, help="the processors the containers may use")
    parser.add_argument("--source", default="/etc/apt/sources.list.d/tomcully.sources")
    parser.add_argument("--prefix", default="macha-upgrade")
    parser.add_argument("--keep", action="store_true", help="leave the containers and volumes")
    args = parser.parse_args()
    work = pathlib.Path(tempfile.mkdtemp(prefix="macha-upgrade-", dir=os.getcwd()))
    test = kind(args, work)
    failed = None

    def stopped(number, _frame):
        raise Failed(f"stopped by signal {number}")
    signal.signal(signal.SIGTERM, stopped)
    signal.signal(signal.SIGINT, stopped)
    try:
        test.build()
        test.stages()
        test.end_stage()
        say("PASSED")
    except Failed as error:
        failed = error
        say(f"FAILED: {error}")
    finally:
        try:
            test.count_log()
            test.save_logs()
        finally:
            if not args.keep:
                test.remove()
                shutil.rmtree(work)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
