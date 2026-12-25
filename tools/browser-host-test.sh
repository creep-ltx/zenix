#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's engine on the PC (DESIGN D82, docs/d82-browser.md section 9): NetSurf's core and libraries from
# ports/netsurf (the pinned copy, the generated files, Zenix's overrides and zsys.c: the same source lists as the Amiga
# build, `make ns-sources`) built for the PC under AddressSanitizer and UBSan with a headless front end
# (tools/host/browser-host.c, every character SIZE/2 pixels wide), the test pages of tools/tests/browser/ loaded from
# files and drawn once whole. Checked from the drawing orders: the title, the Swedish text as UTF-8, named entities
# (hubbub's table as tools/netsurf-vendor.sh re-packs it), the float on the
# left with the paragraph beside it, the three flex items side by side in one row and equally wide, the table's
# cells in rows and its coloured cell, the GIF decoded (its first pixel), the page's height; and that nothing overflowed or
# misbehaved (the sanitizers end the run otherwise; leaks are not checked: NetSurf keeps caches until its exit). zsys.c's iconv is checked too (UTF-8, Latin-1, Windows-1252),
# and (step 2, section 12) zinflate.c, the gzip and deflate bodies: gzip with and without its optional header fields,
# zlib's deflate and raw deflate, each fed in pieces of every size and compared byte for byte; a cut-short and a
# damaged stream refused.
# Step 3 (section 14): the same built a second time with zenith-web-js's JavaScript (Duktape, NetSurf's bindings,
# zjs.c; browser-host.c with HOST_JS): document.write, getElementById with textContent and innerHTML, a timer, a
# button's click handler, a form checked by its script (a short name refused, a good one sent through location.href),
# a runaway loop stopped by the time limit (and the page drawn after it), a script stopped by Esc, a heap held to its
# cap (the script fails, the page goes on), and the page without JavaScript showing <noscript>.
# First (docs/d82-browser.md section 16, patch 0007): QuickJS's hash indexes, taken from the vendored quickjs.c and
# built for the PC with Emu68's fault modelled (a muls.l product keeps its upper 32 bits, which a right shift by a
# register brings in): every index equals the right one and stays in its table (unmasked, atom 51 in a 16-entry table
# gives 311: zenith-web-js's hang on the PiStorm). And the shipped ports/netsurf/upstream and gen equal what
# tools/netsurf-vendor.sh makes from the three release archives (in NETSURF_ARCHIVES, default ~/.cache/zenix-netsurf;
# SKIP without them).
# Section 17 (patch 0008): logins by script against a pretend site on the PC (tools/browser-login-server.py), the
# front end with JavaScript talking HTTP through zenith-web's own fetcher (fetch_http.c, tools/host/net/usys.h): an
# onsubmit property (an async arrow function, fetch with JSON, the session cookie) with Return and with a click, a
# submit listener posting FormData and going on with location.replace, a script-made form (React's way: no parser
# form owner, the root's listeners, controlled fields, a disabled button, new DocumentFragment(), a Path cookie on the
# server's own port) and a wrong password's 401 reaching fetch; each login posted once, never also sent natively.
# Section 18 (patch 0013, zpopup.c): a month summary's patterns (jsreport.html): grid stats with each label above its
# number, a badge and a small button painted inside their clips, window.open('') + document.write in a new tab, print()
# saving the page beside, never over, an earlier one.
cd "$(dirname "$0")/.." || exit 1
export LC_ALL=C     # (D113: numbers read as Zenix reads them, whatever the PC's locale)
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-browser-host.XXXXXX")
trap "[ -n \"\$KEEP\" ] || rm -rf \"\$T\"" EXIT
trap "exit 143" INT TERM HUP        # (the EXIT trap then clears the folder also when stopped, e.g. by timeout)
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2${3:+: $3}"; fail=1; fi; }
Q=ports/netsurf/upstream/quickjs/quickjs.c
qfn() { awk -v f="$1" 'index($0, f) == 1 { on = 1 } on { print } on && /^}/ { exit }' "$Q"; }
{
    cat <<'EOC'
#include <stdint.h>
#include <stdio.h>
typedef uint64_t ureg;                  /* a register as Emu68 leaves it after muls.l: the product's upper half kept */
typedef uint32_t JSAtom;
static int clz_uintptr(ureg a) { return __builtin_clz((uint32_t)a); }
static inline int clz32(uint32_t a) { return __builtin_clz(a); }
static ureg hash_uintptr(ureg a) { return (ureg)(uint32_t)a * 0x61c88647u; }
EOC
    qfn 'static uintptr_t hash_atom(' | sed 's/uintptr_t/ureg/g'
    echo 'typedef void JSObject;'
    qfn 'static uint32_t js_object_list_get_hash(' | sed 's/uintptr_t/ureg/g'
    qfn 'static uint32_t get_shape_hash(' | sed 's/uint32_t h,/ureg h,/'
    echo 'static uint32_t vars_mask(uint32_t m) {'; grep -m1 -E '^ *m = .*clz32\(m\)' "$Q"; echo 'return m; }'
    cat <<'EOC'
static uint32_t ref_atom(uint32_t a, uint32_t mask) { return (uint32_t)(a * 0x61c88647u) >> (1 + __builtin_clz(mask + 1)); }
int main(void)
{
    int bad = 0;
    for (uint32_t bits = 1; bits <= 16; bits++)
        for (uint32_t a = 1, mask = (1u << bits) - 1; a < 5000; a++) {
            if ((uint32_t)hash_atom(a ^ 0x5a5a5, mask, 0x5a5a5) != ref_atom(a, mask) && bad++ < 3)
                printf("hash_atom(%u, %u) = %u, not %u\n", a, mask, (unsigned)hash_atom(a, mask, 0), ref_atom(a, mask));
            if (mask > 1 && js_object_list_get_hash((void *)(ureg)a, mask + 1) != ref_atom(a, mask) && bad++ < 3)
                printf("js_object_list_get_hash(%u, %u) wrong\n", a, mask + 1);
            if (get_shape_hash((ureg)a * 0x9e370001u, bits) != (a * 0x9e370001u) >> (32 - bits) && bad++ < 3)
                printf("get_shape_hash(%u bits) of %u wrong\n", bits, a);
        }
    for (uint32_t m = 1; m < 100000; m++)
        if (vars_mask(m) != 0xFFFFFFFFu >> __builtin_clz(m) && bad++ < 3)
            printf("the variable table's mask of %u is %u\n", m, vars_mask(m));
    ureg unmasked = hash_uintptr(51) >> (1 + clz_uintptr(16));     /* (the model itself: the hang's index) */
    return bad || unmasked != 311;
}
EOC
} > "$T/qhash.c"
cc -O2 -w -o "$T/qhash" "$T/qhash.c" 2>"$T/qhash.log" && "$T/qhash" > "$T/qhash.out"
check $? "QuickJS's hash indexes right and in their tables with Emu68's muls.l/lsr.l fault modelled (patch 0007)" \
    "$(head -3 "$T/qhash.out" "$T/qhash.log" 2>/dev/null)"
# (audit desktop2-10) zauth.c: a host's password from the keyring is sent by itself once, for the 17th host and later too
{
    printf '#include <stdio.h>\n#include <string.h>\n'
    awk '/^#define TRIEDMAX/ || /^static char tried\[/ { on = 1 } on { print } /^}/ { if (on && ++k == 2) exit } /^#define/ { on = 0 }' \
        ports/netsurf/zenix/zauth.c
    cat <<'EOC'
int main(void)
{
    char h[20];
    int again = 0, first = 0;
    for (int i = 0; i < 40; i++) {
        snprintf(h, sizeof h, "host%d:80", i);
        first += !was_tried(h);
        tried_add(h);
        for (int k = 0; k < 5; k++) again += !was_tried(h);
    }
    printf("%d first, %d again\n", first, again);
    return first != 40 || again;
}
EOC
} > "$T/tried.c"
cc -o "$T/tried" "$T/tried.c" 2> "$T/tried.log" && "$T/tried" > "$T/tried.out"
check $? "the keyring's web password goes to a host by itself once, 40 hosts in a run" "$(head -3 "$T/tried.out" "$T/tried.log" 2>/dev/null)"
A=${NETSURF_ARCHIVES:-$HOME/.cache/zenix-netsurf}
if [ -f "$A/netsurf-all-3.11.tar.gz" ] && [ -f "$A/netsurf-switch-93d00ff.tar.gz" ] && [ -f "$A/quickjs-ng-0.19.0.tar.gz" ]; then
    mkdir -p "$T/vend/tools" "$T/vend/ports/netsurf"
    cp tools/netsurf-vendor.sh "$T/vend/tools/"
    (cd ports/netsurf && cp -r patches zenix README netsurf.mk "$T/vend/ports/netsurf/" 2>/dev/null)
    (cd "$T/vend" && bash tools/netsurf-vendor.sh "$A/netsurf-all-3.11.tar.gz" "$A/netsurf-switch-93d00ff.tar.gz" \
        "$A/quickjs-ng-0.19.0.tar.gz") > "$T/vend.log" 2>&1 &&
        diff -rq "$T/vend/ports/netsurf/upstream" ports/netsurf/upstream > "$T/vend.diff" &&
        diff -rq "$T/vend/ports/netsurf/gen" ports/netsurf/gen >> "$T/vend.diff"
    check $? "ports/netsurf/upstream and gen are what tools/netsurf-vendor.sh makes from the release archives and the patches" \
        "$(head -3 "$T/vend.diff" 2>/dev/null; tail -2 "$T/vend.log")"
else
    echo "SKIP the vendored tree against netsurf-vendor.sh (no release archives in $A)"
fi
NS=ports/netsurf; U=$NS/upstream
INC=(-I$NS/zenix/shim -I$U/libwapcaplet/include -I$U/libparserutils/include -I$U/libhubbub/include -I$U/libdom/include
     -I$U/libcss/include -I$U/libnsutils/include -I$U/libnsgif/include -I$U/libnsbmp/include)
# (-fno-sanitize=shift-base: libcss's bloom filter shifts 1 into the sign bit, select/bloom.h, met first by elements
# a script made; gcc does what is meant, and upstream's code stays as it is)
CF=(-std=gnu99 -O1 -g -w -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=all
    "-D_ALIGNED=__attribute__((aligned))" -DSTMTEXPR=1)
# (D114) HOST_M32=1 with HOST_OUT: the two front ends for a 32-bit PC without the sanitizers, pointers and QuickJS's
# values as on the Amiga, for MEMSITES' figures (the checks after the build are not run)
[ -n "$HOST_M32" ] && CF=(-m32 -std=gnu99 -O1 -g -w -D_GNU_SOURCE "-D_ALIGNED=__attribute__((aligned))" -DSTMTEXPR=1)
CORE=(-I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$U/netsurf/content/handlers -I$NS/zenix "${INC[@]}"
      -DWITH_BMP -DWITH_GIF -DNETSURF_LOG_LEVEL=WARNING '-DNETSURF_UA_FORMAT_STRING="Mozilla/5.0 (%s) NetSurf/%d.%d"'
      '-DNETSURF_HOMEPAGE="about:welcome"' '-DNETSURF_BUILTIN_LOG_FILTER="(level:WARNING)"'
      '-DNETSURF_BUILTIN_VERBOSE_FILTER="(level:VERBOSE)"')
make -s ns-sources > "$T/list" || { echo "FAIL make ns-sources"; exit 1; }
mkdir -p "$T/o" "$T/nojs" "$T/js" "$T/svg"
n=0
build() {   # LIB FILE [DEFS]: the core's, the stand-in without JavaScript (nojs), JavaScript's (js), a library's
    local d=o; [ "$1" = nojs ] && d=nojs; [ "$1" = js ] || [ "$1" = qjs ] && d=js; [ "$1" = svg ] && d=svg
    local o="$T/$d/$(echo "$2" | tr '/' '_').o" f
    if [ "$1" = core ] || [ "$1" = nojs ]; then
        f=("${CORE[@]}")
        # (section 17: fetch.c registers the http: fetcher as zenith-web's build does, netsurf.mk; the front end
        # without JavaScript answers that call with no fetcher, the one with JavaScript links fetch_http.c)
        case $2 in */content/fetch.c) f+=(-DWITH_CURL) ;; esac
    elif [ "$1" = js ]; then
        f=("${CORE[@]}" -I$NS/gen -I$U)
    elif [ "$1" = qjs ]; then
        f=(-std=gnu11 -D__DJGPP=1 -I$U/quickjs -DQJS_LE_TYPED_ARRAYS)
    elif [ "$1" = svg ]; then           # (section 16: NetSurf's SVG handler, libsvgtiny read with the HTML parser)
        f=("${CORE[@]}" -DSVGTINY_HUBBUB -I$U/libsvgtiny/include -I$U/libsvgtiny/src -I$NS/gen/libsvgtiny)
    else
        read -r -a f <<< "$(grep "^def $1 " "$T/list" | cut -d' ' -f3-)"
        f=(-I$U/$1/src "${f[@]}" "${INC[@]}")
    fi
    cc "${CF[@]}" "${f[@]}" -c "$2" -o "$o" 2>>"$T/cc.log" || { echo "$2" >> "$T/bad"; return 1; }
}
while read -r kind lib file extra; do
    [ "$kind" = src ] || continue
    build "$lib" "$file" "$extra" &
    n=$((n + 1)); [ $((n % 16)) = 0 ] && wait
