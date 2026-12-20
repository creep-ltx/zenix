#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's settings file on the PC (DESIGN D110, docs/d110-web-options.md 10): ports/netsurf/zenix/zset.c built
# natively with tools/host/zset-test.c, in a scratch home. usage: tools/host/zset-test.sh
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zset.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -O2 -Wall -Wextra -fsanitize=address,undefined -DZENIX_HOST -o "$T/zt" tools/host/zset-test.c \
    ports/netsurf/zenix/zset.c 2>"$T/cc.log" || { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
mkdir -p "$T/home"
"$T/zt" "$T/home" || exit 1
echo "zset-test: ok"
