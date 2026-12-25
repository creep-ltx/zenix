#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The calendar's core on the PC (DESIGN D80, docs/d80-calendar.md 12), no emulator, no root, nothing beyond 127.0.0.1:
#   tools/cal-host-test.sh [PART...]     parts: units sessions size (default: all of them)
# units     tools/host/cal-core-test.c under ASan and UBSan: net/cal/ical.c (events written and read back by D73's
#           reader, edits that keep every other line, EXDATE, split and join) and net/cal/dav.c (XML, multistatus answers,
#           requests, hrefs, the accounts file), then a fuzz step (CAL_FUZZ mutations, default 20000)
# sessions  net/cal/sync.c in tools/host/cal-client.c (sockets and the PC's files) against tools/host/caldav-fake.py:
#           tools/host/cal-test.py's discovery, first sync, changes both ways, a conflict, a refused token, a
#           subscription, a wrong password, one calendar only, a stale calendar home
# size      the m68k programs as built (calsync.zx, zenith-calendar.zx), when there
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-cal.XXXXXX")
trap 'rm -rf "$T"' EXIT
CC=${HOSTCC:-cc}
FLAGS="-DHOST -DCAL_HOST -DMAIL_HOST -std=gnu99 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all"
CORE="net/cal/ical.c net/cal/dav.c net/cal/sync.c display/zenith/zclock.c display/zenith/ics.c net/http/http.c net/mail/compose.c net/mail/mime.c net/mail/proto.c user/zenc.c"
fails=0
bad() { echo "FAIL cal-host-test: $*"; fails=$((fails + 1)); }

part_units() {
    # shellcheck disable=SC2086
    $CC $FLAGS -o "$T/cal-core-test" tools/host/cal-core-test.c $CORE 2>"$T/units.log" || { tail -20 "$T/units.log"; bad "cal-core-test does not build"; return; }
    "$T/cal-core-test" || bad "units"
}
part_sessions() {
    # shellcheck disable=SC2086
    $CC $FLAGS -o "$T/cal-client" tools/host/cal-client.c $CORE 2>"$T/client.log" || { tail -20 "$T/client.log"; bad "cal-client does not build"; return; }
    mkdir -p "$T/s"
    timeout 600 python3 -I tools/host/cal-test.py "$T/s" "$T/cal-client" || { tail -30 "$T/s/runs.log" 2>/dev/null; bad "sessions"; }
}
part_size() {
    local b=${ZENIX_BUILD:-build}
    if [ -f "$b/calsync.zx" ] && [ -f "$b/zenith-calendar.zx" ]; then
        echo "cal-host-test: size: calsync $(stat -c %s "$b/calsync.zx") bytes, zenith-calendar $(stat -c %s "$b/zenith-calendar.zx") bytes"
        [ "$(stat -c %s "$b/calsync.zx")" -le 76800 ] || bad "calsync is over 75 KB (72,668 bytes on 2026-12-16)"
        [ "$(stat -c %s "$b/zenith-calendar.zx")" -le 81920 ] || bad "zenith-calendar is over 80 KB (77,820 bytes on 2026-12-16)"
    else
        echo "SKIPPED cal-host-test: size (make first)"
    fi
}
parts=${*:-units sessions size}
for p in $parts; do "part_$p"; done
[ $fails = 0 ] && echo "cal-host-test: all parts passed" || { echo "cal-host-test: $fails part(s) failed"; exit 1; }
