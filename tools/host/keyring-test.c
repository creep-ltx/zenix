// SPDX-License-Identifier: GPL-2.0-only
/* The keyring's store format on the PC (DESIGN D75, docs/d75-keyring.md 8; tools/host/keyring-test.sh): user/krstore.c
 * built natively with Monocypher. Argon2i's RFC 9106 vector; a store made, opened, entries put, got, listed, removed;
 * every damage refused; the limits; a password change keeps the entries. `keyring-test write FILE` writes a store of
 * made-up entries for the independent reader (keyring-test.py) and prints the password's key in hex. Only made-up
 * test values. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../user/krstore.h"
#include "../../crypto/monocypher/monocypher.h"

static int fails, passes;
static void check(int ok, const char *what)
{
    if (ok) passes++;
    else { fails++; printf("FAIL %s\n", what); }
}
static void fill(uint8_t *p, size_t n, uint8_t v) { memset(p, v, n); }
static uint8_t work[KR_KIB_MAX * 1024];

static const uint8_t salt0[16] = "made-up-salt-16b", wn0[24] = "made-up-wrap-nonce-24byt", bn0[24] = "made-up-body-nonce-24byt";
static const uint8_t key0[32] = "made-up-store-key-of-32-bytes!!";

/* a header for the password (KR_KIB, KR_PASSES) and its key */
static void mkhdr(uint8_t hdr[KR_HDR], const char *pw, uint8_t kek[32])
{
    memset(hdr, 0, KR_HDR);
    kr_hdr_new(hdr, (const uint8_t *)"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", key0, salt0, wn0, KR_KIB, KR_PASSES);
    check(kr_kdf(kek, hdr, pw, strlen(pw), work, sizeof work) == 0, "kdf");
    kr_hdr_rewrap(hdr, kek, key0, salt0, wn0);
}

