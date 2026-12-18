#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copy NetSurf's release source into ports/netsurf/upstream/ (DESIGN D82, docs/d82-browser.md section 3): the
# browser's core and the libraries the Zenix build compiles, with their licences, unchanged; and make the files
# upstream's own build generates (ports/netsurf/gen/) with the same generators. Zenix's own files (ports/netsurf/zenix/,
# netsurf.mk, README) are not touched. JavaScript (zenith-web-js, docs/d82-browser.md section 14): QuickJS-ng's release
# (MIT) into upstream/quickjs/, and netsurf-switch's QuickJS back end (GPL-2.0, a pinned commit of that NetSurf fork)
# into upstream/netsurf/content/handlers/javascript/quickjs/; then Zenix's patches (ports/netsurf/patches/*.patch, in
# their order: each one's head says what, why and from where) are applied to the copy. For an update:
#   tools/netsurf-vendor.sh netsurf-all-X.Y.tar.gz netsurf-switch-COMMIT.tar.gz quickjs-ng-X.Y.Z.tar.gz
# then put the archives' names, sizes and sha256 into ports/netsurf/README, build, run tools/browser-host-test.sh and
# tools/browser-test.sh (a patch that no longer applies stops the script).
# Needs on the PC: tar, patch, perl (two of upstream's generators, read: they only read their tables and write one .inc
# file), a C compiler (libcss's property parser generator) and python3 (hubbub's element table, which upstream makes
# with gperf: the same table, searched by name with a binary search, see gen_elements below; the back end's runtime.js
# as a C array).
set -e
cd "$(dirname "$0")/.."
T=$1 TSW=$2 TQJ=$3
[ -f "$T" ] && [ -f "$TSW" ] && [ -f "$TQJ" ] ||
    { echo "usage: tools/netsurf-vendor.sh netsurf-all-X.Y.tar.gz netsurf-switch-COMMIT.tar.gz quickjs-ng-X.Y.Z.tar.gz" >&2; exit 2; }
W=$(mktemp -d "${TMPDIR:-/tmp}/nsvendor.XXXXXX")
trap 'rm -rf "$W"' EXIT
mkdir "$W/src" "$W/tool" "$W/sw" "$W/qj"
tar -xzf "$T" -C "$W/src"
tar -xzf "$TSW" -C "$W/sw" --wildcards '*/netsurf/content/handlers/javascript/quickjs/*' '*/netsurf/content/handlers/html/rebuild.*' \
    '*/netsurf/content/handlers/html/canvas.*'
tar -xzf "$TQJ" -C "$W/qj"
S=$(echo "$W"/src/netsurf-all-*)
[ -d "$S/netsurf" ] || { echo "netsurf-vendor: $T is not a netsurf-all release" >&2; exit 1; }
U=ports/netsurf/upstream
G=ports/netsurf/gen
rm -rf "$U" "$G"
mkdir -p "$U" "$G"

# the libraries: their headers, sources and licence (no tests, no build systems)
for l in libwapcaplet libparserutils libhubbub libdom libcss libnsutils libnsgif libnsbmp libsvgtiny; do
    mkdir -p "$U/$l"
    cp "$S/$l/COPYING" "$U/$l/"
    cp -r "$S/$l/include" "$S/$l/src" "$U/$l/"
done
cp -r "$S/libdom/bindings" "$U/libdom/"
rm -rf "$U/libdom/bindings/xml"                 # XML documents (expat/libxml2): not built
find "$U" -name Makefile -delete
find "$U" \( -name '*.py' -o -name '*.pl' -o -name '*.gperf' -o -name '*.gen' -o -name 'css_property_parser_gen.c' \) -delete

# the browser's core (GPL-2.0, some files MIT): content, desktop, utils, include, the resources Zenix installs
N=$U/netsurf
mkdir -p "$N/resources"
cp "$S/netsurf/COPYING" "$N/"
cp -r "$S/netsurf/content" "$S/netsurf/desktop" "$S/netsurf/utils" "$S/netsurf/include" "$N/"
rm -rf "$N/content/handlers/javascript/duktape" "$N/content/handlers/javascript/WebIDL"
find "$N" \( -name Makefile -o -name '*.pl' -o -name '*.py' \) -delete
cp "$S/netsurf/resources/"{default.css,adblock.css,quirks.css,internal.css} "$N/resources/"
cp "$S/netsurf/resources/en/"{welcome.html,credits.html,licence.html} "$N/resources/"

