#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Kernel tests from the audit of 2026-12-24 (docs/d129-process-memory.md and the audit's findings K-*). Each part builds
# its test programs from tools/tests/kern/ (they are not part of the system), puts them on a copy of the disk and runs
# them in FS-UAE; every "NAME: PASS" line is counted and no "FAIL" may appear.
#   tools/kern-test.sh [PART...]      (default: every part)
#   split      D129 on the 68020 (no protection): a program in several blocks, the split record's refusals, 200 regions
#   split040   the same on the 68040 with memory protection on
#   stale040   K2-01: with memory protection on, a fresh region shows nothing an earlier program (root's) left
#   exit       K-01, DRV-04: no tick is lost while processes with hundreds of memory blocks end (68020)
#   heal       K-02: a program that writes just outside its memory block is named and ended, the damaged block
#              header rebuilt, the system goes on (68020: without protection)
#   hangup     CON-01: a console's hang-up: a program left on it is ended by SIGHUP, one that ignores it reads the
#              end, cannot write and cannot open the console again
#   altstack   K-03: a program runs on a stack it allocated itself (system calls, ticks, a signal handler there); a
#              main stack that overflows is still caught
#   storm      DRV-02: a device that holds the level-2 interrupt line (a test kernel, DIAG=-DDIAG_IRQSTORM, plays it)
#              no longer hangs the machine: programs go on, the kernel log says it and when it is over
#   guest4     ZINE-03: with memory protection on, a ZINE guest's ExecBase never stands at the machine's address 4
#              (a test kernel, the same as storm's, tells what is there); without, it does while the guest runs
#   oom        K-04, K-05, K-14: the limits (memory kept for root, a user's processes, the tables' last slots), and
#              a console's first use with memory full (the switch refused, no panic)
#   oom040     the same with memory protection on
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-kern-test.XXXXXX)}; mkdir -p "$OUT"
PFX=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null 2>&1 && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
export TOOLPREFIX=$PFX
CC=${PFX}gcc
LIBGCC=$("$CC" -mcpu=68060 -msoft-float -print-libgcc-file-name)
UC=(-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -O2 -Wall -Wextra -fno-strict-aliasing -fno-common
    -ffunction-sections -fdata-sections)
fail=0

prog() {    # prog NAME STACK [mkzexe options]: tools/tests/kern/NAME.c -> $OUT/NAME.zx, as the Makefile builds a program
    local n=$1 st=$2; shift 2
    "$CC" "${UC[@]}" -Iuser -c tools/tests/kern/$n.c -o "$OUT/$n.uo" &&
    "$CC" "${UC[@]}" -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
        "$BD/crt0.o" "$OUT/$n.uo" "$BD/libz.uo" "$LIBGCC" -o "$OUT/$n.uelf" 2>"$OUT/$n.ld.log" &&
    tools/mkzexe.py "$@" "$OUT/$n.uelf" "$OUT/$n.zx" "$st" >"$OUT/$n.mk.log" || { echo "FAIL: building $n"; exit 1; }
}

disk() {    # disk NAME: a fresh copy of the disk for this part in $OUT/NAME, files put on it by put
    D="$OUT/$1"; mkdir -p "$D"
    cp "$BD/zenix.adf" "$BD/zenix.hdf" "$D/" || exit 1
    : > "$D/put.cmd"
}
put() { printf 'rm %s\nwrite %s %s\nsif %s mode 0100755\n' "$2" "$1" "$2" "$2" >> "$D/put.cmd"; }
run() {     # run CONFIG SECONDS: the part's script $D/script.txt on its disk; the files it wrote come back by get
    debugfs -w -f "$D/put.cmd" "$D/zenix.hdf" >"$D/put.log" 2>&1
    ZENIX_BUILD="$D" ZENIX_SERIAL="${ZENIX_SERIAL:-/tmp/zenix-serial}" tools/run-test.sh "$1" "$2" "$D/script.txt" > "$D/run.log" 2>&1
    e2fsck -fn "$D/zenix.hdf" >"$D/fsck.log" 2>&1 || { echo "FAIL: e2fsck finds errors after the run ($D/fsck.log)"; fail=1; }
}
get() { debugfs -R "cat $1" "$D/zenix.hdf" 2>/dev/null; }
count() {   # count NAME FILE WANT: WANT lines with PASS, none with FAIL
    local p f
    p=$(grep -c ': PASS' "$2"); f=$(grep -c 'FAIL' "$2")
    if [ "$p" -eq "$3" ] && [ "$f" -eq 0 ]; then echo "PASS: $1: $p of $3 checks"; else
        echo "FAIL: $1: $p of $3 checks passed, $f failed (log: $D)"; fail=1; fi
}

