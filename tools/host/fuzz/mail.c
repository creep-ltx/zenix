// SPDX-License-Identifier: GPL-2.0-only
/* (from the desktop audit of 2026-12-24) libFuzzer harness for net/mail: a message parsed, its parts decoded, a reply and a forward drafted, rebuilt */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mail.h"
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    char *raw = malloc(n + 1);
    memcpy(raw, d, n); raw[n] = 0;
    struct mmsg m;
    if (mime_parse(&m, raw, (u32)n) == 0) {
        for (int i = 0; i < m.natt; i++) { u32 k; char *p = mime_decode_part(&m.att[i], &k); free(p); }
        for (int kind = DRAFT_REPLY; kind <= DRAFT_FWD; kind++) {
            char *t = mail_draft(kind, &m, "me@example.org", 0);
            if (t) {
                char *rc[64], rb[4096], err[160]; int nr = 0; u32 bn = 0;
                char fr[200]; char *b = mail_build(t, 1700000000u, 12345u, &bn, rc, &nr, rb, sizeof rb, fr, sizeof fr, err, sizeof err);
                free(b);
            }
            free(t);
        }
        struct maddr a[16]; char buf[2048];
        addr_parse_some(m.from, a, 16, buf, sizeof buf);
        addr_parse_some(m.to, a, 16, buf, sizeof buf);
        mime_date(m.date);
        char *h = mime_header(m.hdr, m.hdrlen, "X-Test"); free(h);
        mime_free(&m);
    }
    struct sb b; sb_init(&b, 1 << 20); mime_html(&b, raw, (u32)n); sb_free(&b);
    char o[256]; mutf7_decode(raw, o, sizeof o);
    free(raw);
    return 0;
}