# generated: libparserutils' charset aliases and hubbub's entities (upstream's perl generators, run in the release copy)
(cd "$S/libparserutils" && perl build/make-aliases.pl)
mkdir -p "$G/libparserutils"
cp "$S/libparserutils/src/charset/aliases.inc" "$G/libparserutils/"
(cd "$S/libhubbub" && PERL_HASH_SEED=0 PERL_PERTURB_KEYS=0 perl build/make-entities.pl)   # (the same tree every run)
mkdir -p "$G/libhubbub/treebuilder"
# the entity tree in 10 bytes a node instead of upstream's 18 (209 KB -> 116 KB of the program; docs/d82-browser.md
# section 13): the same tree, its fields in a packed struct of Zenix's (int16 links: 11,631 nodes; a 24-bit value: the
# code points end at 0x1D7FF), named dict through a macro, so that upstream's entities.c reads it unchanged
python3 -I - "$S/libhubbub/src/tokeniser/entities.inc" "$G/libhubbub/entities.inc" <<'EOF'
import re, sys
src = open(sys.argv[1]).read()
head, rest = src.split("static hubbub_entity_node dict[] = {", 1)
body, tail = rest.split("};", 1)
nodes = re.findall(r"\{\s*(-?\w+),\s*(-?\w+),\s*(-?\w+),\s*(-?\w+),\s*(-?\w+)\s*\}", body)
assert len(nodes) < 32767 and all(int(v, 0) < (1 << 24) for *_, v in nodes)
out = [head.rstrip() + "\n\n/* (tools/netsurf-vendor.sh: the tree re-packed: 10 bytes a node, links int16, the value 24 bits) */\n"
       "typedef struct __attribute__((packed)) {\n\tint16_t lt, eq, gt;\n\tuint8_t split;\n\tuint32_t value : 24;\n"
       "} hubbub_entity_node_z;\n#define dict dict_z\n\nstatic const hubbub_entity_node_z dict[] = {\n"]
out += ["\t{ %s, %s, %s, %s, %s },\n" % (lt, eq, gt, split, v) for split, lt, eq, gt, v in nodes]
out.append("};" + tail)
open(sys.argv[2], "w").write("".join(out))
EOF

# generated: hubbub's element names (upstream: gperf over element-type.gperf; here the same table sorted, searched
# without regard to case, as gperf's %ignore-case does)
python3 -I - "$S/libhubbub/src/treebuilder/element-type.gperf" "$G/libhubbub/treebuilder/autogenerated-element-type.c" <<'EOF'
import sys
rows, on = [], False
for line in open(sys.argv[1]):
    line = line.rstrip('\n')
    if line == '%%':
        on = not on
        continue
    if on and line.strip():
        name, typ = [x.strip() for x in line.split(',')]
        rows.append((name.lower(), typ))
rows.sort()
with open(sys.argv[2], 'w') as f:
    f.write('/* Generated by tools/netsurf-vendor.sh from hubbub\'s element-type.gperf (MIT, as hubbub). */\n')
    f.write('#include <string.h>\n#include <strings.h>\n#include "treebuilder/element-type.h"\n')
    f.write('static const struct element_type_map wordlist[] = {\n')
    for n, t in rows:
        f.write('\t{ "%s", %s },\n' % (n, t))
    f.write('};\n')
    f.write('''static const struct element_type_map *
hubbub_element_type_generated_lookup(const char *str, size_t len)
{
\tint lo = 0, hi = (int)(sizeof(wordlist) / sizeof(wordlist[0])) - 1;
\twhile (lo <= hi) {
\t\tint mid = (lo + hi) / 2, c = strncasecmp(str, wordlist[mid].name, len);
\t\tif (c == 0 && wordlist[mid].name[len] != 0) c = -1;
\t\tif (c == 0) return &wordlist[mid];
\t\tif (c < 0) hi = mid - 1; else lo = mid + 1;
\t}
\treturn NULL;
}
''')
EOF

# generated: libcss's property parsers (upstream's generator, a C program, built and run on the PC)
cc -O1 -o "$W/tool/gen_parser" "$S/libcss/src/parse/properties/css_property_parser_gen.c"
mkdir -p "$G/libcss/parse/properties"
grep -E '^[^#][^:]+:' "$S/libcss/src/parse/properties/properties.gen" | while IFS= read -r line; do
    p=${line%%:*}
    "$W/tool/gen_parser" -o "$G/libcss/parse/properties/autogenerated_$p.c" "$line"
done

