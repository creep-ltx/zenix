#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The file-transfer core's PC tests (DESIGN D79 8, docs/d79-transfer.md): net/fx/ built for the PC with the
# sanitizers; tools/host/fx-host.c's units (the listing, the names, LIST and MLSD lines, SFTP against an in-process
# fake server: short reads, replies out of order, damaged packets; FTP's replies), then the SFTP core against the PC's
# own OpenSSH sftp-server over two pipes (no sshd, no root) and the FTP core against tools/host/ftp-fake.py on a free
# port of 127.0.0.1. A missing sftp-server is a SKIPPED line, never a pass.
#   tools/host/fx-test.sh        (work files in FX_TEST_OUT, default build/fx-host)
#   tools/host/fx-test.sh fuzz [SECONDS]   only: FTP and SFTP sessions against a hostile server and the listing
#                                parsers under libFuzzer (tools/host/fx-fuzz.c; audit 2026-12-24 userland-06)
cd "$(dirname "$0")/../.." || exit 1
OUT=${FX_TEST_OUT:-build/fx-host}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
if [ "$1" = fuzz ]; then
    tools/host/fuzz-one.sh fx-fuzz "${2:-60}" "$OUT/fuzz" tools/host/fuzz-seeds/fx 4000 -DFX_HOST -Inet/fx \
        tools/host/fx-fuzz.c net/fx/list.c net/fx/sftp.c net/fx/ftp.c
    case $? in 0|77) exit 0 ;; *) exit 1 ;; esac
fi
HOSTCC=${HOSTCC:-cc}
fails=0
$HOSTCC -std=gnu99 -g -O1 -Wall -Wextra -DFX_HOST -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o "$OUT/fx-host" tools/host/fx-host.c net/fx/list.c net/fx/sftp.c net/fx/ftp.c 2>"$OUT/build.log" ||
    { cat "$OUT/build.log"; echo "FAIL fx-test: fx-host does not build"; exit 1; }
[ -s "$OUT/build.log" ] && { cat "$OUT/build.log"; echo "FAIL fx-test: warnings"; fails=1; }
"$OUT/fx-host" unit > "$OUT/unit.log" 2>&1 || fails=1
grep -a '^FAIL\|runtime error\|ERROR' "$OUT/unit.log"; echo "fx-test: units: $(tail -1 "$OUT/unit.log")"
SS=""
for c in /usr/lib/ssh/sftp-server /usr/libexec/openssh/sftp-server /usr/lib/openssh/sftp-server /usr/libexec/sftp-server; do
    [ -x "$c" ] && { SS=$c; break; }
done
if [ -n "$SS" ]; then
    rm -rf "$OUT/sftp"; mkdir -p "$OUT/sftp"
    "$OUT/fx-host" sftp "$SS" "$OUT/sftp" > "$OUT/sftp.log" 2>&1 || fails=1
    grep -a '^FAIL\|runtime error\|ERROR' "$OUT/sftp.log"; echo "fx-test: sftp-server: $(tail -1 "$OUT/sftp.log")"
else
    echo "SKIPPED fx-test: no OpenSSH sftp-server on this PC"
fi
rm -rf "$OUT/ftp" "$OUT/ftp.port" "$OUT/ftp.cmds"; mkdir -p "$OUT/ftp"
python3 -I tools/host/ftp-fake.py "$OUT/ftp" tester made-up-pw --portfile "$OUT/ftp.port" --log "$OUT/ftp.cmds" > "$OUT/ftp-fake.log" 2>&1 &
fp=$!
for _ in $(seq 50); do [ -s "$OUT/ftp.port" ] && break; sleep 0.1; done
"$OUT/fx-host" ftp "$(cat "$OUT/ftp.port")" tester made-up-pw "$OUT/ftp" > "$OUT/ftp.log" 2>&1 || fails=1
kill $fp 2>/dev/null; wait $fp 2>/dev/null
grep -a '^FAIL\|runtime error\|ERROR' "$OUT/ftp.log"; echo "fx-test: ftp-fake: $(tail -1 "$OUT/ftp.log")"
[ $fails = 0 ] && echo "fx-test: ok" || echo "fx-test: FAILED (logs in $OUT)"
exit $fails
