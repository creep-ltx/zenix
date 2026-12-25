#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The build system itself, on the PC (audit 2026-12-24 SYS-02, SYS-04, SYS-05, SYS-24: it had no test). Nothing is
# compiled: a finished build directory (ZENIX_BUILD, default build) is asked what it would do (make -n).
#  - every object the build compiles has its dependency file (OBJECT.dep, written by the compiler through
#    tools/depcc.sh and tools/purecc.sh), and the file names the build directory as $(BUILD) (a copy of the
#    directory keeps its dependencies);
#  - a changed header rebuilds every object that read it: for each of the headers the audit found worst (errno.h was
#    read by 2,007 objects and rebuilt 49) and for one header of each imported library, the objects whose .dep names
#    the header are all among the compiles of `make -n -W HEADER`;
#  - one run of tools/mklib.py makes its five files (a grouped target);
#  - tools/swcheck.py: a changed DIWV makes exactly the objects old whose sources hold DIW_V and no other, a changed
#    UDIAG those that hold the macro it names, a changed FPU or ZVNUM is refused, and nothing happens when nothing
#    changed;
#  - tools/depcc.sh: the .dep beside the object, its paths rewritten, a caller's own -MF kept.
cd "$(dirname "$0")/.." || exit 1
B=${ZENIX_BUILD:-build}
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-buildtest.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
export TOOLPREFIX=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null 2>&1 && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2${3:+: $3}"; fail=1; fi; }
[ -f "$B/kernel.bin" ] && [ -f "$B/.switches" ] || { echo "FAIL build-host-test: $B is not a finished build (make first)"; exit 1; }

# what `all` compiles: the -o of every compile line of make -n -B (the switches as the directory's, so swcheck is still)
SW=$(sed 's/^\(RELEASE\|FPU\)=$//' "$B/.switches" | grep -v '^$' | sed "s/^\([A-Z]*\)=\(.*\)$/\1=\2/")
mapfile -t SWA <<<"$SW"
mk() { make -n BUILD="$B" "${SWA[@]}" "$@" all 2>"$T/make.err"; }
objs() { grep -E '(^|[ /])(depcc\.sh|purecc\.sh) ' | grep -E ' -c ' | grep -oE ' -o [^ ]+' | sed 's/^ -o //' | sort -u; }
mk -B >"$T/all.txt"
check $? "make -n -B (the build's commands)" "$(head -2 "$T/make.err")"
objs <"$T/all.txt" >"$T/all.objs"
n=$(wc -l <"$T/all.objs")
[ "$n" -ge 3000 ]; check $? "the build compiles $n objects (at least 3000 found in make -n -B)"
miss=0; first=""
while read -r o; do [ -f "$o.dep" ] || { miss=$((miss + 1)); [ -n "$first" ] || first=$o; }; done <"$T/all.objs"
check $miss "every one of them has its dependency file" "$miss have none, the first: $first"
abs=$(grep -lF -- "$(readlink -f "$B")/" $(sed 's/$/.dep/' "$T/all.objs" | head -400) 2>/dev/null | wc -l)
lit=$(grep -lF -- "$B/" $(sed 's/$/.dep/' "$T/all.objs" | head -400) 2>/dev/null | wc -l)
[ "$abs" = 0 ] && { [ "$B" != build ] || [ "$lit" = 0 ]; }
check $? "the dependency files name the build directory as \$(BUILD), not by its path (400 looked at)"
[ "$(grep -c 'tools/mklib.py' "$T/all.txt")" = 1 ]
check $? "tools/mklib.py runs once for its five files" "$(grep -c 'tools/mklib.py' "$T/all.txt") runs"

