#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Fetch a freely licensed Aminet archive for a test, into a cache outside the repository, check it against the
# checksum the test names, and unpack it with Zenix's own unlha built for the PC (DESIGN D57, docs/d57-zine-guest.md
# 14: the programs guest mode is tested with; their licences are listed there). Nothing fetched is ever committed.
# usage: tools/aminet-fetch.sh PATH SHA256 FOLDER
#   PATH    the archive's path on Aminet (util/time/vclock-1.9a.lha)
#   SHA256  its checksum: a changed archive is refused
#   FOLDER  where to unpack it (made empty first)
# The cache: $ZENIX_AMINET_CACHE, or $XDG_CACHE_HOME/zenix-aminet, or ~/.cache/zenix-aminet. Without the network the
# cached copy is used; without either the script says so and ends with status 2 (the test then says SKIP).
set -u
[ $# = 3 ] || { echo "usage: tools/aminet-fetch.sh PATH SHA256 FOLDER" >&2; exit 2; }
cd "$(dirname "$0")/.." || exit 2
P=$1 SUM=$2 DIR=$3
C=${ZENIX_AMINET_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-aminet}
mkdir -p "$C" || exit 2
exec 9>"$C/.lock" && flock 9 || exit 2     # parts run at the same time share the cache: one fetch and build at a time
A=$C/$(basename "$P")
good() { [ -f "$A" ] && [ "$(sha256sum "$A" | cut -d' ' -f1)" = "$SUM" ]; }
if ! good; then
    rm -f "$A.part"
    curl -sfL --max-time 120 -o "$A.part" "https://aminet.net/$P" && mv "$A.part" "$A"
    good || { rm -f "$A"; echo "aminet-fetch: $P: not in the cache and not fetched (or its checksum changed)" >&2; exit 2; }
fi
U=$C/unlha
if [ ! -x "$U" ] || [ user/unlha.c -nt "$U" ] || [ user/arclha.c -nt "$U" ]; then
    gcc -O1 -DZHOST -D_FILE_OFFSET_BITS=64 -Iports/ahiru/upstream/core -Iuser user/unlha.c user/ztz.c user/arcread.c user/arclha.c \
        user/arclzx.c ports/ahiru/upstream/core/arc.c -o "$U.new" 2>"$C/unlha.log" && mv "$U.new" "$U" ||
        { echo "aminet-fetch: unlha did not build for the PC (see $C/unlha.log)" >&2; exit 2; }
fi
rm -rf "$DIR" && mkdir -p "$DIR" || exit 2
"$U" x -q -d "$DIR" "$A" >/dev/null || { echo "aminet-fetch: $P did not unpack" >&2; exit 2; }
