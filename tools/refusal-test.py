#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Show what a start that refuses its store leaves behind, and that the old release can go on.

Three nodes run the old release. One is stopped for its upgrade, the new release refuses its
store, and the old release starts on it again while both peers, still on the old release, take
writes. Each refusal is brought about by one change to the stopped store, undone afterwards, so
what is judged is what the refused start did:

  early      the state's layout marker names a layout nobody knows
  journal    the claims journal ends in a frame that opens and cannot be read
  killed     the same, with the process killed while DATA is still being recovered
  unread     the disk fails every read of the claims journal from its middle on (Dagda 0.8.5 on)
  second     as journal, on the second node, once the first runs the new release

The store is read whole before and after by dagda-migrate, which opens every object and checks
it against its id. Not tested: a refusal on the last node, with both peers on the new release. It
takes upgrade-test.py's arguments, and --new must be the package that is released:

    tools/refusal-test.py --old 0.97.2 --old-libs "dannan-tools=0.12.4" \\
        --new build-deb/macha_0.98.0_arm64.deb --cpu 3
"""

import importlib.util
import pathlib
import sys
import time

_spec = importlib.util.spec_from_file_location(
    "upgrade_test", pathlib.Path(__file__).resolve().with_name("upgrade-test.py"))
upgrade = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(upgrade)
Failed, say, wait_for = upgrade.Failed, upgrade.say, upgrade.wait_for

MARKER = "/data/state/storage-layout"
JOURNAL = "/data/state/retention/claims.log"
RECOVERED = "node data storage ready"
KEPT = "/data/before"
TORN = 60  # bytes of a record left at the end of a pack
REFUSED = "server service initialization failed"
STORE = ("--state /data/state --node-state /data/state --cluster-key /data/cluster.key"
         " --credential macha-custody --credentials-dir /data/credentials"
         " --backend /data/data --control /data/control --cache /data/cache")

# Appends to the claims journal one frame sealed as the node seals its own, whose operation no
# release knows.
FRAME_CPP = """\
#include <array>
#include <cstdint>
#include <memory>

#include "dagda/domain/storage_key.h"
#include "dagda/ledger/retention.h"
#include "dagda/ledger/sealed_journal.h"
#include "dannan/identity/key_custody.h"
#include "dannan/status/log.h"

int main() {
  const auto custody = dannan::identity::KeyCustody::open(
      "/data/state", dannan::identity::KeySource::systemd_credential("macha-custody", "/data/credentials"));
  const auto key = std::make_shared<const dagda::domain::StorageKey>(dagda::domain::StorageKey::derive_node_local(custody));
  namespace format = dagda::ledger::retention_format;
  dagda::ledger::SealedJournal journal("/data/state/retention/claims.log", key, format::journal_aad, format::max_journal_frame,
                                       dannan::status::ScopedLogger(std::make_shared<dannan::status::ConsoleSink>(), "frame"));
  const std::array<std::uint8_t, 2> frame{0xEE, 1};
  // Replayed first, so that the frame goes after the last one; nothing is refused or cut here.
  journal.replay([](auto) {}, format::max_read_frame, "claims journal");
  journal.append(frame);
}
"""
FRAME_CMAKE = """\
cmake_minimum_required(VERSION 3.25)
project(frame CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(dagda CONFIG REQUIRED)
add_executable(frame frame.cpp)
target_link_libraries(frame PRIVATE dagda::dagda)
"""

# Loaded before the C library by one start: reads of the claims journal at or past UNREAD_FROM fail
# as a disk's do. The file itself is not touched.
UNREAD_CPP = """\
#include <cerrno>
#include <cstdlib>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
bool fails(int fd, size_t size, off64_t offset) {
  struct stat opened {}, journal {};
  return fstat(fd, &opened) == 0 && stat("/data/state/retention/claims.log", &journal) == 0 &&
         opened.st_dev == journal.st_dev && opened.st_ino == journal.st_ino &&
         offset + static_cast<off64_t>(size) > std::atoll(std::getenv("UNREAD_FROM"));
}
using Read = ssize_t (*)(int, void*, size_t, off64_t);
ssize_t read_or_fail(const char* name, int fd, void* into, size_t size, off64_t offset) {
  if (fails(fd, size, offset)) {
    errno = EIO;
    return -1;
  }
  return reinterpret_cast<Read>(dlsym(RTLD_NEXT, name))(fd, into, size, offset);
}
}  // namespace

