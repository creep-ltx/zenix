#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The kit's shared library in the emulator (DESIGN D72, docs/d72-zenith-kit.md 2.8), headless: /lib/libzt.1 and a
# small program bound to it (display/test/zltest.c, /tests/zltest), then corrupt variants of it:
#   - the program runs, calls into the library and reads its data (zerrno, zstrerror);
#   - two at once share one copy of the library (free: the shared code grows by the library once, sharing saves it
#     for the second; ps: SHR for both); after the last the library is freed;
#   - a crash in the program's own code: the kernel names image+N and says the library is intact;
#   - a signal handler calling into the library (a5 from the kernel's frame);
#   - the library cannot be overwritten while in use (text file busy), a rename over it is used by the next start;
#   - refused, each with its reason in the kernel's log and nothing run: a program needing more exports than the
#     library has ("too old"), a library path that is not absolute, a missing library, a library that is a ZEX2
#     program, more imports than the file holds, an import at an odd place, a set-user-id program;
#   - the kernel's CPU count (struct uproc's cpu): a busy second counts to the program, a second asleep to idle;
#   - zdb: a breakpoint in the program's own code and one in the library's, each named from its map.
# Run on the A1200 (68020, no MMU) and, with ZLIB_MMU=1 (default too), on a 68030 with memory protection on.
#   tools/zlib-test.sh
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all "$BD/zltest.zx" "$BD/libzt.1" >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1 || { echo "build failed"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-zlib}; mkdir -p "$OUT"
SER=${ZENIX_SERIAL:-/tmp/zenix-zlib-serial}
pass=1
ok()   { echo "PASS $1"; }
bad()  { echo "FAIL $1"; pass=0; }
rx()   { if grep -aqE -- "$3" "$OUT/$1.log"; then ok "$2"; else bad "$2"; fi; }
fv() { awk -v m="==$2" '$0 == m { f = 1; next }
    f && match($0, /shared code: [0-9]+ KB, sharing saves [0-9]+ KB/) { split(substr($0, RSTART, RLENGTH), a, " "); print a[3], a[7]; exit }' "$OUT/$1.log"; }
S() { set -- $(fv "$1" "$2"); echo "${1:--1}"; }
V() { set -- $(fv "$1" "$2"); echo "${2:--1}"; }
cmp_() { if [ "$2" -ge 0 ] && [ "$4" -ge 0 ] && [ "$2" "$3" "$4" ]; then ok "$1 ($2 $3 $4)"; else bad "$1 ($2 $3 $4)"; fi; }

# zdb's symbols (D72): the program's and the library's maps, as nm -n gives them
P=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
"${P}nm" -n "$BD/zltest.uelf" > "$OUT/zltest.map" && "${P}nm" -n "$BD/libzt.puelf" > "$OUT/libzt.1.map" ||
    { echo "FAIL the maps"; exit 1; }
# the corrupt variants, made from the good one (tools/mkzexe.py's ZEXL layout: docs/d72-zenith-kit.md 2.3)
python3 - "$BD/zltest.zx" "$OUT" <<'PY'
import struct, sys
src, out = sys.argv[1], sys.argv[2]
d = open(src, "rb").read()
isz, msz, nrel, roff, stack, nimp = struct.unpack(">6I", d[8:32])
imp = roff + 4 * nrel
def put(name, b):
    open(f"{out}/zltest-{name}", "wb").write(bytes(b))
b = bytearray(d); place, v = struct.unpack(">II", b[imp:imp + 8]); b[imp + 4:imp + 8] = struct.pack(">I", 0xFFF << 16 | v & 0xFFFF); put("old", b)
b = bytearray(d); b[32:56] = b"lib/libzt.1".ljust(24, b"\0"); put("badpath", b)
b = bytearray(d); b[32:56] = b"/lib/nolib.1".ljust(24, b"\0"); put("nolib", b)
b = bytearray(d); b[32:56] = b"/bin/sh".ljust(24, b"\0"); put("notlib", b)
b = bytearray(d); b[28:32] = struct.pack(">I", nimp + 1000); put("manyimp", b)
b = bytearray(d); b[imp:imp + 4] = struct.pack(">I", place | 1); put("badplace", b)
put("suid", d)
PY
{
    echo "mkdir /tests"
    echo "rm /lib/libzt.1"; echo "write $BD/libzt.1 /lib/libzt.1"; echo "sif /lib/libzt.1 mode 0100755"
    echo "rm /tests/zltest"; echo "write $BD/zltest.zx /tests/zltest"; echo "sif /tests/zltest mode 0100755"
    echo "write $OUT/zltest.map /tests/zltest.map"; echo "write $OUT/libzt.1.map /lib/libzt.1.map"
    for f in old badpath nolib notlib manyimp badplace suid; do
        echo "rm /tests/zltest-$f"; echo "write $OUT/zltest-$f /tests/zltest-$f"
        if [ $f = suid ]; then echo "sif /tests/zltest-$f mode 0104755"; else echo "sif /tests/zltest-$f mode 0100755"; fi
    done
} | debugfs -w -f - "$BD/zenix.hdf" >/dev/null 2>&1
debugfs -R 'stat /tests/zltest-suid' "$BD/zenix.hdf" 2>/dev/null | grep -q '^Inode:' || { echo "FAIL the image (debugfs)"; exit 1; }
LK=$(( $(python3 -c 'import struct,sys; print(struct.unpack(">I", open(sys.argv[1],"rb").read()[8:12])[0])' "$BD/libzt.1") / 1024 ))

check() {   # check LOG CPU
    local L=$1
    rx $L "$2: the program runs and calls into the library" "zltest: open said -2, zerrno 2 \(no such file or directory\), strlen 3"
    rx $L "$2: ... and ends with 0" "^run=0"
    cmp_ "$2: one running: the library is shared code" "$(S $L one)" -ge "$(( $(S $L base) + LK ))"
    cmp_ "$2: two running: still one copy" "$(S $L two)" -eq "$(S $L one)"
    cmp_ "$2: ... sharing saves the library ($LK KB) for the second" "$(V $L two)" -ge "$(( $(V $L one) + LK ))"
    rx $L "$2: ps: SHR $LK KB for zltest" " $LK +zltest"
    cmp_ "$2: the last one ended: the library is freed" "$(S $L after)" -eq "$(S $L base)"
    rx $L "$2: a crash in its own code: the kernel names image+N" "\[kernel\] pid [0-9]+ \(zltest\) killed: vector 4 pc=0x[0-9a-f]+ addr=0x0 \(image\+[0-9a-f]+\)"
    rx $L "$2: ... and says the library is intact" "\(zltest\): its shared code is intact"
    rx $L "$2: ... exit 139" "^crash=139"
    rx $L "$2: a signal handler calls into the library" "zltest: signal 10 handled in the library's way"
    rx $L "$2: ... and returns" "^signal=0"
    rx $L "$2: the library in use cannot be overwritten (cp)" "^cp=1"
    rx $L "$2: ... nor appended to" "^app=1"
    rx $L "$2: a library renamed over it is used by the next start" "^==renamed"
    for f in old:"library /lib/libzt.1 too old \([0-9]+ exports, needs 4096\)" \
             badpath:"no library path" nolib:"library /lib/nolib.1: cannot be opened" \
             notlib:"library /bin/sh: not a library" manyimp:"bad imports" \
             badplace:"a relocation points outside the program" \
             suid:"set-user-id with a library"; do
        n=${f%%:*} why=${f#*:}
        rx $L "$2: refused: zltest-$n ($why)" "exec: /tests/zltest-$n refused: $why"
        rx $L "$2: ... and nothing ran" "^$n=12[67]"
    done
    rx $L "$2: the good one still runs after them" "^still=0"
    rx $L "$2: zdb: a breakpoint in the program's own code (main, from zltest.map)" "^breakpoint at 0x[0-9a-f]+ \(main\)$"
    rx $L "$2: ... and one in the library's code, named from /lib/libzt.1.map (started under zdb: a private copy)" \
        "^breakpoint at 0x[0-9a-f]+ \(snprintf\)$"
    c=$(grep -aoE 'zltest: cpu [0-9]+ idle while busy [0-9]+' "$OUT/$1.log" | head -1)
    me=$(echo "$c" | awk '{print $3}') ib=$(echo "$c" | awk '{print $NF}')
    ia=$(grep -aoE 'zltest: idle while asleep [0-9]+' "$OUT/$1.log" | head -1 | awk '{print $NF}')
    [ -n "$me" ] && [ "$me" -ge 80 ] && [ "$ib" -le 20 ] && [ -n "$ia" ] && [ "$ia" -ge 60 ]
    if [ $? = 0 ]; then ok "$2: CPU time: busy 1 s counts $me ticks to it (idle $ib), asleep 1 s counts $ia idle ticks"
    else bad "$2: CPU time: '$c' asleep '$ia'"; fi
}
ZENIX_BUILD=$BD ZENIX_SERIAL=$SER tools/run-test.sh fsuae/a1200-020-fast.fs-uae 300 tools/tests/zlib-test.txt 2>&1 |
    tr -d '\r' | sed 's/\x1b\[[0-9;:]*[mK]//g' > "$OUT/020.log"
check 020 "68020"
if [ "${ZLIB_MMU:-1}" = 1 ]; then
    rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1   # (the first run changed the library)
    { echo "rm /lib/libzt.1"; echo "write $BD/libzt.1 /lib/libzt.1"; echo "sif /lib/libzt.1 mode 0100755"
      echo "mkdir /tests"; echo "rm /tests/zltest"; echo "write $BD/zltest.zx /tests/zltest"; echo "sif /tests/zltest mode 0100755"
      echo "write $OUT/zltest.map /tests/zltest.map"; echo "write $OUT/libzt.1.map /lib/libzt.1.map"
      for f in old badpath nolib notlib manyimp badplace suid; do
          echo "rm /tests/zltest-$f"; echo "write $OUT/zltest-$f /tests/zltest-$f"
          if [ $f = suid ]; then echo "sif /tests/zltest-$f mode 0104755"; else echo "sif /tests/zltest-$f mode 0100755"; fi
      done; } | debugfs -w -f - "$BD/zenix.hdf" >/dev/null 2>&1
    ZENIX_BUILD=$BD ZENIX_SERIAL=$SER ZENIX_FSUAE_SET="uae_mmu_model=68030${ZENIX_FSUAE_SET:+;$ZENIX_FSUAE_SET}" \
        tools/run-test.sh fsuae/matrix/a1200-030.fs-uae 300 tools/tests/zlib-test.txt 2>&1 |
        tr -d '\r' | sed 's/\x1b\[[0-9;:]*[mK]//g' > "$OUT/030.log"
    rx 030 "68030: memory protection is on" "^mmu: memory protection on"
    check 030 "68030 (protection on)"
fi
[ $pass = 1 ] && echo "zlib-test: all passed" || { echo "zlib-test: FAILED (logs in $OUT)"; exit 1; }
