#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The Zenith developer environment on the PC (DESIGN D74, docs/d74-zenith-dev.md): the cross compiler (the same code
# as /bin/tcc) and zld built for the PC, with the package zenith-dev's files as Zenix lays them out:
#  - tcc -zenith builds every C example and zenith-new's template into ZEXL programs (the magic, imports from
#    /lib/libzt.1, no C library), with -g their map and PROG.dbg beside them;
#  - PROG.dbg against the object's stabs (objdump -G): every function's start is the map's, every line of the stabs is
#    there, every argument and local with its frame offset;
#  - tcc refuses a5 in inline assembly with -zenith and with -ffixed-a5 (an operand, a register variable, a clobber,
#    a movem range), and takes it without;
#  - zenith-new: the template's folders (C and Lua), a bad name and an existing folder refused;
#  - zenith-lua, zenith-debug and the package: built, ZEXL, the package's files.
# ZENIX_BUILD names the build directory (default build; make first).
cd "$(dirname "$0")/.." || exit 1
TOP=$(pwd)
B=$(cd "${ZENIX_BUILD:-build}" && pwd) || exit 1
P=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zdev.XXXXXX")
trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2${3:+: $3}"; fail=1; fi; }
make -s BUILD="$B" "$B/tcc/m68k-tcc" "$B/zenith-dev.staged" "$B/zenith-lua.zx" "$B/zenith-debug.zx" "$B/pkg/list" \
    >"$T/make.log" 2>&1
check $? "the build (the cross compiler, zenith-dev's files, zenith-lua, zenith-debug, the packages)" "$(grep -v RWX "$T/make.log" | tail -3)"
cc -std=gnu99 -O2 -o "$T/zld" user/zld.c || exit 1
R=$T/root; mkdir -p "$R"; cp -r "$B/devel/usr" "$R/"; cp -r "$B/zenith-dev/usr" "$R/"
TCC() { TMPDIR="$T" TCC_ZLD="$T/zld" "$B/tcc/m68k-tcc" -B"$R/usr/lib/tcc" "$@"; }
zexl() { [ "$(head -c 8 "$1" 2>/dev/null | tail -c 4)" = ZEXL ] && [ "$(dd if="$1" bs=1 skip=32 count=12 2>/dev/null)" = /lib/libzt.1 ]; }

# ---- the examples and the template ----
for e in hello list canvas form; do
    mkdir -p "$T/$e"; cp "display/dev/examples/$e/main.c" "$T/$e/"
    (cd "$T/$e" && TCC -zenith -g -Wall -o "$e" main.c) >"$T/$e.log" 2>&1 && zexl "$T/$e/$e" &&
        [ -s "$T/$e/$e.map" ] && [ "$(head -1 "$T/$e/$e.dbg")" = "ZDBG 1" ] && ! grep -q warning "$T/$e.log"
    check $? "example $e: tcc -zenith -g builds a ZEXL program bound to /lib/libzt.1, its map and lines beside it" \
        "$(head -3 "$T/$e.log")"
done
(cd "$T" && ZENITH_TEMPLATE="$TOP/display/dev/template" sh "$TOP/display/dev/zenith-new" myapp >/dev/null &&
    cd myapp && TCC -zenith -g -o myapp main.c) >"$T/tpl.log" 2>&1 && zexl "$T/myapp/myapp" &&
    [ -s "$T/myapp/myapp.app" ] && grep -q '^PROG = myapp$' "$T/myapp/Makefile" && ! grep -q '@NAME@' "$T/myapp/main.c"
check $? "zenith-new myapp: main.c, Makefile, myapp.app; built by tcc -zenith" "$(head -3 "$T/tpl.log")"
(cd "$T" && ZENITH_TEMPLATE="$TOP/display/dev/template" sh "$TOP/display/dev/zenith-new" -l luaapp >/dev/null) &&
    [ -s "$T/luaapp/main.lua" ] && grep -q 'zenith-lua main.lua' "$T/luaapp/Makefile" && grep -q 'zt.window("luaapp"' "$T/luaapp/main.lua"
check $? "zenith-new -l luaapp: main.lua and its Makefile"
(cd "$T" && ZENITH_TEMPLATE=x sh "$TOP/display/dev/zenith-new" 'bad/name' 2>/dev/null); [ $? = 2 ]
check $? "zenith-new: a name with a slash refused (status 2)"
(cd "$T" && ZENITH_TEMPLATE="$TOP/display/dev/template" sh "$TOP/display/dev/zenith-new" myapp 2>/dev/null); [ $? = 1 ]
check $? "zenith-new: an existing folder refused (status 1)"

