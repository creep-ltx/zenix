/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pixel's document (pix.h; DESIGN D134, docs/d134-pixel.md). A change is a copy of what is open taken before it,
 * packed (runs of one colour), so every tool's step back is the same few lines. */
#include "libz.h"
#include "pix.h"
#include "pngw.h"
#include "../img/png.h"
#include "../server/amifont.h"
#include "../ttf/ttfont.h"
typedef unsigned char u8;

#define N(p) ((u32)((p)->w * (p)->h))
static void *al(unsigned n) { return malloc(n); }

/* ================================================================ made, freed */
static struct pix *blank(int w, int h)
{
    struct pix *p = calloc(1, sizeof *p);
    if (p && !(p->px = calloc(PIX_MAX * PIX_MAX, 4))) { free(p); return 0; }
    if (!p) return 0;
    p->w = w;
    p->h = h;
    return p;
}
struct pix *pix_new(int w, int h) { return w < 1 || h < 1 || w > PIX_MAX || h > PIX_MAX ? 0 : blank(w, h); }
static void step_free(struct pix_step *s) { free(s->d); s->d = 0; s->n = 0; }
void pix_free(struct pix *p)
{
    if (!p) return;
    for (int i = 0; i < p->nst; i++) step_free(&p->st[i]);
    step_free(&p->open);
    for (int i = 0; i < PIX_GLYPHS; i++) free(p->gl[i].bits);
    free(p->px);
    free(p);
}
static u32 gbytes(const struct pix *p, int w) { return (u32)((w + 7) / 8 * p->h); }
struct pix *pix_newfont(const char *name, int h, int w)
{
    if (h < 4 || h > PIX_GW || w < 1 || w > PIX_GW) return 0;
    struct pix *p = blank(0, h);
    if (!p) return 0;
    p->font = 1;
    snprintf(p->name, sizeof p->name, "%s", name);
    p->base = h - 1 - h / 5;
    p->xsize = w;
    p->flags = 0x42;                    /* FPF_DISKFONT | FPF_DESIGNED */
    p->lo = 32;
    p->hi = 255;
    for (int c = 32; c < PIX_GLYPHS; c++) {
        if (c >= 0x7F && c < 0xA0) continue;
        struct pix_glyph *g = &p->gl[c];
        g->w = g->adv = (short)w;
        g->have = 1;
        if (!(g->bits = calloc(gbytes(p, w), 1))) { pix_free(p); return 0; }
    }
    pix_open(p, 'A');
    return p;
}