# make -n must write nothing (it once remade the included .dep files by its built-in rules, compiling for real)
touch "$T/mark"; sleep 1.1; mk -B >/dev/null
[ -z "$(find "$B" -newer "$T/mark" -type f | head -1)" ]
check $? "make -n -B writes no file in the build directory" "$(find "$B" -newer "$T/mark" -type f | head -2 | tr '\n' ' ')"
# the directory is up to date: with nothing changed only what hangs on the always-made stamps would be compiled (the
# build date, the keys' header); else the header checks below would pass for the wrong reason
mk | objs >"$T/base.objs"
nb=$(wc -l <"$T/base.objs")
[ "$nb" -le 60 ]; check $? "nothing changed: make would compile $nb objects (the build date's and the keys' readers; at most 60)" "the build directory is out of date: run make first"
# a changed header: its readers by the compiler's own lists against what make would compile
python3 - "$B" "$T/all.objs" >"$T/readers.txt" <<'PY'
import os, sys
build, objs = sys.argv[1], [l.strip() for l in open(sys.argv[2])]
want = ["kernel/errno.h", "kernel/udirx.h", "kernel/dbgproto.h", "kernel/netproto.h", "kernel/diskproto.h",
        "kernel/kernel.h", "user/zpw.h", "user/usys.h", "user/krproto.h", "user/libz.h", "user/miniz/miniz.h",
        "display/zt/zt.h", "net/lwip/src/include/lwip/opt.h", "libc/zenix/include/stdio.h"]
readers = {h: [] for h in want}
spell = {h: {h} for h in want}            # as the compiler wrote it (user/../kernel/errno.h): make -W goes by the name
for o in objs:
    if o.startswith(build + "/fpu/"):     # the FPU part's own make (always run, FORCE): make does not hand -W down
        continue
    try:
        rule = open(o + ".dep").read().replace("\\\n", " ").split("\n", 1)[0]
    except OSError:
        continue
    seen = set()
    for x in rule.split(":", 1)[1].split():
        d = os.path.normpath(x)
        if d in readers:
            spell[d].add(x)
            if d not in seen:
                seen.add(d); readers[d].append(o)
for h in want:
    print(h, ",".join(sorted(spell[h])), " ".join(readers[h]))