done < "$T/list"
wait
[ ! -s "$T/bad" ]; check $? "$n upstream files built for the PC" "$(head -3 "$T/bad" 2>/dev/null; grep -m3 error "$T/cc.log")"
cc "${CF[@]}" -I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$NS/zenix "${INC[@]}" \
    -I$U/netsurf/content/handlers -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free -o "$T/browser-host" tools/host/browser-host.c display/ttf/ttf.c $NS/zenix/zsys.c $NS/zenix/zslim.c \
    $NS/zenix/zsvg.c $NS/zenix/zpath.c $NS/zenix/zcssvar.c user/zenc.c "$T"/o/*.o "$T"/nojs/*.o "$T"/svg/*.o -lm 2>"$T/ld.log"
check $? "the headless front end linked" "$(grep -m3 -E 'error|undefined' "$T/ld.log")"
# (D120: the JavaScript part's running CSS animations, zanim.c, beside the core's objects)
JSO=("$T"/o/*.o)
# (D110) saved logins: zlogin.c with zenith-web-js's events, its settings (zset.c on the PC's calls) and the bar and
# keyring stand-ins (tools/host/zlogin-host.c)
cc "${CF[@]}" -DZENIX_HOST -c $NS/zenix/zset.c -o "$T/zset.o" 2>>"$T/ldjs.log"
cc "${CF[@]}" -DHOST_JS "${CORE[@]}" -Idisplay/zt -Idisplay -Iuser -c $NS/zenix/zlogin.c -o "$T/zlogin.o" 2>>"$T/ldjs.log"
cc "${CF[@]}" -Idisplay/zt -Idisplay -Iuser -c tools/host/zlogin-host.c -o "$T/zlogin-host.o" 2>>"$T/ldjs.log"
cc "${CF[@]}" -DHOST_JS -I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include \
    -I$U/netsurf/content/handlers -I$U -I$NS/zenix "${INC[@]}" \
    -Itools/host/net -Idisplay/zt -Idisplay -Inet/http -Iuser/miniz -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free -o "$T/browser-host-js" tools/host/browser-host.c display/ttf/ttf.c $NS/zenix/zjs.c $NS/zenix/zsvg.c $NS/zenix/zpath.c \
    $NS/zenix/zcssvar.c $NS/zenix/zpopup.c $NS/zenix/zjsstore.c $NS/zenix/zsys.c $NS/zenix/fetch_http.c $NS/zenix/zinflate.c user/zcrc.c user/zenc.c net/http/http.c user/miniz/miniz_tinfl.c \
    $NS/zenix/zwebaudio.c tools/host/browser-host-audio.c $NS/zenix/zanim.c \
    "$T/zset.o" "$T/zlogin.o" "$T/zlogin-host.o" "${JSO[@]}" "$T"/js/*.o "$T"/svg/*.o -lm 2>>"$T/ldjs.log"
check $? "the headless front end linked with JavaScript (QuickJS-ng, the back end, zjs.c)" "$(grep -m3 -E 'error|undefined' "$T/ldjs.log")"
[ $fail = 0 ] || exit 1
if [ -n "$HOST_OUT" ]; then             # (D94: tools/browser-render.sh takes the two front ends and stops here)
    mkdir -p "$HOST_OUT" && cp "$T/browser-host" "$T/browser-host-js" "$HOST_OUT/" && cp $NS/gen/Messages "$HOST_OUT/"
    exit $?
fi
R=$U/netsurf/resources
cp $NS/gen/Messages "$T/Messages"
P="$T/pages"; mkdir -p "$P"; cp tools/tests/browser/*.html tools/tests/browser/*.css "$P/"
python3 -c 'from PIL import Image; Image.new("RGB",(48,48),(250,250,40)).save("'"$P"'/pic.gif")' 2>/dev/null
ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/index.html" 800 > "$T/out.txt" 2> "$T/err.txt"
check $? "the test page loaded and drawn with status 0" "$(tail -3 "$T/err.txt")"
grep -q '^done$' "$T/out.txt"; check $? "the drawing ended"
python3 - "$T/out.txt" <<'EOP'
import re, sys
lines = open(sys.argv[1], encoding="utf-8").read().split("\n")
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
texts = [(int(m[1]), int(m[2]), m[6]) for m in (re.match(r"text (-?\d+) (-?\d+) (\d+) (\d+) (\w+) '(.*)'$", l) for l in lines) if m]
rects = [(int(a), int(b), int(c), int(d), col) for a, b, c, d, col in (l.split()[1:] for l in lines if l.startswith("rect "))]
def rect(col): return [r for r in rects if r[4] == col]
check("title Zenix browser test" in lines, "the title")
alltext = " ".join(t[2] for t in texts)
check("Räksmörgås," in alltext and "ÅÄÖ:" in alltext, "the Swedish letters as UTF-8")
ent = [t for t in texts if t[2] == "Entities:"]
eline = "".join(t[2] for t in sorted(t for t in texts if ent and t[1] == ent[0][1]))
check("äöå" in eline and "é—♥" in eline and "\U0001D538" in eline and "☺" in eline,
      "named entities through the re-packed table (äöå, é—♥, 𝔸 past 0xFFFF) and a numeric one: %r" % eline)
fl = rect("c03030")
check(len(fl) >= 1 and fl[0][0] == 8 and fl[0][2] - fl[0][0] == 120 and fl[0][3] - fl[0][1] == 80, "the float: 120 x 80 at the left margin %s" % fl[:1])
beside = [t for t in texts if t[2].startswith("Räksmörgås")]
check(fl and beside and beside[0][0] >= fl[0][2] + 10 and fl[0][1] <= beside[0][1] <= fl[0][3], "the paragraph beside the float %s" % beside[:1])
a, b, c = rect("3070c0"), rect("30a050"), rect("e08020")
ok = a and b and c and a[0][1] == b[0][1] == c[0][1] and a[0][0] < b[0][0] < c[0][0] and abs((a[0][2]-a[0][0]) - (c[0][2]-c[0][0])) <= 1
check(bool(ok), "the flex items in one row, equally wide %s" % [a[:1], b[:1], c[:1]])
check(ok and a[0][1] >= fl[0][3], "the flex row below the float (clear: both)")
y = rect("f0e040")
names = [t for t in texts if t[2] in ("Namn", "Värde", "Ett", "Två")]
check(len(y) == 1 and len(names) >= 4, "the table: its cells and its coloured cell %s" % y)
hdr = [t for t in texts if t[2] == "Namn"]; row1 = [t for t in texts if t[2] == "Ett" and t[1] > (a[0][3] if a else 0)]
check(hdr and row1 and row1[0][1] > hdr[0][1] and row1[0][0] == hdr[0][0], "the table's rows one below the other")
bm = [l for l in lines if l.startswith("bitmap ")]
check(any(l.endswith("fafa28") for l in bm), "the GIF decoded (its colour): %s" % bm[:3])
ext = [l for l in lines if l.startswith("extent ")]
check(ext and int(ext[0].split()[2]) > 900, "the page taller than the window (the spacer): %s" % ext[:1])
bot = rect("6040a0")
check(bool(bot) and bot[0][1] > 600, "the bottom block below the first screen %s" % bot[:1])
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# patch 0042 (found on the PiStorm 2026-12-22, Hacker News): a cell whose <a> is split around a block (the vote arrow)
# adds no empty lines, so the row stays the arrow's height and the title's line is level with the rank's
ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/hnrow.html" 800 > "$T/hn.txt" 2>/dev/null
r=$(awk "/^text .* '1\\.'$/{a=\$3} /^text .* 'Rank and title'$/{b=\$3} END{print a, b}" "$T/hn.txt")
set -- $r; [ -n "$1" ] && [ -n "$2" ] && [ $(( $2 - $1 )) -le 2 ] && [ $(( $1 - $2 )) -le 2 ]
check $? "a vote arrow's row: the rank and the title on one line (y $r)"
# DESIGN D85: a page drawn after zenith-web's slimming (zslim.c: libcss's data, and the attributes and text nothing
# reads, let go while the boxes are built and after; laid out again from the boxes at another width) is drawn exactly
# as without it: every test page, and a copy of aminet.net's front page (fetched now, never kept; SKIP without network)
for pg in "$P"/*.html; do
    ZSLIM_OFF=1 ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$pg" 800 2>/dev/null | grep -v '^slimmed' > "$T/off.txt"
    ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$pg" 800 2>"$T/slim.err" | grep -v '^slimmed' > "$T/on.txt"
    cmp -s "$T/off.txt" "$T/on.txt" && grep -q '^done$' "$T/on.txt" || echo "$(basename "$pg") $(head -2 "$T/slim.err")" >> "$T/slimbad"
done
[ ! -s "$T/slimbad" ]; check $? "every test page drawn the same with the slimming (D85)" "$(head -3 "$T/slimbad" 2>/dev/null)"
if curl -sfL --max-time 60 -A 'Mozilla/5.0 (compatible; zenix-browser-test)' -o "$P/aminet-copy.html" https://aminet.net/; then
    ZSLIM_OFF=1 ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/aminet-copy.html" 1000 2>/dev/null | grep -v '^slimmed' > "$T/off.txt"
    ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/aminet-copy.html" 1000 2>"$T/slim.err" > "$T/on.txt"
    n=$(sed -n 's/^slimmed //p' "$T/on.txt"); grep -v '^slimmed' "$T/on.txt" > "$T/on2.txt"
    cmp -s "$T/off.txt" "$T/on2.txt" && grep -q '^done$' "$T/on2.txt" && [ "$(grep -c '^text' "$T/on2.txt")" -gt 1000 ]
    check $? "aminet.net's front page drawn the same with the slimming ($(grep -c '^text' "$T/on2.txt") texts)" "$(head -3 "$T/slim.err")"
else
    echo "SKIP aminet.net's front page (no network)"
fi
# step 3: JavaScript (zenith-web-js's engine). A run: the page, its environment; the drawing's lines into a file
js() {   # NAME PAGE [VAR=VALUE...]
    local n=$1 pg=$2; shift 2
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" "$@" timeout 120 "$T/browser-host-js" "$PWD/$R" "${BASE:-file://$P}/$pg" 800 \
        > "$T/js-$n.txt" 2> "$T/js-$n.err"
}
cp tools/tests/browser/js*.html tools/tests/browser/get.html "$P/"
js page js.html WAIT=2500 "CLICK=Tryck h"; check $? "the script page loaded with JavaScript, a button clicked" "$(tail -3 "$T/js-page.err")"
js form jsform.html CLICK=Skicka; check $? "the script form loaded, its button clicked" "$(tail -3 "$T/js-form.err")"
js form2 jsform.html "CLICKXY=100 85" TYPE=ra CLICK=Skicka WAIT=500; check $? "the script form typed into and sent" "$(tail -3 "$T/js-form2.err")"
js loop jsloop.html ZJS_LIMIT=1000; check $? "the runaway script's page loaded" "$(tail -3 "$T/js-loop.err")"
js esc jsloop.html ESC=1; check $? "the runaway script's page loaded, Esc pressed" "$(tail -3 "$T/js-esc.err")"
js mem jsmem.html ZJS_CAP=1024; check $? "the hungry script's page loaded" "$(tail -3 "$T/js-mem.err")"
js low js.html FREEKB=600; check $? "the script page loaded with 600 KB free" "$(tail -3 "$T/js-low.err")"
js class jsclass.html WAIT=1000; check $? "the class page loaded" "$(tail -3 "$T/js-class.err")"
js fit jscanvasfit.html SCALE=150 WAIT=500; check $? "the canvas-fitting page loaded at 1.5x" "$(tail -3 "$T/js-fit.err")"
js svg jssvg.html WAIT=500; check $? "the SVG page loaded (inline <svg>, one made by its script)" "$(tail -3 "$T/js-svg.err")"
js anim jsanim.html REDRAW=1300; check $? "the animations page loaded (D107: CSS animations run)" "$(tail -3 "$T/js-anim.err")"
ASAN_OPTIONS=detect_leaks=0 HOME="$T" "$T/browser-host" "$PWD/$R" "file://$P/jsanim.html" 800 > "$T/js-animoff.txt" 2> "$T/js-animoff.err"
ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZTURN=1 KNOCKOUT=1 "$T/browser-host" "$PWD/$R" "file://$P/jsturn.html" 800 > "$T/js-turn.txt" 2> "$T/js-turn.err"
ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/js.html" 800 > "$T/js-off.txt" 2> "$T/js-off.err"
check $? "the script page loaded without JavaScript" "$(tail -3 "$T/js-off.err")"
python3 - "$T" <<'EOP'
import re, sys
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def run(n):
    lines = open("%s/js-%s.txt" % (t, n), encoding="utf-8", errors="replace").read().split("\n")
    first = lines[:lines.index("done")] if "done" in lines else lines
    after = lines[lines.index("redraw"):] if "redraw" in lines else []
    return lines, first, after
def texts(ls): return [m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in ls) if m]
def has(ls, line): return line in ls
import os
check(any(f.startswith("runtime-") and f.endswith(".bc") for f in os.listdir(t + "/.cache/zenith-web")),
      "runtime.js's bytecode kept in ~/.cache/zenith-web")
L, F, A = run("page")
tf = texts(F)
check("Skrivet av skriptet" in tf and any(l.startswith("rect 8 ") and l.endswith("40a040") for l in F),
      "document.write: its block drawn in the page %s" % tf[:4])
check("Ändrad av skriptet" in tf and "Ursprunglig text" not in tf, "getElementById + textContent: the text changed")
check("Ny ruta" in tf and "Gammal ruta" not in tf and any(l.endswith("2050c0") for l in F), "innerHTML: the new block drawn")
check("Utan skript" not in tf, "<noscript> not shown with JavaScript on")
check("title Timer ran" in L and "timer" in tf, "setTimeout: the timer ran after the load (the title and the field)")
check("title Clicked" in L and "tryckt" in texts(A), "the button's click handler ran (the title and the field)")
check("Timern gick" in tf and any(l.endswith("e07010") for l in F) and "Väntar på timern" not in "".join(tf),
      "the timer's change after the load drawn (the re-layout)")
check("Tryckt" in texts(A) and any(l.endswith("c02080") for l in A) and not any(l.endswith("c02080") for l in F),
      "the click's change after the load drawn (the re-layout)")
L, F, A = run("form")
check("title Name too short" in L and "Minst tre tecken" in texts(A) and "title Search page" not in L,
      "the form checked by its script: a short name refused, nothing sent")
L, F, A = run("form2")
check("abra" in texts(L) and "title Search page" in L,
      "the form typed into (no rebuild under the caret) and sent by its script (a relative location.href)")
L, F, A = run("loop")
check(any("js: a script stopped after" in l and "the time limit" in l for l in L) and "jsevent 1" in L,
      "a runaway loop stopped by the time limit %s" % [l for l in L if l.startswith("log js: a script")])
check("Efter skriptet" in texts(F) and any(l.endswith("208080") for l in F), "the page after the runaway loop drawn")
L, F, A = run("esc")
check(any("js: a script stopped after" in l and "(Esc)" in l for l in L) and "jsevent 2" in L, "a running script stopped by Esc")
L, F, A = run("mem")
by = [int(l.split()[1]) for l in L if l.startswith("jsbytes ")]
check("jsevent 3" in L and by and by[0] <= 1024 * 1024 and "Slut" in texts(F),
      "a script held to the heap's cap (1024 KB: %s bytes), the page goes on" % by)
L, F, A = run("svg")
paths = [l.split() for l in L if l.startswith("path ")]
check(any(p[4] == "1000000" for p in paths) and any(p[4] == "c02020" for p in paths),
      "inline <svg> drawn: the filled square and the red circle %s" % paths[:3])
check(any(p[4] == "b030c0" for p in paths),
      "an <svg> a script made (as Lucide does) drawn, its currentColor the text's colour %s" % paths)
L, F, A = run("low")
check("jsevent 4" in L and "Ursprunglig text" in texts(F) and "Skrivet av skriptet" not in texts(F),
      "too little memory free for the scripts: the page shown without them, the reason given (no crash)")
L, F, A = run("anim")                   # (D107) CSS animations run in zenith-web-js
def tx(ls, s): return [int(m.group(1)) for m in (re.match(r"text (-?\d+) -?\d+ \d+ \d+ \w+ '" + s + "'$", l) for l in ls) if m]
check("Fading in" not in texts(F) and "Fading in" in texts(A) and "Waiting" not in texts(F) + texts(A),
      "an animation from opacity 0 hidden at its start, shown at its end; one waiting its delay hidden (fill backwards)")
xf, xa = tx(F, "Sliding in"), tx(A, "Sliding in")
check(not xf and xa and -150 < xa[0] < 0, "a slide-in out of sight (200 pixels left) at its start, part way in at 1.3 s %s %s" % (xf, xa))
check("S" in texts(A) and "g" in texts(A) and "Pulsing" in texts(A),
      "endless ones drawn as they run: a turn (its letters each turned), a pulse")
L3 = open("%s/js-turn.txt" % t, encoding="utf-8").read().split("\n")   # (D107) turned text, one run
tt = [L3[i + 1] for i, l in enumerate(L3[:-1]) if l.startswith("turn ")]
check(any(l.endswith("'Turned 30 degrees'") for l in tt) and any(l.endswith("'Upside down'") for l in tt) and
      "turn 30" in L3 and "turn 270" in L3 and "turn 180" in L3,
      "a turned box's text given to the front end as one run with its angle, through the knockout plotter %s" % tt[:2])
L2 = open("%s/js-animoff.txt" % t, encoding="utf-8").read().split("\n")
check("Fading in" in texts(L2) and "Waiting" in texts(L2) and tx(L2, "Sliding in") == [8],
      "without JavaScript none run: each at its end state or its own style %s" % tx(L2, "Sliding in"))
L = open("%s/js-off.txt" % t, encoding="utf-8").read().split("\n")
check("Utan skript" in texts(L) and "Ursprunglig text" in texts(L) and "Skrivet av skriptet" not in texts(L),
      "without JavaScript: <noscript> shown, no script ran")
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# section 17: logins by script, as the partner's sites make them (generic pages, tools/tests/browser/js{login,formdata,
# app}.html, no site's code), against a pretend site on the PC (tools/browser-login-server.py: fake users) over plain
# HTTP through zenith-web's own fetcher; STEPS is what the user does (a field clicked, typed into, Return or a click)
mkdir -p "$T/login"; mkfifo "$T/login/in"
python3 -I tools/browser-login-server.py "$T/login" "$P" < "$T/login/in" & LSP=$!
exec 7> "$T/login/in"
for _ in $(seq 50); do [ -s "$T/login/port" ] && break; sleep 0.1; done
LP=$(cat "$T/login/port" 2>/dev/null)
login() {   # NAME PATH STEPS: a fresh home (no cookies), the run's lines into login-NAME.txt, the server's into .log
    local n=$1 pg=$2; rm -rf "$T/lhome"; mkdir -p "$T/lhome"; : > "$T/login/http.log"
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T/lhome" STEPS="$3" WAIT=300 timeout 120 "$T/browser-host-js" "$PWD/$R" \
        "http://127.0.0.1:$LP/$pg" 800 > "$T/login-$n.txt" 2> "$T/login-$n.err"
    local r=$?; cp "$T/login/http.log" "$T/login-$n.log"; return $r
}
# (round 14) an https fetch whose TLS helper waits for the random pool (a new machine without a seed file): the status
# line says so and how to help, and when the time limit passes the error says why (a stand-in tlspipe that only waits)
printf '#!/bin/sh\necho "info waiting for the random pool (type on the keyboard or move the mouse)"\nexec sleep 20\n' > "$T/faketls"
chmod +x "$T/faketls"
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZHOST_TLSPIPE="$T/faketls" ZTLS_MS=1500 STATUS=1 WAIT=300 timeout 60 \
    "$T/browser-host-js" "$PWD/$R" "https://127.0.0.1:$LP/x.html" 800 > "$T/pool.txt" 2>&1
grep -q '^status TLS with 127.0.0.1 waits for the random pool: type about 130 keys or move the mouse' "$T/pool.txt" &&
    grep -q 'TLS could not start: the random pool is still empty' "$T/pool.txt"
check $? "TLS waiting for the random pool: said in the status line, and why it failed when the time ran out" \
    "$(grep -m3 'status\|random' "$T/pool.txt")"
pkill -f "$T/faketls" 2>/dev/null
# (round 14) TLS sessions kept across helpers: a stand-in tlspipe -r that records the line it is given and hands back
# a session; three pictures from one https server (at most two handshakes at once): the third gets the session
cat > "$T/fakesess" <<'EOS'
#!/bin/sh
IFS= read -r l; n=$$; echo "$l" > "$FAKEDIR/given.$n"
echo "session new 0303cca820$(printf '%064d' 7)$(printf '%096d' 9)"; sleep 1; echo "error TLS: a stand-in"
EOS
chmod +x "$T/fakesess"; mkdir -p "$T/fs"; rm -f "$T"/fs/given.*
printf '<p><img src="https://127.0.0.1:%s/a.png"><img src="https://127.0.0.1:%s/b.png"><img src="https://127.0.0.1:%s/c.png"></p>' \
    "$LP" "$LP" "$LP" > "$T/sess.html"
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZHOST_TLSPIPE="$T/fakesess" FAKEDIR="$T/fs" WAIT=300 timeout 60 \
    "$T/browser-host-js" "$PWD/$R" "file://$T/sess.html" 800 > "$T/sess.txt" 2>&1
given=$(cat "$T"/fs/given.* 2>/dev/null | sort | uniq -c | tr -s ' ' | tr '\n' ';')
cat "$T"/fs/given.* 2>/dev/null | grep -qx "session 0303cca820$(printf '%064d' 7)$(printf '%096d' 9)" &&
    grep -qx none "$T"/fs/given.* && grep -q 'TLS session new (kept)' "$T/sess.txt"
check $? "TLS sessions kept across tlspipe helpers: the first given none, a later one the session handed back ($given)"
login prop jslogin.html "xy 40 110|type hemligt1|key ret|wait 1000"
check $? "an onsubmit property's login page: the password typed, Return pressed" "$(tail -3 "$T/login-prop.err")"
login click jslogin.html "xy 40 110|type hemligt1|click Logga in|wait 1000"
check $? "an onsubmit property's login page: the password typed, the button clicked" "$(tail -3 "$T/login-click.err")"
login fd form/jsformdata.html "xy 40 110|type hemligt1|key ret|wait 1000"
check $? "a submit listener's login page (FormData, then location.replace): Return pressed" "$(tail -3 "$T/login-fd.err")"
login app app/jsapp.html "xy 40 70|type testare|key ret|wait 300|xy 40 110|type hemligt1|wait 300|key ret|wait 1000"
check $? "a script-made login form (React's way): both fields typed, Return pressed" "$(tail -3 "$T/login-app.err")"
login bad app/jsapp.html "xy 40 70|type testare|xy 40 110|type fel|wait 300|click Logga in|wait 1000"
check $? "the script-made login form with a wrong password" "$(tail -3 "$T/login-bad.err")"
# (D116, patch 0038) a page's scripts read its own address while it loads: location.search and document.URL of the
# second page, reached by a link (the window still showed the first: they read the first page's address)
printf '<!DOCTYPE html><html><head><title>A</title></head><body><a href="locb.html?x=1">go</a></body></html>' > "$P/loca.html"
printf '<!DOCTYPE html><html><head><title>B</title><script>document.title = "S[" + location.search + "] U[" + document.URL.split("/").pop() + "]";</script></head><body>b</body></html>' > "$P/locb.html"
login loc loca.html "click go|wait 500"
grep -q '^title S\[?x=1\] U\[locb.html?x=1\]' "$T/login-loc.txt"
check $? "a loading page's location.search and document.URL are its own, not the page before's" "$(grep '^title' "$T/login-loc.txt" | tail -1)"
# (2026-12-24) -v's "done, N bytes" counts a gzip-coded page's bytes too, unpacked (it said 0: Aminet, GitHub)
sz=$(stat -c %s "$P/gzip.html")
for w in packed/gzip.html gzip.html; do
    login size "$w" "wait 200"
    n=$(sed -n 's|.*fetch http://127[^ ]*/gzip.html: done, \([0-9]*\) bytes.*|\1|p' "$T/login-size.txt" "$T/login-size.err")
    [ "$n" = "$sz" ] && grep -q '^title Packed page' "$T/login-size.txt"
    check $? "a fetched page's bytes counted: /$w $n of $sz"
