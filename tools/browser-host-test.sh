#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's engine on the PC (DESIGN D82, docs/d82-browser.md section 9): NetSurf's core and libraries from
# ports/netsurf (the pinned copy, the generated files, Zenix's overrides and zsys.c: the same source lists as the Amiga
# build, `make ns-sources`) built for the PC under AddressSanitizer and UBSan with a headless front end
# (tools/host/browser-host.c, every character SIZE/2 pixels wide), the test pages of tools/tests/browser/ loaded from
# files and drawn once whole. Checked from the drawing orders: the title, the Swedish text as UTF-8, the float on the
# left with the paragraph beside it, the three flex items side by side in one row and equally wide, the table's
# cells in rows and its coloured cell, the GIF decoded (its first pixel), the page's height; and that nothing overflowed or
# misbehaved (the sanitizers end the run otherwise; leaks are not checked: NetSurf keeps caches until its exit). zsys.c's iconv is checked too (UTF-8, Latin-1, Windows-1252).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-browser-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2${3:+: $3}"; fail=1; fi; }
NS=ports/netsurf; U=$NS/upstream
INC=(-I$NS/zenix/shim -I$U/libwapcaplet/include -I$U/libparserutils/include -I$U/libhubbub/include -I$U/libdom/include
     -I$U/libcss/include -I$U/libnsutils/include -I$U/libnsgif/include -I$U/libnsbmp/include)
CF=(-std=gnu99 -O1 -g -w -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all
    "-D_ALIGNED=__attribute__((aligned))" -DSTMTEXPR=1)
CORE=(-I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$U/netsurf/content/handlers -I$NS/zenix "${INC[@]}"
      -DWITH_BMP -DWITH_GIF -DNETSURF_LOG_LEVEL=WARNING '-DNETSURF_UA_FORMAT_STRING="Mozilla/5.0 (%s) NetSurf/%d.%d"'
      '-DNETSURF_HOMEPAGE="about:welcome"' '-DNETSURF_BUILTIN_LOG_FILTER="(level:WARNING)"'
      '-DNETSURF_BUILTIN_VERBOSE_FILTER="(level:VERBOSE)"')
make -s ns-sources > "$T/list" || { echo "FAIL make ns-sources"; exit 1; }
mkdir -p "$T/o"
n=0
build() {   # LIB FILE
    local o="$T/o/$(echo "$2" | tr '/' '_').o" f
    if [ "$1" = core ]; then
        f=("${CORE[@]}")
    else
        read -r -a f <<< "$(grep "^def $1 " "$T/list" | cut -d' ' -f3-)"
        f=(-I$U/$1/src "${f[@]}" "${INC[@]}")
    fi
    cc "${CF[@]}" "${f[@]}" -c "$2" -o "$o" 2>>"$T/cc.log" || { echo "$2" >> "$T/bad"; return 1; }
}
while read -r kind lib file; do
    [ "$kind" = src ] || continue
    build "$lib" "$file" &
    n=$((n + 1)); [ $((n % 16)) = 0 ] && wait
done < "$T/list"
wait
[ ! -s "$T/bad" ]; check $? "$n upstream files built for the PC" "$(head -3 "$T/bad" 2>/dev/null; grep -m3 error "$T/cc.log")"
cc "${CF[@]}" -I$NS/zenix/override -I$U/netsurf -I$U/netsurf/include -I$NS/zenix "${INC[@]}" \
    -o "$T/browser-host" tools/host/browser-host.c $NS/zenix/zsys.c "$T"/o/*.o 2>"$T/ld.log"
check $? "the headless front end linked" "$(grep -m3 -E 'error|undefined' "$T/ld.log")"
[ $fail = 0 ] || exit 1
R=$U/netsurf/resources
cp $NS/gen/Messages "$T/Messages"
P="$T/pages"; mkdir -p "$P"; cp tools/tests/browser/* "$P/"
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
exit $fail