PY
while read -r h names rest; do
    set -- $rest
    [ $# -gt 0 ] || { check 1 "$h has readers"; continue; }
    wopts=(); IFS=, read -r -a sp <<<"$names"; for x in "${sp[@]}"; do wopts+=(-W "$x"); done
    mk "${wopts[@]}" | objs >"$T/w.objs"
    printf '%s\n' "$@" | sort -u >"$T/r.objs"
    lost=$(comm -23 "$T/r.objs" "$T/w.objs" | wc -l)
    check "$lost" "$h changed: all $# objects that read it are rebuilt ($(comm -23 "$T/w.objs" "$T/base.objs" | wc -l) compiles)" \
        "$lost are not, the first: $(comm -23 "$T/r.objs" "$T/w.objs" | head -1)"
done <"$T/readers.txt"

# tools/depcc.sh
mkdir -p "$T/bd/gen" "$T/inc"
echo 'int x;' >"$T/bd/gen/g.h"; : >"$T/inc/a.h"
printf '#include "g.h"\n#include "a.h"\nint f(void) { return x; }\n' >"$T/a.c"
( cd "$T" && ZENIX_DEPBASE=bd "$OLDPWD/tools/depcc.sh" -m68020-60 -Ibd/gen -Iinc -c a.c -o bd/a.uo ) 2>"$T/cc.err"
[ "$(head -1 "$T/bd/a.uo.dep" 2>/dev/null)" = '$(BUILD)/a.uo: a.c $(BUILD)/gen/g.h inc/a.h' ] && grep -qx 'inc/a.h:' "$T/bd/a.uo.dep"
check $? "depcc.sh: OBJECT.dep beside the object, the build directory as \$(BUILD), each header a target" "$(cat "$T/cc.err" "$T/bd/a.uo.dep" 2>/dev/null | head -3)"
( cd "$T" && ZENIX_DEPBASE=bd "$OLDPWD/tools/depcc.sh" -m68020-60 -Ibd/gen -Iinc -c a.c -o bd/b.o -MMD -MP -MT bd/final -MF bd/own.dep ) 2>>"$T/cc.err"
[ ! -e "$T/bd/b.o.dep" ] && [ "$(head -1 "$T/bd/own.dep" 2>/dev/null)" = '$(BUILD)/final: a.c $(BUILD)/gen/g.h inc/a.h' ]
check $? "depcc.sh: a caller's own -MF and -MT are kept (and rewritten the same way)"
( cd "$T" && ZENIX_DEPBASE=bd ZENIX_NODEP=1 "$OLDPWD/tools/depcc.sh" -m68020-60 -Ibd/gen -Iinc -c a.c -o bd/c.o ) 2>>"$T/cc.err"
[ -f "$T/bd/c.o" ] && [ ! -e "$T/bd/c.o.dep" ]; check $? "depcc.sh: ZENIX_NODEP=1 writes none"

# tools/swcheck.py on a made-up build directory
S=$T/sw; mkdir -p "$S/src" "$S/b/sub"
echo '#ifdef DIW_V' >"$S/src/gfx.h"; echo 'int plain;' >"$S/src/plain.h"; echo '#if DIAG_X' >"$S/src/diag.c"
for o in gfx.o sub/other.o diag.uo real; do : >"$S/b/$o"; done
printf '$(BUILD)/gfx.o: %s/src/gfx.c %s/src/gfx.h\n' "$S" "$S" >"$S/b/gfx.o.dep"; : >"$S/src/gfx.c"
printf '$(BUILD)/sub/other.o: %s/src/plain.h\n' "$S" >"$S/b/sub/other.o.dep"
printf '$(BUILD)/diag.uo: %s/src/diag.c \\\n %s/src/plain.h\n' "$S" "$S" >"$S/b/diag.uo.dep"
printf '$(BUILD)/real: %s/src/gfx.h\n' "$S" >"$S/b/sub/inner.o.dep"; : >"$S/b/sub/inner.o"     # an object that is not the target
sw() { python3 tools/swcheck.py "$S/b" "DIWV=$1" "GFXDEPTH=" "CARDTEST=" "DIAG=" "UDIAG=$2" "ZVNUM=$3" "ZVSTR=" "FPU=$4" "RELEASE=" 2>"$T/sw.err"; }
old() { [ "$(stat -c %Y "$1" 2>/dev/null)" = 1 ]; }      # made old by swcheck: its time is 1970
out=$(sw 0x2C "" "" ""); [ -z "$out" ] && [ -f "$S/b/.switches" ] && ! old "$S/b/gfx.o"
check $? "swcheck: a new directory records its switches and touches nothing"
out=$(sw 0x2C "" "" ""); [ -z "$out" ] && [ ! -s "$T/sw.err" ]; check $? "swcheck: the same switches again: nothing said, nothing done"
out=$(sw 0x38 "" "" "")
[ -z "$out" ] && old "$S/b/gfx.o" && old "$S/b/real" && old "$S/b/sub/inner.o" && ! old "$S/b/sub/other.o" && ! old "$S/b/diag.uo"
check $? "swcheck: DIWV changed: the objects (and the targets) that can see DIW_V are made old, no other" "$(cat "$T/sw.err"; ls "$S/b" "$S/b/sub" | tr '\n' ' ')"
out=$(sw 0x38 "-DDIAG_X=3" "" ""); [ -z "$out" ] && old "$S/b/diag.uo" && ! old "$S/b/sub/other.o"
check $? "swcheck: UDIAG=-DDIAG_X=3: the object whose source holds DIAG_X is made old, no other"
out=$(sw 0x38 "-DDIAG_X=3" "" 1); [ -n "$out" ] && grep -q 'FPU=' <<<"$out" && grep -q '^FPU=$' "$S/b/.switches"
check $? "swcheck: FPU=1 in a directory made without it is refused, the directory's record unchanged" "$out"
out=$(sw 0x38 "-DDIAG_X=3" 2026122401 ""); [ -n "$out" ]; check $? "swcheck: another ZVNUM is refused"

[ $fail = 0 ] && echo "PASS build-host-test" || echo "FAIL build-host-test"
exit $fail
