/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: a font's numbers from its .ttf (wdoc.h's struct wface; DESIGN D127, docs/d127-office.md 17.2): the
 * advances of the characters the display server's fonts have, read once with the TrueType reader; the file is not
 * needed after. */
#include "wdoc.h"
#include "wfont.h"
#include "../ttf/ttf.h"

int wf_load(const unsigned char *ttf, unsigned n, struct wface *f)
{
    struct ttf t;
    memset(f, 0, sizeof *f);
    if (ttf_open(&t, ttf, n)) return -EINVAL;
    f->upem = t.upem;
    f->asc = t.asc; f->desc = t.desc; f->gap = t.gap;
    if (!(f->ext = calloc(WX_N, sizeof *f->ext))) return -ENOMEM;
    int adv, lsb, hi = t.asc, lo = t.desc;
    for (unsigned c = 0x20; c < 0x2300; c++) {
        if (c == 0x530) c = 0x2000;
        unsigned g = c == 0xA0 ? ttf_index(&t, 0x20) : ttf_index(&t, c);
        if (c < 0x100) {
            int x0, y0, x1, y1;
            if (g && c > 0x20 && !(c >= 0x7F && c < 0xA0) && !ttf_box(&t, g, &x0, &y0, &x1, &y1)) { if (y1 > hi) hi = y1; if (y0 < lo) lo = y0; }
        }
        if (!g || ttf_hmetrics(&t, g, &adv, &lsb) || adv < 0) adv = 0;
        if (adv > 65535) adv = 65535;
        if (c < 0x100) f->lat[c - 0x20] = (u16)adv;
        else f->ext[wl_ext(c)] = (u16)adv;
    }
    f->other = (u16)(t.upem / 2);
    for (int i = 0; i < 224; i++) if (!f->lat[i] && i != 0x7F - 0x20 && !(i >= 0x60 && i < 0x80)) f->lat[i] = f->other;
    if (hi <= lo) hi = lo + t.upem;
    f->span = hi - lo;                  /* (the display server's fonts: an em is upem / span of their lines, display/ttf/ttfont.c) */
    f->hi = (short)hi;
    return 0;
}
void wf_free(struct wface *f) { free(f->ext); f->ext = 0; }
