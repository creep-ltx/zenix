#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's memory on a page, measured on the PC (docs/d85-browser-memory.md section 2, docs/d87-browser-memory.md):
# NetSurf's files as zenith-web builds them (the same source lists as tools/browser-host-test.sh, without JavaScript,
# zslim.c's slimming on) built for a 32-bit PC (-m32: pointers as on the Amiga) with tools/host/memtrace.c in place of
# the C library's allocator; the page loaded and drawn by tools/host/browser-host.c, every allocation written to a
# trace; the trace replayed (tools/host/zweb-replay.c) through zmem.c's reserve, zpool.c and user/zmalloc.c with the
# kernel's regions imitated: the bytes in use and held when the page is drawn and at the peak. With KB given, the
# kernel has only that much free memory (one range, placed as kernel/mem.c places blocks): "fits" or the first failed
# request; with "fit", the least memory (in 64 KB steps) the page loads in without a failed request.
# With "sites", the bytes in use at the peak and when drawn by where they were asked for: each block's call chain
# resolved (addr2line) to its first function that is not an allocator's helper (talloc, strdup, dom_string ...).
# usage: tools/browser-memprof.sh PAGE.html [KB | fit | sites]   (PAGE: a file; MEMPROF_DIR keeps the objects)
cd "$(dirname "$0")/.." || exit 1
[ -f "$1" ] || { echo "usage: tools/browser-memprof.sh PAGE.html [KB | fit | sites]" >&2; exit 2; }
PAGE=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
T=${MEMPROF_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-memprof.XXXXXX")}; mkdir -p "$T/o"
[ -n "$MEMPROF_DIR" ] || trap 'rm -rf "$T"' EXIT
NS=ports/netsurf; U=$NS/upstream
INC=(-I$NS/zenix/shim -I$U/libwapcaplet/include -I$U/libparserutils/include -I$U/libhubbub/include -I$U/libdom/include
     -I$U/libcss/include -I$U/libnsutils/include -I$U/libnsgif/include -I$U/libnsbmp/include)
CF=(-m32 -std=gnu99 -O1 -w -D_GNU_SOURCE "-D_ALIGNED=__attribute__((aligned))" -DSTMTEXPR=1)
CORE=(-I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$U/netsurf/content/handlers -I$NS/zenix "${INC[@]}"
      -DWITH_BMP -DWITH_GIF -DNETSURF_LOG_LEVEL=WARNING '-DNETSURF_UA_FORMAT_STRING="Mozilla/5.0 (%s) NetSurf/%d.%d"'
      '-DNETSURF_HOMEPAGE="about:welcome"' '-DNETSURF_BUILTIN_LOG_FILTER="(level:WARNING)"'
      '-DNETSURF_BUILTIN_VERBOSE_FILTER="(level:VERBOSE)"')
make -s ns-sources > "$T/list" || { echo "FAIL make ns-sources"; exit 1; }
rm -f "$T/bad" "$T/cc.log"
# (an object is rebuilt when its source is newer; a changed header rebuilds them all: struct box is in one)
if [ -f "$T/stamp" ] && [ -n "$(find ports/netsurf -name '*.h' -newer "$T/stamp" -print -quit)" ]; then rm -f "$T"/o/*.o; fi
touch "$T/stamp"
n=0
build() {   # LIB FILE: an object, rebuilt when its source (or a patch applied to it) is newer
    local o="$T/o/$(echo "$2" | tr '/' '_').o" f
    [ "$1" = js ] || [ "$1" = qjs ] || [ "$1" = svg ] && return 0
    [ -f "$o" ] && [ "$o" -nt "$2" ] && return 0
    if [ "$1" = core ] || [ "$1" = nojs ]; then
        f=("${CORE[@]}")
    else
        read -r -a f <<< "$(grep "^def $1 " "$T/list" | cut -d' ' -f3-)"
        f=(-I$U/$1/src "${f[@]}" "${INC[@]}")
    fi
    cc "${CF[@]}" "${f[@]}" -c "$2" -o "$o" 2>>"$T/cc.log" || { echo "$2" >> "$T/bad"; return 1; }
}
while read -r kind lib file extra; do
    [ "$kind" = src ] || continue
    build "$lib" "$file" &
    n=$((n + 1)); [ $((n % 12)) = 0 ] && wait
done < "$T/list"
wait
[ ! -s "$T/bad" ] || { echo "FAIL the build: $(head -3 "$T/bad"; grep -m3 error "$T/cc.log")"; exit 1; }
cc "${CF[@]}" -I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$NS/zenix "${INC[@]}" \
    -I$U/netsurf/content/handlers -no-pie -g -o "$T/browser-host" tools/host/browser-host.c display/ttf/ttf.c tools/host/memtrace.c \
    $NS/zenix/zsys.c $NS/zenix/zslim.c $NS/zenix/zpath.c "$T"/o/*.o -lm 2>"$T/ld.log" ||
    { echo "FAIL the link: $(grep -m3 -E 'error|undefined' "$T/ld.log")"; exit 1; }
# the allocator for the PC under other names, as tools/zmalloc-test.sh builds it
mkdir -p "$T/zm"
cat > "$T/zm/zshare.h" <<'EOF'
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
typedef uint32_t u32;
typedef int32_t s32;
typedef size_t zs_size;
typedef size_t zs_ulong;
#define ZS_LIB "libz"
#define malloc zm_malloc
#define free zm_free
#define calloc zm_calloc
#define realloc zm_realloc
void *sys_memalloc(u32 n);
int sys_memfree(void *p);
int sys_memshrink(void *p, u32 n);
int sys_meminfo(u32 out[4]);
int sys_write(int fd, const void *b, u32 n);
void sys_exit(int c);
void zs_badptr(const char *who, const void *p);
int zm_dprintf(const char *f, ...);
#define dprintf(fd, ...) zm_dprintf(__VA_ARGS__)
EOF
cp user/zmalloc.c "$T/zm/"
gcc -m32 -O2 -I"$T/zm" -c "$T/zm/zmalloc.c" -o "$T/zm/zm.o" 2>"$T/zm/cc.log" &&
    gcc -m32 -O2 -I$NS/zenix -o "$T/replay" tools/host/zweb-replay.c $NS/zenix/zpool.c "$T/zm/zm.o" 2>>"$T/zm/cc.log" ||
    { echo "FAIL the replay tool: $(head -5 "$T/zm/cc.log")"; exit 1; }
R=$U/netsurf/resources
cp $NS/gen/Messages "$T/Messages"
MEMSITES=$([ "$2" = sites ] && echo 1) MEMTRACE="$T/trace" "$T/browser-host" "$PWD/$R" "file://$PAGE" 1000 > "$T/out.txt" 2>"$T/err.txt"
grep -q '^done$' "$T/out.txt" || { echo "FAIL the page was not drawn: $(tail -3 "$T/err.txt")"; exit 1; }
echo "page: $(basename "$PAGE"), $(grep -c '^text' "$T/out.txt") texts drawn, $(wc -l < "$T/trace") calls traced"
if [ "$2" = sites ]; then
    "$T/replay" -s "$T/sites" "$T/trace"
    grep '^s ' "$T/trace" > "$T/chains"
    python3 - "$T/browser-host" "$T/chains" "$T/sites" <<'EOP'
import subprocess, sys, collections, re
exe, chains, sites = sys.argv[1:4]
ch = {}
for l in open(chains):
    w = l.split()
    ch[int(w[1], 16)] = [int(x, 16) for x in w[2:] if int(x, 16)]
addrs = sorted({a - 1 for c in ch.values() for a in c})
out = subprocess.run(["addr2line", "-f", "-s", "-e", exe] + ["%x" % a for a in addrs], capture_output=True, text=True).stdout.split("\n")
name = {a: (out[2 * i], out[2 * i + 1]) for i, a in enumerate(addrs)}
helper = re.compile(r"^(malloc|calloc|realloc|strdup|strndup|__strdup|_?talloc|talloc_|__talloc|_talloc|dom_string_create|"
                    r"dom_string_create_interned|dom_string_concat|dom_string_substr|lwc_intern|parserutils_|hubbub_alloc|"
                    r"myrealloc|ns_realloc|css__alloc|css_alloc|xrealloc|nsurl__|.*_alloc$|.*_realloc$|.*_malloc$|"
                    r"_dom_node_create|_dom_document_create|_dom_string|dom_string_)")
def where(c):
    fr = [name.get(a - 1, ("?", "?")) for a in c]
    for f, loc in fr:
        if not helper.match(f) and f != "??":
            return "%s (%s)" % (f, loc.split(" ")[0]), fr
    return fr[0][0] if fr else "?", fr
tot = {"peak": collections.Counter(), "drawn": collections.Counter()}
cnt = {"peak": collections.Counter(), "drawn": collections.Counter()}
for l in open(sites):
    w, s, b, n = l.split()
    s = int(s)
    k = where(ch.get(s, []))[0] if s else "(no site)"
    tot[w][k] += int(b); cnt[w][k] += int(n)
for w in ("peak", "drawn"):
    print("%s: %d bytes in use" % (w, sum(tot[w].values())))
    for k, b in tot[w].most_common(45):
        print("  %9d %7d  %s" % (b, cnt[w][k], k))
EOP
elif [ "$2" = fit ]; then
    lo=1024 hi=32768                    # (KB: the least that fits, in 64 KB steps)
    while [ $((hi - lo)) -gt 64 ]; do
        mid=$(( (lo + hi) / 2 / 64 * 64 ))
        if "$T/replay" -k $mid "$T/trace" > /dev/null; then hi=$mid; else lo=$mid; fi
    done
    echo "fits in $hi KB of free memory (not in $lo)"
    "$T/replay" -k $hi "$T/trace"
elif [ -n "$2" ]; then
    "$T/replay" -k "$2" "$T/trace" && echo "fits in $2 KB" || echo "does not fit in $2 KB"
else
    "$T/replay" "$T/trace"
    echo "(without the pool:)"; "$T/replay" -n "$T/trace"
fi
