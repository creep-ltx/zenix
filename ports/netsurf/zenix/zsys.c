/* SPDX-License-Identifier: GPL-2.0-only */
/* What NetSurf's core takes from a C library that Zenix's lacks (docs/d82-browser.md section 3): iconv for the
 * charsets a form or a saved text is written in (UTF-8, ISO-8859-1 and -15, Windows-1252, US-ASCII; the pages
 * themselves are decoded by libparserutils' own codecs), uname for the user agent, and zlib's gz calls for the
 * messages file (read plain: Zenix installs it unpacked). No system calls here: the PC's test builds this file too. */
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "utils/utsname.h"
#include "zlib.h"

/* ---- iconv ---- */
enum { CS_UTF8, CS_L1, CS_L9, CS_W1252, CS_ASCII };
struct zic { int from, to; };

static int cs_of(const char *n)
{
    char b[32];
    size_t i = 0;
    for (; n[i] && n[i] != '/' && i < sizeof b - 1; i++)     /* "UTF-8//TRANSLIT": the name before the slashes */
        b[i] = n[i];
    b[i] = 0;
    if (!strcasecmp(b, "UTF-8") || !strcasecmp(b, "UTF8")) return CS_UTF8;
    if (!strcasecmp(b, "ISO-8859-1") || !strcasecmp(b, "ISO8859-1") || !strcasecmp(b, "LATIN1")) return CS_L1;
    if (!strcasecmp(b, "ISO-8859-15") || !strcasecmp(b, "ISO8859-15") || !strcasecmp(b, "LATIN9")) return CS_L9;
    if (!strcasecmp(b, "WINDOWS-1252") || !strcasecmp(b, "CP1252")) return CS_W1252;
    if (!strcasecmp(b, "US-ASCII") || !strcasecmp(b, "ASCII")) return CS_ASCII;
    return -1;
}

/* Windows-1252's 0x80-0x9F (0: not assigned) */
static const unsigned short w1252[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E,
    0x0178 };
/* ISO-8859-15's eight places that differ from Latin-1 */
static const unsigned short l9at[8] = { 0xA4, 0xA6, 0xA8, 0xB4, 0xB8, 0xBC, 0xBD, 0xBE };
static const unsigned short l9cp[8] = { 0x20AC, 0x0160, 0x0161, 0x017D, 0x017E, 0x0152, 0x0153, 0x0178 };

static long dec8(int cs, unsigned c)
{
    if (c < 0x80) return c;
    if (cs == CS_ASCII) return -1;
    if (cs == CS_W1252 && c < 0xA0) return w1252[c - 0x80] ? w1252[c - 0x80] : -1;
    if (cs == CS_L9)
        for (int i = 0; i < 8; i++) if (l9at[i] == c) return l9cp[i];
    return c;
}
static int enc8(int cs, unsigned long u)
{
    if (u < 0x80) return (int)u;
    if (cs == CS_ASCII) return -1;
    if (cs == CS_W1252)
        for (int i = 0; i < 32; i++) if (w1252[i] == u) return 0x80 + i;
    if (cs == CS_L9) {
        for (int i = 0; i < 8; i++) if (l9cp[i] == u) return l9at[i];
        for (int i = 0; i < 8; i++) if (l9at[i] == u) return -1;
    }
    if (u >= 0xA0 && u < 0x100) return (int)u;
    return -1;
}

iconv_t iconv_open(const char *to, const char *from)
{
    int t = cs_of(to), f = cs_of(from);
    if (t < 0 || f < 0) {
        errno = EINVAL;
        return (iconv_t)-1;
    }
    struct zic *z = malloc(sizeof *z);
    if (!z) {
        errno = ENOMEM;
        return (iconv_t)-1;
    }
    z->from = f;
    z->to = t;
    return (iconv_t)z;
}
int iconv_close(iconv_t cd)
{
    free(cd);
    return 0;
}
size_t iconv(iconv_t cd, char **inb, size_t *inl, char **outb, size_t *outl)
{
    struct zic *z = (struct zic *)cd;
    size_t done = 0;
    if (!inb || !*inb)
        return 0;                       /* (no shift state to reset) */
    while (*inl) {
        const unsigned char *s = (const unsigned char *)*inb;
        unsigned long u;
        size_t used = 1;
        if (z->from == CS_UTF8) {
            unsigned c = s[0];
            int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
            if (n < 0) { errno = EILSEQ; return (size_t)-1; }
            if ((size_t)n + 1 > *inl) { errno = EINVAL; return (size_t)-1; }
            u = n ? c & (0x3F >> n) : c;
            for (int i = 1; i <= n; i++) {
                if ((s[i] & 0xC0) != 0x80) { errno = EILSEQ; return (size_t)-1; }
                u = u << 6 | (s[i] & 0x3F);
            }
            used = (size_t)n + 1;
        } else {
            long v = dec8(z->from, s[0]);
            if (v < 0) { errno = EILSEQ; return (size_t)-1; }
            u = (unsigned long)v;
        }
        unsigned char o[4];
        size_t on;
        if (z->to == CS_UTF8) {
            if (u < 0x80) { o[0] = (unsigned char)u; on = 1; }
            else if (u < 0x800) { o[0] = (unsigned char)(0xC0 | u >> 6); o[1] = (unsigned char)(0x80 | (u & 0x3F)); on = 2; }
            else if (u < 0x10000) {
                o[0] = (unsigned char)(0xE0 | u >> 12); o[1] = (unsigned char)(0x80 | (u >> 6 & 0x3F));
                o[2] = (unsigned char)(0x80 | (u & 0x3F)); on = 3;
            } else {
                o[0] = (unsigned char)(0xF0 | u >> 18); o[1] = (unsigned char)(0x80 | (u >> 12 & 0x3F));
                o[2] = (unsigned char)(0x80 | (u >> 6 & 0x3F)); o[3] = (unsigned char)(0x80 | (u & 0x3F)); on = 4;
            }
        } else {
            int c = enc8(z->to, u);
            if (c < 0) { errno = EILSEQ; return (size_t)-1; }
            o[0] = (unsigned char)c;
            on = 1;
        }
        if (on > *outl) { errno = E2BIG; return (size_t)-1; }
        memcpy(*outb, o, on);
        *outb += on;
        *outl -= on;
        *inb += used;
        *inl -= used;
        done++;
    }
    (void)done;
    return 0;
}

/* ---- uname: the user agent's system ---- */
int uname(struct utsname *b)
{
    memset(b, 0, sizeof *b);
    strcpy(b->sysname, "Zenix");
    strcpy(b->nodename, "zenix");
    strcpy(b->release, "1");
    strcpy(b->version, "1");
    strcpy(b->machine, "m68k");
    return 0;
}

/* ---- zlib: plain files only ---- */
int inflateInit2(z_stream *s, int bits) { (void)s; (void)bits; return Z_DATA_ERROR; }
int inflate(z_stream *s, int flush) { (void)s; (void)flush; return Z_DATA_ERROR; }
int inflateEnd(z_stream *s) { (void)s; return Z_OK; }
gzFile gzopen(const char *path, const char *mode) { return (gzFile)fopen(path, mode); }
char *gzgets(gzFile f, char *buf, int len) { return fgets(buf, len, (FILE *)f); }
int gzclose(gzFile f) { return fclose((FILE *)f); }
