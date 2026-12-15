#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The keyring's store format on the PC (DESIGN D75, docs/d75-keyring.md 8): user/krstore.c with Monocypher, built
# natively (tools/host/keyring-test.c), the client's file part (user/zkr.c over POSIX: tools/host/zkr-test.c), then a store it writes read by an independent reader (keyring-test.py: HChaCha20
# and the `cryptography` package's RFC 8439 AEAD). Made-up test values only. usage: tools/host/keyring-test.sh
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-keyring.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -O2 -Wall -Wextra -Wno-unterminated-string-initialization -DZENIX_HOST -o "$T/kt" tools/host/keyring-test.c \
    user/krstore.c crypto/monocypher/monocypher.c 2>"$T/cc.log" || { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
"$T/kt" || exit 1
# the client's file part (user/zkr.c) over POSIX, in a scratch home
cc -O2 -Wall -Wextra -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -DZENIX_HOST -o "$T/zt" tools/host/zkr-test.c \
    user/zkr.c 2>"$T/cc2.log" || { echo "FAIL build (zkr)"; cat "$T/cc2.log"; exit 1; }
mkdir -p "$T/home"
"$T/zt" "$T/home" || exit 1
kek=$("$T/kt" write "$T/store") || { echo "FAIL the store could not be written"; exit 1; }
if python3 -c 'import cryptography' 2>/dev/null; then
    python3 tools/host/keyring-test.py "$T/store" "$kek" || exit 1
else
    echo "SKIP the independent reader (no python3 cryptography)"
fi
echo "keyring-test: ok"