/* ================================================================ files */
struct pix *pix_read(const u8 *d, unsigned n, const char **why)
{
    struct pix *p;
    *why = "not enough memory";
    if (png_kind(d, n)) {
        struct png g;
        if ((*why = png_decode(d, n, &g, al, free))) return 0;
        if (g.w > PIX_MAX || g.h > PIX_MAX) { free(g.rgba); *why = "larger than 128 x 128 pixels"; return 0; }
        if (!(p = blank(g.w, g.h))) { free(g.rgba); *why = "not enough memory"; return 0; }
        for (u32 i = 0; i < N(p); i++) {
            const u8 *s = g.rgba + 4 * i;
            p->px[i] = s[3] ? (unsigned)s[3] << 24 | (unsigned)s[0] << 16 | (unsigned)s[1] << 8 | s[2] : 0;
        }
        free(g.rgba);
        return p;
    }
    struct af_font *f = malloc(sizeof *f);
    if (!f) return 0;
    if ((*why = af_load_all(d, n, f, al))) { free(f); return 0; }
    if (f->colour) { *why = "a colour font: not edited"; free(f->bits); free(f); return 0; }
    *why = "not enough memory";
    p = blank(0, f->h);
    if (!p) { free(f->bits); free(f); return 0; }
    p->font = 1;
    p->base = f->base;
    p->xsize = f->xsize;
    p->style = f->style;
    p->flags = f->flags;
    p->lo = f->lo;
    p->hi = f->hi;
    int first = -1;
    for (int c = 0; c < PIX_GLYPHS; c++) {
        const struct af_glyph *s = &f->g[c];
        struct pix_glyph *g = &p->gl[c];
        if (!s->have) continue;
        if (first < 0 && c > 32) first = c;
        g->w = s->w;
        g->kern = s->kern;
        g->adv = s->adv;
        g->have = 1;
        if (!s->w) continue;
        if (!(g->bits = malloc(gbytes(p, s->w)))) { free(f->bits); free(f); pix_free(p); return 0; }
        memcpy(g->bits, f->bits + s->off, gbytes(p, s->w));
    }
    free(f->bits);
    free(f);
    pix_open(p, p->gl['A'].have || first < 0 ? 'A' : first);
    return p;
}
struct mem { u8 *b; u32 n, cap; };
static int mem_out(void *ctx, const void *d, unsigned n)
{
    struct mem *m = ctx;
    if (n > m->cap - m->n) {
        u32 c = (m->n + n) * 2;
        u8 *b = realloc(m->b, c);
        if (!b) return -ENOMEM;
        m->b = b;
        m->cap = c;
    }
    memcpy(m->b + m->n, d, n);
    m->n += n;
    return 0;
}
int pix_prop(const struct pix *p)
{
    for (int c = 0; c < 256; c++)
        if (p->gl[c].have && (p->gl[c].adv != p->xsize || p->gl[c].kern)) return 1;
    return 0;
}
static const char *write_font(struct pix *p, u8 **out, unsigned *n)
{
    int lo = p->lo, hi = p->hi;
    for (int c = 0; c < 256; c++)
        if (p->gl[c].have) { if (c < lo) lo = c; if (c > hi) hi = c; }
    struct afw_glyph *g = calloc((u32)(hi - lo) + 2, sizeof *g);
    u32 all = 0;
    for (int c = lo; c <= hi + 1; c++) all += gbytes(p, p->gl[c > hi ? 256 : c].w);
    u8 *bits = malloc(all + 1);
    const char *why = "not enough memory";
    *out = 0;
    if (all > AF_MAXBYTES) why = "its characters take more than 64 KB (the desktop's limit)";
    else if (g && bits) {
        u32 at = 0;
        for (int c = lo; c <= hi + 1; c++) {
            const struct pix_glyph *s = &p->gl[c > hi ? 256 : c];
            struct afw_glyph *t = &g[c - lo];
            if (!s->have) continue;
            t->x0 = s->kern;
            t->w = s->w;
            t->adv = s->adv;
            t->at = at;
            if (s->w) memcpy(bits + at, s->bits, gbytes(p, s->w));
            at += gbytes(p, s->w);
        }
        const struct afw a = { p->name, p->h, p->base, p->xsize, p->style, (p->flags & 0x5E) | 0x02 | (pix_prop(p) || p->flags & 0x20 ? 0x20 : 0),
                               lo, hi, g, bits, 0, 0, 0 };      /* (FPF_ROMFONT and FPF_REMOVED are not a file's) */
        why = af_write(&a, al, out, n);
        if (!why && *n > AF_MAXFILE) { free(*out); *out = 0; why = "larger than 256 KB (the desktop's limit)"; }
    }
    free(g);
    free(bits);
    return why;
}
const char *pix_write(struct pix *p, u8 **out, unsigned *n)
{
    *out = 0;
    *n = 0;
    if (p->font) return write_font(p, out, n);
    struct mem m = { 0, 0, 0 };
    struct pngw w;
    int r = pngw_open_rgba(&w, p->w, p->h, mem_out, &m);
    if (!r) {
        for (int y = 0; y < p->h && !r; y++) r = pngw_row(&w, p->px + y * p->w);
        int e = pngw_close(&w);
        if (!r) r = e;
    }
    if (r) { free(m.b); return "not enough memory"; }
    *out = m.b;
    *n = m.n;
    return 0;
}

