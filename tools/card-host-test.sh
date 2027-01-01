#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D65: the PC's test of the consoles on a card (card/con.c) and the Picasso II's mode arithmetic (card/cirrus.c,
# its driver functions renamed out of the way of the test's pretend driver): tools/card-host-test.sh (AddressSanitizer)
set -e
cd "$(dirname "$0")/.."
# audit 2026-12-24 CON-06: struct cardhdr, cardenv and cardops are the interface between a kernel and the driver files; a
# change of them without a new CARD_LAYOUT would let a kernel call an older root's driver through a wrong table. The
# hash of card.h (comments and spacing do not count) is kept here with its layout: change both together
python3 - <<'PY'
import hashlib, re, sys
KEPT = (2, "e3d0f9633be97a52")     # (2026-12-31: D139's CARDF_CHIP, a flag more: no table changed)
t = re.sub(r"/\*.*?\*/", " ", open("kernel/card.h").read(), flags=re.S)
got = (int(re.search(r"#define CARD_LAYOUT\s+(\d+)", t).group(1)), hashlib.sha256(" ".join(t.split()).encode()).hexdigest()[:16])
if got != KEPT:
    sys.exit("FAIL: kernel/card.h changed: %s, kept %s: raise CARD_LAYOUT if a driver sees the change, then set KEPT here" % (got, KEPT))
print("ok: card.h is layout %d's" % got[0])
PY
mkdir -p build
F="-DCARD_HOST -Wall -Wextra -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -O1 -g -fsanitize=address,undefined -fno-strict-aliasing"
R="-Ddrv_sync=cl_sync -Ddrv_fill=cl_fill -Ddrv_copy=cl_copy -Ddrv_consize=cl_consize -Ddrv_conpic=cl_conpic -Ddrv_conpal=cl_conpal -Dcard_entry=cl_entry"
cc $F $R -c card/cirrus.c -o build/card-host-cirrus.o
cc $F -o build/card-host-test tools/card-host-test.c card/con.c build/card-host-cirrus.o
build/card-host-test
