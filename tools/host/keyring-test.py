#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# The keyring's store read by an independent reader (DESIGN D75, docs/d75-keyring.md 3): XChaCha20-Poly1305 made of
# HChaCha20 (written here from its definition) and RFC 8439's AEAD from the `cryptography` package, the layout read
# from the design note, not from user/krstore.c. usage: keyring-test.py STORE KEK-HEX
import struct
import sys

from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305


def rotl(v, n):
    return ((v << n) | (v >> (32 - n))) & 0xFFFFFFFF


def qr(s, a, b, c, d):
    s[a] = (s[a] + s[b]) & 0xFFFFFFFF; s[d] = rotl(s[d] ^ s[a], 16)
    s[c] = (s[c] + s[d]) & 0xFFFFFFFF; s[b] = rotl(s[b] ^ s[c], 12)
    s[a] = (s[a] + s[b]) & 0xFFFFFFFF; s[d] = rotl(s[d] ^ s[a], 8)
    s[c] = (s[c] + s[d]) & 0xFFFFFFFF; s[b] = rotl(s[b] ^ s[c], 7)


def hchacha20(key, n16):
    s = list(struct.unpack("<4I", b"expand 32-byte k")) + list(struct.unpack("<8I", key)) + list(struct.unpack("<4I", n16))
    for _ in range(10):
        qr(s, 0, 4, 8, 12); qr(s, 1, 5, 9, 13); qr(s, 2, 6, 10, 14); qr(s, 3, 7, 11, 15)
        qr(s, 0, 5, 10, 15); qr(s, 1, 6, 11, 12); qr(s, 2, 7, 8, 13); qr(s, 3, 4, 9, 14)
    return struct.pack("<8I", *(s[0:4] + s[12:16]))


def xopen(key, nonce, ad, ct, tag):
    sub = hchacha20(key, nonce[:16])
    return ChaCha20Poly1305(sub).decrypt(b"\0\0\0\0" + nonce[16:], ct + tag, ad)


def main():
    data = open(sys.argv[1], "rb").read()
    kek = bytes.fromhex(sys.argv[2])
    ok = True

    def check(c, what):
        nonlocal ok
        print(("PASS " if c else "FAIL ") + what)
        ok = ok and c
    check(data[:4] == b"ZKR1" and data[4] == 2 and data[5] == 1, "magic, version 2 (D110), one lane")
    kib, passes = struct.unpack(">II", data[8:16])
    check(8 <= kib <= 1024 and 1 <= passes <= 16, "Argon2i's parameters (%d KiB, %d passes)" % (kib, passes))
    key = xopen(kek, data[32:56], data[0:32], data[56:88], data[88:104])
    check(len(key) == 32, "the store key unwrapped (XChaCha20-Poly1305, AD bytes 0-31)")
    n = struct.unpack(">I", data[128:132])[0]
    check(len(data) == 132 + n + 16, "the length: 132 + n + 16")
    body = xopen(key, data[104:128], data[0:132], data[132:132 + n], data[132 + n:])
    f = body.split(b"\0")
    check(f[-1] == b"" and (len(f) - 1) % 4 == 0, "the body: entries of four NUL-ended strings")
    ents = [tuple(x.decode() for x in f[i:i + 4]) for i in range(0, len(f) - 1, 4)]
    check(ents == [("sudo", "user", "zenix", "test-pass-1"), ("sftp", "alice", "nas.example", "made-up-secret")],
          "the entries as written: %s" % [e[:3] for e in ents])
    try:
        xopen(key, data[104:128], data[0:131] + b"\x01", data[132:132 + n], data[132 + n:])
        check(False, "a changed AD refused")
    except Exception:
        check(True, "a changed AD refused")
    return 0 if ok else 1


sys.exit(main())