# generated: libsvgtiny's named colours (zenith-web-js's inline SVG, section 16), which upstream makes with gperf: the
# same table, searched by name with a binary search
mkdir -p "$G/libsvgtiny"
python3 -I - "$S/libsvgtiny/src/colors.gperf" "$G/libsvgtiny/autogenerated_colors.c" <<'EOF'
import re, sys
body = open(sys.argv[1]).read().split("%%")[1]
rows = sorted(re.findall(r"^(\w+),\s*(svgtiny_RGB\([^)]*\))", body, re.M))
with open(sys.argv[2], "w") as f:
    f.write("/* generated by tools/netsurf-vendor.sh from libsvgtiny's src/colors.gperf (MIT; upstream: gperf) */\n")
    f.write("#include <string.h>\n#include \"svgtiny.h\"\n#include \"svgtiny_internal.h\"\n\n")
    f.write("static const struct svgtiny_named_color svgtiny_colors[] = {\n")
    for n, c in rows:
        f.write('\t{ "%s", %s },\n' % (n, c))
    f.write("};\n")
    f.write("""static const struct svgtiny_named_color *
svgtiny_color_lookup(register const char *str, register size_t len)
{
\tint lo = 0, hi = (int)(sizeof(svgtiny_colors) / sizeof(svgtiny_colors[0])) - 1;
\twhile (lo <= hi) {
\t\tint mid = (lo + hi) / 2, c = strncmp(str, svgtiny_colors[mid].name, len);
\t\tif (c == 0 && svgtiny_colors[mid].name[len] != 0) c = -1;
\t\tif (c == 0) return &svgtiny_colors[mid];
\t\tif (c < 0) hi = mid - 1; else lo = mid + 1;
\t}
\treturn NULL;
}
""")
EOF

# the English messages (upstream's FatMessages, the "any" platform's keys)
perl "$S/netsurf/tools/split-messages.pl" -l en -p any -f messages -o "$G/Messages" "$S/netsurf/resources/FatMessages"
sed -i '1s|generated from .*/netsurf/resources/|generated from netsurf/resources/|' "$G/Messages"   # (not this PC's path)

# JavaScript: QuickJS-ng (the engine's sources and headers, its licence; no tests, no qjs/qjsc, no libc module)
QS=$(echo "$W"/qj/quickjs-*)
[ -f "$QS/quickjs.c" ] || { echo "netsurf-vendor: $TQJ is not a quickjs-ng release" >&2; exit 1; }
mkdir -p "$U/quickjs"
cp "$QS"/{LICENSE,quickjs.c,quickjs.h,quickjs-atom.h,quickjs-opcode.h,libregexp.c,libregexp.h,libregexp-opcode.h} "$U/quickjs/"
cp "$QS"/{libunicode.c,libunicode.h,libunicode-table.h,dtoa.c,dtoa.h,cutils.h,list.h} "$U/quickjs/"
cp "$QS"/builtin-*.h "$U/quickjs/"
# netsurf-switch's QuickJS back end (GPL-2.0, as NetSurf; its authors' copyright in every file) and its html/rebuild.c
# (taken in by patch 0001), and its canvas (html/canvas.[ch], qjs_canvas.c: step 4, DESIGN D90, adapted by patch 0011)
SW=$(echo "$W"/sw/netsurf-switch-*)
B=$N/content/handlers/javascript/quickjs
mkdir -p "$B"
cp "$SW"/netsurf/content/handlers/javascript/quickjs/{quickjs.c,qjs_dom.c,qjs_native.c,qjs_module.c,qjs_private.h,runtime.js} "$B/"
cp "$SW"/netsurf/content/handlers/javascript/quickjs/qjs_canvas.c "$B/"
cp "$SW"/netsurf/content/handlers/html/rebuild.[ch] "$SW"/netsurf/content/handlers/html/canvas.[ch] "$N/content/handlers/html/"

# Zenix's patches, in name order (each one's head says what, why and the gain): ports/netsurf/patches/*.patch (D85's
# slim-libdom and slim-box: docs/d85-browser-memory.md; D82 step 3's 0001-0006: docs/d82-browser.md section 14)
for p in ports/netsurf/patches/*.patch; do
    [ -e "$p" ] || continue
    patch -s -p1 -d "$U" --no-backup-if-mismatch < "$p" || { echo "netsurf-vendor: $p does not apply" >&2; exit 1; }
done

# generated: the back end's runtime.js (the web platform's JavaScript side) as a C array (upstream: xxd -i)
mkdir -p "$G/quickjs"
python3 -I - "$B/runtime.js" "$G/quickjs/runtime.js.inc" <<'EOF'
import sys
b = open(sys.argv[1], "rb").read()
rows = [", ".join("0x%02x" % c for c in b[i:i + 12]) for i in range(0, len(b), 12)]
open(sys.argv[2], "w").write("unsigned char runtime_js[] = {\n  %s\n};\nunsigned int runtime_js_len = %d;\n"
                             % (",\n  ".join(rows), len(b)))
EOF

for a in "$T" "$TSW" "$TQJ"; do
    echo "netsurf-vendor: $(basename "$a") ($(stat -c %s "$a") bytes, sha256 $(sha256sum "$a" | cut -d' ' -f1))"
done
echo "netsurf-vendor: $(find "$U" -type f | wc -l) upstream files, $(find "$G" -type f | wc -l) generated"
