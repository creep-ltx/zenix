/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-irc's text runs (display/zirc/zfmt.h, DESIGN D77 4): mIRC's codes read (^B bold, ^C colours, ^O reset, ^V
 * reverse, ^] italic, ^_ underline, ^^ strike, ^Q monospace), links found (http://, https://, www.). */
#include "zfmt.h"

#define LMAX 1100                       /* a window's line (the core's lines are at most about 1 KB) */
static unsigned char sfg[LMAX], sbg[LMAX], sfl[LMAX];

static int digits(const char *p, const char *e, int *v)
{
    int k = 0;
    *v = 0;
    while (k < 2 && p + k < e && p[k] >= '0' && p[k] <= '9')
        *v = *v * 10 + (p[k++] - '0');
    return k;
}

static int alnum(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

static int pre(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }

int zfmt_runs(const char *in, int n, char *out, int cap, struct zrun *r, int max)
{
    const char *p = in, *e = in + n;
    int o = 0, fg = ZF_DEF, bg = ZF_DEF, fl = 0;
    if (cap > LMAX) cap = LMAX;
    while (p < e && o < cap - 1) {
        unsigned char c = (unsigned char)*p++;
        int v, k;
        switch (c) {
        case 2: fl ^= ZR_BOLD; continue;
        case 0x1D: fl ^= ZR_ITAL; continue;
        case 0x1F: fl ^= ZR_UNDER; continue;
        case 0x16: fl ^= ZR_REV; continue;
        case 0x1E: fl ^= ZR_STRIKE; continue;
        case 0x11: fl ^= ZR_MONO; continue;
        case 0x0F: fl = 0; fg = bg = ZF_DEF; continue;
        case 3:
            if (!(k = digits(p, e, &v))) { fg = bg = ZF_DEF; continue; }
            p += k;
            fg = v < 16 ? v : ZF_DEF;
            if (p + 1 < e && *p == ',' && p[1] >= '0' && p[1] <= '9') {
                p += 1 + digits(p + 1, e, &v);
                bg = v < 16 ? v : ZF_DEF;
            }
            continue;
        }
        if (c < 32)                     /* (the core lets no other control through; never drawn) */
            continue;
        sfg[o] = (unsigned char)fg; sbg[o] = (unsigned char)bg; sfl[o] = (unsigned char)fl;
        out[o++] = (char)c;
    }
    out[o] = 0;
    for (int i = 0; i < o; i++) {       /* links: marked, never opened */
        if ((i && alnum((unsigned char)out[i - 1])) ||
            !(pre(out + i, "http://") || pre(out + i, "https://") || pre(out + i, "www.")))
            continue;
        int j = i;
        while (j < o && out[j] != ' ' && out[j] != '<' && out[j] != '>' && out[j] != '"')
            j++;
        while (j > i && (out[j - 1] == '.' || out[j - 1] == ',' || out[j - 1] == ';' || out[j - 1] == ':' ||
                         out[j - 1] == '!' || out[j - 1] == '?' || out[j - 1] == ')' || out[j - 1] == '\''))
            j--;
        if (j - i > 4)
            for (int k2 = i; k2 < j; k2++)
                sfl[k2] |= ZR_LINK;
        i = j;
    }
    int nr = 0;
    for (int i = 0; i < o; i++) {
        if (nr && sfg[i] == r[nr - 1].fg && sbg[i] == r[nr - 1].bg && sfl[i] == r[nr - 1].fl) {
            r[nr - 1].len++;
            continue;
        }
        if (nr == max) {                /* past the runs' room: the rest in the last run's style */
            r[nr - 1].len = (unsigned short)(o - r[nr - 1].off);
            break;
        }
        r[nr].off = (unsigned short)i;
        r[nr].len = 1;
        r[nr].fg = sfg[i]; r[nr].bg = sbg[i]; r[nr].fl = sfl[i];
        nr++;
    }
    return nr;
}

unsigned zfmt_hash(const char *s, int n)
{
    unsigned h = 5381;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        h = h * 33 + c;
    }
    return h;
}