/* ================================================================ the steps back */
static u32 pack(const unsigned *s, u32 n, unsigned *o)  /* runs: 1 << 31 | count, colour; count, colours -> longs (o 0: counted) */
{
    u32 k = 0, i = 0;
    while (i < n) {
        u32 r = 1;
        while (i + r < n && s[i + r] == s[i]) r++;
        if (r >= 2) {
            if (o) o[k] = 1u << 31 | r, o[k + 1] = s[i];
            k += 2;
        } else {
            while (i + r < n && (i + r + 1 >= n || s[i + r] != s[i + r + 1])) r++;
            if (o) { o[k] = r; memcpy(o + k + 1, s + i, r * 4); }
            k += 1 + r;
        }
        i += r;
    }
    return k;
}
static void unpack(const unsigned *s, u32 n, unsigned *o, u32 room)
{
    for (u32 i = 0; i < n; ) {
        u32 c = s[i] & 0x7FFFFFFF, run = s[i] >> 31;
        i++;
        if (c > room || (!run && c > n - i)) return;
        room -= c;
        if (run) { while (c--) *o++ = s[i]; i++; }
        else { memcpy(o, s + i, c * 4); o += c; i += c; }
    }
}
static int step_take(const struct pix *p, struct pix_step *s)
{
    const struct pix_glyph *g = &p->gl[p->g];
    memset(s, 0, sizeof *s);
    s->g = (short)(p->font ? p->g : -1);
    s->w = (short)p->w;
    s->h = (short)p->h;
    if (p->font) { s->kern = g->kern; s->adv = g->adv; s->have = g->have; }
    s->n = pack(p->px, N(p), 0);
    if (!(s->d = malloc(s->n * 4 + 4))) return -1;
    pack(p->px, N(p), s->d);
    return 0;
}
static int glyph_put(struct pix *p)     /* what is open, back into its character -> -1 no memory */
{
    struct pix_glyph *g = &p->gl[p->g];
    if (!p->font) return 0;
    u32 n = gbytes(p, p->w), bpr = (u32)(p->w + 7) / 8;
    u8 *b = calloc(n + 1, 1);
    if (!b) return -1;
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++)
            if (p->px[y * p->w + x]) b[(u32)y * bpr + (u32)x / 8] |= (u8)(0x80 >> (x & 7));
    free(g->bits);
    g->bits = b;
    g->w = (short)p->w;
    return 0;
}
static int step_put(struct pix *p, const struct pix_step *s)
{
    if (p->font) p->g = s->g;
    p->w = s->w;
    p->h = s->h;
    unpack(s->d, s->n, p->px, N(p));
    if (!p->font) return 0;
    struct pix_glyph *g = &p->gl[p->g];
    g->kern = s->kern;
    g->adv = s->adv;
    g->have = s->have;
    return glyph_put(p);
}
int pix_begin(struct pix *p)
{
    step_free(&p->open);
    return step_take(p, &p->open);
}
void pix_back(struct pix *p)
{
    if (!p->open.d) return;
    p->w = p->open.w;
    p->h = p->open.h;
    unpack(p->open.d, p->open.n, p->px, N(p));
}
static void step_drop(struct pix *p, int i)
{
    p->stbytes -= p->st[i].n * 4;
    step_free(&p->st[i]);
    memmove(&p->st[i], &p->st[i + 1], (u32)(p->nst - i - 1) * sizeof *p->st);
    memmove(&p->stn[i], &p->stn[i + 1], (u32)(p->nst - i - 1) * sizeof *p->stn);
    p->nst--;
}
int pix_end(struct pix *p)
{
    struct pix_step *o = &p->open;
    if (!o->d) return 0;
    const struct pix_glyph *g = &p->gl[p->g];
    int same = o->w == p->w && o->h == p->h && (!p->font || (o->kern == g->kern && o->adv == g->adv && o->have == g->have));
    if (same && pack(p->px, N(p), 0) == o->n) {
        unsigned *t = malloc(o->n * 4 + 4);
        if (t) { pack(p->px, N(p), t); same = !memcmp(t, o->d, o->n * 4); free(t); } else same = 0;
    } else same = 0;
    if (same) { step_free(o); return 0; }
    if (p->font && p->w && !g->have) p->gl[p->g].have = 1;
    if (glyph_put(p) < 0) { pix_back(p); step_free(o); return 0; }      /* (no memory: the change is not made) */
    while (p->nst > p->at) step_drop(p, p->nst - 1);
    while (p->nst && (p->nst == PIX_STEPS || p->stbytes + o->n * 4 > PIX_STEPBYTES)) step_drop(p, 0);
    p->st[p->nst] = *o;
    p->stn[p->nst] = p->state;
    p->stbytes += o->n * 4;
    p->at = ++p->nst;
    memset(o, 0, sizeof *o);
    p->state = ++p->numbers;
    return 1;
}
static int swap(struct pix *p, int i)   /* the step i and what is there now change places */
{
    struct pix_step now, was = p->st[i];
    if (p->font && p->g != was.g) pix_open(p, was.g);
    if (step_take(p, &now) < 0) return 0;
    if (step_put(p, &was) < 0) { free(now.d); return 0; }
    p->stbytes += now.n * 4 - was.n * 4;
    free(was.d);
    p->st[i] = now;
    unsigned n = p->state;
    p->state = p->stn[i];
    p->stn[i] = n;
    return 1;
}
int pix_undo(struct pix *p) { step_free(&p->open); if (!p->at || !swap(p, p->at - 1)) return 0; p->at--; return 1; }
int pix_redo(struct pix *p) { step_free(&p->open); if (p->at == p->nst || !swap(p, p->at)) return 0; p->at++; return 1; }