done
# (D110, docs/d110-web-options.md 10) saved logins: a plain form (tools/tests/browser/login.html) sent natively, the
# bar answered by a step ("answer N"); the stand-in keyring (tools/host/zlogin-host.c) in $T/fakekr, outside the home
# (kept across these runs): a password found under the home is a leak
rm -rf "$T/dhome" "$T/fakekr"; mkdir -p "$T/dhome"
dlogin() {   # NAME PATH STEPS [VAR=VALUE...]
    local n=$1 pg=$2 st=$3; shift 3; : > "$T/login/http.log"
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T/dhome" FAKE_KEYRING="$T/fakekr" "$@" STEPS="$st" WAIT=300 timeout 120 \
        "$T/browser-host-js" "$PWD/$R" "http://127.0.0.1:$LP/$pg" 800 > "$T/dl-$n.txt" 2> "$T/dl-$n.err"
    local r=$?; cp "$T/login/http.log" "$T/dl-$n.log"; return $r
}
dlogin save login.html "xy 40 70|type alice|xy 40 110|type made-up-pw-1|key ret|wait 1000|answer 0"
check $? "saved logins: a plain form sent, Save" "$(tail -3 "$T/dl-save.err")"
dlogin fill login.html "answer 0|wait 300|click Log in|wait 1000"
check $? "saved logins: the next visit, Fill in, the form sent" "$(tail -3 "$T/dl-fill.err")"
# (audit desktop2-06) the offer is this page's: after a link to another site, whose script makes a login form later, its
# button is gone; it used to fill that form with this site's password
sed "s|</form>|</form><a href=\"http://localhost:$LP/loginlate.html\" style=\"position:absolute;top:200px;left:20px\">Elsewhere</a>|" \
    "$P/login.html" > "$P/loginlink.html"
printf '%s' '<!DOCTYPE html><html><head><title>Late</title></head><body><div id="d">LATEPAGE</div><script>setTimeout(function () {
document.getElementById("d").innerHTML = "<form method=post action=/native/login><input name=name type=text><input name=pw type=password><button type=submit>Log in</button></form>"; }, 300);</script></body></html>' > "$P/loginlate.html"
dlogin away loginlink.html "click Elsewhere|wait 1500|answer 0|wait 300|click Log in|wait 800"
grep -q '^bar Fill in the saved login for 127.0.0.1' "$T/dl-away.txt" && grep -q '/loginlate.html' "$T/dl-away.log" &&
    grep -q '^bar off' "$T/dl-away.txt" && grep -q '^no question' "$T/dl-away.txt" && ! grep -q 'made-up-pw' "$T/dl-away.log" &&
    grep -q '^POST /native/login' "$T/dl-away.log"
check $? "saved logins: another site's page never gets the password offered at this one" "$(tail -3 "$T/dl-away.txt" "$T/dl-away.log" | tr '\n' ' ')"
dlogin update login.html "answer 1|xy 40 70|type alice|xy 40 110|type made-up-pw-2|key ret|wait 1000|answer 0"
check $? "saved logins: another password for the same user, Update" "$(tail -3 "$T/dl-update.err")"
dlogin never login.html "answer 1|xy 40 70|type bob|xy 40 110|type made-up-pw-3|key ret|wait 1000|answer 1"
check $? "saved logins: Never for this site" "$(tail -3 "$T/dl-never.err")"
dlogin never2 login.html "answer 1|xy 40 70|type carl|xy 40 110|type made-up-pw-4|key ret|wait 1000"
check $? "saved logins: the site never asked again" "$(tail -3 "$T/dl-never2.err")"
dlogin get loginget.html "xy 40 70|type dave|xy 40 110|type made-up-pw-5|key ret|wait 1000"
check $? "saved logins: a form sent with GET" "$(tail -3 "$T/dl-get.err")"
rm -f "$T/dhome/.config/zenith-web/logins-never"
dlogin locked login.html "xy 40 70|type erik|xy 40 110|type made-up-pw-6|key ret|wait 1000" FAKE_KEYRING_STATE=locked
check $? "saved logins: a locked keyring" "$(tail -3 "$T/dl-locked.err")"
exec 7>&-; wait $LSP
python3 - "$T" <<'EOP'
import os, re, sys
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def run(n):
    ls = open("%s/login-%s.txt" % (t, n), encoding="utf-8", errors="replace").read().split("\n")
    after = ls[ls.index("steps done"):] if "steps done" in ls else []
    tx = [m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in after) if m]
    log = open("%s/login-%s.log" % (t, n), encoding="utf-8").read().split("\n")
    return tx, log
for n, how in (("prop", "Return in the password field"), ("click", "the submit button clicked")):
    tx, log = run(n)
    posts = [l for l in log if l.startswith("POST ")]
    check(len(posts) == 1 and posts[0].startswith("POST /api/login 200 ct=1 ") and "type=application/json " in posts[0]
          and '"password":"hemligt1"' in posts[0],
          "%s: the onsubmit property ran once, its fetch posted JSON with one Content-Type %s" % (how, posts))
    check(not [l for l in log if l.startswith("GET /jslogin.html")][1:],
          "%s: the form was not also sent natively (the page not loaded again)" % how)
    check(any(l.startswith("GET /api/me 200 ") and "cookie=sid=" in l for l in log) and
          "Inloggad som Testa Testsson" in tx, "%s: the session cookie sent back, the user shown %s" % (how, tx[-1:]))
tx, log = run("fd")
posts = [l for l in log if l.startswith("POST ")]
check(len(posts) == 1 and posts[0].startswith("POST /form/login 200 ct=1 ") and
      "token=t0k3n&email=testare&password=hemligt1" in posts[0],
      "FormData posted once by the submit listener (the hidden token, X-Requested-With, Accept) %s" % posts)
check(any(l.startswith("GET /form/welcome.html 200 ") and "cookie=sid=" in l for l in log) and
      "lkommen Testa Testsson" in tx, "location.replace to the next page, the session cookie sent: %s" % tx[:3])
tx, log = run("app")
posts = [l for l in log if l.startswith("POST ")]
check(len(posts) == 1 and posts[0].startswith("POST /app/api/login 200 ct=1 "),
      "the script-made form: Return with its button disabled sent nothing, then one login %s" % posts)
check(any(l.startswith("GET /app/api/me 200 ") and "cookie=app=" in l for l in log),
      "the folder's cookie (Path=/app/, SameSite=Strict, the server's own port) sent back")
check("Hej Testa Testsson (15 input)" in tx,
      "the user shown; one input event a key (a script writing a field back fires none) %s" % tx[-1:])
tx, log = run("bad")
check("Fel: Wrong name or password" in tx, "a 401 without a login asked for reaches the script's fetch %s" % tx[-1:])
# (D110) saved logins
def out(n):
    return open("%s/dl-%s.txt" % (t, n), encoding="utf-8", errors="replace").read()
def hlog(n):
    return open("%s/dl-%s.log" % (t, n), encoding="utf-8", errors="replace").read()
kr = lambda: open("%s/fakekr" % t).read() if os.path.exists("%s/fakekr" % t) else ""
prop = open("%s/login-prop.txt" % t, encoding="utf-8", errors="replace").read()
check(re.search(r"login form at 127\.0\.0\.1:\d+: save asked", prop) is not None,
      "a script's login (onsubmit cancels, fetch posts) is noticed: Save asked")
o = out("save")
check("bar Save the password for alice at 127.0.0.1" in o and "(This page is not secure.)" in o and
      "| Save | Never for this site | Not now" in o, "Save asked, the page said not secure (http)")
check("keyring put web-form-http alice 127.0.0.1:" in o and re.search(r"login form at 127\.0\.0\.1:\d+: saved", o),
      "Save: the keyring has web-form-http / alice / HOST:PORT")
o = out("fill")
check("Fill in the saved login for 127.0.0.1:" in o and "| alice | Not now" in o and "login form at 127.0.0.1" in o and ": filled" in o,
      "the next visit (http): the bar offers alice, filled on the click")
check("POST /native/login 200" in hlog("fill") and "name=alice&pw=made-up-pw-1" in hlog("fill"),
      "the filled form sent the saved user and password")
o = out("update")
check("Update the saved password for alice" in o and "\tmade-up-pw-2" in kr() and "made-up-pw-1" not in kr(),
      "another password for alice: Update asked, the keyring's entry changed")
o = out("never")
check(re.search(r"login form at 127\.0\.0\.1:\d+: never", o) is not None, "Never for this site chosen")
o = out("never2")
check("never asked (the list)" in o and "Save the password" not in o, "that site is not asked again")
o = out("get")
check("sent with GET, not saved" in o and "history hides" in o, "a GET login: not saved, kept out of the history")
o = out("locked")
check("the keyring is locked" in o and "Passwords can't be saved" in o and "Fill in" not in o,
      "a locked keyring: said once, nothing saved or offered")
import subprocess
leak = subprocess.run(["grep", "-rl", "made-up-pw", "%s/dhome" % t], capture_output=True, text=True).stdout.strip()
check(leak == "", "no password in any file of the home (the keyring holds them) %s" % leak)
logl = [l for n in ("save", "fill", "update", "never", "never2", "get", "locked") for l in out(n).split("\n")
        if l.startswith("log ")]
check(not [l for l in logl if "made-up-pw" in l], "no password in the browser's log lines")
check(not [l for l in logl if "login form" in l and ("alice" in l or "bob" in l)], "the login lines name no user")
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# the partner's sites and Aminet (section 14): copies fetched now (tools/browser-sites.py: never in the repository),
# their root-absolute links made relative for file://; no internet: SKIP
if python3 tools/browser-sites.py fetch "$T/sites" 2>"$T/sites.err"; then
    python3 tools/browser-sites.py files "$T/sites"
    F=$T/sites/files
    site() {   # NAME PAGE [VAR=VALUE...]
        local n=$1 pg=$2; shift 2
        env ASAN_OPTIONS=detect_leaks=0 HOME="$T" "$@" timeout 300 "$T/browser-host-js" "$PWD/$R" "file://$F/$pg" 800 \
            > "$T/site-$n.txt" 2> "$T/site-$n.err"
    }
    site lg bytebandit.xyz/lastguide/index.html ZJS_CAP=65536 WAIT=8000; check $? "lastguide's copy loaded (React, a 525 KB module)" "$(tail -3 "$T/site-lg.err")"
    site sal bytebandit.xyz/salary/index.html WAIT=4000; check $? "salary's copy loaded" "$(tail -3 "$T/site-sal.err")"
    site dp droppoint.se/login.html WAIT=3000; check $? "droppoint.se's login page loaded" "$(tail -3 "$T/site-dp.err")"
    site am aminet.net/index.html; check $? "Aminet's front page loaded (with JavaScript)" "$(tail -3 "$T/site-am.err")"
    ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$F/aminet.net/index.html" 800 > "$T/site-am0.txt" 2>"$T/site-am0.err"
    check $? "Aminet's front page loaded (without JavaScript)" "$(tail -3 "$T/site-am0.err")"
    python3 - "$T" <<'EOP'
import re, sys
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def lines(n): return open("%s/site-%s.txt" % (t, n), encoding="utf-8", errors="replace").read().split("\n")
def texts(ls): return [m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in ls) if m]
L = lines("lg"); tx = texts(L)
peak = [l for l in L if "runtime gone" in l]
check("title Lastguide" in L and "Lastguide" in tx and len(tx) >= 3 and "jsevent 0" in L,
      "lastguide: React drew its first screen %s; %s" % (tx[:4], peak))
L = lines("sal"); tx = texts(L)
check("title Salary Tracker Pro" in L and "Login" in tx and "jsevent 0" in L, "salary: its login view, its scripts ran")
# (section 16: its login box in a fixed full-window flex overlay, centred both ways: patch 0005)
box = [list(map(int, l.split()[1:5])) for l in L if l.startswith(("rect ", "pbox ")) and l.endswith(" ffffff")]
box = [b for b in box if b[2] - b[0] > 300 and b[3] - b[1] > 150][:1]
check(bool(box) and abs(box[0][0] - (800 - box[0][2])) <= 2 and abs(box[0][1] - (600 - box[0][3])) <= 2,
      "salary: the login box centred in the window (flex justify-content and align-items) %s" % box)
L = lines("dp"); tx = texts(L)
check("title DropPoint" in L and "Log In" in tx and "Password" in tx and "jsevent 0" in L,
      "droppoint.se: its login form, its 8 scripts ran")
