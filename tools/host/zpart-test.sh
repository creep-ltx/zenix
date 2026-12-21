#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's part loader on the PC (DESIGN D120, docs/d120-js-module.md 3.1): ports/netsurf/zenix/zpart.c built
# natively with tools/host/zpart-test.c (ASan and UBSan). usage: tools/host/zpart-test.sh
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zpart.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize=alignment -DZPART_HOST -Iports/netsurf/zenix \
    -Iports/netsurf/upstream/netsurf -Iports/netsurf/upstream/netsurf/include -o "$T/zt" tools/host/zpart-test.c \
    ports/netsurf/zenix/zpart.c 2>"$T/cc.log" || { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
"$T/zt" "$T" || exit 1
echo "zpart-test: ok"
