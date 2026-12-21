#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The battery clock's digits (kernel/rtcdigits.h, DESIGN D121) on the PC under AddressSanitizer and UBSan.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-rtc.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/rtc-host-test" \
    tools/rtc-host-test.c || { echo "FAIL the host build"; exit 1; }
"$T/rtc-host-test"