extern "C" ssize_t pread(int fd, void* into, size_t size, off_t offset) {
  return read_or_fail("pread", fd, into, size, offset);
}
extern "C" ssize_t pread64(int fd, void* into, size_t size, off64_t offset) {
  return read_or_fail("pread64", fd, into, size, offset);
}
"""


class RefusalTest(upgrade.UpgradeTest):
    def stages(self):
        self.old = self.args.old
        self.new = upgrade.run("dpkg-deb", "-f", self.args.new, "Version").stdout.decode().strip()
        node, *peers = self.nodes
        self.stage(f"1. three nodes on {self.old}")
        for each in self.nodes:
            each.start()
        for turn, each in enumerate(self.nodes):
            self.files.change(each, f"old-{turn}", 21)
            self.agree()
        self.read_password(node)
        self.users = []
        self.tools(node)
        self.custody_made_by_new(node, peers[0])
        for turn, case in enumerate(("early", "journal", "killed", "unread"), 2):
            self.stage(f"{turn}. {node.name} is refused by {self.new}: {case}")
            self.refusal(node, peers, case)
        second, third = peers
        self.stage(f"6. {node.name} runs {self.new}, and {second.name} is refused by it: second")
        self.change_release(node, self.new_deb, self.new)
        self.files.change(node, "upgraded", 14)
        self.agree()
        self.tools(second)
        # With the third node stopped, the returned one works with the upgraded one alone.
        self.refusal(second, [node, third], "second")
        self.read_alone()

    def tools(self, node):
        """What reads the stopped store and makes the bad frame, beside the old release."""
        node.sh("apt-get install -y --no-install-recommends dagda-tools libdagda-dev cmake g++"
                " ninja-build", timeout=1800)
        node.sh("mkdir -p /frame/build && cat > /frame/frame.cpp", data=FRAME_CPP.encode())
        node.sh("cat > /frame/CMakeLists.txt", data=FRAME_CMAKE.encode())
        node.sh("cd /frame/build && cmake -G Ninja .. && ninja -j1", timeout=1800)
        node.sh("g++ -shared -fPIC -x c++ -o /frame/unread.so -", data=UNREAD_CPP.encode())

    def custody_made_by_new(self, node, peer):
        """The other way round from upgrade-test.py: the new tool makes it, the old one reads it."""
        show = ("CREDENTIALS_DIRECTORY=/data/credentials dannan-custody show --state /tmp/made"
                " --credential made")
        old = peer.text("dpkg-query -W -f '${Version}' dannan-tools").strip()
        node.sh("apt-get install -y --no-install-recommends dannan-tools", timeout=900)
        node.sh("umask 077 && mkdir /tmp/made && dannan-custody init --state /tmp/made"
                " --credential made > /tmp/made.credential")
        new = node.text("dpkg-query -W -f '${Version}' dannan-tools").strip()
        peer.sh("umask 077 && tar -x -C /tmp", data=node.sh("tar -c -C /tmp made made.credential"
                                                           ).stdout)
        peer.sh("cp -p /tmp/made.credential /data/credentials/made")
        shown = peer.sh(show, check=False)
        if new == old:
            raise Failed(f"both dannan-tools are {old}, so the custody question is not asked")
        if shown.returncode:
            raise Failed(f"dannan-tools {old} does not read custody made by {new}: "
                         + shown.stderr.decode(errors="replace")[-300:])
        say(f"  dannan-tools {old} reads custody made by {new}")

    # One refusal, from the stop to the old release serving again.

    def refusal(self, node, peers, case):
        node_id = node.text("cat /data/state/node-id")
        node.stop()
        if case != "early":
            self.tear_pack(node)
        journal = int(node.text(f"stat -c %s {JOURNAL}"))
        before = self.contents(node)
        # Kept until the next case, to compare with and to look into.
        node.sh(f"rm -rf {KEPT} && mkdir {KEPT} && cd /data && cp -a state data control {KEPT}/",
                timeout=1800)
        self.manifest(node, f"{case}-before")
        node.install(self.new_deb)

        if case == "early":
            node.sh(f"cp -p {MARKER} /frame/marker && echo dagda-state-layout-v99 > {MARKER}")
        elif case == "unread":
            planted = node.text(f"sha256sum < {JOURNAL}")
        else:
            node.sh("/frame/build/frame")
            if int(node.text(f"stat -c %s {JOURNAL}")) <= journal:
                raise Failed("the bad frame was not written")
            planted = node.text(f"sha256sum < {JOURNAL}")

        if case == "killed":
            self.kill_in_recovery(node)
        else:
            node.launch(f"UNREAD_FROM={journal // 2} LD_PRELOAD=/frame/unread.so"
                        if case == "unread" else "")
            wait_for("the refusal", 180, lambda: None if REFUSED in node.log_since_start()
                     else "the log has no refusal: " + node.log_tail(5))
            refused = self.say_refusal(node)
            if case == "unread":
                self.names_the_read(refused)
            if not node.running():
                raise Failed("the refused process ended by itself; the document says it does not")
            # An account made on the refused node, and seen on both peers before it is stopped.
            self.add_user(node, f"on-refused-{case}", peers)
        self.files.change(peers[0], f"meanwhile-{case}", 14)
        self.add_user(peers[1], f"on-peer-{case}", peers)
        if case in ("journal", "second", "unread"):
            wait_for("DATA's recovery", 300, lambda: None if RECOVERED in node.log_since_start()
                     else "not recovered yet")
            time.sleep(5)
        node.stop()

        # The change that brought the refusal about is undone; nothing else is.
        if case == "early":
            node.sh(f"cp -p /frame/marker {MARKER}")
        else:
            if node.text(f"sha256sum < {JOURNAL}") != planted:
                raise Failed("the refused start changed the claims journal")
            node.sh(f"truncate -s {journal} {JOURNAL}")
        self.manifest(node, f"{case}-after")
        self.same_store(node, case)
        after = self.contents(node)
        self.name_changes(before, after)
        self.cut_packs(node, case, before, after)

        node.install(self.old_deb)
        if node.version() != self.old:
            raise Failed(f"{node.name} has {node.version()}, not {self.old}")
        node.start()
        self.files.write(node, f"returned-{case}", 14)
        self.agree()
        if node.text("cat /data/state/node-id") != node_id:
            raise Failed(f"{node.name} came back under another id")
        for peer in peers:
            wait_for(f"{peer.name} seeing {node.name}", 120,
                     lambda p=peer: self.not_online(p, node_id.strip()))
        self.users_everywhere(self.nodes)
        # Metadata is written to two nodes: with one peer stopped the returned node is the other.
        peers[1].stop()
        self.files.change(peers[0], f"pair-{case}", 14)
        # Both rounds change the same older files: one after the other, or it is a conflict.
        self.agree([node, peers[0]])
        self.files.change(node, f"pair-returned-{case}", 14)
        self.agree([node, peers[0]])
        peers[1].start()
        self.agree()
        say(f"  {node.name} is on {self.old} again under its own id, and nothing is lost")

    def say_refusal(self, node):
        line = next(each for each in node.log_since_start().splitlines() if REFUSED in each)
        say("  refused: " + line[-260:])
        return line

    def names_the_read(self, refused):
        """The refusal says which file, from where on, and what the system said."""
        for told in (JOURNAL, "cannot be replayed past offset ", "Input/output error",
                     "nothing was changed"):
            if told not in refused:
                raise Failed(f"the refusal of a failed read does not say '{told}'")

    def kill_in_recovery(self, node):
        """Kills macha after it has begun on its store and before DATA is recovered."""
        for wait_ms in (900, 700, 500, 350, 250, 180, 120, 80):
            node.sh("echo '== start killed' >> /data/macha.log")
            # One shell does both, so that docker's own time is not part of the wait.
            node.sh("/usr/bin/macha --config /data/config.yaml >> /data/macha.log 2>&1 & "
                    f"sleep {wait_ms / 1000}; kill -9 $!; wait $! || true")
            log = node.log_since_start()
            node.sh(f"umount -l {upgrade.MOUNT}", check=False)
            if RECOVERED not in log:
                say(f"  killed {wait_ms} ms after its start, DATA not yet recovered; last line: "
                    + log.strip().splitlines()[-1][-160:])
                return
            self.tear_pack(node)  # that recovery cut the last one
        raise Failed("DATA was recovered before every kill: the case was not produced")

    def tear_pack(self, node):
        """Leaves part of a record at the end of DATA's newest pack, as a crash does."""
        name = node.text("ls /data/data/packs/*.pack | tail -1").strip()
        whole = int(node.text(f"stat -c %s {name}"))
        node.sh(f"head -c {TORN} {name} > /frame/part && cat /frame/part >> {name}")
        self.torn = (name.removeprefix("/data/"), whole)

    # The store, read whole.

    def manifest(self, node, name):
        node.sh(f"rm -f /frame/{name}* && dagda-migrate {STORE} --write-manifest /frame/{name}",
                timeout=1800)

    def same_store(self, node, case):
        shown = node.sh(f"dagda-migrate --compare-before /frame/{case}-before"
                        f" --compare-after /frame/{case}-after --expect-before 19"
                        " --expect-after 19", check=False)
        lines = shown.stdout.decode(errors="replace").splitlines()
        told = [line for line in lines if "SAME" not in line and "ZERO" not in line]
        for line in told:
            say("   store: " + line[:240])
        if not any(line.startswith("RESULT:") for line in lines):
            raise Failed("the two readings were not compared: "
                         + shown.stderr.decode(errors="replace")[-300:])
        # Objects, claims and removals must all be there as they were. Let through, and printed
        # above: what is new, the files beside the stores (the node's own state, which its next
        # start shows to be good), and the one cut of exactly the torn tail this test left.
        bad = [line for line in lines if line.startswith("DIFFERENT ")
               and not line.endswith("is new: it was not there before")
               and ": file " not in line
               and (case == "early" or not self.is_the_cut(line))]
        if bad:
            raise Failed(f"the refused start changed the store, {len(bad)} differences: "
                         + " | ".join(bad[:6]))

    def is_the_cut(self, line):
        _, whole = self.torn
        return (line.startswith("DIFFERENT objects backend:/data/data pack ")
                and line.endswith((f" is {whole + TORN} bytes before and {whole} after",
                                   f" offset {whole} is lost (torn tail of {TORN} bytes)")))

    def cut_packs(self, node, case, before, after):
        """No pack changed, but for the one cut of exactly the bytes that tear_pack() added."""
        packs = {name for name in set(before) | set(after) if name.endswith(".pack")}
        for name in sorted(name for name in packs if before.get(name) != after.get(name)):
            if case == "early" or name != self.torn[0] or name not in after:
                raise Failed(f"the refused start changed, made or removed {name}")
            whole = self.torn[1]
            was, now = (int(node.text(f"stat -c %s {root}/{name}")) for root in (KEPT, "/data"))
            same = node.sh(f"cmp -n {whole} {KEPT}/{name} /data/{name} &&"
                           f" tail -c {TORN} {KEPT}/{name} | cmp - /frame/part", check=False)
            if (was, now) != (whole + TORN, whole) or same.returncode:
                raise Failed(f"{name} went from {was} to {now} bytes, not by the torn tail alone")
            say(f"   {name}: the torn {TORN} bytes at {whole} cut, the rest the same")

    def contents(self, node):
        out = node.text("cd /data && find state data control -type f -print0 | sort -z |"
                        " xargs -0 -r sha256sum")
        return dict(reversed(line.split("  ", 1)) for line in out.splitlines())

    def name_changes(self, before, after):
        """Every file the refused start made, removed or changed, for the report."""
        for kind, names in (("new", set(after) - set(before)),
                            ("removed", set(before) - set(after)),
                            ("changed", {n for n in after if before.get(n, after[n]) != after[n]})):
            for name in sorted(names):
                say(f"   {kind}: {name}")

    # Accounts and the cluster's view of the node, through the API.

    def add_user(self, node, name, seen_by):
        token = self.session(node, "root", self.password)
        if not token:
            raise Failed(f"root cannot sign in on {node.name}")
        password = f"made for {name}"
        made = self.api(node, "POST", "/api/v1/users",
                        {"username": name, "password": password, "roles": ["media_viewer"]}, token)
        if made.get("username") != name:
            raise Failed(f"{node.name} made no account: {str(made)[:200]}")
        self.users.append((name, password))
        self.users_everywhere(seen_by)
        say(f"  account {name} made on {node.name}, and it signs in on "
            + " and ".join(each.name for each in seen_by))

    def users_everywhere(self, nodes):
        for node in nodes:
            for name, password in self.users:
                wait_for(f"{name} signing in on {node.name}", 60,
                         lambda n=node, u=name, p=password:
                         None if self.session(n, u, p) else "refused")

    def not_online(self, peer, node_id):
        token = self.session(peer, "root", self.password)
        nodes = self.api(peer, "GET", "/api/v1/status", token=token).get("nodes", [])
        states = [each.get("state") for each in nodes if each.get("id") == node_id]
        return None if states == ["online"] else f"states {states} among {len(nodes)} nodes"


if __name__ == "__main__":
    sys.exit(upgrade.main(RefusalTest, __doc__))
