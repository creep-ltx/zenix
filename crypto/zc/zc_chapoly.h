/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* ChaCha20 and Poly1305 for everything Zenix encrypts with them (ssh, TLS 1.2 and 1.3, the remote control), the inner
 * loops in assembler on the m68k (crypto/zc/zc_chapoly68k.S; docs/d21-crypto-ssh-https.md) */
#include <stddef.h>
#include <stdint.h>

/* data = data ^ stream in place (in 0: the stream itself). ietf: RFC 8439's 12-byte nonce; djb: the original's 8 bytes,
 * as ssh has it, for a counter that stays below 2^32 (ssh's packets start at 0 or 1). ietf gives the next counter */
uint32_t zc_chacha20_ietf(unsigned char *out, const unsigned char *in, size_t n, const unsigned char key[32],
                          const unsigned char nonce[12], uint32_t ctr);
void zc_chacha20_djb(unsigned char *out, const unsigned char *in, size_t n, const unsigned char key[32],
                     const unsigned char nonce[8], uint32_t ctr);

struct zc_poly1305 { uint32_t h[5], k[9], pad[4]; unsigned char b[16]; unsigned n; };
void zc_poly1305_init(struct zc_poly1305 *p, const unsigned char key[32]);
void zc_poly1305_update(struct zc_poly1305 *p, const void *data, size_t n);
void zc_poly1305_pad16(struct zc_poly1305 *p);          /* zeros up to the next 16 bytes, as the AEAD wants */
void zc_poly1305_final(struct zc_poly1305 *p, unsigned char mac[16]);   /* wipes p */

/* the AEAD's tag (RFC 8439 2.8) over aad and the ciphertext c; pk: the one-time key */
void zc_chapoly_tag(const unsigned char pk[32], const void *aad, size_t an, const void *c, size_t cn, unsigned char tag[16]);

/* BearSSL's interfaces (br_chacha20_run, br_poly1305_run) */
uint32_t zc_br_chacha20_run(const void *key, const void *iv, uint32_t cc, void *data, size_t len);
void zc_br_poly1305_run(const void *key, const void *iv, void *data, size_t len, const void *aad, size_t aad_len,
                        void *tag, uint32_t (*ichacha)(const void *, const void *, uint32_t, void *, size_t), int encrypt);
