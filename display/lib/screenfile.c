/* SPDX-License-Identifier: GPL-2.0-only */
/* The screen file's reader (display/screenfile.h; the format in docs/d62-screen-modes.md 6, before it
 * docs/d38-desktop.md "Screen modes" and "Fonts"; frozen in docs/frozen-interfaces.md): "video auto|pal|ntsc",
 * "console hires|hires-lace|auto", "console-colours auto|2|4|8|16", "console-font auto|none|NAME",
 * "desktop hires|hires-lace|superhires|superhires-lace|auto", "desktop-depth auto|2|3|4", "desktop-font NAME SIZE|builtin",
 * "rtg front|WxH|WxHxBITS", "pi off|WxHxBITS" (D63: BITS 8, 16, 32), "console-card off|auto|WxH" and "desktop-card off|auto|WxH[xBITS]" (D65), "console-cell auto|8x8|8x16|16x16|16x32" and "desktop-scale auto|1|1.5|2|3|4" (D66); the older desktop file's "mode ..." and "font ..."; "# comments". Linked into displayd and
 * screenprefs. Cold code: -Os. */
#include "libz.h"
#include "../proto.h"
#include "../screenfile.h"

#define SF_MAX 4096                     /* the shipped /etc/screen with its comments is about 2 KB */