check(any(l.startswith("path ") for l in L), "droppoint.se: its Lucide icon (an <svg> its script made) drawn")
for n in ("am", "am0"):
    L = lines(n); tx = texts(L)
    ext = [int(l.split()[2]) for l in L if l.startswith("extent ")]
    check(any(x.startswith("Aminet - ") for x in [l[6:] for l in L if l.startswith("title ")]) and len(tx) > 1000 and ext
          and ext[0] > 5000, "Aminet's front page: %d texts, %s tall (%s)" % (len(tx), ext[:1], "JavaScript" if n == "am" else "none"))
sys.exit(1 if fails else 0)
EOP
    [ $? = 0 ] || fail=1
else
    echo "SKIP the sites' copies (no internet on the PC: $(head -1 "$T/sites.err"))"
fi
# DESIGN D90 step 4 (docs/d90-modern-web.md sections 8, 9, 12): canvas 2D and Web Audio. canvas.html draws its
# canvas and checks it with getImageData (its text says "Canvas PASS"); the drawn picture is the canvas, its first
# pixel the background, at the canvas's CSS size (128 x 96 for 64 x 48). audio.html plays a 441 Hz square wave
# through a ScriptProcessorNode: the host's sound (tools/host/browser-host-audio.c) counts what reached it: frames,
# both channels (0.5 and 0.25: about 63 + 31 a frame), 882 sign changes a second. NOSOUND=1: the stream refused, the
# context plays silently and the page still runs. And a page whose <meta charset> comes after its first 512 bytes
# (the parser starts again with a new document): its script works on that document (patch 0011).
cp tools/tests/browser/canvas.html tools/tests/browser/audio.html "$P/"
pad=$(printf '%0600d' 0)
printf '<!DOCTYPE html>\n<!-- %s -->\n<html><head><meta charset="utf-8"><title>Late</title></head><body><p id="r">waiting</p><script>document.getElementById("r").textContent = "R\xc3\xa4n";</script></body></html>\n' "$pad" > "$P/latemeta.html"
js canvas canvas.html WAIT=1000; check $? "the canvas page loaded" "$(tail -3 "$T/js-canvas.err")"
js audio audio.html WAIT=1500; check $? "the audio page loaded" "$(tail -3 "$T/js-audio.err")"
js nosound audio.html WAIT=1500 NOSOUND=1; check $? "the audio page loaded with no sound to be had" "$(tail -3 "$T/js-nosound.err")"
js late latemeta.html WAIT=500; check $? "the late-charset page loaded" "$(tail -3 "$T/js-late.err")"
# D103 (patch 0030): the sound first. With the sound behind (AUDIOBEHIND=1) requestAnimationFrame's frames wait for it,
# one each 2 s at the most; as usual they run
cp tools/tests/browser/soundfirst.html "$P/"
js sfirst soundfirst.html WAIT=3500; check $? "the sound-first page loaded" "$(tail -3 "$T/js-sfirst.err")"
js sbehind soundfirst.html WAIT=5000 AUDIOBEHIND=1; check $? "the sound-first page loaded with its sound behind" "$(tail -3 "$T/js-sbehind.err")"
fr() { sed -n "s/^text .* 'Frames \([0-9]*\)'$/\1/p" "$T/js-$1.txt" | tail -1; }
a=$(fr sfirst); b=$(fr sbehind)
[ -n "$a" ] && [ -n "$b" ] && [ "$a" -ge 20 ] && [ "$b" -le 3 ]
check $? "a page's frames wait while its sound is behind (patch 0030): $a frames in 3 s as usual, $b with the sound behind"
python3 - "$T" <<'EOP'
import re, sys
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def lines(n): return open("%s/js-%s.txt" % (t, n), encoding="utf-8", errors="replace").read().split("\n")
def texts(ls): return [m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in ls) if m]
L = lines("canvas"); tx = texts(L)
check("Canvas PASS" in tx, "canvas 2D: fillRect, a path, an arc, a clip, putImageData, globalAlpha read back right %s" %
      [x for x in tx if x.startswith("Canvas")])
bm = [l.split() for l in L if l.startswith("bitmap ")]
check(any(b[3:6] == ["128", "96", "e08020"] for b in bm), "the canvas drawn in the page at its CSS size, its pixels "
      "the canvas's %s" % bm[:2])
L = lines("audio"); tx = texts(L)
a = [list(map(int, l.split()[1:])) for l in L if l.startswith("audio ")]
check("Audio playing 22050" in tx and any("audio: a stream at 22050 Hz" in l for l in L),
      "Web Audio: an AudioContext at the stream's rate, running %s" % [x for x in tx if x.startswith("Audio")])
ok = bool(a) and a[0][0] >= 22050 and a[0][1] == a[0][0] and abs(a[0][2] / a[0][0] - 94) <= 2 and a[0][3] == 0 and \
     a[0][4] == 0 and abs(a[0][5] * 22050 / a[0][0] - 882) <= 9
check(ok, "the ScriptProcessorNode's samples reached the sound: frames, both channels, 441 Hz (frames, not silent, "
      "sum, left only, right only, crossings): %s" % a)
peak = [int(re.search(r"(\d+) KB at the most", l).group(1)) for l in L if "runtime gone" in l]
check(bool(peak) and peak[0] < 1500, "playing does not grow the page's memory (its runtime at the most %s KB; until 2026-12-18 "
      "every buffer's event stayed: 6 MB a minute)" % peak)
L = lines("nosound"); tx = texts(L)
check(any("Audio playing" in x for x in tx) and not any(l.startswith("audio ") for l in L) and
      any("audio: no sound for this page" in l for l in L), "with no sound to be had the page runs silently (its clock by the wall clock, nothing rendered)")