/* ================================================================ drawing */
void pix_put(struct pix *p, int x, int y, unsigned c)
{
    if (x >= 0 && y >= 0 && x < p->w && y < p->h) p->px[y * p->w + x] = c;
}
void pix_line(struct pix *p, int x0, int y0, int x1, int y1, unsigned c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        pix_put(p, x0, y0, c);
        if (x0 == x1 && y0 == y1) return;
        int t = 2 * e;
        if (t >= dy) { e += dy; x0 += sx; }
        if (t <= dx) { e += dx; y0 += sy; }
    }
}
static void order(int *a, int *b) { if (*a > *b) { int t = *a; *a = *b; *b = t; } }
void pix_box(struct pix *p, int x0, int y0, int x1, int y1, unsigned c, int full)
{
    order(&x0, &x1);
    order(&y0, &y1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (full || y == y0 || y == y1 || x == x0 || x == x1) pix_put(p, x, y, c);
}
void pix_oval(struct pix *p, int x0, int y0, int x1, int y1, unsigned c, int full)
{
    order(&x0, &x1);
    order(&y0, &y1);
    /* a row's half width from the middle, in halves of a pixel: the pixels whose centres are inside; the edge is what
     * is inside and has a neighbour (left, right, above, below) that is not */
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (w < 1 || h < 1 || w > 4 * PIX_MAX || h > 4 * PIX_MAX) return;
#define IN(x, y) ((x) >= 0 && (y) >= 0 && (x) < w && (y) < h && \
        (long long)(2 * (x) + 1 - w) * (2 * (x) + 1 - w) * h * h + (long long)(2 * (y) + 1 - h) * (2 * (y) + 1 - h) * w * w <= (long long)w * w * h * h)
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (IN(x, y) && (full || !IN(x - 1, y) || !IN(x + 1, y) || !IN(x, y - 1) || !IN(x, y + 1))) pix_put(p, x0 + x, y0 + y, c);
#undef IN
}
void pix_fill(struct pix *p, int x, int y, unsigned c)
{
    if (x < 0 || y < 0 || x >= p->w || y >= p->h) return;
    unsigned was = p->px[y * p->w + x];
    if (was == c) return;
    unsigned short *q = malloc(N(p) * 2);       /* (each pixel is put there once, coloured as it goes in) */
    if (!q) return;
    u32 n = 0;
    q[n++] = (unsigned short)(y * p->w + x);
    p->px[q[0]] = c;
    while (n) {
        int i = q[--n], X = i % p->w, Y = i / p->w;
        const int nb[4] = { X ? i - 1 : -1, X < p->w - 1 ? i + 1 : -1, Y ? i - p->w : -1, Y < p->h - 1 ? i + p->w : -1 };
        for (int k = 0; k < 4; k++)
            if (nb[k] >= 0 && p->px[nb[k]] == was) { p->px[nb[k]] = c; q[n++] = (unsigned short)nb[k]; }
    }
    free(q);
}
void pix_flip(struct pix *p, int down)
{
    for (int y = 0; y < (down ? p->h / 2 : p->h); y++)
        for (int x = 0; x < (down ? p->w : p->w / 2); x++) {
            unsigned *a = &p->px[y * p->w + x], *b = down ? &p->px[(p->h - 1 - y) * p->w + x] : &p->px[y * p->w + p->w - 1 - x], t = *a;
            *a = *b;
            *b = t;
        }
}
static unsigned *copy_of(const struct pix *p)
{
    unsigned *t = malloc(N(p) * 4 + 4);
    if (t) memcpy(t, p->px, N(p) * 4);
    return t;
}
int pix_turn(struct pix *p)
{
    int w = p->w, h = p->h;
    unsigned *t;
    if ((p->font && w != h) || !(t = copy_of(p))) return -1;
    p->w = h;
    p->h = w;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) p->px[x * h + h - 1 - y] = t[y * w + x];
    free(t);
    return 0;
}
void pix_shift(struct pix *p, int dx, int dy)
{
    unsigned *t = copy_of(p);
    if (!t || !p->w) { free(t); return; }
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++)
            p->px[((y + dy) % p->h + p->h) % p->h * p->w + ((x + dx) % p->w + p->w) % p->w] = t[y * p->w + x];
    free(t);
}
void pix_invert(struct pix *p)
{
    for (u32 i = 0; i < N(p); i++)
        p->px[i] = p->font ? (p->px[i] ? 0 : PIX_INK) : p->px[i] >> 24 ? p->px[i] ^ 0xFFFFFF : 0;
}
int pix_size(struct pix *p, int w, int h, int scale)
{
    unsigned *t;
    if (p->font) h = p->h;
    if (w < (p->font ? 0 : 1) || h < 1 || w > (p->font ? PIX_GW : PIX_MAX) || h > PIX_MAX || !(t = copy_of(p))) return -1;
    int ow = p->w, oh = p->h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int X = scale && ow ? x * ow / w : x, Y = scale ? y * oh / h : y;
            p->px[y * w + x] = X < ow && Y < oh ? t[Y * ow + X] : 0;
        }
    p->w = w;
    p->h = h;
    free(t);
    return 0;
}
int pix_copy(const struct pix *p, struct pix_clip *c)
{
    unsigned *t = copy_of(p);
    if (!t) return -1;
    free(c->px);
    c->px = t;
    c->w = p->w;
    c->h = p->h;
    return 0;
}
void pix_paste(struct pix *p, const struct pix_clip *c)
{
    if (!c->px) return;
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++) {
            unsigned v = x < c->w && y < c->h ? c->px[y * c->w + x] : 0;
            p->px[y * p->w + x] = p->font ? (v >> 24 >= 128 ? PIX_INK : 0) : v;
        }
}

