#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# /dev/crashlogN's reader (kernel/crashlog.c, DESIGN D132) on the PC with the recorder's registers played by an array
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-crashlog.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/t" tools/crashlog-host-test.c || exit 1
"$T/t"
