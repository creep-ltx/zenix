#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web-remote's decoders on the PC (DESIGN D119, docs/d119-remote-render.md 10): the server's coder (remote/,
# Go) writes vectors, ports/netsurf/zenix/zrdec.c built natively with ASan and UBSan decodes them and garbage.
# usage: tools/host/zrdec-test.sh   (needs Go)
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zrdec.XXXXXX")
trap 'rm -rf "$T"' EXIT
command -v go >/dev/null || { echo "SKIP zrdec-test: no Go"; exit 0; }
(cd remote && ZWR_VECTORS="$T" GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod go test -run TestVectors . >"$T/go.log" 2>&1) ||
    { echo "FAIL the vectors"; cat "$T/go.log"; exit 1; }
cc -O2 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/zt" tools/host/zrdec-test.c \
    ports/netsurf/zenix/zrdec.c 2>"$T/cc.log" || { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
"$T/zt" "$T" || exit 1
echo "zrdec-test: ok"
