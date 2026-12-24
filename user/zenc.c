/* SPDX-License-Identifier: GPL-2.0-only */
/* libz's encodings, written once for the whole system: base64 (RFC 4648) and UTF-8's code points. The Zenith programs
 * that use them (no libz of their own), the browser and the PC's tests build this file too, so it includes nothing.
 * (The strict, bounded base64 pair for key files is ssh's own, net/ssh/wire.c; the console's columns are zu8next.) */
static const char zb64t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* a character's six bits, -1 when it is not of the alphabet */
static inline __attribute__((always_inline)) int b64v(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
           c == '+' ? 62 : c == '/' ? 63 : -1;
}
int zb64val(int c) { return b64v(c); }

/* n bytes as base64 with its padding, 0-ended, into out (4 * ((n + 2) / 3) + 1 bytes): the length */
int zb64enc(const void *in, unsigned n, char *out)
{
    const unsigned char *s = in;
    int o = 0;
    for (unsigned i = 0; i < n; i += 3) {
        unsigned v = (unsigned)s[i] << 16 | (i + 1 < n ? (unsigned)s[i + 1] << 8 : 0) | (i + 2 < n ? s[i + 2] : 0);
        out[o++] = zb64t[v >> 18];
        out[o++] = zb64t[v >> 12 & 63];
        out[o++] = i + 1 < n ? zb64t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? zb64t[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

/* the bytes of n characters of base64 into out (n * 3 / 4 + 3 bytes at least): their count. Forgiving, as mail
 * needs it: a character that is not of the alphabet (a line's end) is skipped, the first '=' ends it */
unsigned zb64dec(const char *in, unsigned n, void *out)
{
    unsigned char *d = out;
    unsigned o = 0, bits = 0, nb = 0;
    for (unsigned i = 0; i < n; i++) {
        if (in[i] == '=')
            break;
        int v = b64v((unsigned char)in[i]);
        if (v < 0)
            continue;
        bits = bits << 6 | (unsigned)v;
        nb += 6;
        if (nb >= 8) {
            nb -= 8;
            d[o++] = (unsigned char)(bits >> nb);
        }
    }
    return o;
}

/* the character of UTF-8 at s (n >= 1 bytes left): its bytes (1-4) and *cp its code point. 0: the bytes are no
 * character (a byte that leads nothing, a wrong continuation, an overlong form, a surrogate, above U+10FFFF); -1: n
 * ends before the character does. The caller chooses what a wrong byte is (itself as Latin-1, U+FFFD, an error) */
int zu8cp(const void *s, unsigned n, unsigned *cp)
{
    const unsigned char *p = s;
    unsigned c = *p, k = 0, i;
    if (c >= 0x80) {
        if (c - 0xC2 > 0x32)            /* C2..F4 lead */
            return 0;
        k = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        c &= 0x3Fu >> k;
        for (i = k; i; i--) {
            if (!--n)
                return -1;
            unsigned b = *++p ^ 0x80;
            if (b > 0x3F)
                return 0;
            c = c << 6 | b;
        }
        if (!(c >> (5 * k + 1)) || c > 0x10FFFF || c - 0xD800 < 0x800)   /* overlong (under 0x800, 0x10000), ... */
            return 0;
    }
    *cp = c;
    return (int)k + 1;
}
