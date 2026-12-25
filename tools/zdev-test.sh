#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The Zenith developer environment (DESIGN D74, docs/d74-zenith-dev.md) on Zenix in FS-UAE, the cage rig as
# zedit-test's (an A1200, 68020, 8 + 16 MB fast RAM, a pretend card of 800 x 600 at 32 bits), the package zenith-dev
# written into the image as it installs:
#  - on Zenix's console: zenith-new makes the template and make builds it with tcc -zenith; each example (hello, list,
#    canvas, form) built by its Makefile, and again without -g: the object and the program the PC's cross compiler and
#    zld make from the same file, byte for byte; a C program built with tcc -g (its PROG.dbg); libz's memcpy and
#    memmove checked at every alignment and timed against the copy before D74 (an emulator's figures)
#  - in a Zenith session: the template and the four examples open their windows (screenshots); hello's default
#    button pressed (Return); zenith-lua runs a test script (a window, a repeating timer, the default button, quit,
#    floats) and the four Lua examples (screenshots); zenith-debug on the -g program: stopped at main's first line,
#    next, next, a breakpoint (F9), step into the called function, finish, continue to the breakpoint twice (a
#    variable's value read), continue to the end (the program's output and status)
# usage: tools/zdev-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZT_SHOTS a folder for the PNGs)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zd-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zdev.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
P=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-lua.zx" "$B/zenith-debug.zx" "$B/zenith-dev.staged" "$B/tcc/m68k-tcc" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
cp tools/tests/zdev/dbgprog.c tools/tests/zdev/t.lua "$D/"
# the PC's side: the examples by the cross compiler and zld (a root laid out as Zenix's: devel's and zenith-dev's)
R=$OUT/root; rm -rf "$R"; mkdir -p "$R"
cp -r "$B/devel/usr" "$R/"; cp -r "$B/zenith-dev/usr" "$R/"
cc -std=gnu99 -O2 -o "$OUT/zld-pc" user/zld.c || { echo "FAIL the PC build of zld"; exit 1; }
mkdir -p "$OUT/pc"
for e in hello list canvas form; do
    mkdir -p "$OUT/pc/$e"; cp "display/dev/examples/$e/main.c" "$OUT/pc/$e/"
    ( cd "$OUT/pc/$e" && TCC_ZLD="$OUT/zld-pc" "$B/tcc/m68k-tcc" -B"$R/usr/lib/tcc" -zenith -c main.c -o nog.o &&
      TCC_ZLD="$OUT/zld-pc" "$B/tcc/m68k-tcc" -B"$R/usr/lib/tcc" -zenith -o nog main.c ) >>"$OUT/pc.log" 2>&1 ||
        echo "FAIL the PC's build of $e: $(tail -2 "$OUT/pc.log")"
done
# libz's copy, gcc-built as a Zenith program (the library's memcpy) with the old copy beside it
"${P}gcc" -m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -ffixed-a5 -Os -Iuser -c tools/tests/zdev/membench.c \
    -o "$OUT/membench.o" && "$OUT/zld-pc" -o "$D/membench" "$B/crt0-zl.o" "$OUT/membench.o" "$B/zl/libzt.imp.ld" \
    "$("${P}gcc" -mcpu=68060 -msoft-float -print-libgcc-file-name)" || { echo "FAIL membench's build"; exit 1; }
