/* SPDX-License-Identifier: GPL-2.0-only */
/* mail's core under libFuzzer (net/mail: mail and zenith-mail; audit 2026-12-24 userland-06, whose auditor wrote this
 * harness): a message read (MIME, HTML, dates, addresses, a message built, the settings), and IMAP, POP3 and SMTP
 * sessions against a hostile server. The first byte picks the mode; in a session the byte 0xFF stands for the tag of
 * the command the client sent last, so the fuzzer can answer commands.
 *   tools/host/mail-test.sh fuzz [SECONDS]     (seeds: tools/host/fuzz-seeds/mail) */
#include <stdint.h>
#include "mail.h"
static const uint8_t *in; static size_t inn, inp; static char lasttag[16];
static int rd(void *u, char *b, int n)
{
    (void)u; int k = 0;
    if (inp >= inn) return 0;
    /* up to a newline a call, as a line-wise server sends */
    while (k < n && inp < inn) {
        uint8_t c = in[inp++];
        if (c == 0xFF) { int tl = (int)strlen(lasttag); if (k + tl > n) { inp--; break; } memcpy(b + k, lasttag, tl); k += tl; continue; }
        b[k++] = (char)c;
        if (c == '\n') break;
    }
    return k ? k : 0;
}
static int wr(void *u, const char *b, int n)
{
    (void)u; int i = 0;
    while (i < n && i < 15 && b[i] != ' ' && b[i] != '\r') i++;
    memcpy(lasttag, b, i); lasttag[i] = 0;
    return 0;
}
static int stls(void *u, char *e, int en) { (void)u; (void)e; (void)en; return 0; }
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n < 1) return 0;
    int mode = d[0] & 7;
    d++; n--;
    if (mode == 0 || mode > 4) {
        struct mmsg m;
        char *raw = malloc(n + 1); memcpy(raw, d, n); raw[n] = 0;
        if (mime_parse(&m, raw, (u32)n) == 0) {
            for (int i = 0; i < m.natt; i++) { u32 k; char *p = mime_decode_part(&m.att[i], &k); free(p); }
            for (int k = DRAFT_REPLY; k <= DRAFT_FWD; k++) { char *t = mail_draft(k, &m, "me@example.org", 0); free(t); }
            char *h = mime_header(m.hdr, m.hdrlen, "received"); free(h);
            mime_free(&m);
        }
        struct maddr a[8]; char buf[512], err[100];
        addr_parse(raw, a, 8, buf, sizeof buf, err, sizeof err);
        addr_parse_some(raw, a, 8, buf, sizeof buf);
        mime_date(raw);
        char o[300]; mutf7_decode(raw, o, sizeof o);
        mail_clean(raw, (u32)n, o, sizeof o);
        if (mode == 5) {
            u32 bn; char *rc[MAIL_RCPTMAX]; int nr = 0; char rb[2048], from[128];
            char *b = mail_build(raw, 1700000000u, 42, &bn, rc, &nr, rb, sizeof rb, from, sizeof from, err, sizeof err); free(b);
        }
        if (mode == 6) { struct mail_cfg c; char *t = strdup(raw); if (mail_config(&c, t, err, sizeof err) == 0) mail_cfg_free(&c); else free(t); }
        free(raw);
        return 0;
    }
    static struct mconn c; struct msess s;
    memset(&c, 0, sizeof c); memset(&s, 0, sizeof s);
    in = d; inn = n; inp = 0; lasttag[0] = 0;
    c.rd = rd; c.wr = wr; c.starttls = stls;
    if (mode == 4) {
        char err[200]; char *rc[2] = { "a@b.example", "c@d.example" };
        smtp_send(&c, (n & 1) ? TLS_STARTTLS : TLS_OFF, "user", "pass", 1, "me@example.org", rc, 2, "Subject: x\r\n\r\n.hello\r\n", 23, err, sizeof err);
        return 0;
    }
    s.c = &c; s.pop = mode == 3;
    if (ms_login(&s, mode == 2 ? TLS_STARTTLS : TLS_OFF, "user", "pa ss\"", 1) == 0) {
        ms_folders(&s);
        if (ms_select(&s, "INBOX", 50) == 0) {
            for (int i = 0; i < s.nm && i < 3; i++) {
                char *raw = 0; u32 rn = 0; int cut = 0;
                if (ms_fetch(&s, i, &raw, &rn, &cut) == 0) { struct mmsg m; if (mime_parse(&m, raw, rn) == 0) mime_free(&m); }
                free(raw);
                ms_flag(&s, i, MF_SEEN, 1);
                ms_copy(&s, i, "Other");
            }
            ms_expunge(&s);
            ms_append(&s, "Sent", "Subject: x\r\n\r\nbody\r\n", 21);
        }
        ms_logout(&s);
    }
    ms_free(&s);
    return 0;
}
