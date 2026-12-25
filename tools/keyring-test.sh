#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The keyring (DESIGN D75, docs/d75-keyring.md 8) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of fast
# RAM, Zenith installed as its package gives it (tools/zenith-install.sh). On the serial console, as a person would:
#  - root sets user's password; user logs in (login: the keyring unlocked, a new one); `keyring` says open
#  - as user, sudo starts ztgallery (a pretend card, 800 x 600): Zenith's session with user's programs allowed;
#    zenith-connect adds a place and connects: sudo's question comes with the tick box, ticked (Ctrl+K), the password
#    typed: saved in the keyring once the mount succeeded (/bin/mount is a stand-in that succeeds: no NAS); a second
#    zenith-connect -c is answered from the keyring with no question;
#    zenith-settings' Passwords page lists the entry (service, user, host; no password) and removes it
#  - guest cannot read user's keyring (its own is locked; user's store is 0600 and not guest's)
#  - passwd changes user's password: the keyring follows; logout locks it (keyringd's state from root); a new login
#    opens it with the new password; root's change makes it stale, `keyring unlock` with the old one repairs it
#  - keyringd ends 30 s after the last keyring was locked; nothing secret in the kernel log; the store on the disk
#    holds no password in plain text
# Made-up passwords only (test-pass-N). Screenshots: OUT/kr-*.png, copied to ZT_SHOTS as keyring-*.png when set.
# usage: tools/keyring-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-kr-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-keyring.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-connect.zx" "$B/zenith-settings.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/keyring-check.py script > "$D/s.txt" || exit 1
# (D110) a version 1 store for the third password, built on the PC (tools/host/keyring-test.c write1)
cc -O2 -DZENIX_HOST -o "$D/kt" tools/host/keyring-test.c user/krstore.c crypto/monocypher/monocypher.c 2>"$OUT/kt.log" &&
    "$D/kt" write1 "$D/v1store" "$(python3 tools/keyring-check.py p3)" ||
    { echo "FAIL the version 1 store could not be made"; cat "$OUT/kt.log"; exit 1; }
# a stand-in mount that succeeds (there is no NAS): zenith-connect saves only after sudo's command succeeded
printf '#!/bin/sh\necho "mount (the test'"'"'s stand-in): $*"\nexit 0\n' > "$D/mount"
{
    echo "mkdir /root/zk"
    echo "write $D/s.txt /root/zk/s.txt"
    echo "write $D/v1store /root/zk/v1store"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/mount"; echo "write $D/mount /bin/mount"; echo "sif /bin/mount mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
python3 tools/keyring-check.py serial > "$OUT/kr-script.txt" || exit 1
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/kr.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/kr.fs-uae" "$OUT/kr-script.txt" "$OUT/kr" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/kr-serial-all.txt; tr -d '\r' < "$OUT/kr.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in ask tick list removed; do
    debugfs -R "dump /root/zk/kr-$f.raw $OUT/kr-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/kr-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/kr-$f.raw" 800 600 4 "$OUT/kr-$f.png" >/dev/null 2>&1
done
debugfs -R "dump /home/user/.local/share/keyring/store $OUT/store" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "stat /home/user/.local/share/keyring/store" "$B/zenix.hdf" 2>/dev/null | head -3 > "$OUT/store-stat.txt"
grep -a 'keyring\|zenith-connect: \(bar\|remember\|sudo\)\|zenith-settings: \(keyring\|Removed\)\|passwd: \|login: \|k[0-9]*-[0-9]*-x' "$LA" |
    grep -v '^send\|echo k' | sed 's/^/  /' | head -80
python3 tools/keyring-check.py check "$OUT" "$LA"
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/kr-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/keyring-$(basename "$f" | sed 's/^kr-//')"; done
fi
exit $r