int main(int argc, char **argv)
{
    static uint8_t body[KR_BODYMAX + 256], file[KR_FILEMAX + 64], got[KR_BODYMAX];
    uint8_t hdr[KR_HDR], kek[32], key[32];

    if (argc == 4 && !strcmp(argv[1], "write1")) {     /* (D110) a version 1 store of 64 entries for password argv[3] */
        uint8_t salt[16], nonce[24];
        for (int i = 0; i < 16; i++) salt[i] = (uint8_t)(0x30 + i);
        for (int i = 0; i < 24; i++) nonce[i] = (uint8_t)(0x50 + i);
        memset(hdr, 0, KR_HDR);
        kr_hdr_new(hdr, (const uint8_t *)"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", key0, salt, nonce, KR_KIB, KR_PASSES);
        hdr[4] = 1;
        if (kr_kdf(kek, hdr, argv[3], strlen(argv[3]), work, sizeof work)) return 1;
        kr_hdr_rewrap(hdr, kek, key0, salt, nonce);
        int n = 0;
        for (int i = 0; i < KR_MAXENT1; i++) {
            char h[24];
            snprintf(h, sizeof h, "old%d.example:443", i);
            n = kr_put(body, (size_t)n, "web", "olduser", h, "made-up-v1");
        }
        size_t fl = kr_seal(file, hdr, key0, bn0, body, (size_t)n);
        if (kr_open(got, key0, file, fl) != n) return 1;
        FILE *o = fopen(argv[2], "wb");
        return !o || fwrite(file, 1, fl, o) != fl || fclose(o);
    }
    if (argc == 3 && !strcmp(argv[1], "write")) {
        mkhdr(hdr, "test-pass-1", kek);
        int n = 0;
        n = kr_put(body, (size_t)n, "sudo", "user", "zenix", "test-pass-1");
        n = kr_put(body, (size_t)n, "sftp", "alice", "nas.example", "made-up-secret");
        size_t fl = kr_seal(file, hdr, key0, bn0, body, (size_t)n);
        FILE *o = fopen(argv[2], "wb");
        if (!o || fwrite(file, 1, fl, o) != fl || fclose(o)) return 1;
        for (int i = 0; i < 32; i++) printf("%02x", kek[i]);
        printf("\n");
        return 0;
    }

    /* Argon2i, RFC 9106 5.2: 32 KiB, 3 passes, 4 lanes, a secret and associated data */
    {
        uint8_t pw[32], salt[16], sec[8], ad[12], out[32];
        fill(pw, 32, 1); fill(salt, 16, 2); fill(sec, 8, 3); fill(ad, 12, 4);
        static const uint8_t want[32] = { 0xc8, 0x14, 0xd9, 0xd1, 0xdc, 0x7f, 0x37, 0xaa, 0x13, 0xf0, 0xd7, 0x7f, 0x24,
            0x94, 0xbd, 0xa1, 0xc8, 0xde, 0x6b, 0x01, 0x6d, 0xd3, 0x88, 0xd2, 0x99, 0x52, 0xa4, 0xc4, 0x67, 0x2b, 0x6c, 0xe8 };
        crypto_argon2_config c = { CRYPTO_ARGON2_I, 32, 3, 4 };
        crypto_argon2_inputs in = { pw, salt, 32, 16 };
        crypto_argon2_extras ex = { sec, ad, 8, 12 };
        crypto_argon2(out, 32, work, c, in, ex);
        check(!memcmp(out, want, 32), "Argon2i: RFC 9106's vector");
    }

    /* a store: made, opened */
    mkhdr(hdr, "test-pass-1", kek);
    check(kr_hdr_ok(hdr, KR_HDR), "the header's checks");
    check(kr_unwrap(key, hdr, kek) == 0 && !memcmp(key, key0, 32), "the store key unwrapped by the password's key");
    {
        uint8_t k2[32];
        check(kr_kdf(k2, hdr, "test-pass-2", 11, work, sizeof work) == 0 && kr_unwrap(key, hdr, k2) == -1,
              "a wrong password refused");
        uint8_t z[32] = { 0 };
        check(!memcmp(key, z, 32), "a failed unwrap leaves no key");
    }
    int n = 0;
    size_t fl = kr_seal(file, hdr, key0, bn0, body, 0);
    check(fl == KR_MINFILE && kr_open(got, key0, file, fl) == 0, "an empty store: 148 bytes, opened");
    n = kr_put(body, 0, "sudo", "user", "zenix", "test-pass-1");
    n = kr_put(body, (size_t)n, "sftp", "alice", "nas.example", "made-up-secret");
    n = kr_put(body, (size_t)n, "imap", "", "mail.example", "x");
    check(n > 0 && kr_check(body, (size_t)n) == 3, "three entries put");
    n = kr_put(body, (size_t)n, "sudo", "user", "zenix", "test-pass-3");
    check(kr_check(body, (size_t)n) == 3, "an equal service, user and host replaced, not added");
    fl = kr_seal(file, hdr, key0, bn0, body, (size_t)n);
    int m = kr_open(got, key0, file, fl);
    check(m == n && !memcmp(got, body, (size_t)n), "the store sealed and opened again");
    {
        const char *s, *u, *h, *p;
        int at = kr_find(got, (size_t)m, "sudo", "user", "zenix");
        kr_entry(got, at, &s, &u, &h, &p);
        check(at >= 0 && !strcmp(p, "test-pass-3"), "an entry found by service, user and host: its password");
        check(kr_find(got, (size_t)m, "sudo", "user", "other") < 0, "another host is another entry");
        at = kr_find(got, (size_t)m, "imap", "", "mail.example");
        kr_entry(got, at, &s, &u, &h, &p);
        check(at >= 0 && !*u && !strcmp(p, "x"), "an empty user");
    }
    /* every damage refused */
    {
        int bad = 0;
        for (size_t i = 0; i < fl; i++) {
            file[i] ^= 0x40;
            uint8_t k2[32];
            if (kr_open(got, key0, file, fl) >= 0) bad++;          /* the whole header is the body's AD */
            if (i < KR_HDR && kr_hdr_ok(file, fl) && kr_unwrap(k2, file, kek) == 0) bad++;
            file[i] ^= 0x40;
        }
        check(bad == 0, "a changed byte anywhere in the file refused");
        check(kr_open(got, key0, file, fl - 1) < 0 && kr_open(got, key0, file, fl + 1) < 0 &&
              kr_open(got, key0, file, 100) < 0, "a cut or grown file refused");
        uint8_t k3[32];
        memcpy(k3, key0, 32);
        k3[5] ^= 1;
        check(kr_open(got, k3, file, fl) < 0, "another store key refused");
    }
    /* the strings' limits */
    {
        char l32[40], l64[70], l128[140];
        memset(l32, 'a', 32); l32[32] = 0;
        memset(l64, 'b', 64); l64[64] = 0;
        memset(l128, 'c', 128); l128[128] = 0;
        int k = n;
        check(kr_put(body, (size_t)k, l32, "u", "h", "p") == -22, "a service of 32 bytes refused");
        check(kr_put(body, (size_t)k, "s", l64, "h", "p") == -22, "a user of 64 bytes refused");
        check(kr_put(body, (size_t)k, "s", "u", l64, "p") == -22, "a host of 64 bytes refused");
        check(kr_put(body, (size_t)k, "s", "u", "h", l128) == -22, "a password of 128 bytes refused");
        check(kr_put(body, (size_t)k, "", "u", "h", "p") == -22, "an empty service refused");
        check(kr_put(body, (size_t)k, "s", "u", "h", "") == -22, "an empty password refused");
        check(kr_put(body, (size_t)k, "s\tx", "u", "h", "p") == -22 && kr_put(body, (size_t)k, "s", "u\n", "h", "p") == -22,
              "a control character in a name refused");
        l32[31] = 0; l64[63] = 0; l128[127] = 0;
        int e = kr_put(body, 0, l32, l64, l64, l128);
        check(e == 31 + 63 + 63 + 127 + 4, "the longest strings taken");
        int c = 0;
        n = 0;
        for (int i = 0; i < KR_MAXENT + 6; i++) {
            char sv[8];
            snprintf(sv, sizeof sv, "s%d", i);
            int r = kr_put(body, (size_t)n, sv, "u", "h", "p");
            if (r < 0) { check(r == -7 && i == KR_MAXENT, "the 257th entry refused (E2BIG)"); break; }
            n = r; c++;
        }
        check(c == KR_MAXENT && kr_check(body, (size_t)n) == KR_MAXENT, "256 entries kept (version 2)");
        check(kr_fits(hdr, body, (size_t)n) && kr_version(hdr) == 2, "a version 2 header holds them");
        /* a body over the limit, and 257 entries in a forged body, refused by kr_check (the open) */
        uint8_t *big = malloc(KR_BODYMAX + 400);
        int bn = 0;
        for (int i = 0; i < KR_MAXENT + 1; i++) { memcpy(big + bn, "s\0u\0h\0p", 8); bn += 8; }
        check(kr_check(big, (size_t)bn) < 0, "a body of 257 entries refused");
        size_t bl = kr_seal(file, hdr, key0, bn0, big, (size_t)bn);
        check(kr_open(got, key0, file, bl) < 0, "a sealed body of 257 entries refused at the open");
        /* (D110) version 1: 64 entries and 16 KB still its limits; its header upgraded keeps the password's key */
        {
            uint8_t h1[KR_HDR], h2[KR_HDR], kk[32];
            memcpy(h1, hdr, KR_HDR);
            h1[4] = 1;
            kr_hdr_rewrap(h1, kek, key0, salt0, wn0);
            check(kr_hdr_ok(h1, KR_HDR) && kr_version(h1) == 1 && kr_unwrap(kk, h1, kek) == 0,
                  "a version 1 header still read");
            bn = 64 * 8;
            bl = kr_seal(file, h1, key0, bn0, big, (size_t)bn);
            check(kr_open(got, key0, file, bl) == bn, "a version 1 store of 64 entries opened");
            bn = 65 * 8;
            bl = kr_seal(file, h1, key0, bn0, big, (size_t)bn);
            check(kr_open(got, key0, file, bl) < 0 && !kr_fits(h1, big, (size_t)bn),
                  "65 entries under a version 1 header refused (and do not fit it)");
            kr_hdr_upgrade(h2, h1, kek, key0, (const uint8_t *)"upgrade-nonce-of-24bytes");
            check(kr_version(h2) == 2 && !memcmp(h2 + 8, h1 + 8, 24) && kr_unwrap(kk, h2, kek) == 0 &&
                  !memcmp(kk, key0, 32), "the upgrade: version 2, the same salt and parameters, the same store key");
            bl = kr_seal(file, h2, key0, bn0, big, (size_t)bn);
            check(kr_open(got, key0, file, bl) == bn && kr_fits(h2, big, (size_t)bn), "65 entries in version 2");
            uint8_t bigb[KR_BODYMAX1 + 8];
            memset(bigb, 0, sizeof bigb);
            check(!kr_fits(h1, bigb, KR_BODYMAX1 + 1), "a body past 16 KB does not fit version 1");
        }
        memset(big, 0, 10);
        check(kr_check(big, 10) < 0, "an entry without its four strings refused");
        free(big);
        n = 0;
        n = kr_put(body, 0, "sudo", "user", "zenix", "test-pass-3");
        n = kr_put(body, (size_t)n, "sftp", "alice", "nas.example", "made-up-secret");
        int d = kr_del(body, (size_t)n, "sudo", "user", "zenix");
        check(d > 0 && kr_check(body, (size_t)d) == 1 && kr_find(body, (size_t)d, "sftp", "alice", "nas.example") == 0,
              "an entry removed, the other kept");
        check(kr_del(body, (size_t)d, "sudo", "user", "zenix") == -2, "removing a missing entry: ENOENT");
        n = d;
    }
    /* the header's parameters: out of range refused before any work */
    {
        uint8_t h2[KR_HDR];
        memcpy(h2, hdr, KR_HDR);
        h2[8] = 0x10;                   /* 256 GiB: past KR_KIB_MAX */
        check(kr_kdf(kek, h2, "x", 1, work, sizeof work) == -22, "a header asking for too much memory refused");
        memcpy(h2, hdr, KR_HDR);
        h2[8] = 0; h2[9] = 0; h2[10] = (uint8_t)((4 * KR_KIB + 1) >> 8); h2[11] = (uint8_t)(4 * KR_KIB + 1);
        check(!kr_hdr_ok(h2, KR_HDR), "a header asking 4x today's memory + 1 KiB refused");
        h2[10] = (uint8_t)((4 * KR_KIB) >> 8); h2[11] = (uint8_t)(4 * KR_KIB);
        check(kr_hdr_ok(h2, KR_HDR), "4x today's memory accepted");
        memcpy(h2, hdr, KR_HDR);
        h2[15] = 4 * KR_PASSES + 1;
        check(!kr_hdr_ok(h2, KR_HDR), "more than 4x today's passes refused");
        h2[15] = 4 * KR_PASSES;
        check(kr_hdr_ok(h2, KR_HDR), "4x today's passes accepted");
        memcpy(h2, hdr, KR_HDR);
        h2[15] = 0;
        check(!kr_hdr_ok(h2, KR_HDR), "zero passes refused");
        memcpy(h2, hdr, KR_HDR);
        h2[4] = 3;
        check(!kr_hdr_ok(h2, KR_HDR), "another version (3) refused");
        h2[4] = 0;
        check(!kr_hdr_ok(h2, KR_HDR), "version 0 refused");
    }
    /* a password change: the same store key wrapped again; the body untouched */
    {
        fl = kr_seal(file, hdr, key0, bn0, body, (size_t)n);
        uint8_t h2[KR_HDR], k2[32], salt[16] = "another-salt-16b", nonce[24] = "another-nonce-of-24bytes";
        memcpy(h2, file, KR_HDR);
        memcpy(h2 + 16, salt, 16);
        check(kr_kdf(k2, h2, "test-pass-2", 11, work, sizeof work) == 0, "the new password's key");
        kr_hdr_rewrap(h2, k2, key0, salt, nonce);
        uint8_t nf[KR_FILEMAX];
        size_t nl = kr_seal(nf, h2, key0, bn0, body, (size_t)n);
        uint8_t kk[32];
        uint8_t k1[32];
        check(kr_kdf(k1, nf, "test-pass-1", 11, work, sizeof work) == 0 && kr_unwrap(kk, nf, k1) == -1,
              "after the change the old password no longer opens it");
        check(kr_unwrap(kk, nf, k2) == 0 && kr_open(got, kk, nf, nl) == n && !memcmp(got, body, (size_t)n),
              "the new one does, with every entry");
    }
    printf("keyring-test: %d checks passed, %d failed\n", passes, fails);
    return fails != 0;
}
