#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# live_sandbox_check.sh SOURCE_DIR RUNNER [open]
#
# Runs a probe as a live plugin in the real systemd units and checks what it can
# reach, then that it is gone once the connection closes. Needs root and
# systemd; leaves only the empty directories of /run/macha-live. With "open" the unit has no sandbox and does
# not end its processes: every check must then fail.
set -eu
source_dir=$1
runner=$2
mode=${3:-sandboxed}
units=/run/systemd/system
live=/usr/local/lib/macha-live-check
state=/var/lib/macha-live-check
name=probe-check

clean() {
    systemctl stop "macha-live-$name.socket" "macha-live-$name@*.service" 2>/dev/null || true
    # What an open unit left behind, known by its own argument.
    pkill -KILL -f '^sleep 98765$' 2>/dev/null || true
    rm -rf "$units/macha-live-$name.socket" "$units/macha-live-$name@.service" "$live" "$state"
    systemctl daemon-reload
}
trap clean EXIT
clean

mkdir -p "$live" "$state"
# Readable by anyone, so that only the sandbox can hide it.
echo secret >"$state/secret"
chmod 755 "$state"
chmod 644 "$state/secret"
install -m 755 "$runner" "$live/macha-live-runner"
cat >"$live/macha-live-$name" <<'PROBE'
#!/bin/sh
trap '' HUP TERM INT
echo "uid $(id -u)"
while read -r key value; do
    case $key in CapEff: | CapBnd: | NoNewPrivs:) echo "$key $value" ;; esac
done </proc/self/status
cat /var/lib/macha-live-check/secret 2>/dev/null || echo "state hidden"
[ -e /run/credentials ] && echo "credentials seen" || echo "credentials hidden"
[ -e /proc/1/status ] && echo "processes seen" || echo "processes hidden"
( : >/usr/macha-live-written ) 2>/dev/null && rm /usr/macha-live-written && echo "usr written" || echo "usr read-only"
[ -r /etc/resolv.conf ] && echo "resolver there"
[ -r /etc/ssl/certs/ca-certificates.crt ] && echo "certificates there"
echo "data limit $(ulimit -d)"
echo "root: $(ls -A / | tr '\n' ' ')"
echo "run: $(ls -A /run | tr '\n' ' ')"
# One out of the group and session, as a plugin that means to stay would be.
setsid sleep 98765 &
echo done
sleep 98765
PROBE
chmod 755 "$live/macha-live-$name"

for unit in .socket @.service; do
    sed -e "s|@MACHA_LIVE_PLUGIN@|$name|g" -e "s|@MACHA_LIVE_DIR@|$live|g" \
        -e "s|@MACHA_SERVICE_USER@|root|g" "$source_dir/systemd/macha-live$unit.in" \
        >"$units/macha-live-$name$unit"
done
if [ "$mode" = open ]; then
    sed -i -e '/^# A user of its own/,$d' -e 's/^KillMode=.*/KillMode=process/' \
        "$units/macha-live-$name@.service"
fi
systemctl daemon-reload
systemctl start "macha-live-$name.socket"

python3 -I - "/run/macha-live/$name.sock" <<'CLIENT'
import socket, subprocess, sys, time
s = socket.socket(socket.AF_UNIX); s.settimeout(20); s.connect(sys.argv[1])
said = b""
while not said.endswith(b"done\n"):
    more = s.recv(4096)
    if not more: break
    said += more
lines = said.decode().splitlines()
def left(): return subprocess.run(["pgrep", "-f", "^sleep 98765$"], capture_output=True).stdout.split()
running = len(left())
s.close()
end = time.monotonic() + 10
while left() and time.monotonic() < end: time.sleep(0.05)
bad = 0
def check(what, ok):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what)
check("runs as a user of its own", any(l.startswith("uid ") and int(l[4:]) >= 61184 for l in lines))
for want in ("CapEff: 0000000000000000", "CapBnd: 0000000000000000", "NoNewPrivs: 1", "state hidden",
             "credentials hidden", "processes hidden", "usr read-only", "data limit 262144"):
    check(want, want in lines)
check("nothing of it runs once the connection closes", running == 2 and not left())
print("needed by a network client:", [l for l in lines if l.endswith(" there")])
print(f"{bad} failed"); print("said:", lines)
sys.exit(1 if bad else 0)
CLIENT