static int num(const char *q)           /* a whole number, or -1 */
{
    int v = 0;
    if (!*q)
        return -1;
    for (; *q; q++) {
        if (*q < '0' || *q > '9' || v > 100000)
            return -1;
        v = v * 10 + (*q - '0');
    }
    return v;
}
static int dmode(const char *w)         /* a desktop mode's name -> DPYM_*, or -1 */
{
    static const char *const n[5] = { "hires", "hires-lace", "", "superhires", "superhires-lace" };
    if (!strcmp(w, "auto"))
        return DPYM_HIRES;
    for (int i = 0; i < 5; i++)
        if (i != DPYM_RTG && !strcmp(w, n[i]))
            return i;
    return -1;
}
/* "WxH" or "WxHxBITS" -> 0 */
static int rtgsize(const char *w, int *rw, int *rh, int *rb)
{
    char t[24];
    if (strlen(w) >= sizeof t)
        return -1;
    strcpy(t, w);
    char *x = strchr(t, 'x'), *y = x ? strchr(x + 1, 'x') : 0;
    if (!x)
        return -1;
    *x = 0;
    if (y)
        *y = 0;
    int a = num(t), b = num(x + 1), c = y ? num(y + 1) : 0;
    if (a < 320 || a > 4096 || b < 200 || b > 4096 || (y && c != 8 && c != 16 && c != 24 && c != 32))
        return -1;
    *rw = a, *rh = b, *rb = c;
    return 0;
}
int dpy_scaleword(const char *w)
{
    static const char *const n[] = { "auto", "1", "1.5", "2", "3", "4" };
    static const unsigned char q[] = { 0, 2, 3, 4, 6, 8 };
    for (int i = 0; i < 6; i++)
        if (!strcmp(w, n[i]))
            return q[i];
    return -1;
}
const char *dpy_scalename(int q, char *b)
{
    if (!q)
        strcpy(b, "auto");
    else if (q & 1)
        snprintf(b, 8, "%d.5", q / 2);
    else
        snprintf(b, 8, "%d", q / 2);
    return b;
}
int dpy_cellword(const char *w)
{
    static const char *const n[] = { "auto", "8x8", "8x16", "16x16", "16x32" };
    static const unsigned short c[] = { 0, 8 | 8 << 8, 8 | 16 << 8, 16 | 16 << 8, 16 | 32 << 8 };
    for (int i = 0; i < 5; i++)
        if (!strcmp(w, n[i]))
            return c[i];
    return -1;
}
int dpy_screenfile(const char *path, struct dpyscreen *s, const char *who)
{
    memset(s, 0, sizeof *s);
    s->mode = DPYM_HIRES;
    s->fdef = 1;
    strcpy(s->cfont, "auto");
    int fd = sys_open(path, O_RDONLY), n = 0, r, ln = 0, bad = 0, bln = 0;
    const char *bw = "";
    if (fd < 0)
        return -ENOENT;
    char *b = malloc(SF_MAX);
    if (b)
        while (n < SF_MAX - 1 && (r = sys_read(fd, b + n, (u32)(SF_MAX - 1 - n))) > 0)
            n += r;
    sys_close(fd);
    if (!b)
        return 0;                       /* no memory: the defaults */
    b[n] = 0;
    for (char *l = b, *e; *l; l = e) {
        ln++;
        char *w[4];
        int k = 0;
        for (e = l; *e && *e != '\n'; e++)
            if (*e == ' ' || *e == '\t' || *e == '\r')
                *e = 0;
            else if (e == l || !e[-1])
                w[k < 4 ? k++ : 3] = e;
        if (*e)
            *e++ = 0;
        if (!k || *w[0] == '#')
            continue;
        int v = k == 3 ? num(w[2]) : -1, m = k == 2 ? dmode(w[1]) : -1, ok = 1;
        int tw = 0, th = 0, tb = 0;
        const char *key = w[0];
        int font = !strcmp(key, "font") || !strcmp(key, "desktop-font");
        if (k == 2 && (!strcmp(key, "mode") || !strcmp(key, "desktop")) && m >= 0 &&
            (m < DPYM_SHRES || key[0] == 'd'))
            s->mode = m, s->found |= SF_DESKTOP;
        else if (font && ((k == 2 && !strcmp(w[1], "builtin")) || (k == 3 && !strcmp(w[1], "topaz") && v == 8)))
            s->font[0] = 0, s->size = s->fdef = 0, s->found |= SF_DESKTOP;     /* the 8 x 8: Topaz 8 is the ROM's */
        else if (font && k == 3 && v > 0 && v < 1000 && strlen(w[1]) < sizeof s->font) {
            strcpy(s->font, w[1]);
            s->size = v;
            s->fdef = 0;
            s->found |= SF_DESKTOP;
        } else if (k == 2 && !strcmp(key, "desktop-depth") && (!strcmp(w[1], "auto") || !strcmp(w[1], "2") || !strcmp(w[1], "3") ||
                                                               !strcmp(w[1], "4")))
            s->depth = w[1][0] == 'a' ? 0 : w[1][0] - '0', s->found |= SF_DESKTOP;
        else if (k == 2 && !strcmp(key, "video") && (!strcmp(w[1], "auto") || !strcmp(w[1], "pal") ||
                                                    !strcmp(w[1], "ntsc")))
            s->video = w[1][0] == 'a' ? 0 : w[1][0] == 'p' ? 1 : 2, s->found |= SF_VIDEO;
        else if (k == 2 && !strcmp(key, "console") && (m == DPYM_HIRES || m == DPYM_LACE))
            s->cmode = m, s->found |= SF_CONSOLE;
        else if (k == 2 && !strcmp(key, "console-colours") && (!strcmp(w[1], "auto") || num(w[1]) == 2 ||
                                                              num(w[1]) == 4 || num(w[1]) == 8 || num(w[1]) == 16))
            s->colours = w[1][0] == 'a' ? 0 : num(w[1]), s->found |= SF_CONSOLE;
        else if (k == 2 && !strcmp(key, "console-font") && strlen(w[1]) < sizeof s->cfont && !strchr(w[1], '/')) {
            strcpy(s->cfont, w[1]);
            s->found |= SF_CONSOLE;
        } else if (k == 2 && !strcmp(key, "rtg") && (!strcmp(w[1], "front") ||
                                                    (rtgsize(w[1], &tw, &th, &tb) == 0 && tb != 8))) {
            if (w[1][0] == 'f')
                tw = th = tb = 0;
            s->rw = tw, s->rh = th, s->rbits = tb;
            s->found |= SF_RTG;
        } else if (k == 2 && !strcmp(key, "pi") && (!strcmp(w[1], "off") ||
                                                   (rtgsize(w[1], &tw, &th, &tb) == 0 && th >= 256 && tb && tb != 24))) {
            if (w[1][0] == 'o')
                tw = th = tb = 0;
            s->pw = tw, s->ph = th, s->pbits = tb;      /* (D63: 8, 16 or 32 bits, at least 320 x 256) */
            s->found |= SF_PI;
        } else if (k == 2 && (!strcmp(key, "console-card") || !strcmp(key, "desktop-card")) &&
                   (!strcmp(w[1], "off") || !strcmp(w[1], "auto") ||
                    (rtgsize(w[1], &tw, &th, &tb) == 0 && th >= 256 && tb != 24 && (key[0] == 'd' || !tb)))) {
            int v = w[1][0] == 'o' ? -1 : w[1][0] == 'a' ? 0 : 1;    /* (D65: off, auto, a size) */
            if (v < 1)
                tw = th = tb = 0;
            if (key[0] == 'c')
                s->cc = v, s->ccw = tw, s->cch = th, s->found |= SF_CCARD;
            else
                s->dc = v, s->dcw = tw, s->dch = th, s->dcbits = tb, s->found |= SF_DCARD;
        } else if (k == 2 && !strcmp(key, "console-cell") && dpy_cellword(w[1]) >= 0)
            s->ccell = dpy_cellword(w[1]), s->found |= SF_CCELL;     /* (D66) */
        else if (k == 2 && !strcmp(key, "zdesk-card") && (!strcmp(w[1], "off") || !strcmp(w[1], "auto")))
            s->zc = w[1][0] == 'o' ? -1 : 0, s->found |= SF_ZCARD;     /* (D65 12.1) */
        else if (k == 2 && !strcmp(key, "desktop-scale") && dpy_scaleword(w[1]) >= 0)
            s->dscale = dpy_scaleword(w[1]), s->found |= SF_DSCALE;
        else
            ok = 0;
        if (!ok && !bad++) {
            bw = w[0];
            bln = ln;
        }
    }
    if (bad)
        dprintf(2, "%s: %s line %d: not understood (man screenprefs \"FILES\"): %s%s\n", who, path, bln, bw,
                bad > 1 ? " (and more lines)" : "");
    free(b);
    return 0;
}