# ---- PROG.dbg against the stabs ----
cp tools/tests/zdev/dbgprog.c "$T/"
(cd "$T" && TCC -g -c dbgprog.c -o dbgprog.o && TCC -g -o dbgprog dbgprog.c) >"$T/dbg.log" 2>&1
check $? "tcc -g: a C library program with its map and lines" "$(head -3 "$T/dbg.log")"
python3 - "$T" "${P}objdump" <<'EOF'
import re, subprocess, sys
t, objdump = sys.argv[1], sys.argv[2]
dbg = open(t + "/dbgprog.dbg").read().splitlines()
mp = {l.split()[2]: int(l.split()[0], 16) for l in open(t + "/dbgprog.map") if len(l.split()) == 3}
st = subprocess.run([objdump, "-G", t + "/dbgprog.o"], capture_output=True, text=True).stdout.splitlines()
bad = []
funcs = {l.split()[1]: int(l.split()[2], 16) for l in dbg if l.startswith("f ")}
for n in ("main", "sq"):
    if funcs.get(n) != mp.get(n):
        bad.append("%s starts at %s, the map says %s" % (n, funcs.get(n), mp.get(n)))
want = [int(l.split()[3]) for l in st if " SLINE " in l and int(l.split()[4], 16) % 2 == 0]   # (zld leaves out a
# line at an odd offset: tcc's last line of a function names the function's end)
got = [int(l.split()[2]) for l in dbg if l.startswith("L ")]
if sorted(set(want)) != sorted(set(got)):
    bad.append("lines %s, the stabs %s" % (sorted(set(got)), sorted(set(want))))
vs = {l.split()[1]: (l.split()[0], int(l.split()[2]), l.split()[4]) for l in dbg if l[:2] in ("a ", "v ")}
for n, v in (("x", ("a", 8, "i")), ("y", ("v", -4, "i")), ("i", ("v", None, "i")), ("s", ("v", None, "i"))):
    if n not in vs or vs[n][0] != v[0] or vs[n][2] != v[2] or (v[1] is not None and vs[n][1] != v[1]):
        bad.append("%s: %s" % (n, vs.get(n)))
print("; ".join(bad) if bad else "ok")
sys.exit(1 if bad else 0)
EOF
check $? "dbgprog.dbg: functions at the map's places, the stabs' lines, the arguments and locals with their frame offsets"

# ---- a5 in inline assembly ----
printf 'int main(void) { int r; __asm__ volatile("move.l %%%%a5,%%0" : "=d"(r)); return r; }\n' >"$T/a1.c"
printf 'int main(void) { register int x asm("a5") = 1; return x; }\n' >"$T/a2.c"
printf 'int main(void) { __asm__ volatile("nop" ::: "a5"); return 0; }\n' >"$T/a3.c"
printf 'int main(void) { __asm__ volatile("movem.l %%%%d2/%%%%a4-%%%%a6,-(%%%%sp)\\n movem.l (%%%%sp)+,%%%%d2/%%%%a4-%%%%a6" ::: "memory"); return 0; }\n' >"$T/a4.c"
for f in a1 a2 a3 a4; do
    for o in -zenith -ffixed-a5; do
        (cd "$T" && TCC $o -c $f.c -o $f.o) >"$T/$f.log" 2>&1
        [ $? != 0 ] && grep -q "a5 is the library's" "$T/$f.log"
        check $? "tcc $o refuses a5 in inline assembly ($f)" "$(head -2 "$T/$f.log")"
    done
    (cd "$T" && TCC -c $f.c -o $f.o) >"$T/$f.log" 2>&1
    check $? "plain tcc takes it ($f)" "$(head -2 "$T/$f.log")"
done

# ---- zenith-lua, zenith-debug, the package ----
zexl "$B/zenith-lua.zx" && zexl "$B/zenith-debug.zx"
check $? "zenith-lua and zenith-debug are ZEXL programs bound to /lib/libzt.1"
tar tzf "$B/pkg/zenith-dev.tgz" >"$T/pkg.txt" 2>/dev/null
for f in bin/zenith-new bin/zenith-lua bin/zenith-debug usr/lib/zenith/crt0-zl.o usr/lib/zenith/libzt.imp.ld \
         usr/include/zenith/user/libz.h usr/include/zenith/display/zt/zt.h usr/share/doc/zenith-dev/guide.md \
         usr/share/zenith-dev/template/main.c usr/share/zenith-dev/examples/lua/canvas.lua; do
    grep -qx "$f" "$T/pkg.txt" || { echo "  missing $f"; false; } || break
done
check $? "the package zenith-dev holds the programs, the headers, the start, the imports, the template, the examples, the guide"
[ $fail = 0 ] && echo "zdev-host-test: all passed"
exit $fail
