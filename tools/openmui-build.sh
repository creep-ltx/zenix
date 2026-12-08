#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# OpenMUI for ZINE's guest mode (DESIGN D57, docs/d57-zine-guest.md 16.2 and 17.2): the partner's open MUI work-alike
# (github.com/creep-ltx/openmui, AROS Public License 1.1, its own package and licence: never committed here), cloned
# at a pinned commit and built from its own repository with the AmigaOS cross compiler into a cache outside this
# repository (nothing in OpenMUI's repository is changed); then its files copied, stripped:
#   tools/openmui-build.sh FOLDER            the tests' copy: FOLDER/Libs/muimaster.library, FOLDER/Libs/OpenMUI/*.mui,
#                                            FOLDER/Examples/{HelloZune,Notify,...,PSI,OpenMUI-Prefs}
#   tools/openmui-build.sh --package FOLDER  the package's files (the Makefile's pkg/list, tools/mkzup.py's openmui
#                                            package): FOLDER/Libs/..., FOLDER/LICENSE, FOLDER/LEGAL, FOLDER/VERSION
#   tools/openmui-build.sh --prog SRC OUT    a test program of ours (C, MUI's names) built against the pinned
#                                            OpenMUI's headers with its own flags, stripped (tools/tests/zine/gmui.c)
# The source: $ZENIX_OPENMUI_REPO (a git URL or a local clone; default the public repository). The compiler:
# $ZENIX_AMIGAOS_CROSS (a prefix such as /opt/amiga/bin/m68k-amigaos-), else m68k-amigaos-gcc on PATH, else
# $HOME/opt/amiga-gcc16/bin; its folder must also hold sfdc, fd2sfd and flexcat. The cache: $ZENIX_OPENMUI_CACHE, or
# $XDG_CACHE_HOME/zenix-openmui, or ~/.cache/zenix-openmui. Exit status: 0 done; 2 OpenMUI is not available here (no
# compiler, the source not fetched: the tests say SKIP, the package is left out with a line saying why); 1 it is
# available and its build or the copy failed (a release must not lose the package without a word).
set -u
usage() { echo "usage: tools/openmui-build.sh [--package] FOLDER | --prog SRC OUT" >&2; exit 2; }
MODE=tests
case ${1-} in
    --package) MODE=package; shift; [ $# = 1 ] || usage ;;
    --prog) MODE=prog; shift; [ $# = 2 ] || usage ;;
    -*) usage ;;
    *) [ $# = 1 ] || usage ;;
esac
COMMIT=89735243977853679ccd4066e6e4aa047e7035a1     # OpenMUI 1.1b4, branch lean (2026-12-07)
EXAMPLES="HelloZune Notify HGroup VGroup VHGroup HVGroup"
REPO=${ZENIX_OPENMUI_REPO:-https://github.com/creep-ltx/openmui.git}
C=${ZENIX_OPENMUI_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-openmui}
mkdir -p "$C" || exit 2
exec 9>"$C/.lock" && flock 9 || exit 2     # parts running at the same time share the cache: one build at a time
if [ -n "${ZENIX_AMIGAOS_CROSS-}" ]; then CROSS=$ZENIX_AMIGAOS_CROSS
elif command -v m68k-amigaos-gcc >/dev/null; then CROSS=$(dirname "$(command -v m68k-amigaos-gcc)")/m68k-amigaos-
else CROSS=$HOME/opt/amiga-gcc16/bin/m68k-amigaos-; fi
[ -x "${CROSS}gcc" ] || { echo "openmui-build: no AmigaOS cross compiler (${CROSS}gcc; set ZENIX_AMIGAOS_CROSS)" >&2; exit 2; }
S=$C/src-$COMMIT O=$C/build-$COMMIT
MK=(make -C "$S/workbench/libs/muimaster" -f GNUmakefile -j4 CROSS="$(basename "$CROSS")" BUILD="$O")
if [ ! -f "$O/done2" ]; then        # (done2: the library, the examples, PSI and the preferences editor, 17.3)
    if [ ! -d "$S/.git" ]; then
        rm -rf "$S.part"
        git clone -q --no-checkout "$REPO" "$S.part" 2>/dev/null && git -C "$S.part" checkout -q "$COMMIT" && mv "$S.part" "$S" ||
            { rm -rf "$S.part"; echo "openmui-build: $REPO at $COMMIT could not be fetched" >&2; exit 2; }
    fi
    rm -rf "$O" && mkdir -p "$O" || exit 1
    tg=(core "$O/Prefs/PSI" prefs); for e in $EXAMPLES; do tg+=("$O/Examples/$e"); done
    PATH=$(dirname "$CROSS"):$PATH "${MK[@]}" "${tg[@]}" >"$C/build.log" 2>&1 ||
        { echo "openmui-build: the build failed (see $C/build.log)" >&2; exit 1; }
    touch "$O/done2"
fi
if [ $MODE = prog ]; then           # a test program of ours, OpenMUI's examples' flags (tools/components.mk)
    mkdir -p "$(dirname "$2")" &&
        PATH=$(dirname "$CROSS"):$PATH "${CROSS}gcc" -m68000 -msoft-float -noixemul -std=gnu17 -Os -Wall -Wno-pointer-sign \
            -DNO_INLINE_STDARG -I"$O/include" -I"$S/workbench/libs/muimaster/include" -Wl,-u,___stkinit -o "$2.full" "$1" -lmui \
            >"$C/prog.log" 2>&1 && "${CROSS}strip" -o "$2" "$2.full" && rm -f "$2.full" ||
        { cat "$C/prog.log" >&2; echo "openmui-build: $1 did not build" >&2; exit 1; }
    exit 0
fi
DEST=$1
# FOLDER is replaced only when it is absent, empty or one this script made (its mark), never any other folder
if [ -e "$DEST" ] && [ ! -f "$DEST/.openmui-build" ] && [ -n "$(ls -A "$DEST" 2>/dev/null)" ]; then
    echo "openmui-build: $DEST: not empty and not made by this script" >&2; exit 1
fi
rm -rf "$DEST" && mkdir -p "$DEST/Libs/OpenMUI" && echo "$COMMIT" > "$DEST/.openmui-build" || exit 1
"${CROSS}strip" -o "$DEST/Libs/muimaster.library" "$O/muimaster.library" &&
    for f in "$O"/OpenMUI/*.mui; do "${CROSS}strip" -o "$DEST/Libs/OpenMUI/$(basename "$f")" "$f" || exit 1; done ||
    { echo "openmui-build: copying the build failed" >&2; exit 1; }
if [ $MODE = package ]; then
    cp "$S/LICENSE" "$DEST/LICENSE" && cp "$S/LEGAL" "$DEST/LEGAL" && tr -d '\n' < "$S/VERSION" > "$DEST/VERSION" ||
        { echo "openmui-build: copying the licence failed" >&2; exit 1; }
    exit 0
fi
mkdir -p "$DEST/Examples" &&
    for e in $EXAMPLES; do "${CROSS}strip" -o "$DEST/Examples/$e" "$O/Examples/$e" || exit 1; done &&
    "${CROSS}strip" -o "$DEST/Examples/PSI" "$O/Prefs/PSI" && "${CROSS}strip" -o "$DEST/Examples/OpenMUI-Prefs" "$O/Prefs/OpenMUI" ||
    { echo "openmui-build: copying the examples failed" >&2; exit 1; }
