/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf: the display list drawn (DESIGN D71 12.5) into a strip of rows. Paths: each pixel row sampled on 4 lines,
 * the crossings found on each and the spans between them added at 1/16 pixel across: 64 samples a pixel, the nonzero
 * or even-odd rule. Glyphs: their coverage from the TrueType rasteriser (display/ttf/ttf.c's ttf_grey: 4 x 4 samples)
 * kept in a small cache by font, glyph and size; a glyph larger than the rasteriser's 64 pixels drawn at a half or a
 * third and enlarged. Images: already at their size. Each item blended over the white page with its opacity. */
#include "pdfint.h"

/* ---- the glyph cache ---- */
#define GC 512
struct gent { const struct pfont *f; u16 gid, k; s32 em64, emx64; s16 x0, top, w, h, base; u8 cov[]; };
struct gcache { struct gent *e[GC]; void *work; struct ttf_grey *g; u32 bytes; };
void prast_free(struct pdl *d)
{
    struct gcache *c = d->gcache;
    if (!c) return;
    for (int i = 0; i < GC; i++) free(c->e[i]);
    free(c->work);
    free(c->g);
    free(c);
    d->gcache = 0;
}
static struct gent *glyph(struct pdl *d, const struct pfont *f, unsigned gid, s32 em64, s32 emx64)
{
    struct gcache *c = d->gcache;
    if (!c) {
        c = d->gcache = calloc(1, sizeof *c);
        if (!c) return 0;
        c->work = malloc(TTF_WORK);
        c->g = malloc(sizeof *c->g);
        if (!c->work || !c->g) return 0;
    }
    u32 h = ((u32)(unsigned long)f >> 4) * 31u + gid * 131u + (u32)em64 * 7u + (u32)emx64;
    h %= GC;
    struct gent *e = c->e[h];
    if (e && e->f == f && e->gid == gid && e->em64 == em64 && e->emx64 == emx64) return e;
    if (!c->work || !c->g) return 0;
    /* the size the rasteriser takes: at most 64 lines a picture */
    int k = 1;
    while (em64 / k > 46 * 64 && k < 8) k++;
    s32 e64 = em64 / k, ex64 = emx64 / k;
    if (e64 < 64) e64 = 64;
    if (ex64 < 64) ex64 = 64;
    if (ex64 > 15360) ex64 = 15360;
    if (e64 > 8192) e64 = 8192;
    int em = e64 / 64, lines = em * 135 / 100 + 3, base = em * 105 / 100 + 1;
    if (lines > TTF_MAXH) lines = TTF_MAXH;
    if (base > lines - 1) base = lines - 1;
    const char *why = ttf_grey(&f->t, gid, e64, ex64, lines, base, c->work, c->g);
    if (why) return 0;
    u32 n = (u32)((c->g->w + 1) / 2 * c->g->h);
    free(c->e[h]);
    c->e[h] = e = malloc(sizeof *e + n + 1);
    if (!e) return 0;
    e->f = f; e->gid = (u16)gid; e->em64 = em64; e->emx64 = emx64; e->k = (u16)k;
    e->x0 = (s16)c->g->x0; e->top = (s16)c->g->top; e->w = (s16)c->g->w; e->h = (s16)c->g->h; e->base = (s16)base;
    memcpy(e->cov, c->g->cov, n);
    return e;
}
static inline void blend(unsigned *p, unsigned c, int a)   /* a 0-255 over an opaque pixel */
{
    if (a <= 0) return;
    if (a >= 255) { *p = 0xFF000000u | (c & 0xFFFFFF); return; }
    unsigned d = *p;
    int ia = 255 - a;
    unsigned r = (((c >> 16) & 255) * (unsigned)a + ((d >> 16) & 255) * (unsigned)ia) / 255;
    unsigned g = (((c >> 8) & 255) * (unsigned)a + ((d >> 8) & 255) * (unsigned)ia) / 255;
    unsigned b = ((c & 255) * (unsigned)a + (d & 255) * (unsigned)ia) / 255;
    *p = 0xFF000000u | r << 16 | g << 8 | b;
}
static void draw_glyph(struct pdl *d, const struct pitem *it, unsigned *px, int W, int y0, int H)
{
    struct gent *e = glyph(d, it->g.font, it->g.gid, it->g.em64, it->g.emx64);
    if (!e) return;
    int k = e->k, ox = (it->g.x >> 4) + e->x0 * k, oy = (it->g.y >> 4) - (e->base + 1) * k + e->top * k;
    int a0 = (int)(it->colour >> 24);
    int cx0 = it->cx0 > 0 ? it->cx0 : 0, cx1 = it->cx1 < W ? it->cx1 : W;
    int cy0 = it->cy0 > y0 ? it->cy0 : y0, cy1 = it->cy1 < y0 + H ? it->cy1 : y0 + H;
    for (int r = 0; r < e->h * k; r++) {
        int y = oy + r;
        if (y < cy0 || y >= cy1) continue;
        const u8 *row = e->cov + (r / k) * ((e->w + 1) / 2);
        unsigned *dst = px + (u32)(y - y0) * (u32)W;
        for (int c = 0; c < e->w * k; c++) {
            int x = ox + c;
            if (x < cx0 || x >= cx1) continue;
            int cc = c / k, v = cc & 1 ? row[cc >> 1] & 15 : row[cc >> 1] >> 4;
            if (v) blend(dst + x, it->colour, v * 17 * a0 / 255);
        }
    }
}
static void draw_image(const struct pitem *it, unsigned *px, int W, int y0, int H)
{
    int cx0 = it->cx0 > 0 ? it->cx0 : 0, cx1 = it->cx1 < W ? it->cx1 : W;
    int cy0 = it->cy0 > y0 ? it->cy0 : y0, cy1 = it->cy1 < y0 + H ? it->cy1 : y0 + H;
    int op = (int)(it->colour >> 24);
    for (int r = 0; r < it->im.h; r++) {
        int y = it->im.y + r;
        if (y < cy0 || y >= cy1) continue;
        const unsigned *s = it->im.px + (u32)r * (u32)it->im.w;
        unsigned *dst = px + (u32)(y - y0) * (u32)W;
        for (int c = 0; c < it->im.w; c++) {
            int x = it->im.x + c;
            if (x < cx0 || x >= cx1) continue;
            int a = (int)(s[c] >> 24) * op / 255;
            blend(dst + x, s[c], a);
        }
    }
}
/* a path: crossings on 4 lines a pixel row, spans at 1/16 pixel */
struct edge { s32 xa, ya, xb, yb; int dir; };
static void draw_fill(struct pdl *d, const struct pitem *it, unsigned *px, int W, int y0, int H)
{
    int ry0 = it->y0 > y0 ? it->y0 : y0, ry1 = it->y1 < y0 + H ? it->y1 : y0 + H;
    int cx0 = it->cx0 > 0 ? it->cx0 : 0, cx1 = it->cx1 < W ? it->cx1 : W;
    if (ry0 < it->cy0) ry0 = it->cy0;
    if (ry1 > it->cy1) ry1 = it->cy1;
    if (ry0 >= ry1 || cx0 >= cx1) return;
    const s32 *p = d->pt + it->f.first;          /* (first: an index of the s32 list) */
    u32 n = it->f.n;
    /* the edges that reach the strip's rows */
    struct edge *E = malloc((n + 2) * sizeof *E);
    s32 *xs = malloc((n + 2) * 8);
    u16 *acc = calloc((u32)(cx1 - cx0) + 2, 2);
    if (!E || !xs || !acc) { free(E); free(xs); free(acc); return; }
    u32 ne = 0;
    s32 sy0 = ry0 * 16, sy1 = ry1 * 16;
    for (u32 i = 0; i < n;) {
        while (i < n && p[2 * i] == PMARK) i++;
        u32 s = i;
        while (i < n && p[2 * i] != PMARK) i++;
        u32 e = i;
        if (e - s < 2) continue;
        for (u32 k = s; k < e; k++) {
            u32 k2 = k + 1 < e ? k + 1 : s;         /* (each subpath closed) */
            s32 xa = p[2 * k], ya = p[2 * k + 1], xb = p[2 * k2], yb = p[2 * k2 + 1];
            if (ya == yb) continue;
            int dir = 1;
            if (ya > yb) { s32 t = xa; xa = xb; xb = t; t = ya; ya = yb; yb = t; dir = -1; }
            if (yb <= sy0 || ya >= sy1) continue;
            E[ne].xa = xa; E[ne].ya = ya; E[ne].xb = xb; E[ne].yb = yb; E[ne].dir = dir;
            ne++;
        }
    }
    s32 lo = cx0 * 16, hi = cx1 * 16;
    for (int y = ry0; y < ry1; y++) {
        int any = 0;
        for (int sub = 0; sub < 4; sub++) {
            s32 sy = y * 16 + 2 + 4 * sub;
            u32 nx = 0;
            for (u32 k = 0; k < ne; k++) {
                const struct edge *g = &E[k];
                if (sy < g->ya || sy >= g->yb) continue;
                s32 x = g->xa + (s32)((s64)(sy - g->ya) * (g->xb - g->xa) / (g->yb - g->ya));
                u32 j = nx++;           /* (in order of x as they come: an insertion) */
                while (j > 0 && xs[2 * (j - 1)] > x) { xs[2 * j] = xs[2 * (j - 1)]; xs[2 * j + 1] = xs[2 * (j - 1) + 1]; j--; }
                xs[2 * j] = x;
                xs[2 * j + 1] = g->dir;
            }
            int wind = 0;
            for (u32 j = 0; j + 1 < nx + 1 && j < nx; j++) {
                wind += xs[2 * j + 1];
                int in = it->rule ? (wind & 1) : wind != 0;
                if (!in || j + 1 >= nx) continue;
                s32 a = xs[2 * j], b = xs[2 * (j + 1)];
                if (a < lo) a = lo;
                if (b > hi) b = hi;
                if (a >= b) continue;
                any = 1;
                int pa = a >> 4, pb = b >> 4;
                if (pa == pb) { acc[pa - cx0] += (u16)(b - a); continue; }
                acc[pa - cx0] += (u16)(16 - (a & 15));
                for (int q = pa + 1; q < pb; q++) acc[q - cx0] += 16;
                if (pb < cx1) acc[pb - cx0] += (u16)(b & 15);
            }
        }
        if (!any) continue;
        unsigned *dst = px + (u32)(y - y0) * (u32)W;
        int a0 = (int)(it->colour >> 24);
        for (int x = cx0; x < cx1; x++) {
            int v = acc[x - cx0];
            if (!v) continue;
            acc[x - cx0] = 0;
            if (v > 64) v = 64;
            blend(dst + x, it->colour, v * a0 / 64);
        }
    }
    free(E);
    free(xs);
    free(acc);
}
void pdl_draw(struct pdl *d, unsigned *argb, int w, int y0, int h)
{
    for (u32 i = 0; i < (u32)w * (u32)h; i++) argb[i] = 0xFFFFFFFFu;
    for (u32 i = 0; i < d->nit; i++) {
        const struct pitem *it = &d->it[i];
        if (it->y1 <= y0 || it->y0 >= y0 + h) continue;
        if (it->kind == IT_FILL) draw_fill(d, it, argb, w, y0, h);
        else if (it->kind == IT_GLYPH) draw_glyph(d, it, argb, w, y0, h);
        else draw_image(it, argb, w, y0, h);
    }
}
