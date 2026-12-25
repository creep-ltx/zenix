#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Mail (DESIGN D77, docs/d77-zenith-mail.md 7) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of
# fast RAM and FS-UAE's A2065 (slirp), Zenith installed as its package gives it (tools/zenith-install.sh) and
# zenith-mail, a pretend card of 1024 x 640; tools/zmail-servers.py runs tools/host/mail-fake.py's IMAP (TLS) and SMTP
# (STARTTLS) on two free ports of the PC with a test CA made at this run (its anchors the image's /etc/ssl/anchors,
# rsa.test in /etc/hosts as 10.0.2.2). On the serial console a user logs in (the keyring opens) and starts Zenith's
# session (ztgallery -s); zenith-mail -v shows the account form (filled in by keys: the servers with their ports,
# "Remember the password" ticked), the list, a message read and its attachment saved, a reply with a file attached
# and a new message sent, a message deleted; started again it takes the password from the keyring; then the terminal's
# mail sends with the same account and the keyring's password. tools/zmail-check.py checks the program's -v lines,
# the fake servers' log and the messages received, the files on the image. Screenshots: OUT/zm-*.png, copied to
# ZT_SHOTS as zmail-*.png when set. Made-up names and passwords only.
# usage: tools/zmail-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
# In tools/check.sh's STOCK list (the fake servers on the PC, the program's time limits in emulated seconds): run by
# itself with ZENIX_FAST=1 it keeps stock speed too, as check.sh runs it (as player-test and zpkg-emu-test do)
why=$(tools/check.sh --stock-reason zmail-test)
if [ "${ZENIX_FAST:-0}" != 0 ] && [ -n "$why" ]; then echo "zmail-test: at stock speed, not in warp mode: $why"; export ZENIX_FAST=0; fi
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zm-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zmail.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
python3 -c 'import cryptography' 2>/dev/null || { echo "FAIL Python's cryptography module is missing"; exit 1; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-mail.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# with the fake servers running: their ports into the scripts, the files onto the image, the run
T=$1 OUT=$2 B=$3
read -r IP SP < "$T/ports"
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/zmail-check.py script "$IP" "$SP" > "$D/s.txt" || exit 1
python3 tools/zmail-check.py serial > "$OUT/zm-script.txt" || exit 1
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test\n' > "$D/hosts"
head -c 64 /dev/urandom > "$D/seed"
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /root/zm/seed > /dev/random
echo setup-done
EOF2
{
    echo "mkdir /root/zm"; echo "mkdir /etc/network"; echo "mkdir /etc/ssl"
    for f in s.txt setup.sh seed; do echo "rm /root/zm/$f"; echo "write $D/$f /root/zm/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /etc/ssl/anchors"; echo "write $T/tls/test.anchors /etc/ssl/anchors"; echo "sif /etc/ssl/anchors mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-mail"; echo "write $B/zenith-mail.zx /bin/zenith-mail"; echo "sif /bin/zenith-mail mode 0100755"
    echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
    echo "rm /usr/share/zenith/apps/mail.app"; echo "write display/zmail/mail.app /usr/share/zenith/apps/mail.app"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zm.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=5400 timeout -k 20 5500 python3 tools/shot.py "$OUT/zm.fs-uae" "$OUT/zm-script.txt" "$OUT/zm" \
    >"$OUT/shot.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
python3 -I tools/zmail-servers.py "$T" -- "$OUT/inner.sh" "$T" "$OUT" "$B" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/zm-serial-all.txt; tr -d '\r' < "$OUT/zm.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in form main read compose deleted again narrow; do
    debugfs -R "dump /home/user/zm-$f.raw $OUT/zm-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zm-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zm-$f.raw" 1024 640 4 "$OUT/zm-$f.png" >/dev/null 2>&1
done
debugfs -R "dump /home/user/saved.pdf $OUT/saved.pdf" "$B/zenix.hdf" >/dev/null 2>&1
grep -a 'zenith-mail: \|k[0-9]*-42-x\|st-[0-9]*-x' "$LA" | grep -v '^send\|echo k' | sed 's/^/  /' | head -120
python3 tools/zmail-check.py check "$OUT" "$LA" "$T/smtp" "$T/mail.log"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zm-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zmail-$(basename "$f" .png | sed 's/^zm-//').png"; done
fi
exit $r
