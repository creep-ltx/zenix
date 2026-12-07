#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# OpenMUI for ZINE's guest mode tests (DESIGN D57, docs/d57-zine-guest.md 16): the partner's open MUI work-alike
# (github.com/creep-ltx/openmui, AROS Public License 1.1, its own package and licence: never committed here), cloned
# at a pinned commit and built from its own repository with the AmigaOS cross compiler into a cache outside this
# repository; then its muimaster.library, its class files and its tutorial examples copied to FOLDER:
#   FOLDER/Libs/muimaster.library  FOLDER/Libs/OpenMUI/*.mui  FOLDER/Examples/{HelloZune,Notify,HGroup,VGroup,...}
# usage: tools/openmui-build.sh FOLDER
# The source: $ZENIX_OPENMUI_REPO (a git URL or a local clone; default the public repository). The compiler:
# $ZENIX_AMIGAOS_CROSS (a prefix such as /opt/amiga/bin/m68k-amigaos-), else m68k-amigaos-gcc on PATH, else
# $HOME/opt/amiga-gcc16/bin; its folder must also hold sfdc, fd2sfd and flexcat. The cache: $ZENIX_OPENMUI_CACHE, or
# $XDG_CACHE_HOME/zenix-openmui, or ~/.cache/zenix-openmui. Without a compiler or the source the script says so and
# ends with status 2 (the test then says SKIP).
set -u
[ $# = 1 ] || { echo "usage: tools/openmui-build.sh FOLDER" >&2; exit 2; }
COMMIT=89735243977853679ccd4066e6e4aa047e7035a1     # OpenMUI 1.1b4, branch lean (2026-12-07)
EXAMPLES="HelloZune Notify HGroup VGroup VHGroup HVGroup"
DEST=$1
REPO=${ZENIX_OPENMUI_REPO:-https://github.com/creep-ltx/openmui.git}
C=${ZENIX_OPENMUI_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-openmui}
mkdir -p "$C" || exit 2
exec 9>"$C/.lock" && flock 9 || exit 2     # parts running at the same time share the cache: one build at a time
if [ -n "${ZENIX_AMIGAOS_CROSS-}" ]; then CROSS=$ZENIX_AMIGAOS_CROSS
elif command -v m68k-amigaos-gcc >/dev/null; then CROSS=$(dirname "$(command -v m68k-amigaos-gcc)")/m68k-amigaos-
else CROSS=$HOME/opt/amiga-gcc16/bin/m68k-amigaos-; fi
[ -x "${CROSS}gcc" ] || { echo "openmui-build: no AmigaOS cross compiler (${CROSS}gcc; set ZENIX_AMIGAOS_CROSS)" >&2; exit 2; }
S=$C/src-$COMMIT O=$C/build-$COMMIT
if [ ! -f "$O/done" ]; then
    if [ ! -d "$S/.git" ]; then
        rm -rf "$S.part"
        git clone -q --no-checkout "$REPO" "$S.part" && git -C "$S.part" checkout -q "$COMMIT" && mv "$S.part" "$S" ||
            { rm -rf "$S.part"; echo "openmui-build: $REPO at $COMMIT could not be fetched" >&2; exit 2; }
    fi
    rm -rf "$O" && mkdir -p "$O" || exit 2
    tg=(core); for e in $EXAMPLES; do tg+=("$O/Examples/$e"); done
    PATH=$(dirname "$CROSS"):$PATH make -C "$S/workbench/libs/muimaster" -f GNUmakefile -j4 CROSS="$(basename "$CROSS")" \
        BUILD="$O" "${tg[@]}" >"$C/build.log" 2>&1 ||
        { echo "openmui-build: the build failed (see $C/build.log)" >&2; exit 2; }
    touch "$O/done"
fi
# FOLDER is replaced only when it is absent, empty or one this script made (its mark), never any other folder
if [ -e "$DEST" ] && [ ! -f "$DEST/.openmui-build" ] && [ -n "$(ls -A "$DEST" 2>/dev/null)" ]; then
    echo "openmui-build: $DEST: not empty and not made by this script" >&2; exit 2
fi
rm -rf "$DEST" && mkdir -p "$DEST/Libs/OpenMUI" "$DEST/Examples" && echo "$COMMIT" > "$DEST/.openmui-build" || exit 2
"${CROSS}strip" -o "$DEST/Libs/muimaster.library" "$O/muimaster.library" &&
    for f in "$O"/OpenMUI/*.mui; do "${CROSS}strip" -o "$DEST/Libs/OpenMUI/$(basename "$f")" "$f" || exit 2; done &&
    for e in $EXAMPLES; do "${CROSS}strip" -o "$DEST/Examples/$e" "$O/Examples/$e" || exit 2; done ||
    { echo "openmui-build: copying the build failed" >&2; exit 2; }