K() { printf 'key %s %s\nsleep %s\n' "$1" "${3:-}" "${2:-150}"; }
{
    printf 'session\nsleep 1500\n'
    printf 'run /root/zd/myapp/myapp\nsleep 5000\nmoveto 790 590\nsleep 300\ndump /root/zd/myapp.raw\n'
    printf 'run /bin/pkill -x myapp\nsleep 1000\n'
    for e in hello list canvas form; do
        printf 'run /root/zd/ex/%s/%s\nsleep 5000\n' "$e" "$e"
        [ $e = hello ] && K 0x44 800            # Return: the default button pressed ("Pressed 1 time")
        printf 'moveto 790 590\nsleep 300\ndump /root/zd/%s.raw\nrun /bin/pkill -x %s\nsleep 1000\n' "$e" "$e"
    done
    printf 'run /bin/zenith-lua /root/zd/t.lua\nsleep 4000\n'
    K 0x44 2500                                 # Return: the default button: the script quits
    for e in hello list canvas form; do
        printf 'run /bin/zenith-lua /root/zd/ex/lua/%s.lua\nsleep 7000\nmoveto 790 590\nsleep 300\n' "$e"
        printf 'dump /root/zd/lua-%s.raw\nrun /bin/pkill -x zenith-lua\nsleep 1000\n' "$e"
    done
    printf 'run /bin/zenith-debug -v /root/zd/dbgprog\nsleep 9000\nmoveto 790 590\nsleep 300\ndump /root/zd/dbg0.raw\n'
    K 0x55 3000; K 0x55 3000                    # F6, F6: next, next (to the loop's body)
    K 0x58 2000                                 # F9: a breakpoint on that line
    K 0x56 5000                                 # F7: step into sq
    printf 'moveto 790 590\nsleep 300\ndump /root/zd/dbg1.raw\n'
    K 0x57 5000                                 # F8: finish (back in main)
    K 0x54 5000; K 0x54 5000                    # F5, F5: to the breakpoint, twice
    printf 'moveto 790 590\nsleep 300\ndump /root/zd/dbg2.raw\n'
    K 0x54 5000                                 # F5: to the end
    printf 'moveto 790 590\nsleep 300\ndump /root/zd/dbg3.raw\n'
    K 0x10 1000 0x63                            # Ctrl-Q
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'
} > "$D/s1.txt"
{
    echo "mkdir /root/zd"
    for f in "$D"/*; do echo "write $f /root/zd/$(basename "$f")"; done
    echo "sif /root/zd/membench mode 0100755"
    (cd "$B/zenith-dev" && find usr -type d | sort) | while read -r d; do echo "mkdir /$d"; done
    (cd "$B/zenith-dev" && find usr -type f | sort) | while read -r f; do echo "write $B/zenith-dev/$f /$f"; done
    for p in zenith-lua zenith-debug; do echo "rm /bin/$p"; echo "write $B/$p.zx /bin/$p"; echo "sif /bin/$p mode 0100755"; done
    echo "rm /bin/zenith-new"; echo "write display/dev/zenith-new /bin/zenith-new"; echo "sif /bin/zenith-new mode 0100755"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
S() { printf 'send %s; echo %s-$((40+2))\\r\nwait %s-42 %s\n' "$1" "$2" "$2" "${3:-900}"; }
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    S "mkdir -p /root/zd/ex && cp -r /usr/share/zenith-dev/examples/* /root/zd/ex/ && cd /root/zd" zd-a 120
    S "zenith-new myapp && cd myapp && time make && ls -l myapp myapp.dbg && cd /root/zd" zd-b
    for e in hello list canvas form; do
        S "cd /root/zd/ex/$e && time make && tcc -zenith -c main.c -o nog.o && tcc -zenith -o nog main.c && ls -l $e nog; cd /root/zd" "zd-$e"
    done
    S "time tcc -g -o dbgprog dbgprog.c && head -3 dbgprog.dbg" zd-c
    S "/root/zd/membench" zd-m 300
    S "mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings" zd-t 60
    echo "send ztgallery -fb 800x600x4 -s /root/zd/s1.txt\\r"
    echo "wait zenith: leaving 6000"
    echo "sleep 8"
    S "sync" zd-end 60
    echo "shot end"
} > "$OUT/zd-script.txt"
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
    fsuae/a1200-020-fast.fs-uae "$OUT/zd.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=9000 timeout -k 20 9100 python3 tools/shot.py "$OUT/zd.fs-uae" "$OUT/zd-script.txt" "$OUT/zd" \
    >"$OUT/shot.log" 2>&1
L=$OUT/zd-serial-all.txt; tr -d '\r' < "$OUT/zd.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
for f in myapp hello list canvas form lua-hello lua-list lua-canvas lua-form dbg0 dbg1 dbg2 dbg3; do
    debugfs -R "dump /root/zd/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
for e in hello list canvas form; do
    debugfs -R "dump /root/zd/ex/$e/nog.o $OUT/pc/$e/zenix.o" "$B/zenix.hdf" >/dev/null 2>&1
    debugfs -R "dump /root/zd/ex/$e/nog $OUT/pc/$e/zenix.prog" "$B/zenix.hdf" >/dev/null 2>&1
done
debugfs -R "dump /root/zd/myapp/myapp $OUT/myapp.prog" "$B/zenix.hdf" >/dev/null 2>&1
grep -a 'real\|zenith-debug: \(at line\|status\|var [is] \|output\)\|zdev: \|membench: \|ZDBG\|^f main\|zenith-lua' "$L" |
    sed 's/^/  /' | head -120
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2${3:+: $3}"; fail=1; fi; }
[ "$(head -c 8 "$OUT/myapp.prog" 2>/dev/null | tail -c 4)" = ZEXL ]
check $? "zenith-new's template built on Zenix by make (tcc -zenith): a ZEXL program"
for e in hello list canvas form; do
    cmp -s "$OUT/pc/$e/nog.o" "$OUT/pc/$e/zenix.o" && cmp -s "$OUT/pc/$e/nog" "$OUT/pc/$e/zenix.prog"
    check $? "$e: tcc -zenith's object and zld's program on Zenix are the PC's byte for byte"
done
grep -aq '^f main [0-9a-f]* [0-9a-f]*$' "$L" || grep -aq 'ZDBG 1' "$L"
check $? "tcc -g wrote the program's debug lines on Zenix (dbgprog.dbg)"
grep -aq 'membench: checks ok' "$L"
check $? "libz's memcpy and memmove right at every alignment and length (the library's)"
python3 - "$OUT" <<'EOF'
import os, sys
from PIL import Image
out = sys.argv[1]
bad = []
for f in ("myapp", "hello", "list", "canvas", "form", "lua-hello", "lua-list", "lua-canvas", "lua-form", "dbg0", "dbg2"):
    p = os.path.join(out, f + ".png")
    if not os.path.exists(p):
        bad.append(f + " (no picture)")
        continue
    im = Image.open(p).convert("RGB")
    cols = len(set(im.resize((200, 150)).getdata()))
    if cols < 12:
        bad.append("%s (%d colours: no window)" % (f, cols))
print("windows: " + (", ".join(bad) if bad else "all drawn"))
sys.exit(1 if bad else 0)
EOF
check $? "the template, the four examples, the four Lua examples and zenith-debug drew their windows"
miss=0
for t in myapp Hello List Canvas Form "Lua test" "dbgprog - zenith-debug"; do
    grep -aq "zenith: window [0-9]* \"$t\"" "$L" || { echo "  no window \"$t\""; miss=1; }
done
[ $miss = 0 ]
check $? "the session managed each program's window (C and Lua: myapp, Hello, List, Canvas, Form; zenith-debug)"
[ "$(grep -ac 'zenith: window [0-9]* "\(Hello\|List\|Canvas\|Form\)"' "$L")" -ge 8 ]
check $? "the four Lua examples opened their windows too (eight windows of those titles)"
grep -aq 'zdev: window open, theme daylight' "$L" && grep -aq 'zdev: timer 2' "$L" && grep -aq 'zdev: pressed after' "$L" &&
    grep -aq 'zdev: after run' "$L" && grep -aq 'zdev: floats 3.142' "$L"
check $? "zenith-lua: zt's window, a repeating timer, the default button's callback, zt.quit, the C library's floats"
grep -aq 'zenith-debug: at line 5' "$L"
check $? "zenith-debug: started and stopped at main's first statement (line 5)"
grep -aq 'zenith-debug: at line 6' "$L" && grep -aq 'zenith-debug: at line 7' "$L"
check $? "zenith-debug: next, next (lines 6 and 7)"
grep -aq 'zenith-debug: at line 2' "$L"
check $? "zenith-debug: step into sq (line 2)"
grep -aq 'zenith-debug: status: Stopped at a breakpoint: dbgprog.c:7' "$L" && grep -aq 'zenith-debug: var i = 2' "$L"
check $? "zenith-debug: continued to the breakpoint at line 7, the loop's i read as 2"
grep -aq 'zenith-debug: output: sum 5' "$L" && grep -aq 'zenith-debug: status: The program exited, status 5' "$L"
check $? "zenith-debug: continued to the end: the program's output and its status"
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zdev-$(basename "$f")"; done
fi
[ $fail = 0 ] && echo "zdev-test: all passed"
exit $fail
