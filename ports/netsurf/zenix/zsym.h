/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's symbols font (D116, docs/d94-render.md section 23): the arrows, checks, crosses, stars, menu bars and
 * shapes pages write as text and the Go fonts lack, in display/ttf/zenix-symbols.ttf (tools/mksymfont.py). Shared by
 * the drawing (zplot.c) and the PC's render harness (tools/host/browser-host.c with ZFONTS), so that both take the
 * same characters from it and give them the same advance. The font's code points are compiled in (zsymtab.h): a page
 * without such a character never reads the font. All of them are U+2000-U+2FFF (UTF-8 0xE2 0x80-0xBF ..). */
#ifndef ZSYM_H
#define ZSYM_H
#include "zfont.h"
#include "zsymtab.h"

#define ZSYM_FILE "zenix-symbols.ttf"

/* 1 when cp is drawn from the symbols font */
static inline int zsym_is(unsigned cp)
{
    if (cp < zsym_cps[0] || cp > zsym_cps[sizeof zsym_cps / sizeof zsym_cps[0] - 1])
        return 0;
    unsigned lo = 0, hi = sizeof zsym_cps / sizeof zsym_cps[0];
    while (lo < hi) {
        unsigned m = (lo + hi) / 2;
        if (zsym_cps[m] == cp) return 1;
        if (zsym_cps[m] < cp) lo = m + 1; else hi = m;
    }
    return 0;
}
/* 1 when s (n bytes of UTF-8) has a character of the font (a quick look for the lead byte first) */
static inline int zsym_in(const char *s, unsigned long n)
{
    const unsigned char *u = (const unsigned char *)s;
    for (unsigned long i = 0; i + 2 < n; i++)
        if (u[i] == 0xE2 && zsym_is((u[i + 1] & 0x3Fu) << 6 | (u[i + 2] & 0x3Fu) | 0x2000u))
            return 1;
    return 0;
}
/* the em in 1/64 pixel of a Go font of `lines` lines (ttf2font -a's layout: the Latin-1 extent fills the lines): the
 * symbols are drawn at the text's em */
static inline int zsym_em64(int lines) { return lines * 64 * ZFONT_UPEM / ZFONT_SPAN; }
/* a glyph's advance in 1/64 pixel from its advance in font units (upem the font's) at em64 */
static inline int zsym_a64(int adv, int upem, int em64) { return upem ? adv * em64 / upem : 0; }

#endif
