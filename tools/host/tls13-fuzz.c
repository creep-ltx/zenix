/* SPDX-License-Identifier: GPL-2.0-only */
/* wasabid's own TLS 1.3 server under libFuzzer (crypto/zc/zc_tls13s.c; audit 2026-12-24, whose auditor wrote this
 * harness): what anyone on the network can send before they are known (records, the ClientHello, alerts), and the
 * DER and PEM helpers. The first byte picks the mode. keys.h (the server's certificate, its key and the CA) is made
 * with openssl at every run in the work folder, never kept in the tree.
 *   tools/host/wasabi-test.sh fuzz13 [SECONDS]      (seeds: tools/host/fuzz-seeds/tls13) */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zc_tls13s.h"
#include "keys.h"
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n < 1) return 0;
    int mode = d[0] % 3; d++; n--;
    if (mode == 1) { uint8_t pk[32]; const uint8_t *tb, *sg; uint32_t tn; uint8_t *c = malloc(n + 1); memcpy(c, d, n); zt13_cert_pk(c, (uint32_t)n, pk, &tb, &tn, &sg); uint8_t seed[32]; zt13_pkcs8_seed(c, (uint32_t)n, seed); free(c); return 0; }
    if (mode == 2) { char *c = malloc(n + 1); memcpy(c, d, n); c[n] = 0; zt13_pem(c, (uint32_t)n, "CERTIFICATE"); free(c); return 0; }
    static struct zt13 t; uint8_t seed[32], rnd[64], buf[2048];
    memset(rnd, 7, sizeof rnd);
    if (zt13_pkcs8_seed(P8, sizeof P8, seed) || zt13_init(&t, CERT, sizeof CERT, seed, CA, sizeof CA, rnd)) abort();
    size_t i = 0;
    while (i < n) {
        size_t k = n - i > 97 ? 97 : n - i;
        long r = zt13_in(&t, d + i, (uint32_t)k);
        if (r < 0) break;
        while (zt13_read(&t, buf, sizeof buf) > 0) ;
        t.outn = t.outoff = 0;                      /* (the network takes what was queued) */
        if (r == 0 && t.st != ZT13S_OPEN) break;
        i += (size_t)r;
    }
    zt13_write(&t, d, n > 100 ? 100 : (uint32_t)n);
    zt13_close(&t);
    return 0;
}
