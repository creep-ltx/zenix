#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# File transfer (DESIGN D79, docs/d79-transfer.md 8) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of
# fast RAM and FS-UAE's A2065 (slirp), Zenith installed (tools/zenith-install.sh) and zenith-transfer, a pretend card of
# 1024 x 640. tools/transfer-servers.py runs on free ports of the PC (reached as 10.0.2.2; no namespace, no root): a
# private OpenSSH sshd as the user who runs the test (public key only, internal-sftp, its own host key) and
# tools/host/ftp-fake.py (FTP, and FTPS with a test CA made at this run: its anchors the image's /etc/ssl/anchors,
# rsa.test in /etc/hosts as 10.0.2.2). On the serial console a user logs in (the keyring opens); sftp -b (the unknown
# host key asked on the terminal, yes; mkdir, put, get, rename, a failing -rm that goes on), ftp -b (the password asked;
# the batch stops at a failing get: status 1), ftp -s -b (FTPS: AUTH TLS, PROT P); then Zenith's session (ztgallery
# -s) with zenith-transfer -v: FTP with the password typed and kept, a folder entered by a double click, Ctrl+D, a row
# dragged onto the server's table, rename and delete on the server, a local folder; started again: the password from
# the keyring; SFTP by the key: Esc cancels the first connect, the new host key asked in the bar (Return trusts it), a
# download. Then the terminal's ftp takes the password zenith-transfer saved. tools/transfer-check.py checks the -v
# lines, the files on the PC and on the image byte for byte, the keyring and the settings. Screenshots OUT/zt-*.png,
# copied to ZT_SHOTS as ztransfer-*.png when set. Made-up names and passwords only.
# usage: tools/transfer-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zt-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-transfer.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
python3 -c 'import cryptography' 2>/dev/null || { echo "FAIL Python's cryptography module is missing"; exit 1; }
for t in /usr/bin/sshd ssh-keygen debugfs e2fsck; do command -v $t >/dev/null || { echo "FAIL $t is not installed"; exit 1; }; done
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-transfer.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
head -c 300000 /dev/urandom > "$OUT/up.bin"
head -c 100000 /dev/urandom > "$OUT/g.bin"
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# with the servers running: their ports into the scripts, the files onto the image, the run
T=$1 OUT=$2 B=$3
read -r SP FP PU < "$T/ports"
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/transfer-check.py script "$SP" "$FP" "$PU" > "$D/s.txt" || exit 1
python3 tools/transfer-check.py serial "$SP" "$FP" "$PU" > "$OUT/zt-script.txt" || exit 1
python3 tools/transfer-check.py batches "$D" || exit 1
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test\n' > "$D/hosts"
printf '# a test run\nlocal /home/user/gui\n' > "$D/settings"
head -c 64 /dev/urandom > "$D/seed"
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /root/tt/seed > /dev/random
echo setup-done
EOF2
U=/home/user
{
    echo "mkdir /root/tt"; echo "mkdir /etc/network"; echo "mkdir /etc/ssl"
    for f in s.txt setup.sh seed; do echo "rm /root/tt/$f"; echo "write $D/$f /root/tt/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /etc/ssl/anchors"; echo "write $T/tls/test.anchors /etc/ssl/anchors"; echo "sif /etc/ssl/anchors mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-transfer"; echo "write $B/zenith-transfer.zx /bin/zenith-transfer"; echo "sif /bin/zenith-transfer mode 0100755"
    echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
    echo "rm /usr/share/zenith/apps/transfer.app"; echo "write display/ztransfer/transfer.app /usr/share/zenith/apps/transfer.app"
    # the user's files (uid 1000): the batches, the files to send, the ssh key, zenith-transfer's local folder
    for d in $U/tt $U/.ssh $U/gui $U/.config $U/.config/zenith-transfer; do
        echo "mkdir $d"; echo "sif $d uid 1000"; echo "sif $d gid 1000"
    done
    echo "sif $U/.ssh mode 040700"
    for f in s1 f1 f2 f3; do echo "write $D/$f.txt $U/tt/$f.txt"; echo "sif $U/tt/$f.txt uid 1000"; done
    echo "write $D/zt800.sh $U/tt/zt800.sh"; echo "sif $U/tt/zt800.sh uid 1000"
    echo "write $OUT/up.bin $U/up.bin"; echo "sif $U/up.bin uid 1000"
    echo "write $OUT/g.bin $U/gui/g.bin"; echo "sif $U/gui/g.bin uid 1000"
    echo "write $T/ssh/amiga_key $U/.ssh/id_ed25519"; echo "sif $U/.ssh/id_ed25519 uid 1000"; echo "sif $U/.ssh/id_ed25519 mode 0100600"
    echo "write $D/settings $U/.config/zenith-transfer/settings"; echo "sif $U/.config/zenith-transfer/settings uid 1000"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zt.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=5400 timeout -k 20 5500 python3 tools/shot.py "$OUT/zt.fs-uae" "$OUT/zt-script.txt" "$OUT/zt" \
    >"$OUT/shot.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
python3 -I tools/transfer-servers.py "$T" -- "$OUT/inner.sh" "$T" "$OUT" "$B" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/zt-serial-all.txt; tr -d '\r' < "$OUT/zt.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in ftp download dragged again hostkey sftp sftpget; do
    debugfs -R "dump /home/user/zt-$f.raw $OUT/zt-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zt-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zt-$f.raw" 1024 640 4 "$OUT/zt-$f.png" >/dev/null 2>&1
done
grep -a 'zenith-transfer: \|^st-\|^sftp\|^ftp' "$LA" | sed 's/^/  /' | head -150
python3 tools/transfer-check.py check "$OUT" "$LA" "$T"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zt-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/ztransfer-$(basename "$f" .png | sed 's/^zt-//').png"; done
fi
exit $r