L = lines("late"); tx = texts(L)
check("Rän" in tx and "waiting" not in tx, "a <meta charset> after 512 bytes: the script works on the new document %s" % tx[:2])
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# D90 (patch 0012): typed arrays keep their elements little-endian on every CPU. typedarrays.html's values pass and
# its layout is little-endian; the same with QuickJS built again with the swap forced (QJS_TA_SWAP: the 68k's code
# paths on the PC): every value still right (each place that reads or writes an element swaps), only the four layout
# checks see the PC's bytes the other way round
cp tools/tests/browser/typedarrays.html "$P/"
js typed typedarrays.html WAIT=300; check $? "the typed-array page loaded" "$(tail -3 "$T/js-typed.err")"
grep -q "'Typed PASS'" "$T/js-typed.txt"; check $? "typed arrays: values and little-endian layout" "$(grep -a "Typed" "$T/js-typed.txt" | head -2)"
mkdir -p "$T/swap"
cc "${CF[@]}" -std=gnu11 -D__DJGPP=1 -I$U/quickjs -DQJS_LE_TYPED_ARRAYS -DQJS_TA_SWAP -c $U/quickjs/quickjs.c -o "$T/swap/quickjs.o" 2>"$T/swap.log" &&
    cc "${CF[@]}" -DHOST_JS -I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$U/netsurf/content/handlers -I$U -I$NS/zenix \
       "${INC[@]}" -Itools/host/net -Idisplay/zt -Idisplay -Inet/http -Iuser/miniz -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free -o "$T/browser-host-swap" tools/host/browser-host.c display/ttf/ttf.c $NS/zenix/zjs.c \
       $NS/zenix/zsvg.c $NS/zenix/zpath.c $NS/zenix/zcssvar.c $NS/zenix/zpopup.c $NS/zenix/zjsstore.c $NS/zenix/zsys.c $NS/zenix/fetch_http.c $NS/zenix/zinflate.c user/zcrc.c user/zenc.c net/http/http.c \
       user/miniz/miniz_tinfl.c $NS/zenix/zwebaudio.c tools/host/browser-host-audio.c "$T/zset.o" "$T/zlogin.o" \
       "$T/zlogin-host.o" "${JSO[@]}" $NS/zenix/zanim.c \
       $(ls "$T"/js/*.o | grep -v '/ports_netsurf_upstream_quickjs_quickjs.c.o$') "$T/swap/quickjs.o" "$T"/svg/*.o -lm 2>>"$T/swap.log"
check $? "QuickJS built with the typed arrays' swap forced" "$(grep -m3 -E 'error|undefined' "$T/swap.log")"
ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 120 "$T/browser-host-swap" "$PWD/$R" "file://$P/typedarrays.html" 800 > "$T/swap.txt" 2>/dev/null
python3 - "$T/swap.txt" <<'EOP'
import re, sys
tx = " ".join(m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in open(sys.argv[1], errors="replace")) if m)
ok = "Typed FAIL" in tx and "values:" not in tx and tx.count("layout:") == 4
print(("PASS " if ok else "FAIL ") + "the swap forced: every value right, only the 4 layout checks flipped: %s" % tx[:160])
sys.exit(0 if ok else 1)
EOP
[ $? = 0 ] || fail=1
# D118 (patch 0040, docs/d118-cracktro.md): QuickJS's fast paths (for-of and array destructuring over a plain array
# without an iterator object; Math.round/min/max/pow... called without a frame) compute what the language says:
# tools/tests/browser/qjs-fast.js (holes, length changes in a walk, break/throw/return, generators and yield*, a
# replaced iterator, next or Symbol.iterator, an observed Iterator.prototype.return; Math with -0, NaN, coercions;
# let/const updated in place and their TDZ; obj[key] = val's order, keys as floats) run by QuickJS alone (tools/host/qjs-run.c, under the sanitizers) against
# QuickJS's results before the patch (node's, but for two lines the file names)
mkdir -p "$T/qjs"
cc "${CF[@]}" -std=gnu11 -D__DJGPP=1 -I$U/quickjs -DQJS_LE_TYPED_ARRAYS -DQJS_PLATFORM_CLOCK -o "$T/qjs/qjs-run" \
    tools/host/qjs-run.c $U/quickjs/quickjs.c $U/quickjs/libregexp.c $U/quickjs/libunicode.c $U/quickjs/dtoa.c -lm \
    2>"$T/qjs/cc.log"
check $? "QuickJS alone built (qjs-run)" "$(grep -m3 -E 'error|undefined' "$T/qjs/cc.log")"
ASAN_OPTIONS=detect_leaks=0 timeout 120 "$T/qjs/qjs-run" tools/tests/browser/qjs-fast.js > "$T/qjs/out.txt" 2>&1
cmp -s "$T/qjs/out.txt" tools/tests/browser/qjs-fast.expect
check $? "QuickJS's array walks, Math calls, let updates and element stores give the results they gave before" "$(diff "$T/qjs/out.txt" tools/tests/browser/qjs-fast.expect | head -4)"
# D128 (patch 0045): Date in local time; the .expect is what Node gives in the same zone
TZ=Europe/Stockholm ASAN_OPTIONS=detect_leaks=0 timeout 120 "$T/qjs/qjs-run" tools/tests/browser/qjs-date.js > "$T/qjs/date.txt" 2>&1
cmp -s "$T/qjs/date.txt" tools/tests/browser/qjs-date.expect
check $? "JavaScript's Date in Stockholm's time, round both changes of the year, as Node" "$(diff "$T/qjs/date.txt" tools/tests/browser/qjs-date.expect | head -4)"
# Section 18 (patch 0013): a month summary's patterns (jsreport.html, made-up figures): a grid of auto-fit columns
# whose items are flex columns of a <span> label and a <strong> number (each a flex item of its own: the label above
# the number), a badge (an inline with padding and a background) and a small button in a header bar, each painted
# whole inside the clip in effect (CLIPS=1: the host says NetSurf's clips); its button's script (stopPropagation, an
# awaited fetch, window.open('', '_blank'), document.write, close, print): the written page opened in a new tab
# (zpopup.c: window:N), print() asking and then saving it as ~/TITLE.html (no Documents folder here), a second
# print beside it (-1), never over it; the opened page drawn
# (pages that fetch are served over HTTP from here on: a page from the disk may not fetch files, patch 0046)
mkfifo "$T/sop.in"; python3 -I tools/browser-sop-server.py "$T" "$P" < "$T/sop.in" & SOP=$!
exec 8> "$T/sop.in"
for _ in $(seq 50); do [ -s "$T/sop-ports" ] && break; sleep 0.1; done
read -r PA PB < "$T/sop-ports"
cp tools/tests/browser/jsreport.html "$P/"
BASE=http://127.0.0.1:$PA
js report jsreport.html CLIPS=1 CLICK=PDF WAIT=500 "STEPS=answer 0"; check $? "the report page loaded, its PDF button clicked" "$(tail -3 "$T/js-report.err")"
js report2 jsreport.html CLICK=PDF WAIT=500 "STEPS=answer 0"; check $? "the report page's button clicked a second time" "$(tail -3 "$T/js-report2.err")"
js reptab jsreport.html CLICK=PDF WAIT=500 OPENHERE=1     # (the written page shown in place of the first)
BASE=
ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/jsreport.html" 800 > "$T/report-nojs.txt" 2>/dev/null
python3 - "$T" <<'EOP'
import re, sys, os
t = sys.argv[1]
def lines(n):
    p = os.path.join(t, n)
    return open(p, encoding="utf-8", errors="replace").read().split("\n") if os.path.exists(p) else []
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def first_draw(L):
    return L[:L.index("done")] if "done" in L else L
def texts(L):
    return [(int(m[1]), int(m[2]), int(m[3]), m[4]) for m in (re.match(r"text (-?\d+) (-?\d+) (\d+) \d+ \w+ '(.*)'$", l) for l in L) if m]
def stats(L):
    T = {x[3]: x for x in texts(first_draw(L))}
    pairs = [(T.get(a), T.get(b)) for a, b in (("GROSS", "23,456.7"), ("HOURS", "162"), ("EXTRA", "12"), ("HOLIDAY", "+2,345.6"))]
    return pairs if all(a and b for a, b in pairs) else None
# (D104, patch 0027) classes added by scripts to elements that had one restyle them; opacity 0 hides
C = [l.split() for l in lines("js-class.txt") if l.startswith(("rect ", "pbox "))]
check(len([c for c in C if c[-1] == "00aa00"]) == 3 and not [c for c in C if c[-1] == "cc0000"],
      "classes a script adds restyle (html.js after html.light, .open later), opacity 0 draws nothing %s" %
      sorted(set(c[-1] for c in C)))
# (D104, patch 0027) at 1.5x innerWidth/innerHeight are CSS pixels and devicePixelRatio 1.5: a canvas fitted to
# the window by script fits (it was laid out 1.5 times too big, cut off at the bottom)
m = [re.match(r"title fit (\d+)x(\d+) dpr ([\d.]+) canvas ([\d.]+)px ([\d.]+)px", l) for l in lines("js-fit.txt")]
m = [x for x in m if x]
check(bool(m) and m[-1].group(3) == "1.5" and float(m[-1].group(4)) <= int(m[-1].group(1)) and
      float(m[-1].group(5)) <= int(m[-1].group(2)), "a canvas fitted to the window by script fits at 1.5x %s" %
      (m[-1].group(0) if m else None))
L = lines("js-report.txt")
p = stats(L)
check(bool(p) and all(a[1] == p[0][0][1] for a, b in p) and all(p[i][0][0] + 100 < p[i + 1][0][0] for i in range(3)),
      "the grid's four stats side by side in one row (repeat(auto-fit, minmax(100px, 1fr)), gap) %s" % [a[:2] for a, b in p or []])
check(bool(p) and all(b[0] == a[0] and b[1] >= a[1] + a[2] for a, b in p),
      "each stat's label above its number (flex-direction: column of a <span> and a <strong>) %s" % [(a[:2], b[:2]) for a, b in p or []])
q = stats(lines("report-nojs.txt"))
check(bool(q) and all(b[0] == a[0] and b[1] >= a[1] + a[2] for a, b in q), "the same without JavaScript (zenith-web): the label above the number")
# every fill and text of the first drawing inside the clip NetSurf set for it (a text: its size above the baseline)
clip, bad, seen = None, [], set()
for l in first_draw(L):
    f = l.split()
    if f[:1] == ["clip"]:
        clip = list(map(int, f[1:5]))
    elif f[:1] in (["rect"], ["pbox"]) and f[5] in ("e67e22", "e74c3c") and clip:
        x0, y0, x1, y1 = map(int, f[1:5]); seen.add(f[5])
        if x0 < clip[0] or y0 < clip[1] or x1 > clip[2] or y1 > clip[3]: bad.append((l, clip))
    elif f[:1] == ["text"] and clip and l.endswith(("'PDF'", "'+4h OT'")):
        x, y, sz = int(f[1]), int(f[2]), int(f[3]); seen.add(l[-6:])
        if y - sz < clip[1] or y + sz // 3 > clip[3]: bad.append((l, clip))
r = [list(map(int, l.split()[1:5])) for l in first_draw(L) if l.startswith(("rect ", "pbox ")) and l.endswith("e67e22")]
b = [x for x in texts(first_draw(L)) if x[3] == "+4h OT"]
check(len(seen) == 4 and not bad, "the badge and the button with their padding, background and text inside the clip %s" % bad[:2])
check(bool(r and b) and r[0][1] <= b[0][1] - b[0][2] + 2 and r[0][3] >= b[0][1] + 2 and r[0][0] < b[0][0],
      "the badge's background around its text, its padding outside the text (%s, %s)" % (r[:1], b[:1]))
check("title Printed" in L and "title Header clicked" not in L, "the button's click ran its script, not the header's (stopPropagation)")
op = [l for l in L if l.startswith("open ")]
check(op == ["open window:1 1"], "window.open('', '_blank') + document.write/close: the page opened in a new tab %s" % op)
bar = [l for l in L if l.startswith("bar ")]
check(len(bar) == 2 and re.match(r"bar No printing here: save 127\.0\.0\.1:\d+'s page as ~/Report-March-m3\.html\? \| Save \| No$", bar[0]) and
      bar[1] == "bar The page is saved as ~/Report-March-m3.html", "print(): the bar asks, and says where the page went %s" % bar)
saved = os.path.join(t, "Report-March-m3.html")
check(os.path.exists(saved) and open(saved).read().startswith("<html><head><title>Report - March / m3</title>") and
      open(saved).read().endswith("</table></body></html>"), "print(): the page written whole into ~/Report-March-m3.html")
L2 = lines("js-report2.txt")
check("bar The page is saved as ~/Report-March-m3-1.html" in L2 and os.path.exists(os.path.join(t, "Report-March-m3-1.html")),
      "a second print saved beside the first (-1), never over it %s" % [l for l in L2 if l.startswith("bar ")])
L3 = lines("js-reptab.txt")
check("title Report - March / m3" in L3 and any(l.endswith("b0e0c0") for l in L3) and any(x[3] == "Hours" for x in texts(L3)),
      "the written page drawn in its tab: its title, its style, its table")
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# Section 19 (D93, patch 0014): the page drawn at the desktop's scale (1.5x: SCALE=150, as zweb.c sets NetSurf's scale
# option): the report page's fills and texts at 1.5 times their 1x places and sizes (a window as wide in CSS pixels), its badge and button inside their
# clips, its button hit by a click at the drawn place; the script form's field clicked at 1.5 times its 1x place, typed
# into and sent; a picture drawn at 1.5 times its size (index.html without JavaScript)
# (a window 1200 pixels wide: 800 CSS pixels at 1.5x, the 1x run's width)
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" SCALE=150 CLIPS=1 CLICK=PDF WAIT=500 timeout 120 "$T/browser-host-js" "$PWD/$R" \
    "http://127.0.0.1:$PA/jsreport.html" 1200 > "$T/js-report15.txt" 2> "$T/js-report15.err"
check $? "the report page at 1.5x, its PDF button clicked" "$(tail -3 "$T/js-report15.err")"
js form15 jsform.html SCALE=150 "CLICKXY=150 128" TYPE=ra CLICK=Skicka WAIT=500; check $? "the script form at 1.5x typed into and sent" "$(tail -3 "$T/js-form15.err")"
SCALE=150 ASAN_OPTIONS=detect_leaks=0 "$T/browser-host" "$PWD/$R" "file://$P/index.html" 800 > "$T/index15.txt" 2>/dev/null
python3 - "$T" <<'EOP'
import re, sys, os
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
def lines(n):
    p = os.path.join(t, n)
    L = open(p, encoding="utf-8", errors="replace").read().split("\n") if os.path.exists(p) else []
    return L
def first(L): return L[:L.index("done")] if "done" in L else L
def rects(L, col): return [list(map(int, l.split()[1:5])) for l in first(L) if l.startswith(("rect ", "pbox ")) and l.endswith(col)]
def texts(L): return [(int(m[1]), int(m[2]), int(m[3]), m[4]) for m in (re.match(r"text (-?\d+) (-?\d+) (\d+) \d+ \w+ '(.*)'$", l) for l in first(L)) if m]
A, B = lines("js-report.txt"), lines("js-report15.txt")
ok = True
for col in ("e67e22", "e74c3c", "2c3e50", "c8b8e0"):
    a, b = rects(A, col), rects(B, col)
    ok = ok and len(a) == len(b) > 0 and all(abs(v * 1.5 - w) <= 2 for ra, rb in zip(a, b) for v, w in zip(ra, rb))
check(ok, "1.5x: the badge, the button, the header and the block at 1.5 times their 1x places %s %s" % (rects(A, "e67e22"), rects(B, "e67e22")))
ta, tb = {x[3]: x for x in texts(A)}, {x[3]: x for x in texts(B)}
names = ("GROSS", "23,456.7", "PDF", "+4h OT", "March")
check(all(n in ta and n in tb and abs(ta[n][2] * 1.5 - tb[n][2]) <= 1 and abs(ta[n][1] * 1.5 - tb[n][1]) <= 2 for n in names),
      "1.5x: the texts at 1.5 times their 1x size and baseline %s" % [(tb.get(n) or ("?",))[:3] for n in names])
clip, bad = None, []
for l in first(B):
    f = l.split()
    if f[:1] == ["clip"]: clip = list(map(int, f[1:5]))
    elif f[:1] in (["rect"], ["pbox"]) and f[5] in ("e67e22", "e74c3c") and clip:
        x0, y0, x1, y1 = map(int, f[1:5])
        if x0 < clip[0] or y0 < clip[1] or x1 > clip[2] or y1 > clip[3]: bad.append(l)
    elif f[:1] == ["text"] and clip and l.endswith(("'PDF'", "'+4h OT'")):
        y, sz = int(f[2]), int(f[3])
        if y - sz < clip[1] or y + sz // 3 > clip[3]: bad.append(l)
check(not bad, "1.5x: the badge and the button inside their clips %s" % bad[:2])
check("title Printed" in B and "title Header clicked" not in B, "1.5x: the click at the drawn place hit the PDF button")
F = lines("js-form15.txt")
check(any(re.match(r"text .* 'abra'$", l) for l in F) and "title Search page" in F,
      "1.5x: the form's field clicked at its drawn place, typed into and sent ('abra')")
bm = [list(map(int, l.split()[1:5])) for l in lines("index15.txt") if l.startswith("bitmap ")]
check(any(b[2] == 72 and b[3] == 72 for b in bm), "1.5x: the 48 x 48 picture drawn 72 x 72 %s" % bm[:2])
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# DESIGN D90 (docs/d90-modern-web.md): the modern-web corpus, tools/tests/browser/modern/*.html, each page checking
# itself in its script (harness.js) and writing "PASS|FAIL NAME P/N" and its failing checks into the page. A page's
# checks are counted in its file (T.test(, T.seq(, T.syntax(), so a page whose script dies scores none. The checks
# known to fail (XFAIL below, each with its reason) are said; any other failure fails the test, and an expected
# failure that passes is said too (take it off the list).
cp -r tools/tests/browser/modern "$P/modern"
for pg in "$P"/modern/*.html; do
    n=$(basename "$pg" .html)
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=5000 timeout 180 "$T/browser-host-js" "$PWD/$R" "http://127.0.0.1:$PA/modern/$n.html" 800 \
        > "$T/modern-$n.txt" 2> "$T/modern-$n.err"
    echo "$? $n" >> "$T/modern-rc"
done
# patch 0046, the same-origin policy: a page of A tries to read files, about:, and the site B (audit 2026-12-24
# desktop2-01: every one of them came back, with the user's cookies)
cp tools/tests/browser/sop.html "$P/"; : > "$T/sop.log"
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=6000 timeout 180 "$T/browser-host-js" "$PWD/$R" \
    "http://127.0.0.1:$PA/sop.html?http://127.0.0.1:$PB" 800 > "$T/sop.txt" 2> "$T/sop.err"
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=3000 timeout 180 "$T/browser-host-js" "$PWD/$R" \
    "file://$P/sop.html?http://127.0.0.1:$PB" 800 > "$T/sopf.txt" 2>> "$T/sop.err"
# patch 0048 (audit desktop2-04): localStorage kept in a file a site, by scheme, host and port, 512 KB at most
rm -rf "$T/st"; mkdir -p "$T/st"
stor() {    # NAME ADDRESS: storage.html's lines, joined
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T/st" WAIT=300 timeout 60 "$T/browser-host-js" "$PWD/$R" "$2" 800 > "$T/st-$1.txt" 2>> "$T/st.err" ||
        echo "status $?"
    sed -n "s/^text .* '\([a-z]*=.*\)'\$/\1/p" "$T/st-$1.txt" | tr '\n' ' '
}
SA=http://127.0.0.1:$PA
v="$(stor 1 "$SA/storage.html")$(stor 2 "$SA/storage.html")$(stor port "http://127.0.0.1:$PB/pages/storage.html")$(stor file "file://$P/storage.html")"
[ "$v" = "visits=1;null;null;null visits=2;null;null;null visits=1;null;null;null visits=1;null;null;null " ]
check $? "localStorage is there at the next start, another port's and the disk's are their own" "$v $(tail -2 "$T/st.err")"
v="$(stor leave "$SA/storage.html?leave")$(stor two "$SA/storage2.html")$(stor 3 "$SA/storage.html")"
[ "$v" = "visits=3;null;null;L visits=4;O;I;L " ]
check $? "localStorage: a key set as the page is left is kept, two pages open at once keep both keys" "$v"
v="$(stor full "$SA/storage.html?full")$(stor odd "$SA/storage.html?odd")"
[ "$v" = "visits=5;O;I;L over=QuotaExceededError22;null escapes=QuotaExceededError under=ok;ok;QuotaExceededError22;409600 odd=null;p;8 visits=6;O;I;L kept=true;p;409600;8 " ]
check $? "localStorage: past 512 KB setItem throws QuotaExceededError and the old value stays; odd texts and keys come back" "$v"
v=$(cd "$T/st/.config/zenith-web" && stat -c '%a %n' storage storage/* | sort | tr '\n' ' ')
w=$(printf '%s\n' "600 storage/local-file.json" "600 storage/local-http-127.0.0.1-$PA.json" "600 storage/local-http-127.0.0.1-$PB.json" "700 storage" | sort | tr '\n' ' ')
[ "$v" = "$w" ]
check $? "localStorage's folder is 0700, its files 0600, named by scheme, host and port" "$v"
# patch 0049 (audit desktop2-12): print() writes nothing before the bar's Save, and asks once for each click (30 calls
# in a loop left 30 files); the page a script wrote has its opener's origin and address and is no file: page
rm -rf "$T/pr"; mkdir -p "$T/pr/Documents"
prn() { env ASAN_OPTIONS=detect_leaks=0 HOME="$T/pr" "$@" timeout 60 "$T/browser-host-js" "$PWD/$R" "$SA/print.html" 800 \
            2>"$T/pr.err" | grep -c '^bar No printing here'; ls "$T/pr/Documents" | tr '\n' ' '; }
a=$(prn); b=$(prn "STEPS=answer 1"); c=$(prn "STEPS=answer 0"); d=$(prn "STEPS=click AGAIN|answer 0")
[ "$a" = "1" ] && [ "$b" = "1" ] && [ "$c" = "1"$'\n'"Page-0.html " ] && [ "$d" = "2"$'\n'"Page-0-1.html Page-0.html " ]
check $? "print(): 30 calls ask once and write nothing until Save; a click later it asks again" "$a / $b / $c / $d $(tail -2 "$T/pr.err")"
n=$(wc -l < "$T/sop.log")
env ASAN_OPTIONS=detect_leaks=0 HOME="$T/pr" WAIT=1500 OPENHERE=1 timeout 60 "$T/browser-host-js" "$PWD/$R" \
    "$SA/written.html?http://127.0.0.1:$PB" 800 > "$T/written.txt" 2> "$T/written.err"
v=$(sed -n "s/^text .* '\([a-z]*=.*\)'\$/\1/p" "$T/written.txt" | tr '\n' ' ')
[ "$v" = "where=window:1;$SA store=W own=own-body disk=refused other=refused end=1 " ] &&
    tail -n "+$((n + 1))" "$T/sop.log" | grep -q 'A GET /own cookie=[^ ]*asession=1' && ! ls "$T/pr/.cache/zenith-web" | grep -q window
check $? "a page written by a script has its opener's origin (its site's answers and storage, no files, no other site)" "$v $(tail -2 "$T/written.err")"
# patch 0050 (audit desktop2-05): a page, plain or packed, and a script's answer past page-max end in an error that says
# so (8 MB from 28 KB of gzip); a download of the same size comes whole
big() {     # PATH [VAR=...]: "FETCH-LINE|the page's text"
    local u=$1; shift
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=2500 "$@" timeout 90 "$T/browser-host-js" "$PWD/$R" "$SA/$u" 800 > "$T/big.txt" 2> "$T/big.err" ||
        echo "status $?"
    sed -n "s/^text .* '\(it is larger.*\)'\$/\1/p; s/^text .* '\(fetch=.*\)'\$/\1/p; s/^download done/&/p" "$T/big.txt" | sort -u | tr '\n' ' '
}
v="$(big bigpage PAGEMAX=2048)/$(big 'bigpage?g' PAGEMAX=2048)/$(big 'bigpage?d' PAGEMAX=2048)/$(big 'bigtext?g' PAGEMAX=2048)"
w="it is larger than 2048 KB, the most the setting page-max allows "
[ "$v" = "$w/$w/$w/$w" ]; check $? "page-max: 8 MB of page or text, plain, gzip or deflate, refused past 2 MB, and why" "$v"
v="$(big bigfetch.html PAGEMAX=2048)$(big bigfetch.html ZJS_CAP=65536)"
[ "$v" = "fetch=refused fetch=8370060 " ]; check $? "page-max holds for a script's fetch too" "$v $(tail -2 "$T/big.err")"
v="$(big bigfile PAGEMAX=2048)$(big 'bigfile?g' PAGEMAX=2048)"
[ "$v" = "download done 8370060 bytes download done 8370060 bytes " ]; check $? "page-max leaves downloads alone, a packed one too" "$v"
# patch 0052 (audit desktop2-07): a cookie for a name many owners share (co.uk, github.io) is refused; one for the
# site's own domain, a short one under a country too (dn.se), goes to its other hosts
ck() {      # HOST NAMES OWN-HOST OTHER-HOST: the cookies the site's other host and another site got
    local n; n=$(wc -l < "$T/sop.log")
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZHOST_ALL=127.0.0.1 WAIT=4000 timeout 60 "$T/browser-host-js" "$PWD/$R" \
        "http://$1:$PA/suffix.html?$2&http://$3:$PA/to?http://$4:$PA/own" 800 > "$T/ck.txt" 2> "$T/ck.err"
    tail -n "+$((n + 1))" "$T/sop.log" | sed -n 's/.* \/\(to\|own\) cookie=\(.*\) origin=.*/\1:\2/p' | sed 's/asession=1//; s/; *$//' | tr '\n' ' '
}
a=$(ck evil.co.uk co.uk+evil.co.uk www.evil.co.uk bank.co.uk); b=$(ck me.GitHub.io github.io+me.github.io a.me.github.io you.github.io)
c=$(ck www.dn.se dn.se+se m.dn.se svt.se); d=$(ck my.site.example site.example+example x.site.example y.example)
[ "$a" = "to:for-evil-co-uk=1 own:- " ] && [ "$b" = "to:for-me-github-io=1 own:- " ] && [ "$c" = "to:for-dn-se=1 own:- " ] &&
    [ "$d" = "to:for-site-example=1 own:- " ]
check $? "a cookie for .co.uk or .github.io is refused, one for the site's own domain kept" "$a/ $b/ $c/ $d $(tail -1 "$T/ck.err")"
# (audit desktop2-09) a name's lookup stopped by the user: the next try asks again (it waited 25 s for the answer nobody
# would take, and failed)
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZHOST_NAMEMS="30000 50" LOADMS=300 WAIT=100 \
    STEPS="stop|go http://slow.test:$PA/get.html|wait 1500" timeout 60 "$T/browser-host-js" "$PWD/$R" "http://slow.test:$PA/get.html" 800 \
    > "$T/name.txt" 2> "$T/name.err"
grep -q '^log fetch http://slow.test.*done' "$T/name.txt"; check $? "a name's lookup stopped: asked again by the next try" "$(grep '^log \(name\|fetch\)' "$T/name.txt" | tail -2 | tr '\n' ' ')"
# patch 0053 (audit desktop2-13): frames in frames end (48 in all tabs, 4 deep: 670 pages in 3 s before), a page and its
# frame share the scripts' memory, 2000 timers at once, a server that sends a byte now and then is given up
n=$(wc -l < "$T/sop.log")
lim() { local u=$1; shift; env ASAN_OPTIONS=detect_leaks=0 HOME="$T" "$@" timeout 60 "$T/browser-host-js" "$PWD/$R" "$SA/$u" 800 2>> "$T/lim.err" |
        sed -n "s/^log js console: //p; s/^text .* '\(the server sends too slowly\)'$/\1/p" | tr '\n' ','; }
