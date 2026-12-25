#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web-remote's seal and ADPCM decoder on the PC (DESIGN D124, docs/d124-remote-full.md 12): the render server's
# sealing (remote/, Go) writes vectors, ports/netsurf/zenix/zrseal.c (over Monocypher) and zrdec.c's zr_adpcm, built
# natively with ASan and UBSan, open, seal and decode them exactly as the server does.
# usage: tools/host/zrseal-test.sh   (needs Go)
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zrseal.XXXXXX")
trap 'rm -rf "$T"' EXIT
command -v go >/dev/null || { echo "SKIP zrseal-test: no Go"; exit 0; }
(cd remote && ZWR_VECTORS="$T" GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod go test -run TestSealVectors . >"$T/go.log" 2>&1) ||
    { echo "FAIL the vectors"; cat "$T/go.log"; exit 1; }
cc -O2 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -Icrypto/monocypher -Iuser \
    -o "$T/zt" tools/host/zrseal-test.c ports/netsurf/zenix/zrseal.c ports/netsurf/zenix/zrdec.c \
    crypto/monocypher/monocypher.c user/sha256.c 2>"$T/cc.log" || { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
"$T/zt" "$T" || exit 1
echo "zrseal-test: ok"
