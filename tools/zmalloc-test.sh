#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The allocator on the PC (docs/d27-c-library.md "The allocator"): user/zmalloc.c built for a 32-bit PC with the
# kernel's regions imitated (tools/zmalloc-host.c). Checked: its region count is the kernel's NREG; a stray free, a
# double free and a huge request are refused and a damaged header stops the program (134); a grown heap keeps its
# quick lists (audit B3-11); three seeds of a million
# random calls keep every block's bytes (no overlap, realloc keeps the contents, calloc is zero) and give every chunk
# but the kept ones back; the regions hold megabytes; and each recorded program's allocations (tools/testdata/mtrace,
# from a ZMALLOC_TRACE build in FS-UAE) are replayed and held within the budget below (the bytes held at the peak,
# as `ps` counts them; the power-of-two allocator before 2026-10-30 held the second figure). The speeds are printed
# (the PC: they compare builds, they say nothing of a 68020).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
pass=1
fail() { echo "FAIL $*"; pass=0; }
# D129: the kernel's limit is asked for at run time (sys_memalloc_nreg: -r here); ZM_NREG is the old kernels' 16, and
# today's kernel gives more
kn=$(sed -n 's/^#define NREG_MAX  *\([0-9]*\) .*/\1/p' kernel/kernel.h)
zn=$(sed -n 's/^#define ZM_NREG  *\([0-9]*\)u .*/\1/p' user/zmalloc.c)
[ -n "$kn" ] && [ "$zn" = 16 ] && [ "$kn" -gt 16 ] && echo "PASS the allocator knows the old limit ($zn regions) and asks for the kernel's ($kn)" ||
    fail "user/zmalloc.c's ZM_NREG ($zn) is not 16, or kernel/kernel.h's NREG_MAX ($kn) is not more"
cat > "$T/zshare.h" <<'EOF'
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
typedef uint32_t u32;
typedef size_t zs_size;
typedef size_t zs_ulong;
#define ZS_LIB "libz"
#define malloc zm_malloc
#define free zm_free
#define calloc zm_calloc
#define realloc zm_realloc
void *sys_memalloc(u32 n);
u32 sys_memalloc_nreg(void);
int sys_memfree(void *p);
int sys_meminfo(u32 out[4]);
int sys_write(int fd, const void *b, u32 n);
void sys_exit(int c);
void zs_badptr(const char *who, const void *p);
int zm_dprintf(const char *f, ...);
#define dprintf(fd, ...) zm_dprintf(__VA_ARGS__)
EOF
cp user/zmalloc.c "$T/"
if ! gcc -m32 -O2 -Wall -Wextra -Werror -I"$T" -c "$T/zmalloc.c" -o "$T/zm.o" 2>"$T/cc.log" ||
   ! gcc -m32 -O2 -Wall -Wextra -Wno-clobbered -c tools/zmalloc-host.c -o "$T/h.o" 2>>"$T/cc.log" ||
   ! gcc -m32 "$T/h.o" "$T/zm.o" -o "$T/zmh" 2>>"$T/cc.log"; then
    cat "$T/cc.log"; echo "FAIL the allocator does not build for the PC (gcc -m32)"; exit 1
fi
Z="$T/zmh"
o=$($Z bad 2>&1)
case "$o" in "bad: "*) echo "PASS stray and double frees reported and ignored, a damaged header stops (134)" ;; *) fail "the bad pointers" ;; esac
o=$($Z quick -r 16 2>&1)
case "$o" in "quick: "*) echo "PASS $o" ;; *) fail "$o" ;; esac
o=$($Z grow -r 16 2>&1)
case "$o" in "grow: a block"*) echo "PASS $o" ;; *) fail "$o" ;; esac
for s in 1 7 1234; do
    o=$($Z stress -r 16 $s); echo "     $o"
    case "$o" in *"every block kept"*"0 calls out of regions"*) ;; *) fail "stress, seed $s: $o" ;; esac
    e=$(echo "$o" | sed -n 's/.*at the end \([0-9]*\) B in \([0-9]*\) regions/\1 \2/p')
    [ -n "$e" ] && [ ${e% *} -lt 131072 ] || fail "stress, seed $s: freed memory not given back ($e)"