v=$(lim nest WAIT=3000); k=$(tail -n "+$((n + 1))" "$T/sop.log" | grep -c /nest)
[ "$k" = 49 ]; check $? "a page of frames that hold frames without an end: 48 frames made" "$k $(tail -1 "$T/lim.err")"
v=$(lim tabcap.html ZJS_CAP=8192); w=$(lim tabcap2.html ZJS_CAP=8192 WAIT=3000)
last() { echo "$w" | tr ',' '\n' | sed -n "s/^$1 got \([0-9]*\) KB$/\1/p" | tail -1; }
t=$(($(last frame) + $(last page)))
echo "$v" | grep -q 'page got 3072 KB,page done,timers 2000 RangeError,$' && [ "$t" -ge 4000 ] && [ "$t" -lt 6144 ]
check $? "two frames of a page share its scripts' memory (3 MB each asked for of 8), 2000 timers a page" "$v / frames together $t KB"
v=$(lim drip ZSLOW_MS=1500); [ "$v" = "the server sends too slowly," ]; check $? "a server that sends 10 bytes a second is given up" "$v"
# patch 0055: an answer's script leaves the page while it still loads (its requests were freed inside their own answer)
v=""
for _ in 1 2 3 4; do
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=1500 timeout 60 "$T/browser-host-js" "$PWD/$R" "$SA/leavefetch.html" 800 > "$T/lf.txt" 2> "$T/lf.err"
    v="$v$? $(sed -n 's/^title //p' "$T/lf.txt" | tail -1);"
done
[ "$v" = "0 Search page;0 Search page;0 Search page;0 Search page;" ]
check $? "a script goes to another page from a fetch's answer while its own still loads" "$v $(grep -m1 -o 'SUMMARY.*' "$T/lf.err")"
exec 8>&-; wait "$SOP" 2>/dev/null
# patch 0047 (audit desktop2-02, -03, -14): nests without an end. 5000 <div>, 800 tables, 5000 inline elements, a
# picture of 3000 <g>: drawn to a depth the 128 KB stack holds, and the page after them; a promise chain that never
# ends stopped by the time limit, the script after it run
python3 - "$P" <<'EOP'
import base64, sys
p = sys.argv[1]
def page(n, body): open("%s/nest-%s.html" % (p, n), "w").write("<!DOCTYPE html><html><head><title>%s</title></head><body>%s<p>AFTERNEST</p></body></html>" % (n, body))
page("div", "".join("<div>%s" % ("DEPTH%d" % i if i in (50, 110, 130, 4000) else "") for i in range(5000)) + "</div>" * 5000)
page("table", "<table><tr><td>" * 800 + "INNER" + "</td></tr></table>" * 800)
page("cell", '<div style="display:table-cell">' * 800 + "INNER" + "</div>" * 800)
page("inline", "<b>" * 5000 + "BOLDINNER" + "</b>" * 5000)
def svg(k): return base64.b64encode(('<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24"><rect x="2" y="2" '
    'width="20" height="20" fill="#c02020"/>' + '<g fill="#30a050">' * k + '<rect x="0" y="0" width="9" height="9"/>' + "</g>" * k +
    "</svg>").encode()).decode()
for n, k in (("svg", 3000), ("svg20", 20)):         # (in the page: this front end takes no .svg file from the disk)
    page(n, '<img src="data:image/svg+xml;base64,%s" width="24" height="24">' % svg(k))
open(p + "/nest-jobs.html", "w").write('<!DOCTYPE html><html><head><title>start</title></head><body><p id="o">x</p><script>'
    'Promise.resolve().then(function () { document.getElementById("o").textContent = "JOBSRUN"; });</script><script>'
    'function f() { Promise.resolve().then(f); } f(); (async function () { for (;;) await 0; })();</script>'
    '<script>document.title = "NEXTRAN";</script></body></html>')
EOP
for n in div table cell inline svg svg20; do
    env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 120 "$T/browser-host" "$PWD/$R" "file://$P/nest-$n.html" 800 > "$T/nest-$n.txt" 2> "$T/nest-$n.err"
    r=$?; [ $r = 0 ] && grep -q "'AFTERNEST'" "$T/nest-$n.txt"
    check $? "a page of nested $n without an end is drawn, and what comes after them (status $r)" "$(grep -m1 ERROR "$T/nest-$n.err")"
done
grep -q "'DEPTH50'" "$T/nest-div.txt" && grep -q "'DEPTH110'" "$T/nest-div.txt" && ! grep -q "'DEPTH130'" "$T/nest-div.txt"
check $? "110 nested <div> are drawn, 130 not"
grep -q "'BOLDINNER'" "$T/nest-inline.txt"; check $? "nested inline elements keep their text"
grep -q '^path.*c02020' "$T/nest-svg.txt" && ! grep -q '^path.*30a050' "$T/nest-svg.txt" && grep -q '^path.*30a050' "$T/nest-svg20.txt"
check $? "a picture's shapes in 20 groups are drawn, those in 3000 left out, the rest of it drawn"
# patch 0051 (audit desktop2-15): the document's tree is walked, copied and let go without a call a level, and the
# parser nests 512 deep: 3000 <b> of a page, 10000 elements a script made, 20000 of innerHTML, in 2 MB of stack (the
# sanitizer's frames; before, 10000 ended in a stack overflow); a copy and its text as they were
python3 - "$P" <<'EOP'
import sys
p = sys.argv[1]
def page(n, body): open("%s/deep-%s.html" % (p, n), "w").write("<!DOCTYPE html><html><head><title>start</title></head><body>%s</body></html>" % body)
page("tags", "<b>" * 3000 + "INNER" + "</b>" * 3000 + """<p id="e">AFTER</p><script>
var l = document.getElementsByTagName('b'), d = 0, n = l[l.length - 1]; for (; n; n = n.parentNode) d++;
document.title = 'tags ' + l.length + ' depth ' + d + ' ' + document.querySelectorAll('#e').length + ' ' + l[0].textContent;</script>""")
page("made", """<p id="e">AFTER</p><div id="r"></div><script>
var r = document.getElementById('r'), n = r, i, c, k = 0;
for (i = 0; i < 10000; i++) { c = document.createElement(i % 2 ? 'span' : 'b'); n.appendChild(c); n = c; }
n.textContent = 'LEAF'; n.id = 'leaf'; c = r.cloneNode(true); for (n = c; n; n = n.firstChild) k++;
document.title = 'made ' + r.getElementsByTagName('*').length + ' ' + k + ' ' + r.textContent + ' ' + c.textContent + ' ' + r.querySelector('#leaf').tagName;
c = null; r.parentNode.removeChild(r); r = n = null;</script>""")
page("html", """<div id="r"></div><script>
var r = document.getElementById('r'); r.innerHTML = '<i>'.repeat(20000) + 'X' + '</i>'.repeat(20000);
document.title = 'html ' + r.getElementsByTagName('i').length + ' ' + r.textContent; r.innerHTML = '';</script>""")
page("copy", """<div id="a">one<b>two<i>three</i></b><!-- no -->four<u></u><s>five</s></div><script>
var a = document.getElementById('a'), c = a.cloneNode(true), s = a.cloneNode(false);
document.title = c.outerHTML + '|' + c.textContent + '|' + s.outerHTML + '|' + (c.lastChild.previousSibling.tagName) + a.querySelectorAll('*').length;</script>""")
nest = "<div style='display:grid'>" * 60 + "x" + "</div>" * 60
page("read", nest + """<div id="q" style="height:7px"></div><script>
setTimeout(function () { var q = document.getElementById('q'); q.style.height = '9px'; document.title = 'high ' + q.offsetHeight; }, 300);</script>""")
EOP
v=""
for n in tags made html copy; do
    v="$v$( (ulimit -s 2048; env ASAN_OPTIONS=detect_leaks=0 ZJS_CAP=65536 ZJS_STACK=512 HOME="$T" WAIT=200 timeout 120 "$T/browser-host-js" "$PWD/$R" \
        "file://$P/deep-$n.html" 800 2> "$T/deep-$n.err" || echo "status $?") | sed -n 's/^title //p; /^status/p' | tail -1);"
done
[ "$v" = 'tags 3000 depth 514 1 INNER;made 10000 10002 LEAF LEAF SPAN;html 20000 X;<div id="a">one<b>two<i>three</i></b><!-- no -->four<u></u><s>five</s></div>|onetwothreefourfive|<div id="a"></div>|U4;' ]
check $? "documents nested without an end: read, copied and let go; the parser's limit 512" "$v $(grep -h -m1 ERROR "$T"/deep-*.err)"
# (audit desktop2-11) a script that reads a place: the page laid out when its nesting fits into the stack that is left
rd() { env ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=1500 "$@" timeout 60 "$T/browser-host-js" "$PWD/$R" "file://$P/deep-read.html" 800 2>/dev/null |
       sed -n "s/^title //p; s/^log js: a script's layout \(skipped\).*/\1/p" | sort -u | tr '\n' ' '; }
a=$(rd STACKLEFT=70000); b=$(rd STACKLEFT=50000)
[ "$a" = "high 9 start " ] && [ "$b" = "high 7 skipped start " ]; check $? "a script's layout of 60 nested grids runs with 70 KB of stack left, not with 50" "$a/ $b"
s0=$SECONDS; env ZJS_LIMIT=2000 ASAN_OPTIONS=detect_leaks=0 HOME="$T" WAIT=300 timeout 60 "$T/browser-host-js" "$PWD/$R" \
    "file://$P/nest-jobs.html" 800 > "$T/nest-jobs.txt" 2> "$T/nest-jobs.err"
r=$?; [ $r = 0 ] && grep -q "'JOBSRUN'" "$T/nest-jobs.txt" && grep -q '^title NEXTRAN' "$T/nest-jobs.txt"
check $? "a promise chain without an end is stopped, the next script runs ($((SECONDS - s0)) s, status $r)" "$(tail -2 "$T/nest-jobs.err")"
python3 - "$T" <<'EOP'
import re, sys
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + "same origin: " + what)
    fails += not ok
def said(f):
    return dict(m.group(1).split("=", 1) for m in re.finditer(r"^text -?\d+ -?\d+ \d+ \d+ \w+ '(\w+=.*)'$", open(t + f, errors="replace").read(), re.M))
g, l = said("/sop.txt"), said("/sopf.txt")
log = [dict([("site", x.split()[0]), ("how", x.split()[1]), ("path", x.split()[2])] + [w.split("=", 1) for w in x.split()[3:] if "=" in w])
       for x in open(t + "/sop.log")]
b = [x for x in log if x["site"] == "B"]
for k in "file folder about secret tofile tosecret around noapi login xhr".split():
    check(g.get(k) == "refused", "%s is not the page's to read (%s)" % (k, g.get(k)))
check(g.get("own") == "own-body;-;-;seen", "its own site is read, without Set-Cookie (%s)" % g.get("own"))
check(g.get("open") == "open-body;-;yes;-", "an answer open to all is read, only the headers it shows (%s)" % g.get("open"))
check(g.get("mine", "").startswith("mine-body") and g.get("tomine", "").startswith("mine-body"),
      "an answer that names the page's site is read, after a redirect too (%s, %s)" % (g.get("mine"), g.get("tomine")))
check(g.get("api", "").startswith("api-body"), "JSON to another site after its yes (%s)" % g.get("api"))
check(g.get("natives") == "undefined", "the browser's own functions are out of the page's reach (%s)" % g.get("natives"))
check(b and all(x["cookie"] == "-" and x["secret"] == "-" for x in b), "no cookie goes to another site (%d requests)" % len(b))
check(any("asession=1" in x["cookie"] for x in log if x["path"] == "/own"), "its own site gets its cookie")
check(not any("bcookie" in x["cookie"] for x in log), "another site's cookie is not kept")
how = [x["how"] for x in b if x["path"] == "/noapi"]
check(how and set(how) == {"OPTIONS"}, "JSON is not sent to a site that did not say yes")
who = [x["origin"] for x in b if x["path"] == "/mine"]
check(len(who) == 3 and all(x.startswith("http://127.0.0.1:") for x in who[:2]) and who[2] == "null",
      "the other site is told who asks, a page from the disk as null %s" % who)
check(all(x["login"] == "-" for x in b), "a login goes to no site that did not name it")
own = [x for x in log if x["path"] == "/own"]
check(own and not any("made" in x["cookie"] for x in own), "a script sets no Cookie header")
check("split" in g, "a header with a line break is left out, the request made")
for k in "file folder secret".split():
    check(l.get(k) == "refused", "a page from the disk: %s refused (%s)" % (k, l.get(k)))
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || { fail=1; tail -3 "$T/sop.err"; }
python3 - "$T" "$P/modern" <<'EOP'
import os, re, sys
t, d = sys.argv[1], sys.argv[2]
XFAIL = {   # check: reason (docs/d90-modern-web.md section 6)
}
rcs = dict(reversed(l.split()) for l in open(t + "/modern-rc"))
total = passed = 0
fails = 0
for f in sorted(os.listdir(d)):
    if not f.endswith(".html"): continue
    name = f[:-5]
    src = open(os.path.join(d, f), encoding="utf-8").read()
    n = len(re.findall(r"\bT\.(?:test|seq|syntax)\(", src))
    lines = open("%s/modern-%s.txt" % (t, name), encoding="utf-8", errors="replace").read().split("\n")
    texts = [m.group(1) for m in (re.match(r"text -?\d+ -?\d+ \d+ \d+ \w+ '(.*)'$", l) for l in lines) if m]
    head = [i for i, x in enumerate(texts) if re.match(r"(PASS|FAIL) \S+ \d+/\d+$", x)]
    if not head or rcs.get(name) != "0":
        print("FAIL modern %s: no result (status %s)" % (name, rcs.get(name))); fails += 1; total += n; continue
    p, got = map(int, texts[head[-1]].split()[2].split("/"))
    failing = [re.sub(r" \((got .*|timeout|\w*Error: .*)\)$", "", x) for x in texts[head[-1] + 1:]]
    total += n; passed += p
    bad = [x for x in failing if x not in XFAIL]
    if got != n: bad.append("%d of its %d checks answered" % (got, n))
    print("%s modern %s: %d/%d%s" % ("FAIL" if bad else "PASS", name, p, n,
          "".join("; XFAIL %s (%s)" % (x, XFAIL[x]) for x in failing if x in XFAIL) + "".join("; " + x for x in bad)))
    fails += 1 if bad else 0
    for x in XFAIL:
        if any(x == c for c in failing): continue
        if ("T.test('" + x + "'") in src or ('T.test("' + x + '"') in src or ("T.seq('" + x + "'") in src:
            print("NOTE modern %s: '%s' passes now: take it off XFAIL" % (name, x))
print("modern web corpus: %d of %d checks pass" % (passed, total))
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# zsys.c's iconv against the PC's
cat > "$T/ic.c" <<'EOC'
#include <stdio.h>
#include <string.h>
#include <iconv.h>
static int conv(const char *to, const char *from, const char *in, size_t n, char *out, size_t cap)
{
    iconv_t cd = iconv_open(to, from);
    if (cd == (iconv_t)-1) return -1;
    char *i = (char *)in, *o = out; size_t il = n, ol = cap;
    size_t r = iconv(cd, &i, &il, &o, &ol);
    iconv_close(cd);
    return r == (size_t)-1 ? -2 : (int)(cap - ol);
}
int main(void)
{
    char o[64]; int n;
    n = conv("ISO-8859-1", "UTF-8", "R\xc3\xa4ksm\xc3\xb6rg\xc3\xa5s", 13, o, sizeof o);
    printf("%d %d\n", n, n == 10 && !memcmp(o, "R\xe4ksm\xf6rg\xe5s", 10));
    n = conv("UTF-8", "WINDOWS-1252", "\x80\x93", 2, o, sizeof o);
    printf("%d %d\n", n, n == 6 && !memcmp(o, "\xe2\x82\xac\xe2\x80\x9c", 6));
    n = conv("US-ASCII", "UTF-8", "\xc3\xa4", 2, o, sizeof o);
    printf("%d\n", n);
    n = conv("KOI8-R", "UTF-8", "a", 1, o, sizeof o);
    printf("%d\n", n);
    return 0;
}
EOC
cc -std=gnu99 -O1 -fsanitize=address,undefined -I$NS/zenix/shim -I$U/netsurf -I$NS/zenix/override -o "$T/ic" "$T/ic.c" \
    $NS/zenix/zsys.c 2>"$T/ic.log" && "$T/ic" > "$T/ic.txt"
