#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The clock's dates, time zones and texts and the .ics reader on the PC (docs/d73-zenith-clock.md 8), under
# AddressSanitizer and UBSan: display/zenith/zclock.c and ics.c (tools/zclock-host-test.c), then the fuzz step
# (ZCLOCK_FUZZ mutations, default 20000).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zclock.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -DHOST -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/zclock-host-test" \
    tools/zclock-host-test.c display/zenith/zclock.c display/zenith/ics.c || { echo "FAIL the host build"; exit 1; }
"$T/zclock-host-test"
