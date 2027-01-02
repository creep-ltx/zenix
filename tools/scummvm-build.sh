#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ScummVM for Zenix (docs/d140-scummvm.md): version 2.5.1, the last under "GPL version 2 or later", fetched at build time and
# checked against a fixed sum (never committed here); Zenix's own part is ports/scummvm. Built in a cache outside the repository:
#   tools/scummvm-build.sh BUILD FOLDER    BUILD: this repository's build folder (crt0.o, libc.a);
#                                          -> FOLDER/scummvm.elf, LICENSE and the engines' own data files
# The source: $ZENIX_SCUMMVM_TAR (scummvm-2.5.1.tar.xz) or scummvm.org. The compiler, with C++: ${ZENIX_CXX}g++, else
# ~/opt/m68k-elf-cxx/bin/m68k-elf-g++ (how to build it: docs/d140-scummvm.md 8). The cache: $ZENIX_SCUMMVM_CACHE,
# or $XDG_CACHE_HOME/zenix-scummvm, or ~/.cache/zenix-scummvm. Engines: $ZENIX_SCUMMVM_ENGINES (default: sky).
# Exit status: 0 done; 2 not available here (no compiler, no source: the package is left out with a line); 1 it failed.
set -u
[ $# = 2 ] && [ "${1#-}" = "$1" ] || { echo "usage: tools/scummvm-build.sh BUILD FOLDER" >&2; exit 2; }
V=2.5.1 SUM=9fd8db38e4456144bf8c34dacdf7f204e75f18e8e448ec01ce08ce826a035f01
URL=https://downloads.scummvm.org/frs/scummvm/$V/scummvm-$V.tar.xz
ENGINES=${ZENIX_SCUMMVM_ENGINES:-sky}
Z=$(cd "$(dirname "$0")/.." && pwd); B=$(cd "$1" && pwd) || exit 2
X=${ZENIX_CXX:-$HOME/opt/m68k-elf-cxx/bin/m68k-elf-}
[ -x "${X}g++" ] || { echo "scummvm-build: no C++ compiler (${X}g++; set ZENIX_CXX)" >&2; exit 2; }
U=$X; [ -x "${U}ar" ] || U=${TOOLPREFIX:-$HOME/opt/m68k-elf/bin/m68k-elf-}         # (the binary tools)
C=${ZENIX_SCUMMVM_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-scummvm}
mkdir -p "$C" "$2" || exit 2
O=$(cd "$2" && pwd)
exec 9>"$C/.lock" && flock 9 || exit 2
T=$C/scummvm-$V.tar.xz
sumok() { [ "$(sha256sum < "$1" 2>/dev/null)" = "$SUM  -" ]; }
if ! sumok "$T"; then
    if [ -n "${ZENIX_SCUMMVM_TAR-}" ]; then cp "$ZENIX_SCUMMVM_TAR" "$T.part"
    else curl -fsSL --max-time 600 -o "$T.part" "$URL"; fi ||
        { echo "scummvm-build: $V could not be fetched" >&2; exit 2; }
    sumok "$T.part" || { echo "scummvm-build: the fetched file is not ScummVM $V (its sum is another)" >&2; exit 1; }
    mv "$T.part" "$T"
fi
# one folder for each way to build it: our patch, the C library's headers, the engines
H=$({ cat "$0" "$Z/ports/scummvm/scummvm.diff"; find "$Z/ports/scummvm/zenix/inc" "$Z/libc/zenix/include" -type f -print0 | sort -z | xargs -0 cat
      cat "$B/libc-inc/zenix-consts.h"; echo "$ENGINES" "$X"; "${X}g++" --version; } | sha256sum | cut -c1-12)
W=$C/b-$H S=$C/b-$H/scummvm-$V
G=$("${X}gcc" -print-file-name=include)
export ZCXX_FLAGS="-m68020-60 -msoft-float -ffunction-sections -fdata-sections -fno-common -fno-threadsafe-statics \
-U_FORTIFY_SOURCE -D__zenix__ -isystem $Z/ports/scummvm/zenix/inc -isystem $G -isystem $Z/libc/zenix/include \
-isystem $B/libc-inc -isystem $Z/libc/picolibc/newlib/libc/machine/m68k -isystem $Z/libc/picolibc/newlib/libc/tinystdio \
-isystem $Z/libc/picolibc/newlib/libc/locale -isystem $Z/libc/picolibc -isystem $Z/libc/picolibc/newlib/libc/include"
export ZCXX_LINK="-nostdlib -nostartfiles -T $Z/link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--no-warn-rwx-segments \
-Wl,--defsym=vfprintf=__d_vfprintf -Wl,--defsym=vfscanf=__d_vfscanf $B/crt0.o"
export ZCXX="$X" ZCXX_END="$W/o/rt.o $("${X}g++" -mcpu=68060 -msoft-float -print-file-name=libsupc++.a) $B/libc.a \
$("${X}gcc" -mcpu=68060 -msoft-float -print-libgcc-file-name)"
export SOURCE_DATE_EPOCH=1642896000 TZ=UTC0          # (its version line has the time of building: one and the same every time)
log=$C/build.log; : > "$log"
fail() { echo "scummvm-build: $1 (see $log)" >&2; exit 1; }
if [ ! -f "$W/configured" ]; then
    find "$C" -maxdepth 1 -type d -name 'b-????????????' ! -name "b-$H" -exec rm -rf {} +
    mkdir -p "$W/o" "$W/bin" && tar -xJf "$T" -C "$W" && patch -s -p1 -d "$S" < "$Z/ports/scummvm/scummvm.diff" >> "$log" 2>&1 ||
        fail "unpacking failed"
    # ScummVM's configure knows systems by their name; of those it knows, this one asks for the least
    for t in strings ar ranlib strip as nm; do ln -sf "${U}$t" "$W/bin/m68k-atari-mintelf-$t"; done
    cat > "$W/bin/zcxx" <<'Y'
#!/usr/bin/env bash
# compiles with Zenix's C library's headers; links with its start code, script and libraries
for a in "$@"; do case $a in -c|-E|-S|-M|-MM|--version|-dumpversion|-v|-dumpmachine) exec "${ZCXX}g++" $ZCXX_FLAGS "$@";; esac; done
exec "${ZCXX}g++" $ZCXX_FLAGS $ZCXX_LINK "$@" $ZCXX_END
Y
    chmod +x "$W/bin/zcxx"