split_part() {      # split_part NAME CONFIG
    prog splittest 131072 --split
    grep -q 'split at' "$OUT/splittest.mk.log" || { echo "FAIL: mkzexe wrote no split record for splittest"; fail=1; return; }
    # the same program without the record: the same image and the same relocations, in another order
    tools/mkzexe.py "$OUT/splittest.uelf" "$OUT/splittest-one.zx" 131072 >/dev/null
    python3 - "$OUT" <<'PY' || { echo "FAIL: $1: the split record on the PC"; fail=1; }
import struct, sys
o = sys.argv[1]
a, b = open(o + "/splittest.zx", "rb").read(), open(o + "/splittest-one.zx", "rb").read()
img, mem, n, ro = struct.unpack(">4I", a[8:24])
assert a[:ro] == b[:ro], "the image differs"
ra, rb = struct.unpack(">%dI" % n, a[ro:ro + 4 * n]), struct.unpack(">%dI" % n, b[ro:ro + 4 * n])
assert sorted(ra) == list(rb), "the relocations differ"
magic, ts, nc, z = struct.unpack(">4sIII", a[ro + 4 * n:])
assert magic == b"ZSPL" and z == 0 and ts % 2 == 0 and 32 <= ts <= img and nc <= n and len(b) == ro + 4 * n
assert list(ra[:nc]) == sorted(ra[:nc]) and list(ra[nc:]) == sorted(ra[nc:])
for i, r in enumerate(ra):                  # each word's value lies where its list says (this program has no "one below")
    v = struct.unpack(">I", a[r:r + 4])[0]
    assert (v < ts) == (i < nc) or v == ts - 4 or v >= ts - 4, (hex(r), hex(v))
def bad(name, text_size=ts, nrel=nc, zero=0, magic=b"ZSPL"):
    open(o + "/" + name, "wb").write(a[:ro + 4 * n] + struct.pack(">4sIII", magic, text_size, nrel, zero))
bad("bad-odd", text_size=ts + 1)
bad("bad-small", text_size=16)
bad("bad-big", text_size=img + 2)
bad("bad-nrel", nrel=n + 1)
bad("bad-zero", zero=1)
bad("nomagic", magic=b"ZSPX")             # not a record: loaded in one block
open(o + "/cut", "wb").write(a[:-8])       # half a record: none
PY
    disk "$1"
    put "$OUT/splittest.zx" /tests/splittest
    for f in bad-odd bad-small bad-big bad-nrel bad-zero nomagic cut; do put "$OUT/$f" /tests/$f; done
    put "$OUT/splittest-one.zx" /tests/splitone
    cat > "$D/script.txt" <<'EOS'
wait zenix:/# 120
sleep 1
send /tests/splittest > /tmp/split.out 2>&1; echo status=$? >> /tmp/split.out\r
wait zenix:\S*[#$] 240
send for f in bad-odd bad-small bad-big bad-nrel bad-zero; do /tests/$f _self >/dev/null 2>&1; echo "$f status=$?"; done > /tmp/bad.out 2>&1\r
wait zenix:\S*[#$] 60
send for f in nomagic cut splitone; do /tests/$f _self; echo "$f status=$?"; done > /tmp/one.out 2>&1\r
wait zenix:\S*[#$] 90
send dmesg > /tmp/dmesg.out; free >> /tmp/dmesg.out; sync; echo finished-split\r
wait (?m)^finished-split$ 60
stop
EOS
    run "$2" 600
    get /tmp/split.out > "$D/split.out"; get /tmp/bad.out > "$D/bad.out"; get /tmp/one.out > "$D/one.out"; get /tmp/dmesg.out > "$D/dmesg.out"
    cat "$D/split.out"
    grep -q '^status=0' "$D/split.out" || { echo "FAIL: $1: splittest's status"; fail=1; }
    # the parent's 5 own checks, regions, the limit, no room, three pieces, afterwards = 10, and each child's 5
    count "$1 (a program in several blocks)" "$D/split.out" $((10 + 5 + 5))
    n=$(grep -c 'status=126\|status=127\|status=8' "$D/bad.out"); k=$(grep -c 'refused: bad split record' "$D/dmesg.out")
    if [ "$(grep -c 'status=' "$D/bad.out")" -eq 5 ] && ! grep -q 'status=0' "$D/bad.out" && [ "$k" -eq 5 ]; then
        echo "PASS: $1: 5 damaged split records refused, each said in the kernel log"; else
        echo "FAIL: $1: damaged split records: $(tr '\n' ' ' < "$D/bad.out"), $k log lines"; fail=1; fi
    if [ "$(grep -c 'status=0' "$D/one.out")" -eq 3 ] && [ "$(grep -c ': PASS' "$D/one.out")" -eq 15 ] && ! grep -q FAIL "$D/one.out"; then
        echo "PASS: $1: a file without a record (wrong magic, cut, built without --split) runs in one block"; else
        echo "FAIL: $1: the files without a record ($D/one.out)"; fail=1; fi
    grep -q 'panic\|corrupt' "$D/dmesg.out" "$D/run.log" && { echo "FAIL: $1: a panic or a damaged heap in the log"; fail=1; }
}

# simple_part NAME CONFIG SECONDS WANT COMMAND: one command of test programs already put on the disk; its output's
# PASS lines counted
simple_part() {
    local name=$1 conf=$2 secs=$3 want=$4; shift 4
    cat > "$D/script.txt" <<EOS
wait zenix:/# 120
sleep 1
send $* > /tmp/$name.out 2>&1; echo status=\$? >> /tmp/$name.out; dmesg > /tmp/dmesg.out; sync; echo finished-part\r
wait (?m)^finished-part\$ $secs
stop
EOS
    run "$conf" $((secs + 150))
    get /tmp/$name.out > "$D/$name.out"; get /tmp/dmesg.out > "$D/dmesg.out"
    cat "$D/$name.out"
    count "$name" "$D/$name.out" "$want"
    grep -q 'panic\|heap corrupt' "$D/dmesg.out" "$D/run.log" && { echo "FAIL: $name: a panic or a damaged heap in the log"; fail=1; }
}

oom_part() {        # oom_part NAME CONFIG
    prog limtest 16384 --split
    disk "$1"
    put "$OUT/limtest.zx" /tests/limtest
    cat > "$D/script.txt" <<'EOS'
wait zenix:/# 120
sleep 1
send /tests/limtest 2>&1 | tee /tmp/lim.out; echo status=$? >> /tmp/lim.out\r
wait memory is full: switch consoles now 400
send \x1d8
sleep 1
send \x1d1
send echo lim-over-$((40+2))\r
wait (?m)^lim-over-42$ 240
send dmesg > /tmp/dmesg.out; free >> /tmp/dmesg.out; sync; echo finished-oom\r
wait (?m)^finished-oom$ 60
stop
EOS
    run "$2" 760
    get /tmp/lim.out > "$D/lim.out"; get /tmp/dmesg.out > "$D/dmesg.out"
    cat "$D/lim.out"
    count "$1 (limits, full memory)" "$D/lim.out" 12
    grep -q 'holder has [0-9]* files, then -23' "$D/lim.out" || { echo "FAIL: $1: no holder met the open-file table's limit"; fail=1; }
    # (with protection on the crumbs between a program's pages may hold a console: no refusal to look for)
    [ "$1" = oom040 ] || { grep -q 'console 9: no memory' "$D/dmesg.out" && grep -q 'console 8: no memory' "$D/dmesg.out"; } ||
        { echo "FAIL: $1: the refused consoles are not in the kernel log"; fail=1; }
    grep -q '^limit: uid 1000' "$D/dmesg.out" || { echo "FAIL: $1: the limit reached is not in the kernel log"; fail=1; }
    grep -q 'panic\|heap corrupt' "$D/dmesg.out" "$D/run.log" && { echo "FAIL: $1: a panic in the log"; fail=1; }
}

diag_disk() {       # diag_disk NAME: as disk, with a test kernel of its own (a variant: its own build directory)
    local B="$OUT/b-diag"
    [ -f "$OUT/diag.adf" ] || {
        make -s -j3 BUILD="$B" DIAG=-DDIAG_IRQSTORM all >"$OUT/diag-build.log" 2>&1 || { echo "FAIL: $1: the DIAG_IRQSTORM build ($OUT/diag-build.log)"; fail=1; return 1; }
        mv "$B/zenix.adf" "$OUT/diag.adf"; mv "$B/zenix.hdf" "$OUT/diag.hdf"; rm -rf "$B"; }
    D="$OUT/$1"; mkdir -p "$D"
    cp "$OUT/diag.adf" "$D/zenix.adf"; cp "$OUT/diag.hdf" "$D/zenix.hdf"
    : > "$D/put.cmd"
}
guest4_part() {
    prog guest4 16384 --split
    diag_disk guest4 || return
    put "$OUT/guest4.zx" /tests/guest4
    simple_part guest4 fsuae/matrix/a1200-040.fs-uae 120 5 "/tests/guest4 prot"
    diag_disk guest4-020 || return
    put "$OUT/guest4.zx" /tests/guest4
    simple_part guest4-020 fsuae/a1200-020-fast.fs-uae 120 4 "/tests/guest4"
}
storm_part() {
    prog stormtest 16384 --split
    diag_disk storm || return
    put "$OUT/stormtest.zx" /tests/stormtest
    simple_part storm fsuae/a1200-020-fast.fs-uae 120 1 /tests/stormtest
    grep -q 'irq: level 2 is held by a device' "$D/dmesg.out" && grep -q 'irq: level 2 is quiet again' "$D/dmesg.out" ||
        { echo "FAIL: storm: the kernel log does not say the storm and its end"; fail=1; }
}

[ $# = 0 ] && set -- split split040 stale040 exit heal altstack hangup storm guest4 oom oom040
for part in "$@"; do
    case "$part" in
    split)    split_part split fsuae/a1200-020-fast.fs-uae ;;
    split040) split_part split040 fsuae/matrix/a1200-040.fs-uae ;;
    stale040) prog stale 16384 --split; disk stale040; put "$OUT/stale.zx" /tests/stale
              simple_part stale040 fsuae/matrix/a1200-040.fs-uae 120 1 "/tests/stale fill >/dev/null; /bin/sudo -u user /tests/stale look"
              grep -q 'mmu: memory protection on' "$D/dmesg.out" || { echo "FAIL: stale040: memory protection is not on"; fail=1; } ;;
    exit)     prog exittest 16384 --split; disk exit; put "$OUT/exittest.zx" /tests/exittest
              simple_part exit fsuae/a1200-020-fast.fs-uae 240 1 /tests/exittest ;;
    heal)     prog healtest 16384 --split; disk heal; put "$OUT/healtest.zx" /tests/healtest
              simple_part heal fsuae/a1200-020-fast.fs-uae 120 5 /tests/healtest
              [ "$(grep -c 'its memory: killed' "$D/dmesg.out")" -ge 3 ] && [ "$(grep -c 'is rebuilt' "$D/dmesg.out")" -eq 3 ] ||
                  { echo "FAIL: heal: the kernel log does not name the three programs and the three rebuilt headers"; fail=1; } ;;
    hangup)   prog hangtest 16384 --split; disk hangup; put "$OUT/hangtest.zx" /tests/hangtest
              simple_part hangup fsuae/a1200-020-fast.fs-uae 90 4 /tests/hangtest ;;
    altstack) prog altstack 16384 --split; disk altstack; put "$OUT/altstack.zx" /tests/altstack
              simple_part altstack fsuae/a1200-020-fast.fs-uae 90 3 /tests/altstack ;;
    storm)    storm_part ;;
    guest4)   guest4_part ;;
    oom)      oom_part oom fsuae/a1200-020-fast.fs-uae ;;
    oom040)   oom_part oom040 fsuae/matrix/a1200-040.fs-uae ;;
    *) echo "kern-test: no part $part"; exit 2 ;;
    esac
done
[ $fail = 0 ] && echo "PASS: kern-test $*" || { echo "FAIL: kern-test (logs: $OUT)"; exit 1; }
