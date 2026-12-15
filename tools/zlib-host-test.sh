#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Host test of the kit's shared library (DESIGN D72, docs/d72-zenith-kit.md 2.8): tools/mklib.py and tools/mkzexe.py's
# ZLB1 and ZEXL files, read back by tools/zlib-check.py, which loads them as the kernel does (proc.c's lib_bind) and
# checks every import against the ELF it came from:
#   - /lib/libzt.1: its header (ZEX2's rules, the export table inside the shared part, every export a link address
#     of the symbol the list names);
#   - every Zenith program: its imports, each bound word equal to the symbol's address in the library + the addend,
#     gcc's tail calls rewritten to jmp/jsr abs.l, no relocation left that names an import;
#   - refused, each with its reason: a PC-relative data reference to an import (in code, and a PC-relative word in
#     data that is no branch), a program whose code names a5 (also inside a movem's range, under a "__" name that is
#     not libgcc's), a
#     program with constructors, a symbol the list lacks (a link error);
#   - the export list only grew since main (no line changed, removed or moved).
#   tools/zlib-host-test.sh            (BUILD=dir: the build to read; default build)
cd "$(dirname "$0")/.." || exit 1
B=${BUILD:-build}
OUT=$(mktemp -d /tmp/zenix-zlib.XXXXXX)
trap 'rm -rf "$OUT"' EXIT
PFX=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null 2>&1 && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
export TOOLPREFIX=$PFX
CC=${PFX}gcc
LIBGCC=$("$CC" -mcpu=68060 -msoft-float -print-libgcc-file-name)
PROGS="zenith zenith-files zenith-view zenith-term zenith-settings zenith-edit zenith-calc zenith-monitor zenith-shot
       zenith-software zenith-mdview zenith-help ztgallery"
make -s "$B/libzt.1" "$B/crt0-zl.o" $(for p in $PROGS; do echo "$B/$p.zx"; done) >"$OUT/make.log" 2>&1 ||
    { tail -20 "$OUT/make.log"; echo "FAIL build"; exit 1; }
pass=1
ok()  { echo "PASS $1"; }
bad() { echo "FAIL $1"; pass=0; }

# the library and every program, loaded as the kernel loads them
for p in $PROGS; do
    if python3 tools/zlib-check.py "$B/libzt.puelf" "$B/libzt.1" "$B/$p.uelf" "$B/$p.zx" >"$OUT/$p.log" 2>&1; then
        ok "$p: $(tail -1 "$OUT/$p.log")"
    else
        bad "$p: $(tail -3 "$OUT/$p.log" | tr '\n' ' ')"
    fi
done

# refused programs (each a tiny program linked as a Zenith program is)
F=(-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -O2 -fno-common -ffunction-sections -fdata-sections)
link() {   # link NAME OBJ...: as the Makefile's ZLLINK
    local n=$1; shift
    "$CC" "${F[@]}" -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
        -Wl,-u,__init_array_start,-u,__init_array_end,-u,__fini_array_start,-u,__fini_array_end "$B/crt0-zl.o" "$@" \
        "$B/zl/libzt.imp.ld" "$LIBGCC" -o "$OUT/$n.elf" >"$OUT/$n.ld.log" 2>&1
}
refused() {   # refused NAME WHAT PATTERN
    if python3 tools/mkzexe.py "$OUT/$1.elf" "$OUT/$1.zx" >"$OUT/$1.log" 2>&1; then
        bad "$2 (mkzexe accepted it)"
    elif grep -qE -- "$3" "$OUT/$1.log"; then
        ok "$2: $(grep -E -- "$3" "$OUT/$1.log" | head -1 | sed 's/^[^:]*: //')"
    else
        bad "$2: $(cat "$OUT/$1.log")"
    fi
}
cat >"$OUT/pcrel.S" <<'EOF'
    .text
    .globl main
main: lea zt_th(%pc),%a0
    move.l %a0,%d0
    rts
EOF
cat >"$OUT/range.S" <<'EOF'
    .text
    .globl main, __mine
main: jsr __mine
    rts
__mine: movem.l %d2/%a2-%a6,-(%sp)
    movem.l (%sp)+,%d2/%a2-%a6
    rts
EOF
cat >"$OUT/pcdata.S" <<'EOF'
    .text
    .globl main
main: lea pcd,%a0
    move.l %a0,%d0
    rts
    .data
pcd: .long zt_th - .
EOF
cat >"$OUT/usea5.c" <<'EOF'
int main(void) { register int x asm("a5"); asm volatile("move.l %%d0,%0" : "=r"(x)); return x; }
EOF
cat >"$OUT/ctor.c" <<'EOF'
extern int zerrno;
static int v;
static void c(void) { v = 1; }
__attribute__((used, section(".init_array"))) static void (*const cp)(void) = c;
int main(void) { return v + zerrno; }
EOF
cat >"$OUT/missing.c" <<'EOF'
extern int zt_no_such_function(void);
int main(void) { return zt_no_such_function(); }
EOF
"$CC" -m68020-60 -c "$OUT/pcrel.S" -o "$OUT/pcrel.o" && link pcrel "$OUT/pcrel.o" &&
    refused pcrel "a PC-relative reference to an import" "only a 32-bit address may name"
"$CC" -m68020-60 -c "$OUT/range.S" -o "$OUT/range.o" && link range "$OUT/range.o" &&
    refused range "a5 inside a movem's register range, in a function whose name starts with __ (not libgcc's)" \
        "__mine uses a5"
"$CC" -m68020-60 -c "$OUT/pcdata.S" -o "$OUT/pcdata.o" && link pcdata "$OUT/pcdata.o" &&
    refused pcdata "a PC-relative word naming an import outside code (not a branch to rewrite)" "only a 32-bit address may name"
"$CC" "${F[@]}" -c "$OUT/usea5.c" -o "$OUT/usea5.o" && link usea5 "$OUT/usea5.o" &&
    refused usea5 "a program whose code names a5" "uses a5"
"$CC" "${F[@]}" -ffixed-a5 -c "$OUT/ctor.c" -o "$OUT/ctor.o" && link ctor "$OUT/ctor.o" &&
    refused ctor "a program with constructors" "runs no constructors"
"$CC" "${F[@]}" -ffixed-a5 -c "$OUT/missing.c" -o "$OUT/missing.o"
if link missing "$OUT/missing.o"; then bad "a symbol the list lacks (linked)"
elif grep -q "undefined reference to .zt_no_such_function" "$OUT/missing.ld.log"; then
    ok "a symbol the list lacks: a link error naming it"
else bad "a symbol the list lacks: $(head -3 "$OUT/missing.ld.log")"; fi

# the export list only grows (against main's, when there is a main to compare with)
L=display/zt/libzt.exports
strip() { sed 's/#.*//; s/[[:space:]]//g; /^$/d'; }
if git rev-parse -q --verify main >/dev/null && git cat-file -e "main:$L" 2>/dev/null; then
    git show "main:$L" | strip >"$OUT/old"
    strip <"$L" >"$OUT/new"
    if [ "$(head -n "$(wc -l <"$OUT/old")" "$OUT/new")" = "$(cat "$OUT/old")" ]; then
        ok "the export list only grew since main ($(wc -l <"$OUT/old") -> $(wc -l <"$OUT/new") slots)"
    else
        bad "the export list changed a slot main has (append only: docs/d72-zenith-kit.md 2.5)"
    fi
else
    ok "the export list: main has none yet ($(strip <"$L" | wc -l) slots)"
fi
[ $pass = 1 ] && echo "zlib-host-test: all passed" || { echo "zlib-host-test: FAILED"; exit 1; }
