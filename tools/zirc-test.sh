#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-irc (DESIGN D77, docs/d77-zenith-irc.md 8) in FS-UAE: an A1200 (68EC020) with 8 MB of fast RAM and FS-UAE's
# A2065 (slirp) to tools/host/irc-fake.py on the PC in a user, mount and network namespace (tools/irc-ns.py, as
# tools/irc-test.sh: TLS 1.2 on rsa.test:6697 with a test CA made at this run; SASL asked, with made-up names), Zenith
# installed as its package gives it (tools/zenith-install.sh) on a pretend card of 800 x 600 driven by ztgallery -s
# (tools/zirc-check.py script). On the serial console: user's password set, user logs in (the keyring opens), the
# network and the random pool set up through sudo, then ztgallery as user's session:
#  - zenith-irc's first start: the form (a custom server, a nick, SASL with a password, Remember ticked with Ctrl+K,
#    two channels); it connects over TLS, SASL is taken, the password is saved in the keyring, the channels joined;
#    a line received (bob's greeting with our nick: a highlight), a line and /me sent, /msg bob: his answer opens a
#    private window; Ctrl+P, Ctrl+N and Alt+4 switch; a new line draws only its own rows; Ctrl+Q
#  - the second start: the network from its file, the password from the keyring (no form): SASL taken again
#  - keyring list holds irc/zenix-tester/rsa.test; the networks file is 600 and holds no password
# Screenshots: OUT/zi-*.png (ZT_SHOTS=DIR copies them as zirc-*.png).
# usage: tools/zirc-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zirc-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zirc.XXXXXX")}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
for t in debugfs e2fsck resize2fs; do command -v $t >/dev/null || { echo "FAIL $t is not installed"; exit 1; }; done
python3 -c 'import cryptography' 2>/dev/null || { echo "FAIL Python's cryptography module is missing"; exit 1; }
unshare --map-root-user --map-auto -nm true 2>/dev/null || { echo "FAIL unshare --map-root-user --map-auto fails (newuidmap, /etc/subuid)"; exit 1; }
rm -f "$B/zenix.hdf"                    # (a fresh root: no settings or keyring from an earlier run)
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-irc.zx" "$B/tlspipe.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 200M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/zirc-check.py script > "$D/s.txt" || exit 1
python3 tools/zirc-check.py serial > "$OUT/zi-script.txt" || exit 1
head -c 64 /dev/urandom > "$D/seed"
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test\n' > "$D/hosts"
cat > "$D/setup.sh" <<'EOS'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /tests/seed > /dev/random
echo setup-done
EOS
{
    echo "mkdir /root/zi"; echo "mkdir /tests"; echo "mkdir /etc/network"; echo "mkdir /etc/ssl"
    for f in s.txt seed setup.sh; do echo "rm /tests/$f"; echo "write $D/$f /tests/$f"; done
    echo "sif /tests/seed mode 0100600"
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    # the package zenith-irc as zpkg would put it there
    echo "rm /bin/zenith-irc"; echo "write $B/zenith-irc.zx /bin/zenith-irc"; echo "sif /bin/zenith-irc mode 0100755"
    echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
    echo "rm /usr/share/zenith/apps/irc.app"; echo "write display/zirc/irc.app /usr/share/zenith/apps/irc.app"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed -e '/^\[fs-uae\]/a network_card = a2065' -e 's/^fast_memory *=.*/fast_memory = 8192/' fsuae/a1200-020-fast.fs-uae > "$OUT/zi.fs-uae"
grep -q '^fast_memory = 8192' "$OUT/zi.fs-uae" || sed -i '/^\[fs-uae\]/a fast_memory = 8192' "$OUT/zi.fs-uae"
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# inside the namespace: this run's CA's anchors onto the image, then the run
T=$1 OUT=$2 B=$3
debugfs -w -R "rm /etc/ssl/anchors" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -w -R "write $T/tls/test.anchors /etc/ssl/anchors" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -w -R "sif /etc/ssl/anchors mode 0100644" "$B/zenix.hdf" >/dev/null 2>&1
ZENIX_BUILD=$B tools/run-test.sh "$OUT/zi.fs-uae" 6000 "$OUT/zi-script.txt"
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/ns; rm -rf "$T"; mkdir -p "$T"
IRC_FAKE_SASL="zenix-tester test-pass-irc" unshare --map-root-user --map-auto -nm python3 -I tools/irc-ns.py "$T" -- \
    "$OUT/inner.sh" "$T" "$OUT" "$B" 2>&1 | tr -d '\r' | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/zi-serial-all.txt"
for f in form filled joined chat prev query again; do
    debugfs -R "dump /root/zi/zi-$f.raw $OUT/zi-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zi-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zi-$f.raw" 800 600 4 "$OUT/zi-$f.png" >/dev/null 2>&1
done
grep -a 'zenith-irc: \(first\|form\|remember\|connect\|registered\|keyring\|window\|drawn\|bar\|leaving\|shown\)' \
    "$OUT/zi-serial-all.txt" | sed 's/^/  /' | head -60
python3 tools/zirc-check.py check "$OUT/zi-serial-all.txt" "$T/irc.log"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zi-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zirc-$(basename "$f" | sed 's/^zi-//')"; done
fi
exit $r
