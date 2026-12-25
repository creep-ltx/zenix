/* SPDX-License-Identifier: GPL-2.0-only */
/* the file-transfer cores under libFuzzer (net/fx: ftp, sftp and the listings; audit 2026-12-24 userland-06, whose
 * auditor wrote this harness): an FTP session and an SFTP session against a hostile server, and the listing parsers.
 * The first byte picks the mode. FTP: the control stream is the input up to a 0xFE byte, the data connection's bytes
 * what follows it.
 *   tools/host/fx-test.sh fuzz [SECONDS]       (seeds: tools/host/fuzz-seeds/fx) */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fx.h"
static const uint8_t *in, *din; static size_t inn, inp, dinn, dinp;
static int rd(void *u, char *b, int n)
{
    (void)u; int k = 0;
    while (k < n && inp < inn) { char c = (char)in[inp++]; b[k++] = c; if (c == '\n') break; }
    return k;
}
static int rdraw(void *u, char *b, int n)
{
    (void)u; size_t k = inn - inp; if (k > (size_t)n) k = (size_t)n; if (k > 37) k = 37;
    memcpy(b, in + inp, k); inp += k; return (int)k;
}
static int wr(void *u, const char *b, int n) { (void)u; (void)b; (void)n; return 0; }
static int tls(void *u, char *e, int en) { (void)u; (void)e; (void)en; return 0; }
static int dopen(void *u, int port, char *e, int en) { (void)u; (void)port; (void)e; (void)en; dinp = 0; return 0; }
static int drd(void *u, char *b, int n)
{
    (void)u; size_t k = dinn - dinp; if (k > (size_t)n) k = (size_t)n; if (k > 61) k = 61;
    memcpy(b, din + dinp, k); dinp += k; return (int)k;
}
static void dclose(void *u, int a) { (void)u; (void)a; }
static int sink(void *u, u32 off, const char *b, u32 n) { (void)u; (void)off; volatile char c = n ? b[n - 1] : 0; (void)c; return 0; }
static int src(void *u, u32 off, char *b, u32 n) { (void)u; if (off >= 5000) return 0; if (n > 5000 - off) n = 5000 - off; memset(b, 'x', n); return (int)n; }
static void touch(struct fxlist *l)
{
    volatile unsigned s = 0;
    fx_sort(l, FXS_NAME, 0); fx_sort(l, FXS_TIME, 1);
    for (int i = 0; i < l->n; i++) { s += strlen(fx_name(l, i)); char o[600]; fx_join(o, sizeof o, "/dir", fx_name(l, i)); }
    fx_free(l);
}
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n < 1) return 0;
    int mode = d[0] & 3; d++; n--;
    if (mode == 0) {
        char *t = malloc(n + 1); memcpy(t, d, n); t[n] = 0;
        struct fxlist l; memset(&l, 0, sizeof l);
        for (char *p = t; *p; ) { char *e = strchr(p, '\n'); if (e) *e = 0; ftp_parse_list(&l, p, 1798000000u); ftp_parse_mlsd(&l, p); if (!e) break; p = e + 1; }
        touch(&l);
        char o[64]; fx_clean(o, sizeof o, (const char *)d, (u32)n); fx_base(t);
        free(t);
        return 0;
    }
    in = d; inn = n; inp = 0; din = d + n; dinn = 0; dinp = 0;
    if (mode == 3) {
        struct sftp s; memset(&s, 0, sizeof s); s.rd = rdraw; s.wr = wr;
        if (sftp_init(&s) == 0) {
            char o[300]; struct fxent e; struct fxlist l; memset(&l, 0, sizeof l);
            sftp_realpath(&s, ".", o, sizeof o);
            sftp_stat(&s, "/x", &e);
            sftp_list(&s, "/", &l); touch(&l);
            sftp_get(&s, "/f", 0, sink, 0, 0);
            sftp_put(&s, "/g", 5000, src, 0, 0);
            sftp_mkdir(&s, "/d"); sftp_rename(&s, "/a", "/b"); sftp_remove(&s, "/a"); sftp_rmdir(&s, "/d");
        }
        sftp_free(&s);
        return 0;
    }
    for (size_t i = 0; i < n; i++) if (d[i] == 0xFE) { inn = i; din = d + i + 1; dinn = n - i - 1; break; }
    static struct ftp f; memset(&f, 0, sizeof f);
    f.rd = rd; f.wr = wr; f.starttls = tls; f.dopen = dopen; f.dtls = tls; f.drd = drd; f.dwr = wr; f.dclose = dclose; f.now = 1798000000u;
    if (ftp_greet(&f) == 0 && ftp_login(&f, "user", "pass", mode == 2) == 0) {
        char o[300]; struct fxlist l; memset(&l, 0, sizeof l); u32 sz;
        ftp_pwd(&f, o, sizeof o); ftp_cwd(&f, "pub");
        ftp_list(&f, &l); touch(&l);
        ftp_size(&f, "f", &sz);
        ftp_get(&f, "f", 0, sink, 0, 0);
        ftp_put(&f, "g", 5000, src, 0, 0);
        ftp_mkdir(&f, "d"); ftp_rename(&f, "a", "b"); ftp_remove(&f, "a"); ftp_rmdir(&f, "d");
        ftp_quit(&f);
    }
    return 0;
}