[ "$(tr '\n' ' ' < "$T/ic.txt")" = "10 1 6 1 -2 -1 " ]; check $? "iconv: Latin-1, Windows-1252, a refusal, an unknown charset" "$(cat "$T/ic.txt" "$T/ic.log" | head -5)"
# (D109) zpool.c, zenith-web's small-block pool: a block freed twice and a place inside a block are reported and
# ignored, and the slab's list of freed blocks stays whole (every block given out again once, none twice)
cat > "$T/zp.c" <<'EOC'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zpool.h"
void *zpool_sys_alloc(size_t n) { return malloc(n); }
void zpool_sys_free(void *p) { free(p); }
static int bad[3];
static void told(const void *p, int why) { (void)p; if (why >= 1 && why <= 2) bad[why]++; }
int main(void)
{
    enum { N = 300 };
    char *b[N], *c[N];
    int fail = 0;
    zpool_bad = told;
    for (int i = 0; i < N; i++) { b[i] = zpool_alloc(20); memset(b[i], 0x5a, 20); }    /* (the mark's bytes too) */
    zpool_free(b[7]);
    zpool_free(b[7]);                   /* twice */
    zpool_free(b[9] + 4);               /* inside a block */
    zpool_free(b[11]);
    if (bad[1] != 1 || bad[2] != 1) { printf("reported: twice %d, inside %d\n", bad[1], bad[2]); fail = 1; }
    c[0] = zpool_alloc(20); c[1] = zpool_alloc(20); c[2] = zpool_alloc(20);
    if (c[0] == c[1] || c[1] == c[2] || c[0] == c[2]) { printf("a block given out twice\n"); fail = 1; }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < N; j++)
            if (c[i] == b[j] && j != 7 && j != 11) { printf("a live block given out again\n"); fail = 1; }
    if (zpool_free(c[2]) != 1 || bad[1] != 1) { printf("a good free reported\n"); fail = 1; }
    return fail;
}
EOC
cc -std=gnu99 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$NS/zenix -o "$T/zp" "$T/zp.c" \
    $NS/zenix/zpool.c 2>"$T/zp.log" && "$T/zp" > "$T/zp.out" 2>&1
check $? "zpool.c: a block freed twice and a place inside a block reported and ignored, the freed list whole (D109)" \
    "$(head -3 "$T/zp.log" "$T/zp.out")"

# zinflate.c (gzip and deflate bodies) with miniz's inflater, under the sanitizers
cat > "$T/zi.c" <<'EOC'
#include <stdio.h>
#include <stdlib.h>
#include "zinflate.h"
static int out(void *u, const unsigned char *p, size_t n) { (void)u; fwrite(p, 1, n, stdout); return 0; }
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[2], "rb");
    static unsigned char b[1 << 20];
    size_t n = fread(b, 1, sizeof b, f), at = 0;
    unsigned seed = (unsigned)atoi(argv[3]);
    struct zinflate *z = 0;
    int r = 0;
    while (at < n && !r) {
        seed = seed * 1103515245u + 12345u;
        size_t k = seed % 3000 + 1;     /* (pieces of 1 to 3000 bytes: the header's fields split anywhere) */
        if (k > n - at) k = n - at;
        r = zinflate(&z, atoi(argv[1]), b + at, k, 1, out, 0);
        at += k;
    }
    if (!r) r = zinflate(&z, atoi(argv[1]), b, 0, 0, out, 0);
    zinflate_free(&z);
    return r == 0 ? 0 : 10 - r;
}
EOC
cc -std=gnu99 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$NS/zenix -Iuser/miniz -o "$T/zi" \
    "$T/zi.c" $NS/zenix/zinflate.c user/zcrc.c user/miniz/miniz_tinfl.c 2>"$T/zi.log"