done
[ $pass = 1 ] && echo "PASS three million random calls: every block's bytes kept, freed chunks given back"
# D129: on a kernel with 1,024 regions the heap grows in steps of at most 256 KB (a bigger region only for a bigger
# block: the stress asks for blocks up to 300 KB, the 3 MB of small blocks for none)
o=$($Z stress -r 1024 7); echo "     $o"
case "$o" in *"every block kept"*"0 calls out of regions"*) echo "PASS a million random calls with 1,024 regions" ;; *) fail "stress with 1,024 regions: $o" ;; esac
o=$($Z growth -r 1024 3000000); b=$(echo "$o" | sed -n 's/.*the biggest \([0-9]*\) KB.*/\1/p'); h=$(echo "$o" | sed -n 's/.*asked, \([0-9]*\) KB held.*/\1/p')
[ -n "$b" ] && [ "$b" -le 256 ] && [ "$h" -le 3600 ] && echo "PASS $o (1,024 regions: no chunk over 256 KB)" || fail "the heap's steps with 1,024 regions: $o"
o=$($Z growth -r 16 3000000); b16=$(echo "$o" | sed -n 's/.*the biggest \([0-9]*\) KB.*/\1/p')
echo "     (with 16 regions: $o)"
for sz in 100 20000; do
    o=$($Z room -r 16 $sz); k=$(echo "$o" | sed -n 's/^room: \([0-9]*\) KB.*/\1/p')
    least=$([ $sz = 100 ] && echo 16384 || echo 4096)      # (16 and 4 MB: zenith-web on aminet.net, 2026-12-17)
    [ -n "$k" ] && [ "$k" -ge $least ] && echo "PASS $o" || fail "the regions hold too little: $o (at least $least KB)"
done
# memory short and in pieces (a busy machine): a chunk is as big as the biggest piece, not halved until it fits, so the
# 16 regions are not used up by crumbs (zenith-web on 24 MB refused 64 KB with 3.4 MB free, 2026-12-17; halving alone
# reached 5,499 KB of 8,000 here)
o=$($Z short -r 16 8000); k=$(echo "$o" | sed -n 's/^short: \([0-9]*\) KB.*/\1/p')
[ -n "$k" ] && [ "$k" -ge 6000 ] && echo "PASS $o" || fail "short memory in pieces: too little used: $o (at least 6000 KB)"
# a modest program on a small machine holds at most about twice what it asked (the heap grows by its own size)
o=$($Z growth -r 16 400000); a=$(echo "$o" | sed -n 's/^growth: \([0-9]*\) KB asked, \([0-9]*\) KB held.*/\1/p'); h=$(echo "$o" | sed -n 's/.*asked, \([0-9]*\) KB held.*/\1/p')
[ -n "$h" ] && [ "$h" -le $((a * 2 + 64)) ] && echo "PASS $o (at most twice)" || fail "a 400 KB program holds too much: $o"
# realloc shrinking a block to a fraction gives the rest back (NetSurf's fetch buffers: 19 MB kept on aminet.net)
o=$($Z shrink -r 16); r=$?
b=$(echo "$o" | sed -n 's/.* \([0-9]*\) KB held before, \([0-9]*\) KB after (96 of 96 fit).*/\1 \2/p')
[ $r = 0 ] && [ -n "$b" ] && [ ${b#* } -le $(( ${b% *} + 1024 )) ] && echo "PASS $o" ||
    fail "shrinking blocks did not give their room back ($r): $o"
# trace: the most KB held at the peak (measured 2026-10-30, about 5% room), and what the old allocator held
while read -r name budget old; do
    zcat "tools/testdata/mtrace/$name.gz" > "$T/$name"
    o=$($Z replay -r 16 "$T/$name")
    k=$(echo "$o" | sed -n 's/.*at the end, [0-9]* (\([0-9]*\) KB) at the peak.*/\1/p')
    case "$o" in *failed*) fail "$name: a call failed in the replay: $o"; continue ;; esac
    o2=$($Z replay -r 1024 "$T/$name"); k2=$(echo "$o2" | sed -n 's/.*at the end, [0-9]* (\([0-9]*\) KB) at the peak.*/\1/p')
    case "$o2" in *failed*) fail "$name with 1,024 regions: a call failed in the replay: $o2"; continue ;; esac
    [ -n "$k2" ] && [ "$k2" -le "$budget" ] || fail "$name with 1,024 regions: $k2 KB held at the peak, over its budget of $budget"
    [ -n "$k" ] && [ "$k" -le "$budget" ] && echo "PASS $name: $k KB held at the peak (budget $budget, the old allocator $old)" ||
        fail "$name: $k KB held at the peak, over its budget of $budget: $o"
done <<'EOF'
ahiru 188 393
ahiru-lha 206 329
maki 102 169
markdown 65 169
netd-loopback 20 85
netd-nfs 12 21
nfscd 65 121
sh 5 5
sumi 53 85
wasabid 20 41
EOF
$Z speed "$T/netd-loopback" "$T/ahiru" | sed 's/^/     /'
[ $pass = 1 ] && echo "zmalloc-test: all passed" || { echo "zmalloc-test: FAILED"; exit 1; }
