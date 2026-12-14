/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A small TLS 1.3 server (DESIGN D24, docs/d24-remote.md "Parity with the AmigaOS Wasabi": wasabid's optional
 * encryption, as the AmigaOS Wasabi has it). One configuration only, the one the owner's Wasabi client asks for
 * (its tls_context: TLS 1.3, both sides with an Ed25519 certificate signed by the user's own Wasabi CA):
 *   TLS_CHACHA20_POLY1305_SHA256, X25519, Ed25519 signatures, a client certificate required (signed by the CA's
 *   Ed25519 key; dates and names are not checked, as AmigaOS's wasabid: the CA's signature is the name), no
 *   HelloRetryRequest, no PSK or resumption, no 0-RTT, no session tickets, no key update (a KeyUpdate is refused).
 * The primitives are monocypher's (X25519, Ed25519 with SHA-512, ChaCha20, Poly1305) and BearSSL's SHA-256.
 *
 * No system calls and no allocation: the caller owns the struct (about 30 KB) and moves bytes: raw bytes from the
 * network into zt13_in, raw bytes for the network out of out[outoff..outn), plaintext out with zt13_read and in with
 * zt13_write. Built for Zenix (wasabid's OS layer) and the PC (its tests, against Python's ssl).
 */
#ifndef ZC_TLS13S_H
#define ZC_TLS13S_H

#include <stdint.h>
#include "../bearssl/inc/bearssl_hash.h"

#define ZT13_REC     16384              /* a record's plaintext at most */
#define ZT13_INCAP   (ZT13_REC + 256 + 5)
#define ZT13_HSCAP   8192               /* a handshake message at most (the client's certificate) */
#define ZT13_OUTCAP  8192               /* raw bytes waiting for the network */
#define ZT13_WMAX    4096               /* zt13_write's plaintext a call at most */

/* errors (negative) */
#define ZT13_EPROTO  (-71)              /* a malformed or unexpected message: the connection is to be closed */
#define ZT13_ECERT   (-13)              /* the client's certificate or its proof refused */
#define ZT13_ECLOSED (-32)              /* the peer closed (close_notify or another alert) */

struct zt13_dir { uint8_t key[32], iv[12]; uint64_t seq; };
struct zt13 {
    int st;                             /* ZT13S_* */
    int err;
    /* the server's own: its certificate (DER), its Ed25519 secret key (monocypher's 64 bytes), the CA's public key */
    const uint8_t *cert;
    uint32_t certn;
    uint8_t sk[64], capk[32];
    uint8_t rnd[64];                    /* 64 random bytes the caller gives before the handshake: random, X25519 */
    /* the handshake */
    br_sha256_context th;               /* the transcript's hash */
    uint8_t hs[32], chs[32], shs[32], ms[32], cap[32], cpk[32];     /* cap: the client's application secret; cpk: its key */
    uint8_t sid[32];
    int sidn;
    struct zt13_dir rd, wr;
    int rdenc, wrenc;
    /* bytes */
    uint8_t in[ZT13_INCAP];
    uint32_t inn;
    uint8_t hsb[ZT13_HSCAP];            /* handshake messages being put together */
    uint32_t hsn;
    uint32_t ptoff, ptn;                /* plaintext ready in in[] (decrypted in place) */
    uint8_t out[ZT13_OUTCAP];
    uint32_t outn, outoff;
};
#define ZT13S_HELLO  0                  /* waiting for the ClientHello */
#define ZT13S_CCERT  1                  /* the server's flight sent: the client's Certificate next */
#define ZT13S_CCV    2                  /* its CertificateVerify */
#define ZT13S_CFIN   3                  /* its Finished */
#define ZT13S_OPEN   4                  /* application data both ways */
#define ZT13S_DEAD   5

/* t's keys: the server certificate's DER bytes (kept, not copied), the Ed25519 private key's 32-byte seed, the CA's
 * certificate (DER: its Ed25519 public key is taken) and 64 random bytes -> 0, ZT13_ECERT (not an Ed25519 CA) */
int zt13_init(struct zt13 *t, const uint8_t *cert, uint32_t certn, const uint8_t seed[32], const uint8_t *ca,
              uint32_t can, const uint8_t rnd[64]);
/* raw bytes from the network: up to n taken -> how many (0: the input buffer is full until zt13_read empties it),
 * or a negative error (a TLS alert is queued in out[]; send it, then close) */
long zt13_in(struct zt13 *t, const uint8_t *b, uint32_t n);
/* plaintext received -> bytes (0: none yet) */
uint32_t zt13_read(struct zt13 *t, uint8_t *b, uint32_t n);
/* plaintext to send (only open: ZT13S_OPEN) -> bytes taken, 0 when out[] has no room for a record now */
uint32_t zt13_write(struct zt13 *t, const uint8_t *b, uint32_t n);
/* the end: a close_notify queued */
void zt13_close(struct zt13 *t);

/* the DER helpers (pure, for the tests too): an Ed25519 certificate's public key -> 0; a PEM's first block of the
 * given label ("CERTIFICATE", "PRIVATE KEY") decoded in place -> its bytes, or -1; a PKCS#8 Ed25519 key's seed -> 0 */
int zt13_cert_pk(const uint8_t *der, uint32_t n, uint8_t pk[32], const uint8_t **tbs, uint32_t *tbsn,
                 const uint8_t **sig);
long zt13_pem(char *text, uint32_t n, const char *label);
int zt13_pkcs8_seed(const uint8_t *der, uint32_t n, uint8_t seed[32]);

#endif
