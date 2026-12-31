#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# The package zenith-dev's files (DESIGN D74 3.4, docs/d74-zenith-dev.md), staged in BUILD/zenith-dev as they lie on
# Zenix, for tools/mkzup.py's family zenith-dev (which also carries /bin/zenith-new, zenith-lua and zenith-debug):
#   /usr/include/zenith/...        the headers a Zenith program includes (libz.h, zt.h, keys.h and what they include,
#                                  found by the compiler: gcc -MM), below it the source tree's paths (their relative
#                                  includes hold); tcc -zenith searches user, display and display/zt
#                                  and display/lib/dblit.c, the blitter for a program (D139)
#   /usr/lib/zenith/crt0-zl.o      the start of a program bound to /lib/libzt.1
#   /usr/lib/zenith/libzt.imp.ld   the kit's import list (the library's slots)
#   /usr/share/zenith-dev/template zenith-new's files; /usr/share/zenith-dev/examples the C and Lua examples
#   /usr/share/doc/zenith-dev/guide.md   docs/zenith-dev-guide.md
# Usage: tools/mkzenithdev.sh BUILD   (TOOLPREFIX from the environment, as the Makefile exports it)
set -e
B=$1
P=${TOOLPREFIX:-m68k-elf-}
D=$B/zenith-dev
rm -rf "$D.new"
mkdir -p "$D.new/usr/include/zenith" "$D.new/usr/lib/zenith" "$D.new/usr/share/zenith-dev" "$D.new/usr/share/doc/zenith-dev"
printf '#include "libz.h"\n#include "zt.h"\n#include "keys.h"\n#include "dblit.h"\n' >"$D.new/h.c"
"${P}gcc" -m68020-60 -ffreestanding -nostdinc -isystem "$("${P}gcc" -print-file-name=include)" -Iuser -Idisplay \
    -Idisplay/zt -MM "$D.new/h.c" | tr ' \\' '\n\n' | grep '\.h$' | while read -r h; do
    r=$(realpath --relative-to=. "$h")
    case $r in ../*|/*) echo "mkzenithdev.sh: $h is outside the source tree" >&2; exit 1 ;; esac
    mkdir -p "$D.new/usr/include/zenith/$(dirname "$r")"
    cp "$r" "$D.new/usr/include/zenith/$r"
done
rm "$D.new/h.c"
mkdir -p "$D.new/usr/include/zenith/display/lib"
cp display/lib/dblit.c "$D.new/usr/include/zenith/display/lib/"    # (D139: compiled with the program that blits)
cp "$B/crt0-zl.o" "$B/zl/libzt.imp.ld" "$D.new/usr/lib/zenith/"
cp -r display/dev/template display/dev/examples "$D.new/usr/share/zenith-dev/"
cp docs/zenith-dev-guide.md "$D.new/usr/share/doc/zenith-dev/guide.md"
rm -rf "$D"
mv "$D.new" "$D"
touch "$D.staged"
