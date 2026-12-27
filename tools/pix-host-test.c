/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pixel's document on the PC (tools/pix-host-test.sh; DESIGN D134): every tool against a plain picture, random
 * changes undone and redone, PNG files and Amiga fonts written and read back. usage: t DIR FONTFILE... */
#include "libz.h"
#include "pix.h"
#include "../display/img/png.h"
#include "../display/server/amifont.h"

typedef unsigned char u8;
static void *al(unsigned n) { return malloc(n); }
static int bad;
static void ck(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (!ok) bad++; }
static unsigned rnd(void) { static unsigned s = 12345; s = s * 1103515245u + 12345u; return s >> 8; }
static unsigned sum(const struct pix *p)        /* all of it: the picture, or every character */
{
    unsigned h = 5381;
#define A(v) h = h * 33 + (unsigned)(v)
    A(p->w); A(p->h);
    for (int i = 0; i < p->w * p->h; i++) A(p->px[i]);
    if (p->font)
        for (int c = 0; c < PIX_GLYPHS; c++) {
            const struct pix_glyph *g = &p->gl[c];
            A(g->w); A(g->kern); A(g->adv); A(g->have);
            for (int y = 0; y < p->h; y++) for (int x = 0; x < g->w; x++) A(pix_glyph_at(p, c, x, y));
        }
    return h;
}
static unsigned glyphs(struct pix *p) { int g = p->g; pix_open(p, 'A'); unsigned h = sum(p); pix_open(p, g); return h; }
static int count(const struct pix *p, unsigned c) { int n = 0; for (int i = 0; i < p->w * p->h; i++) n += p->px[i] == c; return n; }
static void change(struct pix *p)
{
    static const unsigned col[5] = { 0, 0xFF000000, 0xFFCC2211, 0x80336699, 0xFFFFFFFF };
    static struct pix_clip clip;
    int x0 = (int)(rnd() % 140) - 6, y0 = (int)(rnd() % 140) - 6, x1 = (int)(rnd() % 140) - 6, y1 = (int)(rnd() % 140) - 6;
    unsigned c = p->font ? (rnd() & 1 ? PIX_INK : 0) : col[rnd() % 5];
    if (p->font) pix_open(p, 32 + (int)(rnd() % 95));
    pix_begin(p);
    switch (rnd() % 14) {
    case 0: pix_put(p, x0 % (p->w + 1), y0 % (p->h + 1), c); break;
    case 1: pix_line(p, x0, y0, x1, y1, c); break;
    case 2: pix_box(p, x0, y0, x1, y1, c, 0); break;
    case 3: pix_box(p, x0, y0, x1, y1, c, 1); break;
    case 4: pix_oval(p, x0, y0, x1, y1, c, (int)(rnd() & 1)); break;
    case 5: pix_fill(p, x0, y0, c); break;
    case 6: pix_flip(p, (int)(rnd() & 1)); break;
    case 7: pix_turn(p); break;
    case 8: pix_shift(p, x0, y0); break;
    case 9: pix_invert(p); break;
    case 10: pix_size(p, 1 + (int)(rnd() % (p->font ? 20 : 128)), 1 + (int)(rnd() % 128), (int)(rnd() & 1)); break;
    case 11: pix_copy(p, &clip); break;
    case 12: pix_paste(p, &clip); break;
    case 13: if (p->font) pix_metrics(p, p->w + (int)(rnd() % 3) - 1, (int)(rnd() % 5) - 2, (int)(rnd() % 20)); break;
    }
    pix_end(p);
}
static void walk(struct pix *p, const char *what)       /* random work, back and forward: each state the same as it was */
{
    static unsigned h[4000], st[4000];
    int at = 0, ok = 1, back = 0;
    h[0] = p->font ? glyphs(p) : sum(p);
    st[0] = p->state;
    for (int i = 0; i < 3500 && ok; i++) {
        unsigned r = rnd() % 8;
        if (r < 5) {
            unsigned was = p->state;
            change(p);
            if (p->state != was) at++, h[at] = p->font ? glyphs(p) : sum(p), st[at] = p->state;
        } else if (r < 7) { if (pix_undo(p)) at--, back++; }
        else if (pix_redo(p)) at++;
        ok = at >= 0 && (p->font ? glyphs(p) : sum(p)) == h[at] && p->state == st[at] && p->stbytes <= PIX_STEPBYTES + PIX_MAX * PIX_MAX * 4 + 8;
        unsigned b = 0;
        for (int k = 0; k < p->nst; k++) b += p->st[k].n * 4;
        ok = ok && b == p->stbytes;
    }
    ck(ok && back > 300, what);
}
static u8 *slurp(const char *f, unsigned *n)
{
    FILE *i = fopen(f, "rb");
    static u8 b[1 << 20];
    *n = i ? (unsigned)fread(b, 1, sizeof b, i) : 0;
    if (i) fclose(i);
    return b;
}
static void put(const char *dir, const char *name, const u8 *d, unsigned n)
{
    char f[400];
    snprintf(f, sizeof f, "%s/%s", dir, name);
    FILE *o = fopen(f, "wb");
    if (o) { fwrite(d, 1, n, o); fclose(o); }
}
int main(int argc, char **argv)
{
    const char *why;
    u8 *o;
    unsigned n;
    struct pix *p = pix_new(16, 16), *q;
    ck(p && !pix_new(129, 4) && !pix_new(0, 4), "a new picture; 129 across and 0 refused");
    pix_begin(p); pix_line(p, 0, 0, 15, 15, 0xFFFF0000); ck(pix_end(p) && count(p, 0xFFFF0000) == 16, "a line from corner to corner: 16 pixels");
    pix_begin(p); pix_fill(p, 15, 0, 0x8000FF00); pix_end(p); ck(count(p, 0x8000FF00) == 120 && count(p, 0) == 120, "a fill stops at a diagonal line: 120 pixels, 120 left");
    pix_begin(p); pix_box(p, 9, 9, 2, 3, 0xFF0000FF, 0); pix_end(p); ck(count(p, 0xFF0000FF) == 26, "a box's edge, its corners given backwards: 26 pixels");
    pix_begin(p); ck(!pix_end(p) && p->nst == 3, "a change that changed nothing is no step");
    ck(pix_undo(p) && pix_undo(p) && pix_undo(p) && !pix_undo(p) && !pix_changed(p) && count(p, 0) == 256, "three steps back: empty, and unchanged since it was new");
    pix_begin(p); pix_oval(p, 0, 0, 15, 15, 0xFF000000, 1); pix_end(p);
    int same = 1; for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) same &= p->px[y * 16 + x] == p->px[x * 16 + y] && p->px[y * 16 + x] == p->px[(15 - y) * 16 + x];
    ck(same && p->px[0] == 0 && p->px[7] && p->px[7 * 16], "a full circle: the same in all directions, its edges touched, no corners");
    pix_begin(p); pix_box(p, 1, 2, 3, 2, 0x40123456, 1); pix_end(p);
    unsigned h = sum(p);
    why = pix_write(p, &o, &n); ck(!why && n > 60, "written as a PNG");
    put(argv[1], "a.png", o, n);
    q = pix_read(o, n, &why); ck(q && sum(q) == h, "read back: the same pixels, their transparency too");
    pix_free(q);
    int cut = 1; for (unsigned k = 0; k < n; k += 3) { q = pix_read(o, k, &why); if (q) { for (int i = 0; i < q->w * q->h; i++) cut &= 1; pix_free(q); } else cut &= why != 0; }
    ck(cut, "cut anywhere: a reason or what was there, never a crash");
    free(o);
    unsigned c[8]; int k = pix_colours(p, c, 8); ck(k == 2 && c[0] == 0xFF000000 && c[1] == 0x40123456, "its colours, the most used first");
    ck(pix_colour("#12aBcD", c) && c[0] == 0xFF12ABCD && pix_colour("12345680", c) && c[0] == 0x80123456 && pix_colour("f80", c) && c[0] == 0xFFFF8800 && !pix_colour("12345", c) && !pix_colour("red", c), "colours typed: 6, 8 and 3 digits; 5 and a word refused");
    pix_free(p);
    p = pix_new(48, 32);
    walk(p, "3500 random changes to a picture, back and forward");
    pix_free(p);
    p = pix_newfont("Test", 11, 8); ck(p && p->g == 'A' && p->w == 8 && p->h == 11 && !pix_turn(p) == 0, "a new font 8 x 11, A open; a character that is not square is not turned");
    walk(p, "3500 random changes to a font's characters, back and forward");
    for (int prop = 0; prop < 2; prop++) {
        if (prop) { pix_open(p, 'i'); pix_begin(p); pix_metrics(p, 3, 1, 5); pix_end(p); }
        else while (pix_undo(p)) { }
        why = pix_write(p, &o, &n); h = glyphs(p); q = why ? 0 : pix_read(o, n, &why);
        ck(q && glyphs(q) == h && q->base == p->base && q->xsize == 8 && (q->flags & 0x20) == (prop ? 0x20 : 0),
           prop ? "a proportional one written and read back the same" : "a fixed-width font written and read back the same, what it lacks still lacking");
        if (!prop) { pix_free(q); free(o); }
    }
    struct af_font *f = malloc(sizeof *f);
    ck(!af_load(o, n, f, al) && f->nglyphs > 180 && f->h == 11, "the desktop's own reader takes it");
    free(f->bits); pix_free(q); free(o); pix_free(p);
    for (int a = 2; a < argc; a++) {
        u8 *d = slurp(argv[a], &n);
        char t[500];
        p = pix_read(d, n, &why);
        if (!p) { printf("FAIL %s: %s\n", argv[a], why); bad++; continue; }
        snprintf(p->name, sizeof p->name, "Test");
        why = pix_write(p, &o, &n);
        q = why ? 0 : pix_read(o, n, &why);
        snprintf(t, sizeof t, "%s: opened, saved, opened: the same (%d lines, characters %d-%d)", strrchr(argv[a], '/') ? strrchr(argv[a], '/') + 1 : argv[a], p->h, p->lo, p->hi);
        ck(q && glyphs(q) == glyphs(p) && q->lo == p->lo && q->hi == p->hi && q->base == p->base && q->gl[256].have == p->gl[256].have, t);
        pix_free(q); pix_free(p); free(o);
    }
    free(f);
    printf(bad ? "pix-host-test: %d failed\n" : "pix-host-test: all passed\n", bad);
    return bad != 0;
}