fi
"${HOSTCC:-cc}" -O1 "$Z/ports/scummvm/opltables.c" -o "$W/o/opltables" -lm && "$W/o/opltables" > "$W/o/t.h" &&
    { cmp -s "$W/o/t.h" "$S/audio/softsynth/opl/opl-tables.h" || cp "$W/o/t.h" "$S/audio/softsynth/opl/opl-tables.h"; } || fail "opltables.c failed"
mkdir -p "$S/backends/platform/zenix" || fail "copying failed"
for f in module.mk zenix.cpp zscumm.h; do      # (by what is in them: the cache is every worktree's)
    cmp -s "$Z/ports/scummvm/zenix/$f" "$S/backends/platform/zenix/$f" || cp "$Z/ports/scummvm/zenix/$f" "$S/backends/platform/zenix/$f" || fail "copying failed"
done
"${X}g++" $ZCXX_FLAGS -Os -c "$Z/ports/scummvm/zenix/rt.cpp" -o "$W/o/rt.o" >> "$log" 2>&1 || fail "rt.cpp failed"
# the client libraries of the display and the sound server, unchanged, over the C library (as in /bin/lua)
mkdir -p "$W/o/c" && cp "$Z/user/sndlib.c" "$Z/display/lib/libdisplay.c" "$Z/ports/scummvm/zenix/zscumm.c" "$W/o/c/" || fail "copying failed"
for f in sndlib libdisplay zscumm; do
    "${X}gcc" $ZCXX_FLAGS -std=gnu17 -ffreestanding -O2 -Wall -I"$Z/ports/lua/zenix/shim" -I"$Z/user" -I"$Z/display" \
        -I"$Z/display/lib" -I"$Z/ports/scummvm/zenix" -c "$W/o/c/$f.c" -o "$W/o/$f.o" >> "$log" 2>&1 || fail "$f.c failed"
done
if [ ! -f "$W/configured" ]; then
    (cd "$S" && PATH=$W/bin:$PATH CXX=$W/bin/zcxx AR=${U}ar RANLIB=${U}ranlib STRIP=${U}strip PKG_CONFIG_LIBDIR=unset \
        CXXFLAGS="-DDISABLE_FANCY_THEMES" ./configure --host=m68k-atari-mintelf --backend=zenix --enable-release \
        --disable-all-engines --enable-engine="$ENGINES" --disable-png --disable-mt32emu --disable-lua --disable-nuked-opl \
        --disable-16bit --disable-highres --disable-scalers --disable-aspect --disable-translation --disable-eventrecorder \
        --disable-tts --disable-bink --disable-detection-full --disable-timidity --disable-cloud --disable-hq-scalers --disable-edge-scalers) >> "$log" 2>&1 ||
        fail "configure failed"
    touch "$W/configured"
fi
rm -f "$S/scummvm"
(cd "$S" && PATH=$W/bin:$PATH make -j"${ZENIX_JOBS:-$(nproc)}" \
    CXXFLAGS="-DDISABLE_FANCY_THEMES -U__STRICT_ANSI__ -W -Wno-unused-parameter -Wno-empty-body -fno-operator-names -std=gnu++11 -fno-exceptions -fomit-frame-pointer -Os -g0" \
    LDFLAGS="-Wl,--gc-sections" LIBS="$W/o/zscumm.o $W/o/libdisplay.o $W/o/sndlib.o" scummvm) >> "$log" 2>&1 || fail "the build failed"
cp "$S/scummvm" "$O/scummvm.elf" && cp "$S/COPYING" "$O/LICENSE" && cp "$S/dists/engine-data/sky.cpt" "$O/" || fail "copying the build failed"
