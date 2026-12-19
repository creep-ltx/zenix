/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's store file (DESIGN D75, docs/d75-keyring.md 3; frozen once shipped): Argon2i over the password wraps
 * a 32-byte store key, which seals the list of entries (XChaCha20-Poly1305, Monocypher). No system calls and no
 * memory of its own beyond what the caller passes: keyringd and the PC test (tools/host/keyring-test.sh) build it. */
#ifndef KRSTORE_H
#define KRSTORE_H

#include <stddef.h>
#include <stdint.h>

#define KR_MAGIC "ZKR1"
#define KR_HDR 104                      /* magic, parameters, salt, the wrapped store key */
#define KR_BODYOFF 132                  /* + the body nonce and the body's length */
#define KR_TAG 16
#define KR_MINFILE (KR_BODYOFF + KR_TAG)        /* an empty store: 148 bytes */
/* (D110) version 2: the same layout with room for 256 entries in a 32 KB body; version 1 (64 entries, 16 KB) is still
 * read, and its header is made version 2 at the unlock (keyringd), written so at the next change (the client keeps
 * the version 1 file as store.v1 then, for a system rolled back) */
#define KR_VERSION 2                    /* written; 1 and 2 are read */
#define KR_BODYMAX 32768                /* version 2's limits */
#define KR_MAXENT 256
#define KR_BODYMAX1 16384               /* version 1's */
#define KR_MAXENT1 64
#define KR_FILEMAX (KR_BODYOFF + KR_BODYMAX + KR_TAG)
#define KR_LISTMAX (KR_MAXENT * (31 + 63 + 63 + 3))    /* KR_LIST's answer at most: every entry's names */
#define KR_SVCMAX 31                    /* bytes of each string, without its NUL */
#define KR_USERMAX 63
#define KR_HOSTMAX 63
#define KR_PWMAX 127
#define KR_KIB 24                       /* Argon2i for new stores: 24 KiB x 3 passes (docs/d75-keyring.md 9: measured) */
#define KR_PASSES 3

/* the parameters a header names; refused outside these (a damaged or hostile file must not take all memory) */
#define KR_KIB_MIN 8
#define KR_KIB_MAX (4 * KR_KIB)         /* a file may ask four times today's cost, no more (a hostile header) */
#define KR_PASSES_MAX (4 * KR_PASSES)

/* Argon2i of the password with the header's salt and parameters into kek; work: kib KiB (the caller's). 0, or -22
   for parameters out of range (nothing computed) */
int kr_kdf(uint8_t kek[32], const uint8_t *hdr, const char *pw, size_t pwlen, void *work, size_t worksize);
uint32_t kr_kib(const uint8_t *hdr);    /* the header's memory in KiB (checked by kr_kdf) */
/* a new header: magic, parameters, salt (random), the store key wrapped under kek with a random nonce */
void kr_hdr_new(uint8_t hdr[KR_HDR], const uint8_t kek[32], const uint8_t key[32], const uint8_t salt[16],
                const uint8_t nonce[24], uint32_t kib, uint32_t passes);
/* the same store key wrapped again (another salt and kek): a password change */
void kr_hdr_rewrap(uint8_t hdr[KR_HDR], const uint8_t kek[32], const uint8_t key[32], const uint8_t salt[16],
                   const uint8_t nonce[24]);
int kr_hdr_ok(const uint8_t *hdr, size_t len);          /* the magic, version (1 or 2) and parameters: 1 */
int kr_version(const uint8_t *hdr);     /* the header's version (checked by kr_hdr_ok) */
/* (D110) a version 1 header made version 2 into out: the same salt and parameters, so the same password's key, the
 * store key wrapped again with a new nonce (the version is in the wrap's AD) */
void kr_hdr_upgrade(uint8_t out[KR_HDR], const uint8_t *hdr, const uint8_t kek[32], const uint8_t key[32],
                    const uint8_t nonce[24]);
/* the body (n bytes) within the limits of the header's version: 1 */
int kr_fits(const uint8_t *hdr, const uint8_t *body, size_t n);
/* the store key out of the header: 0, or -1 (the password's key does not open it; key zeroed) */
int kr_unwrap(uint8_t key[32], const uint8_t *hdr, const uint8_t kek[32]);

/* the body: entries "service\0user\0host\0password\0" one after another */
/* open a whole file (len bytes, at most KR_FILEMAX) with the store key: the body's plain bytes into body (room
   KR_BODYMAX) -> its length, or -1 a damaged or foreign file (body wiped) */
int kr_open(uint8_t *body, const uint8_t key[32], const uint8_t *file, size_t len);
/* a file from a header and a plain body (n bytes): out needs KR_BODYOFF + n + KR_TAG -> that length */
size_t kr_seal(uint8_t *out, const uint8_t *hdr, const uint8_t key[32], const uint8_t nonce[24], const uint8_t *body,
               size_t n);
/* the body checked: every entry four strings in their limits, at most KR_MAXENT -> the count, or -1 */
int kr_check(const uint8_t *body, size_t n);
int kr_check_max(const uint8_t *body, size_t n, int maxent);    /* the same with another count limit */
/* an entry's offset in the body by its first three strings -> offset, or -1 */
int kr_find(const uint8_t *body, size_t n, const char *svc, const char *user, const char *host);
/* the entry at off: its four strings */
void kr_entry(const uint8_t *body, int off, const char **svc, const char **user, const char **host, const char **pw);
int kr_entry_len(const uint8_t *body, int off);
/* an entry put (an equal service/user/host replaced) -> the new length, -7 (E2BIG) past the limits, -22 bad strings */
int kr_put(uint8_t *body, size_t n, const char *svc, const char *user, const char *host, const char *pw);
/* an entry removed -> the new length, or -2 (ENOENT) */
int kr_del(uint8_t *body, size_t n, const char *svc, const char *user, const char *host);
/* the strings' rules: service 1-31, user and host 0-63, no control characters; password 1-127 -> 1 */
int kr_names_ok(const char *svc, const char *user, const char *host);
int kr_pw_ok(const char *pw);

#endif