/* ================================================================ the font's characters, colours */
unsigned pix_glyph_at(const struct pix *p, int c, int x, int y)
{
    const struct pix_glyph *g = &p->gl[c];
    if (x < 0 || y < 0 || x >= g->w || y >= p->h || !g->bits) return 0;
    return g->bits[y * ((g->w + 7) / 8) + x / 8] >> (7 - (x & 7)) & 1;
}
void pix_open(struct pix *p, int g)
{
    if (!p->font || g < 0 || g >= PIX_GLYPHS) return;
    step_free(&p->open);
    p->g = g;
    p->w = p->gl[g].w;
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++) p->px[y * p->w + x] = pix_glyph_at(p, g, x, y) ? PIX_INK : 0;
}
static int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void pix_metrics(struct pix *p, int w, int kern, int adv)
{
    struct pix_glyph *g = &p->gl[p->g];
    if (!p->font) return;
    if (w != p->w) pix_size(p, within(w, 0, PIX_GW), p->h, 0);
    g->kern = (short)within(kern, -64, 64);
    g->adv = (short)within(adv, 0, 255);
    g->have = p->w || g->adv;
    if (!g->have) g->kern = 0;          /* (nothing of it is in a file) */
}
int pix_colours(const struct pix *p, unsigned *out, int max)
{
    enum { M = 256 };                   /* (a picture of more colours: the first 256 of them) */
    static unsigned c[M], n[M];
    int k = 0;
    for (u32 i = 0; i < N(p); i++) {
        unsigned v = p->px[i];
        int j = 0;
        if (!(v >> 24)) continue;
        while (j < k && c[j] != v) j++;
        if (j < k) n[j]++;
        else if (k < M) { c[k] = v; n[k++] = 1; }
    }
    int m = 0;
    for (; m < max && m < k; m++) {
        int b = m;
        for (int j = m + 1; j < k; j++) if (n[j] > n[b]) b = j;
        unsigned tc = c[b], tn = n[b];
        for (int j = b; j > m; j--) c[j] = c[j - 1], n[j] = n[j - 1];   /* (the others stay in the picture's order) */
        c[m] = tc;
        n[m] = tn;
        out[m] = tc;
    }
    return m;
}
int pix_colour(const char *s, unsigned *c)
{
    unsigned v = 0;
    int n = 0;
    while (*s == ' ' || *s == '#') s++;
    for (; *s && *s != ' '; s++, n++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) >= 'a' && (*s | 32) <= 'f' ? (*s | 32) - 'a' + 10 : -1;
        if (d < 0 || n == 8) return 0;
        v = v << 4 | (unsigned)d;
    }
    if (n == 3) v = 0xFF000000u | (v & 0xF00) * 0x1100 | (v & 0xF0) * 0x110 | (v & 15) * 0x11;
    else if (n == 6) v |= 0xFF000000u;
    else if (n == 8) v = v << 24 | v >> 8;
    else return 0;
    *c = v >> 24 ? v : 0;
    return 1;
}
