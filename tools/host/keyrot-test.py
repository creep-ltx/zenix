#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""keyrot-test.sh's helper (DESIGN D21 amendment 1): what tools/zsign.py refuses to make, made for the tests.

  keyrot-test.py forge LIST KEY NUMBER COUNT PUB...   a record added to LIST with no check at all: signed by KEY
                                                      whoever it is, with this record number and this count byte
  keyrot-test.py bundle OUT VNUM                      a small system bundle of the channel "test"
  keyrot-test.py raw PUB                              a public key as 64 hex characters
  keyrot-test.py damage LIST OUTDIR                   LIST's second record damaged in each field, and cut: OUTDIR/cd-*.list
"""
import hashlib
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import mkzup  # noqa: E402
import zsign  # noqa: E402

a = sys.argv[1:]
if a[:1] == ["forge"] and len(a) >= 5:
    path, key, number, count = a[1], a[2], int(a[3]), int(a[4])
    body = b"ZKL1" + bytes([1, count, 0, 0]) + number.to_bytes(4, "big") + b"".join(zsign.raw_public(p) for p in a[5:])
    body = (body + bytes(zsign.KEYS_BODY))[:zsign.KEYS_BODY]
    sig = zsign.sig_blob(key, zsign.raw_public(key, private=True), zsign.KEYS_LABEL + b"\0" + hashlib.sha256(body).digest())
    with open(path, "ab") as f:
        f.write(body + sig)
elif a[:1] == ["bundle"] and len(a) == 3:
    open(a[1], "wb").write(mkzup.bundle_bytes([(b"boot/zenix", b"not a kernel: the key list's test " + a[2].encode())],
                                              int(a[2]), "0.0t", 20261224, 0, "test"))
elif a[:1] == ["raw"] and len(a) == 2:
    print(zsign.raw_public(a[1]).hex())
elif a[:1] == ["damage"] and len(a) == 3:
    d = open(a[1], "rb").read()
    for name, at in (("key", 220 + 20), ("sig", 220 + 200), ("count", 220 + 5), ("number", 220 + 11), ("first", 30)):
        x = bytearray(d)
        x[at] ^= 4
        open(os.path.join(a[2], "cd-%s.list" % name), "wb").write(x)
    open(os.path.join(a[2], "cd-cut.list"), "wb").write(d[:439])
    open(os.path.join(a[2], "cd-cut2.list"), "wb").write(d[:330])
    open(os.path.join(a[2], "cd-long.list"), "wb").write(d + b"\0")
else:
    sys.exit(__doc__)