check $? "zinflate.c built for the PC" "$(head -3 "$T/zi.log")"
python3 - "$T" <<'EOP'
import gzip, os, struct, sys, zlib
t = sys.argv[1]
data = b"".join(b"Line %d: R\xc3\xa4ksm\xc3\xb6rg\xc3\xa5s, zenith-web inflates this. " % i + os.urandom(i % 7) for i in range(6000))
open(t + "/plain", "wb").write(data)
open(t + "/a.gz", "wb").write(gzip.compress(data))
raw = zlib.compressobj(9, zlib.DEFLATED, -15)
body = raw.compress(data) + raw.flush()
hdr = b"\x1f\x8b\x08" + bytes([4 | 8 | 16 | 2]) + b"\0\0\0\0\0\3"
hdr += struct.pack("<H", 5) + b"extra" + b"name.html\0" + b"a comment\0"
hdr += struct.pack("<H", zlib.crc32(hdr) & 0xFFFF)
open(t + "/b.gz", "wb").write(hdr + body + struct.pack("<II", zlib.crc32(data), len(data) & 0xFFFFFFFF))
open(t + "/c.zlib", "wb").write(zlib.compress(data))
open(t + "/d.raw", "wb").write(body)
g = gzip.compress(data)
open(t + "/e.cut", "wb").write(g[:len(g) // 2])
bad = bytearray(g); bad[200:260] = b"\xff" * 60
open(t + "/f.bad", "wb").write(bytes(bad))
EOP
for c in "1 a.gz" "1 b.gz" "2 c.zlib" "2 d.raw"; do
    set -- $c; ok=0
    for seed in 1 2 3; do
        "$T/zi" "$1" "$T/$2" $seed > "$T/zi.out" 2>>"$T/zi.err" && cmp -s "$T/zi.out" "$T/plain" || ok=1
    done
    check $ok "zinflate: $2 (enc $1) inflated byte for byte, fed in pieces" "$(head -3 "$T/zi.err")"
done
"$T/zi" 1 "$T/e.cut" 1 > /dev/null 2>>"$T/zi.err"; [ $? = 11 ]; check $? "zinflate: a gzip body cut short is refused"
"$T/zi" 1 "$T/f.bad" 1 > /dev/null 2>>"$T/zi.err"; [ $? = 11 ]; check $? "zinflate: a damaged gzip body is refused" "$(head -3 "$T/zi.err")"

# (D113, patch 0035) position: sticky: scrolled down, a sticky header is drawn at the view's top after what scrolls
# under it, and a sticky box inside a block stays below the top only while its block lasts
cat > "$T/sticky.html" <<'EOH'
<!DOCTYPE html><html><head><style>
body{margin:0} .page{min-height:3000px}
header{position:sticky;top:0;height:40px;background:#c02040;z-index:10}
.c{height:200px;background:#e0e0f0;margin:10px 0}
.box{height:300px;position:relative} .s2{position:sticky;top:50px;height:20px;background:#208040}
</style></head><body><div class="page"><header>top</header><div class="c"></div><div class="box"><div class="s2"></div></div>
<div class="c"></div><div class="c"></div></div></body></html>
EOH
st=""
for sy in 0 400 900; do
    st="$st $sy:$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" SCROLLY=$sy timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/sticky.html" 800 2>/dev/null |
        grep '^rect' | grep 'c02040\|208040' | tr ' ' , | tr '\n' ';')"
done
[ "$st" = " 0:rect,0,0,800,40,c02040;rect,0,260,800,280,208040; 400:rect,0,50,800,70,208040;rect,0,0,800,40,c02040; 900:rect,0,0,800,40,c02040;" ]
check $? "position: sticky: a header at the view's top after the content, a box held only while its block lasts" "$st"
sed 's|<header>top</header>|<header>top <input style="width:200px"></header>|' "$T/sticky.html" > "$T/sticky2.html"
env ASAN_OPTIONS=detect_leaks=0 HOME="$T" SCROLLY=400 "CLICKXY=60 415" TYPE=xq timeout 60 "$T/browser-host" "$PWD/$R" \
    "file://$T/sticky2.html" 800 2>/dev/null | grep -q "^text .*'xq'"
check $? "position: sticky: a click where the scrolled header is drawn reaches its field (typed into)"
cat > "$T/fixed.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0} .page{height:3000px;position:relative}
.bg{position:fixed;inset:0;z-index:-10;background:#e8eef6}
.ban{position:fixed;left:0;right:0;bottom:0;height:30px;background:#203060}
.c{height:200px;background:#fff;margin:10px}
</style></head><body><div class="page"><div class="bg"></div><div class="c"></div><div class="c"></div>
<div class="c" style="margin-top:300px"></div><div class="ban"></div></div></body></html>
EOH
fx=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" SCROLLY=500 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/fixed.html" 800 \
    2>/dev/null | grep '^rect' | tr ' ' , | tr '\n' ';')
[ "$fx" = "rect,0,0,800,600,ffffff;rect,0,0,800,600,e8eef6;rect,10,220,790,420,ffffff;rect,0,570,800,600,203060;" ]
check $? "position: fixed: the view's size, with the view when scrolled: a background (z-index -10) under the content, a banner at the bottom over it" "$fx"
# (D114, patch 0037) inside a scrolled box: a sticky header held at the box's top (drawn after what scrolls under
# it), a fixed box neither moved by the box's scroll nor cut by its overflow (SCROLLBOX: the box scrolled first)
cat > "$T/scrbox.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0}
#sc{height:200px;overflow:auto;position:relative;margin-top:20px}
.h{position:sticky;top:0;height:30px;background:#c02040}
.c{height:150px;background:#e0e0f0;margin:10px 0}
.f{position:fixed;left:0;top:300px;width:100px;height:20px;background:#203060}
</style></head><body><div id="sc"><div class="h">head</div><div class="c"></div><div class="c"></div><div class="c"></div>
<div class="f"></div></div></body></html>
EOH
sb=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" SCROLLY=0 "SCROLLBOX=sc 120" timeout 60 "$T/browser-host" "$PWD/$R" \
    "file://$T/scrbox.html" 800 2>/dev/null | grep '^rect' | grep 'c02040\|203060\|e0e0f0' | tr ' ' , | tr '\n' ';')
[ "$sb" = "rect,0,20,784,90,e0e0f0;rect,0,100,784,236,e0e0f0;rect,0,20,784,50,c02040;rect,0,300,100,320,203060;" ]
check $? "inside a scrolled box: a sticky header at the box's top after what scrolls under it, a fixed box where the view puts it" "$sb"
# (D114, patch 0037) filter: grayscale, invert, brightness, opacity() on a box's colours (D116: and blur)
cat > "$T/filter.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0} div{height:20px}</style></head><body>
<div style="background:#c03020;filter:grayscale(100%)"></div><div style="background:#2050d0;filter:invert(1)"></div>
<div style="background:#c03020;filter:brightness(.5)"></div><div style="background:#c03020;filter:opacity(.5)"></div>
<div style="background:#c03020;filter:blur(2px)"></div><div style="background:#c03020;filter:none"></div></body></html>
EOH
fl=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/filter.html" 800 2>/dev/null |
    grep '^rect' | awk '$3 < 120 && $4 - $2 == 800 { print $6 }' | tr '\n' ' ')
# (D116: blur(2px) is a picture of the box blurred, reaching 6 pixels past it: d = 4, 3 d / 2)
blb=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/filter.html" 800 2>/dev/null |
    grep '^bitmap' | cut -d' ' -f2-5)
[ "$fl" = "ffffff 4d4d4d dfaf2f 601810 df978f c03020 " ] && [ "$blb" = "-6 74 812 32" ]
check $? "filter: grayscale, invert, brightness and opacity() drawn on the box's colours, blur as a blurred picture, none as the box" "$fl / $blb"
# (D114) logical properties as a left-to-right page has them (zcssvar.c: Tailwind 4's px-*, py-*, mx-auto), a
# negative z-index inside an isolate box drawn over that box's background, an SVG's CSS fill
cat > "$T/logical.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0}
.a{padding-block:10px;padding-inline:20px 5px;background:#c02040}
.b{width:200px;margin-inline:auto;background:#208040;height:10px}
.c{position:relative;inset-inline-start:30px;margin-block-start:7px;background:#203060;height:10px;width:50px}
.d{padding-inline:var(--p, 12px);background:#808000} .e{padding-block:3px !important;background:#008080}
.iso{position:relative;isolation:isolate;background:#e0e0e0;height:20px}
.pill{position:absolute;inset:0;z-index:-10;background:#3070f0}
.fl{fill:#11aa33} :root{--a:var(--b);--b:#123456}
</style></head><body><div class="a" id="a">x</div><div class="b" id="b"></div><div class="c" id="c"></div>
<div class="d" id="d">y</div><div class="e" id="e">z</div><div class="iso" id="iso"><span class="pill"></span></div>
<svg class="fl" width="10" height="10" viewBox="0 0 10 10"><path d="M0 0H10V10H0Z"/></svg>
<svg width="10" height="10" viewBox="0 0 10 10"><path fill="var(--a)" d="M0 0H10V10H0Z"/></svg></body></html>
EOH
lgo=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" BOXES=1 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/logical.html" 800 2>/dev/null)
lg=$(echo "$lgo" | grep '^box [a-e] ' | cut -d' ' -f2- | tr ' ' , | tr '\n' ';')
[ "$lg" = "a,0,0,800,37;b,300,37,200,10;c,30,54,50,10;d,0,64,800,17;e,0,81,800,23;" ]
check $? "logical properties: padding-block/-inline (two values), margin-inline auto, inset-inline-start, margin-block-start, a var(), !important" "$lg"
iso=$(echo "$lgo" | grep '^rect' | grep 'e0e0e0\|3070f0' | cut -d' ' -f6 | tr '\n' ' ')
[ "$iso" = "e0e0e0 3070f0 " ]
check $? "isolation: isolate: a z-index -10 child drawn over its isolate parent's background" "$iso"
echo "$lgo" | grep -q '^path .*11aa33' && echo "$lgo" | grep -q '^path .*123456'
check $? "an inline SVG's fill from a CSS class (fill-* on the <svg>), and fill=\"var(--a)\" through a variable naming another" "$(echo "$lgo" | grep '^path' | cut -c1-60 | tr '\n' ' ')"
# (D114, patch 0037) #RGBA and #RRGGBBAA colours (Tailwind 4 writes transparent as #0000): half see-through red over
# white, nothing drawn for #0000, #f008, #123 as before
cat > "$T/hexa.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0;background:#fff} div{height:10px}
.a{background:#c0302080} .b{background:#0000} .c{background:#f008} .d{background:#123}
</style></head><body><div class="a"></div><div class="b"></div><div class="c"></div><div class="d"></div></body></html>
EOH
hx=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/hexa.html" 800 2>/dev/null |
    grep '^rect' | awk '$3 < 40 && $4 - $2 == 800 && $5 - $3 == 10 { print $3 ":" $6 }' | tr '\n' ' ')
[ "$hx" = "0:e09890 20:ff7777 30:112233 " ]
check $? "#RRGGBBAA and #RGBA colours, #0000 transparent" "$hx"
# (D114) a button's overflow visible, as Firefox's: a badge placed above a tab button is drawn; its content centred
cat > "$T/badge.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0;padding:50px}
.btn{position:relative;display:flex;height:44px;align-items:center}
.badge{position:absolute;top:-19px;left:19px;height:24px;background:#30c060}
</style></head><body><button class="btn">Assistent<span class="badge">Nyhet</span></button></body></html>
EOH
bd=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/badge.html" 800 2>/dev/null |
    grep '30c060' | cut -d' ' -f2-5)
by=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/badge.html" 800 2>/dev/null |
    grep "'Assistent'" | cut -d' ' -f3)
[ -n "$bd" ] && [ "$(echo "$bd" | cut -d' ' -f2)" -lt 50 ] && [ "${by:-0}" -ge 70 ] && [ "${by:-0}" -le 84 ]
check $? "a badge above its button drawn (a button's overflow visible), the button's text centred in its 44 pixels" "$bd / $by"
# (D114, patch 0037) zenith-web-js: a big inline script's text emptied once it has run (what it made stays), a short
# function's source kept for toString(), a long one's not (QuickJS kept a copy of every function's source)
python3 - "$T/bigscript.html" <<'EOP'
import sys
big = "/*" + "x" * 17000 + "*/ window.k = 7;"
long_fn = "function longf() { var a = 0; " + "a += 1; " * 300 + "return a; }"
open(sys.argv[1], "w").write("<!DOCTYPE html><html><head><title>t</title></head><body><script>%s</script><script>%s\n"
    "document.title = 'len ' + document.scripts[0].text.length + ' k ' + window.k + ' ts ' + (function(){return 1}).toString()"
    " + ' long ' + (longf.toString().indexOf('native') > 0) + ' ' + longf();</script></body></html>" % (big, long_fn))
EOP
bs=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host-js" "$PWD/$R" "file://$T/bigscript.html" 800 2>/dev/null |
    grep '^title' | tail -1)
[ "$bs" = "title len 0 k 7 ts function(){return 1} long true 300" ]
check $? "a 17 KB inline script's text emptied once run (its global kept), toString() of a short function its source, of a long one native code" "$bs"
# (D116) the setting script-source: every function's source kept, the long one's toString() its text
mkdir -p "$T/ssrc/.config/zenith-web" && echo "script-source yes" > "$T/ssrc/.config/zenith-web/settings"
bs2=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T/ssrc" timeout 60 "$T/browser-host-js" "$PWD/$R" "file://$T/bigscript.html" 800 2>/dev/null |
    grep '^title' | tail -1)
[ "$bs2" = "title len 0 k 7 ts function(){return 1} long false 300" ]
check $? "script-source yes: a long function's toString() its source, not native code" "$bs2"

# (D116) the symbols font: a character the Go fonts lack (here a menu bar and a check) takes its advance from
# display/ttf/zenix-symbols.ttf, as zplot.c measures it (ZSYM=0: Go's box, 8 pixels, as before)
printf '<!DOCTYPE html><html><head><meta charset="utf-8"><style>body{margin:0;font-size:14px} span{display:inline-block}</style></head><body><span id="m">\xe2\x98\xb0\xe2\x9c\x93</span> <span id="t">ab</span></body></html>' > "$T/sym.html"
sy=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZFONTS="$PWD/display/ttf" BOXES=1 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/sym.html" 800 2>/dev/null | grep '^box [mt] ' | cut -d' ' -f2,5 | tr '\n' ' ')
sy0=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" ZFONTS="$PWD/display/ttf" ZSYM=0 BOXES=1 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/sym.html" 800 2>/dev/null | grep '^box [mt] ' | cut -d' ' -f2,5 | tr '\n' ' ')
[ "$sy" = "m 25 t 16 " ] && [ "$sy0" = "m 17 t 16 " ]
check $? "the symbols font: a menu bar and a check measured from it (25 pixels at 14 px; 17, two boxes, without it)" "$sy / $sy0"

# (D116, patch 0038) a shop's search field and buttons: min-height with box-sizing border-box is the border box's (a
# padded one-row textarea was 72 pixels, not 48), an absolute box in a padded flex container is placed from its
# padding box (bottom: 4px), a <button> shown as flex is block-level and as wide as its content, and a custom
# property set to initial makes var() take its fallback (Tailwind 4's * { --tw-leading: initial })
cat > "$T/fields.html" <<'EOH'
<!DOCTYPE html><html><head><style>*{box-sizing:border-box;margin:0;padding:0} body{font-size:16px}
#w{position:relative;display:flex;flex-direction:column;padding:4px 0;height:56px;width:400px}
#q{min-height:48px;height:48px;padding:12px 24px;line-height:24px;width:100%;resize:none}
#g{position:absolute;right:4px;bottom:4px;width:48px;height:48px}
#b{display:flex;padding:10px 20px;font-size:14px;line-height:20px} #c{display:inline-block}
:root{--lh:22px} *{--tw-leading:initial} #p{line-height:var(--tw-leading,var(--lh))}
</style></head><body><div id="w"><textarea id="q" rows="1"></textarea><span id="g"></span></div>
<button id="b" type="button"><span>Skapa konto</span></button><span id="c">x</span><p id="p">a</p></body></html>
EOH
fb=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" BOXES=1 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/fields.html" 800 2>/dev/null |
    grep '^box [qgbcp] ' | cut -d' ' -f2- | tr ' ' , | tr '\n' ';')
echo "$fb" | grep -q '^q,0,4,400,48;g,348,4,48,48;b,0,56,[0-9]*,[0-9]*;c,0,9[0-9],[0-9]*,[0-9]*;p,0,[0-9]*,800,22;$' &&
    [ "$(echo "$fb" | cut -d';' -f3 | cut -d, -f4)" -lt 200 ]
check $? "min-height border-box, an absolute box in a padded flex box, a flex <button> block-level and fit, var() past initial" "$fb"

# (D116, patch 0038) filter's blur() and drop-shadow(): a blurred fill as a picture of it blurred (three box blurs of
# d = 15 pixels for 8px, reaching 23 past the box), a drop-shadow as the box drawn first in its colour, moved
cat > "$T/blur.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0} div{width:100px;height:40px}
#a{background:#c03020;filter:blur(8px)} #b{background:#2050d0;filter:drop-shadow(4px 6px 0 #000000);margin-top:40px}</style></head>
<body><div id="a"></div><div id="b"></div></body></html>
EOH
bl=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/blur.html" 800 2>/dev/null |
    grep -E '^(rect|bitmap)' | sed 1d | cut -d' ' -f1-6 | tr '\n' ';')
[ "$bl" = "bitmap -23 -23 146 86 ffffff;rect 4 86 104 126 000000;rect 0 80 100 120 2050d0;" ]
check $? "filter blur(): a fill as a blurred picture reaching past the box; drop-shadow(): the box in its colour, moved, under it" "$bl"

# (D117, patch 0039) a comment before an at-rule (styled-components' "/*!sc*/"): the @media's var() resolved; <source>
# and <track> void (a <picture> keeps its <img>); innerHTML keeps a leading <script> (React makes script elements so)
cat > "$T/d117.html" <<'EOH'
<!DOCTYPE html><html><head><style>:root{--o:320px}/*!sc*/
@media screen and (min-width:10px){#w{width:calc(100% - var(--o))}}</style></head><body style="margin:0">
<div id="w">w</div><picture id="p"><source srcset="a 1x"><source srcset="b 1x"><img src="c" alt=""></picture>
<script>var p=document.getElementById('p'),d=document.createElement('div');d.innerHTML='<script><\/script>';
document.title='kids '+[].map.call(p.childNodes,function(c){return c.nodeName}).join(',')+' script '+(d.firstChild?d.firstChild.nodeName:'none');</script></body></html>
EOH
dw=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" BOXES=1 timeout 60 "$T/browser-host-js" "$PWD/$R" "file://$T/d117.html" 800 2>/dev/null |
    grep -E '^box w |^title kids' | tail -2 | tr '\n' ';')
[ "$dw" = "box w 0 0 480 17;title kids SOURCE,SOURCE,IMG script SCRIPT;" ] || [ "$dw" = "title kids SOURCE,SOURCE,IMG script SCRIPT;box w 0 0 480 17;" ]
check $? "a comment before an @media (its var() resolved), <source> void in a <picture>, innerHTML's leading <script> kept" "$dw"

# (D117) inline SVG: <use href="#id"> draws the <symbol> it names, mapped onto its box (a sprite's icons were empty), and
# an <svg> without width and height takes the default object size, 300 wide, in its viewBox's shape (a logo sized
# width: 100% in a shrinking box was 0 wide)
cat > "$T/use.html" <<'EOH'
<!DOCTYPE html><html><head><style>body{margin:0} .h{display:flex;height:40px} .h svg{width:100%}</style></head><body>
<svg style="display:none"><symbol id="sq" viewBox="0 0 10 10"><path d="M0 0H10V10H0Z" fill="#c03020"/></symbol></svg>
<svg width="40" height="40" viewBox="0 0 40 40"><use href="#sq"></use></svg>
<div class="h"><a id="a" href="#"><svg viewBox="0 0 100 20"><path d="M0 0H100V20H0Z"/></svg></a></div></body></html>
EOH
us=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" BOXES=1 timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/use.html" 800 2>/dev/null |
    grep -E '^path .*c03020|^box a ' | cut -d' ' -f1-6 | sort -u | tr '\n' ';')
[ "$us" = "box a 0 43 300 63;path 13 0 0 1000000 c03020;" ]
check $? "inline SVG: <use> of a <symbol> drawn at its box's size; an <svg> without width and height 300 wide" "$us"

# (D117) a theme variable set per body class (.site-B on <body>, read from the page before its <head>'s sheets are
# converted): the rule naming the body's class is the page's own value; other sites' classes and dark variants not
cat > "$T/bodycls.html" <<'EOH'
<!DOCTYPE html><html><head><style>.site-A{--c:#aa0000} .site-B{--c:#00bb00} .site-B [data-theme='dark']{--c:#000000}
#x{height:10px;background:var(--c)}</style></head><body class="foo site-B"><div id="x"></div></body></html>
EOH
bc=$(env ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/bodycls.html" 800 2>/dev/null |
    grep '^rect' | sed -n 2p | cut -d' ' -f6)
[ "$bc" = "00bb00" ]
check $? "a variable set by the rule naming <body>'s class (a site's theme), not by other classes' rules" "$bc"

# (D111) memory running out at every point of a styled page's load (MEMCAP: the host's allocator refuses a request that
# would take it past the cap, as Zenix's memory ends; the caches are emptied after it as zweb.c does): no use after
# free, double free or wild free under the sanitizers (libcss freed a parent's bloom filter after a failed selection:
# Zenix patch 0034), at caps from where the page cannot start to where it fits
python3 - "$T/oom.html" <<'EOP'
import sys
css = "".join(".c%d { color: #%06x; padding: %dpx } .c%d > .c%d { margin: %dpx }\n" % (i, i * 2654435 & 0xffffff, i % 9, i, i + 1, i % 5) for i in range(400))
body = "".join("<div class='c%d c%d'><p class='c%d'>text %d <span class='c%d'>s</span></p>" % (i, i + 1, i + 2, i, i + 3) for i in range(300)) + "</div>" * 300
open(sys.argv[1], "w").write("<!DOCTYPE html><html><head><style>%s</style></head><body>%s</body></html>" % (css, body))
EOP
bad=""
for cap in 1500 1600 1700 1800 1900 2000 2100 2200 2300 2400; do
    for b in browser-host browser-host-js; do
        env ASAN_OPTIONS=detect_leaks=0 HOME="$T" MEMCAP=$cap LOADMS=2000 timeout 120 "$T/$b" "$PWD/$R" "file://$T/oom.html" 800 \
            > /dev/null 2> "$T/oom.err"
        r=$?
        if [ $r -gt 1 ] || grep -q 'Sanitizer\|runtime error' "$T/oom.err"; then
            bad="$bad $b@$cap($r: $(grep -m1 -o 'Sanitizer: [a-z-]*\|runtime error.*' "$T/oom.err"))"
        fi
    done
done
[ -z "$bad" ]; check $? "memory running out at 10 points of a styled page's load: no sanitizer error, both front ends" "$bad"
# (round 14, docs/d94-render.md section 25: zpath.c, patch 0043) SVG paths as zplot.c draws them, read from the spans:
# a ring with its hole by nonzero (the inner circle the other way round) and by evenodd (both the same way), the arcs'
# flags written together ("a10 10 0 1020 0", which stopped the path before), a sub-path of 150 corners whole (round 13
# drew at most 64 corners of a piece: a fragment), a stroke 4 wide, its edges' pixels partly covered; and, when
# rsvg-convert is there, every pixel within reach of its drawing of the same picture
python3 - "$T/svgshapes.html" "$T/svgshapes.svg" <<'EOP'
import math, sys
star = "M160 20" + "".join("L%.2f %.2f" % (160 + (18 if i % 2 else 16) * math.sin(i * math.pi / 75),
                                             20 - (18 if i % 2 else 16) * math.cos(i * math.pi / 75)) for i in range(1, 150)) + "Z"
inner = ('<path d="M10 20a10 10 0 1020 0a10 10 0 10-20 0ZM15 20a5 5 0 1 1 10 0a5 5 0 1 1-10 0Z" fill="#000"/>'
         '<path fill-rule="evenodd" d="M40 20a10 10 0 1020 0a10 10 0 10-20 0ZM45 20a5 5 0 1010 0a5 5 0 10-10 0Z" fill="#000"/>'
         '<path d="M70 32.5H120" stroke="#000" stroke-width="4" fill="none"/>'
         '<path d="M75 8h.01M85 4l10 8" stroke="#000" stroke-width="4" stroke-linecap="round" fill="none"/>'
         '<path d="%s" fill="#000"/>' % star)
svg = '<svg xmlns="http://www.w3.org/2000/svg" width="200" height="40" viewBox="0 0 200 40">%s</svg>' % inner
open(sys.argv[2], "w").write(svg)
open(sys.argv[1], "w").write('<!DOCTYPE html><html><head><style>body{margin:0}</style></head><body>%s</body></html>' % svg)
EOP
env LC_ALL=C ASAN_OPTIONS=detect_leaks=0 HOME="$T" timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/svgshapes.html" 800 \
    > "$T/svgshapes.txt" 2>/dev/null
ref=""; command -v rsvg-convert >/dev/null && rsvg-convert -b white "$T/svgshapes.svg" -o "$T/svgshapes.png" 2>/dev/null &&
    ref="$T/svgshapes.png"
python3 - "$T/svgshapes.txt" "$ref" <<'EOP'
import sys
cov = {}
for l in open(sys.argv[1]):
    p = l.split()
    if p and p[0] == "span":
        x0, y, x1, c = map(int, p[1:5])
        for x in range(x0, x1):
            cov[(x, y)] = max(cov.get((x, y), 0), c)
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what); fails += 0 if ok else 1
g = lambda x, y: cov.get((x, y), 0)
check(g(20, 20) == 0 and g(12, 20) == 256 and g(20, 12) == 256 and g(20, 28) == 256,
      "SVG: a ring's hole by nonzero, its arcs' flags written together (hole %d, ring %d %d %d)" % (g(20, 20), g(12, 20), g(20, 12), g(20, 28)))
check(g(50, 20) == 0 and g(42, 20) == 256 and g(50, 27) == 256,
      "SVG: a ring's hole by fill-rule evenodd (hole %d, ring %d %d)" % (g(50, 20), g(42, 20), g(50, 27)))
check(g(95, 31) == 256 and g(95, 33) == 256 and g(95, 29) == 0 and g(95, 36) == 0 and 0 < g(95, 30) < 256,
      "SVG: a stroke 4 wide, its edge rows partly covered (%s)" % [g(95, y) for y in range(28, 37)])
check(g(160, 20) == 256 and g(160 + 14, 20) == 256 and g(160 - 15, 20) == 256 and g(160, 34) == 256,
      "SVG: a sub-path of 150 corners filled whole (%d %d %d %d)" % (g(160, 20), g(174, 20), g(145, 20), g(160, 34)))
check(any(0 < c < 256 for c in cov.values()), "SVG: the edges' pixels partly covered (anti-aliased)")
check(g(75, 8) == 256 and g(68, 32) == 0 and g(85, 4) == 256,
      "SVG: round ends (Lucide's dot of a line .01 long drawn; a butt end not past its point) (%d %d %d)" % (g(75, 8), g(68, 32), g(85, 4)))
if sys.argv[2]:
    from PIL import Image
    r = Image.open(sys.argv[2]).convert("L")
    off = [(x, y) for y in range(40) for x in range(200) if abs((255 - min(255, g(x, y))) - r.getpixel((x, y))) > 64]
    tot = sum(abs((255 - min(255, g(x, y))) - r.getpixel((x, y))) for y in range(40) for x in range(200)) / 8000
    check(not off and tot < 4, "SVG: every pixel within 64 levels of rsvg-convert's drawing, %.2f on average (%s)" % (tot, off[:5]))
else:
    print("SKIP the comparison with rsvg-convert (not installed)")
sys.exit(1 if fails else 0)
EOP
[ $? = 0 ] || fail=1
# (round 14, patch 0044) the space before a text that starts an inline is kept (Hacker News's "Caught (space.com)" ran
# together), once: not doubled when the text before already ends with one, and none at a line's start
sp() {
    printf '<!DOCTYPE html><html><head><style>body{margin:0;font:13px sans-serif} .s{font-size:8pt}</style></head><body>%s</body></html>' "$1" > "$T/sp.html"
    env LC_ALL=C ASAN_OPTIONS=detect_leaks=0 HOME="$T" ${2:+$2} timeout 60 "$T/browser-host" "$PWD/$R" "file://$T/sp.html" 800 2>/dev/null |
        awk "/^text .* '\\(/{print \$2; exit}"
}
a0=$(sp '<span><a href="x">Caught</a><span class="s">(<a href="y">site</a>)</span></span>')
a1=$(sp '<span><a href="x">Caught</a><span class="s"> (<a href="y">site</a>)</span></span>')
a1s=$(sp '<span><a href="x">Caught</a><span class="s"> (<a href="y">site</a>)</span></span>' ZSLIM_OFF=1)
a2=$(sp '<span><a href="x">Caught</a> <span class="s"> (<a href="y">site</a>)</span></span>')
b0=$(sp 'AB<span>(C)</span>'); b1=$(sp 'AB<span> (C)</span>'); b2=$(sp 'AB <span> <b></b> (C)</span>')
c1=$(sp '<span> (C)</span>')
[ -n "$a0" ] && [ -n "$a1" ] && [ "$a1" -ge $((a0 + 2)) ] && [ "$a1s" = "$a1" ] && [ "$a2" = "$a1" ] &&
    [ "$b1" -ge $((b0 + 2)) ] && [ "$b2" = "$b1" ] && [ "$c1" = 0 ]
check $? "the space before an inline's text kept once (HN's title and site: ( at $a0 without the space, $a1 with it, $a1s unslimmed, $a2 with two; AB(C) $b0, AB (C) $b1, $b2; at a line's start $c1)"
exit $fail
