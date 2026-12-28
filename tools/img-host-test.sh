#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's picture library on the PC (display/img/, DESIGN D70 stage 10, docs/d70-zenith.md 26): every decoder against
# a reference decode, the box reducer against a model (tools/img-host-test.py), then damaged copies of each format
# decoded under AddressSanitizer and UBSan (IMG_MUTATIONS a format, default 3000). Needs PIL, numpy, djpeg and cjpeg
# (libjpeg-turbo's tools: the JPEG reference).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-img-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
for t in djpeg cjpeg; do command -v $t >/dev/null || { echo "FAIL $t is missing (libjpeg-turbo's tools)"; exit 1; }; done
# jpeg.c with -fwrapv as the Makefile builds it; the rest without (so the sanitizers see any signed overflow there)
SAN="-Wall -Wextra -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all -Iuser/miniz -Idisplay/img"
cc $SAN -fwrapv -c display/img/jpeg.c -o "$T/jpeg.o" 2>"$T/cc.log" &&
    cc $SAN -o "$T/img-host-test" tools/img-host-test.c "$T/jpeg.o" display/img/bmp.c display/img/imgrows.c \
    display/img/imgkind.c display/img/imgscale.c display/img/png.c user/zcrc.c display/img/pic.c user/miniz/miniz_tinfl.c 2>>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
grep -v miniz "$T/cc.log" | grep -q warning && { echo "FAIL warnings:"; grep -v miniz "$T/cc.log"; exit 1; }
export ASAN_OPTIONS=detect_leaks=0
python3 tools/img-host-test.py "$T/img-host-test" "$T/d" || exit 1
N=${IMG_MUTATIONS:-3000}
for f in j-420.jpg j-420-prog.jpg j-restart-prog.jpg j-noninterleaved.jpg b8-rle.bmp b32-alpha.bmp p-rgba.png; do
    [ -f "$T/d/$f" ] || continue
    "$T/img-host-test" fuzz "$T/d/$f" "$N" 1 2>/dev/null || { echo "FAIL fuzz $f"; exit 1; }
done
for f in "$T"/d/pics/*.iff "$T"/d/pics/*.gif; do
    "$T/img-host-test" fuzz "$f" 300 2 2>/dev/null || { echo "FAIL fuzz $(basename "$f")"; exit 1; }
done
# Amiga icons' colour pictures (zenith-files, display/zfiles/amicon.c)
cc $SAN -Idisplay/zfiles -o "$T/amicontest" tools/tests/amicontest.c display/zfiles/amicon.c user/miniz/miniz_tinfl.c 2>"$T/cc2.log" ||
    { echo "FAIL amicontest's build"; cat "$T/cc2.log"; exit 1; }
python3 tools/tests/amicontest.py "$T/amicontest" "$T/ic" || exit 1
for f in "$T"/ic/*.info; do
    "$T/amicontest" fuzz "$f" "$N" 2>"$T/fuzz.log" || { echo "FAIL fuzz $(basename "$f")"; tail -5 "$T/fuzz.log"; exit 1; }
done
echo "img-host-test: ok"
