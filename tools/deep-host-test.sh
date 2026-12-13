#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's deep bitmap (display/server/deep.c, DESIGN D70, docs/d70-zenith.md 15) on the PC, under AddressSanitizer
# and UBSan (tools/deep-host-test.c: every drawing operation against a plain model, the 8-bit palette and dither, the
# push into every card format with the pointer, clipped, at every scale).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-deep-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/deep-host-test" \
    tools/deep-host-test.c display/server/deep.c display/server/fb.c || { echo "FAIL the host build"; exit 1; }
"$T/deep-host-test"
