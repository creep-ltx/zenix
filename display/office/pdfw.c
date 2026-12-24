/* SPDX-License-Identifier: GPL-2.0-only */
/* PDF written (pdfw.h). The objects: 1 the catalogue, 2 the pages' list, 3 the information, then five a font (the
 * font, its descendant, descriptor, file and the way back to Unicode), then each page and its contents. A font's file keeps
 * its glyphs' numbers: the unused ones are only emptied, so nothing in it is renumbered. */
#include "pdfw.h"
#include "../ztools/zdefl.h"
#include <stdarg.h>

typedef unsigned char u8;
typedef unsigned short u16;
struct buf { u8 *p; unsigned n, cap; int err; };
struct font {
    struct ttf t;
    char name[40];
    int obj;
    u16 *uni;                           /* a glyph's character: 0 not used (0xFFFF: a part of another, or no character) */
};
struct pdfw {
    int (*out)(void *, const void *, unsigned);
    void *ctx;
    unsigned pos;
    int err;
    unsigned *off; int nobj, cobj;      /* the objects' places in the file (from 1) */
    int *page; int npage, cpage;
    struct buf c;                       /* the page's contents */
    int w, h, open, nfont;
    int img[PW_IMGS], nimg;             /* the open page's pictures (their objects) */
    unsigned rgb; int haverg;
    char title[200];
    struct font f[PW_FONTS];
};

/* ---- bytes ---- */
static int bput(struct buf *b, const void *d, unsigned n)
{
    if (b->err || !n) return b->err;
    if (b->cap - b->n < n) {
        unsigned c = b->cap + b->cap / 2 + n + 512;
        u8 *p = realloc(b->p, c);
        if (!p) return b->err = -ENOMEM;
        b->p = p;
        b->cap = c;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    return 0;
}
static void bstr(struct buf *b, const char *s) { bput(b, s, (unsigned)strlen(s)); }
static void bnum(struct buf *b, int v)  /* 1/1000s as a number and a space */
{
    char t[20];
    int k = 0, a = v < 0 ? -v : v, w = a / 1000, f = a % 1000;
    k = snprintf(t, sizeof t, "%s%d", v < 0 ? "-" : "", w);
    if (f) {
        t[k++] = '.';
        t[k++] = (char)('0' + f / 100);
        if (f % 100) { t[k++] = (char)('0' + f / 10 % 10); if (f % 10) t[k++] = (char)('0' + f % 10); }
    }
    t[k++] = ' ';
    bput(b, t, (unsigned)k);
}
static void put(struct pdfw *p, const void *d, unsigned n)
{
    if (p->err || !n) return;
    int r = p->out(p->ctx, d, n);
    if (r < 0) p->err = r;
    p->pos += n;
}
static void say(struct pdfw *p, const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    put(p, b, n < (int)sizeof b ? (unsigned)n : (unsigned)sizeof b - 1);
}
static int obj_new(struct pdfw *p)
{
    if (p->nobj + 1 >= p->cobj) {
        int c = p->cobj ? p->cobj * 2 : 64;
        unsigned *v = realloc(p->off, (size_t)c * sizeof *v);
        if (!v) { p->err = p->err ? p->err : -ENOMEM; return 1; }
        p->off = v;
        p->cobj = c;
    }
    p->off[++p->nobj] = 0;
    return p->nobj;
}
static void obj(struct pdfw *p, int n) { if (p->err) return; p->off[n] = p->pos; say(p, "%d 0 obj\n", n); }
static int zout(void *ctx, const void *d, unsigned n) { return bput(ctx, d, n); }
static void stream(struct pdfw *p, int n, const char *dict, const void *d, unsigned len)        /* an object with deflated bytes */
{
    struct buf z = { 0, 0, 0, 0 };
    struct zdefl *q = zdefl_new(2, zout, &z);
    bput(&z, "\x78\x01", 2);
    int r = q ? zdefl_write(q, d, len) : -ENOMEM;
    if (!r) r = zdefl_finish(q);
    zdefl_free(q);
    unsigned a = zdefl_adler(1, d, len);
    u8 e[4] = { (u8)(a >> 24), (u8)(a >> 16), (u8)(a >> 8), (u8)a };
    bput(&z, e, 4);
    if (r || z.err) { p->err = p->err ? p->err : -ENOMEM; free(z.p); return; }
    obj(p, n);
    say(p, "<< %s/Length %u /Filter /FlateDecode >>\nstream\n", dict, z.n);
    put(p, z.p, z.n);
    say(p, "\nendstream\nendobj\n");
    free(z.p);
}

struct pdfw *pw_new(int (*out)(void *, const void *, unsigned), void *ctx, const char *title)
{
    struct pdfw *p = calloc(1, sizeof *p);
    if (!p) return 0;
    p->out = out;
    p->ctx = ctx;
    snprintf(p->title, sizeof p->title, "%s", title ? title : "");
    obj_new(p); obj_new(p); obj_new(p);
    put(p, "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n", 15);
    return p;
}
int pw_font(struct pdfw *p, const u8 *d, unsigned n, const char *name)
{
    if (p->nfont == PW_FONTS) return -ENOMEM;
    struct font *f = &p->f[p->nfont];
    if (ttf_open(&f->t, d, n)) return -EINVAL;
    if (!(f->uni = calloc(f->t.nglyphs ? f->t.nglyphs : 1, 2))) return -ENOMEM;
    int k = 0;
    for (; name[k] && k < 39; k++) f->name[k] = (name[k] >= '0' && name[k] <= '9') || ((name[k] | 32) >= 'a' && (name[k] | 32) <= 'z') ? name[k] : '-';
    f->obj = p->nobj + 1;
    for (int i = 0; i < 5; i++) obj_new(p);
    return p->nfont++;
}
static unsigned u8next(const char *s, int n, int *i)    /* the next character, U+FFFD for a wrong byte */
{
    unsigned c = (u8)s[(*i)++];
    int k = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (!k) return c;
    if (k < 0) return 0xFFFD;
    c &= 0x3Fu >> k;
    while (k--) { if (*i >= n || ((u8)s[*i] & 0xC0) != 0x80) return 0xFFFD; c = c << 6 | ((u8)s[(*i)++] & 63); }
    return c;
}
static int scaled(int v, int size, int upem) { return (int)((long long)v * size / upem); }
int pw_textw(const struct pdfw *p, int font, int size, const char *s, int n)
{
    const struct ttf *t = &p->f[font].t;
    long w = 0;
    for (int i = 0; i < n; ) {
        int a = 0, l;
        ttf_hmetrics(t, ttf_index(t, u8next(s, n, &i)), &a, &l);
        w += a;
    }
    return scaled((int)w, size, t->upem);
}
int pw_ascent(const struct pdfw *p, int font, int size) { return scaled(p->f[font].t.asc, size, p->f[font].t.upem); }

static void page_end(struct pdfw *p)
{
    if (!p->open) return;
    p->open = 0;
    if (p->c.err) p->err = p->err ? p->err : p->c.err;
    int pg = obj_new(p), co = obj_new(p);
    if (p->npage == p->cpage) {
        int c = p->cpage ? p->cpage * 2 : 16;
        int *v = realloc(p->page, (size_t)c * sizeof *v);
        if (!v) { p->err = p->err ? p->err : -ENOMEM; return; }
        p->page = v;
        p->cpage = c;
    }
    p->page[p->npage++] = pg;
    struct buf b = { 0, 0, 0, 0 };
    bstr(&b, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ");
    bnum(&b, p->w);
    bnum(&b, p->h);
    bstr(&b, "] /Resources << /Font << ");
    for (int i = 0; i < p->nfont; i++) { char t[32]; snprintf(t, sizeof t, "/F%d %d 0 R ", i, p->f[i].obj); bstr(&b, t); }
    char t[48];
    bstr(&b, ">> ");
    if (p->nimg) {                      /* (zenith-write's pictures) */
        bstr(&b, "/XObject << ");
        for (int i = 0; i < p->nimg; i++) { snprintf(t, sizeof t, "/I%d %d 0 R ", p->img[i], p->img[i]); bstr(&b, t); }
        bstr(&b, ">> ");
        p->nimg = 0;
    }
    snprintf(t, sizeof t, ">> /Contents %d 0 R >>\nendobj\n", co);
    bstr(&b, t);
    if (b.err) p->err = p->err ? p->err : b.err;
    else { obj(p, pg); put(p, b.p, b.n); }
    free(b.p);
    stream(p, co, "", p->c.p, p->c.n);
    p->c.n = 0;
}
void pw_page(struct pdfw *p, int w, int h) { page_end(p); p->w = w; p->h = h; p->open = 1; p->haverg = 0; bput(&p->c, "", 0); }
static void colour(struct pdfw *p, unsigned rgb)
{
    if (p->haverg && p->rgb == rgb) return;
    p->haverg = 1;
    p->rgb = rgb;
    for (int s = 16; s >= 0; s -= 8) bnum(&p->c, (int)(rgb >> s & 255) * 1000 / 255);
    bstr(&p->c, "rg\n");
}
static void rect(struct pdfw *p, int x, int y, int w, int h) { bnum(&p->c, x); bnum(&p->c, p->h - y - h); bnum(&p->c, w); bnum(&p->c, h); bstr(&p->c, "re "); }
void pw_fill(struct pdfw *p, int x, int y, int w, int h, unsigned rgb) { colour(p, rgb); rect(p, x, y, w, h); bstr(&p->c, "f\n"); }
void pw_image(struct pdfw *p, int x, int y, int w, int h, const unsigned *rgb, int iw, int ih)
{
    char t[140];
    if (p->nimg >= PW_IMGS || iw <= 0 || ih <= 0 || iw > 8192 || ih > 8192 || p->err) return;
    unsigned n = (unsigned)iw * (unsigned)ih;
    u8 *d = malloc(n * 3);
    if (!d) { p->err = -ENOMEM; return; }
    for (unsigned i = 0; i < n; i++) { d[3 * i] = (u8)(rgb[i] >> 16); d[3 * i + 1] = (u8)(rgb[i] >> 8); d[3 * i + 2] = (u8)rgb[i]; }
    int o = obj_new(p);
    snprintf(t, sizeof t, "/Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 ", iw, ih);
    stream(p, o, t, d, n * 3);
    free(d);
    p->img[p->nimg++] = o;
    bstr(&p->c, "q ");
    bnum(&p->c, w); bstr(&p->c, "0 0 "); bnum(&p->c, h); bnum(&p->c, x); bnum(&p->c, p->h - y - h);
    snprintf(t, sizeof t, "cm /I%d Do Q\n", o);
    bstr(&p->c, t);
}
void pw_poly(struct pdfw *p, const int *xy, int n, unsigned rgb)
{
    colour(p, rgb);
    for (int i = 0; i < n; i++) {
        bnum(&p->c, xy[2 * i]);
        bnum(&p->c, p->h - xy[2 * i + 1]);
        bstr(&p->c, i ? "l " : "m ");
    }
    bstr(&p->c, "f\n");
}
void pw_clip(struct pdfw *p, int x, int y, int w, int h) { bstr(&p->c, "q "); rect(p, x, y, w, h); bstr(&p->c, "W n\n"); }
void pw_unclip(struct pdfw *p) { bstr(&p->c, "Q\n"); p->haverg = 0; }
void pw_text(struct pdfw *p, int font, int size, int x, int y, unsigned rgb, const char *s, int n)
{
    static const char hx[] = "0123456789ABCDEF";
    struct font *f = &p->f[font];
    char t[24];
    int slant = size < 0;
    if (n <= 0) return;
    if (slant) size = -size;
    colour(p, rgb);
    snprintf(t, sizeof t, "BT /F%d ", font);
    bstr(&p->c, t);
    bnum(&p->c, size);
    bstr(&p->c, slant ? "Tf 1 0 .2126 1 " : "Tf ");
    bnum(&p->c, x);
    bnum(&p->c, p->h - y);
    bstr(&p->c, slant ? "Tm <" : "Td <");
    for (int i = 0; i < n; ) {
        unsigned c = u8next(s, n, &i), g = ttf_index(&f->t, c);
        if (g >= f->t.nglyphs) g = 0;
        if (!f->uni[g] || f->uni[g] == 0xFFFF) f->uni[g] = (u16)(c && c < 0xFFFF && g ? c : 0xFFFF);
        char h[4] = { hx[g >> 12 & 15], hx[g >> 8 & 15], hx[g >> 4 & 15], hx[g & 15] };
        bput(&p->c, h, 4);
    }
    bstr(&p->c, "> Tj ET\n");
}
int pw_pages(const struct pdfw *p) { return p->npage + p->open; }

/* ---- the fonts ---- */
static unsigned g16(const u8 *q) { return (unsigned)q[0] << 8 | q[1]; }
static unsigned g32(const u8 *q) { return (unsigned)q[0] << 24 | (unsigned)q[1] << 16 | (unsigned)q[2] << 8 | q[3]; }
static void w16(u8 *q, unsigned v) { q[0] = (u8)(v >> 8); q[1] = (u8)v; }
static void w32(u8 *q, unsigned v) { w16(q, v >> 16); w16(q + 2, v); }
static unsigned gplace(const struct ttf *t, unsigned g, unsigned *len)  /* a glyph's bytes in the glyf table (len 0: empty) */
{
    const u8 *l = t->d + t->loca;
    unsigned a = t->loc32 ? g32(l + 4 * g) : 2 * g16(l + 2 * g), b = t->loc32 ? g32(l + 4 * g + 4) : 2 * g16(l + 2 * g + 2);
    *len = b > a && b <= t->glyfn ? b - a : 0;
    return a;
}
static void parts(struct font *f)       /* a used glyph made of others uses them */
{
    const struct ttf *t = &f->t;
    for (int more = 1; more; ) {
        more = 0;
        for (unsigned g = 0; g < t->nglyphs; g++) {
            unsigned len, a, i = 10, fl;
            if (!f->uni[g]) continue;
            a = gplace(t, g, &len);
            const u8 *q = t->d + t->glyf + a;
            if (len < 12 || !(q[0] & 0x80)) continue;
            do {
                if (i + 4 > len) break;
                fl = g16(q + i);
                unsigned k = g16(q + i + 2);
                if (k < t->nglyphs && !f->uni[k]) { f->uni[k] = 0xFFFF; more = 1; }
                i += 4 + (fl & 1 ? 4 : 2) + (fl & 8 ? 2 : fl & 0x40 ? 4 : fl & 0x80 ? 8 : 0);
            } while (fl & 0x20);
        }
    }
}
static u8 *subset(struct font *f, unsigned *n)  /* the font's file with the used glyphs only (malloc's) */
{
    static const char want[9][5] = { "cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep" };
    const struct ttf *t = &f->t;
    const u8 *d = t->d;
    unsigned num = g16(d + 4), src[9], len[9], nt = 0, glen = 0, total;
    memset(len, 0, sizeof len);
    for (unsigned i = 0; i < num && 12 + 16 * i + 16 <= t->n; i++)
        for (int k = 0; k < 9; k++)
            if (!memcmp(d + 12 + 16 * i, want[k], 4)) {
                src[k] = g32(d + 20 + 16 * i);
                len[k] = g32(d + 24 + 16 * i);
                if (src[k] > t->n || len[k] > t->n - src[k]) return 0;
            }
    if (len[3] < 54) return 0;
    for (unsigned g = 0; g < t->nglyphs; g++) if (f->uni[g] || !g) { unsigned l; gplace(t, g, &l); glen += (l + 3) & ~3u; }
    len[2] = glen;
    len[6] = 4u * (t->nglyphs + 1u);
    total = 12;
    for (int k = 0; k < 9; k++) if (len[k] || k == 2) { nt++; total += 16 + ((len[k] + 3) & ~3u); }
    u8 *o = calloc(1, total + 4);
    if (!o) return 0;
    w32(o, 0x00010000);
    w16(o + 4, nt);
    unsigned e = 0;
    while (2u << e <= nt) e++;
    w16(o + 6, 16u << e);
    w16(o + 8, e);
    w16(o + 10, 16 * nt - (16u << e));
    unsigned at = 12 + 16 * nt, i = 0, headat = 0;
    for (int k = 0; k < 9; k++) {
        if (!len[k] && k != 2) continue;
        u8 *q = o + at, *r = o + 12 + 16 * i++;
        if (k == 2 || k == 6) {         /* the glyphs and their places are made anew */
            unsigned w = 0;
            for (unsigned g = 0; g < t->nglyphs; g++) {
                if (k == 6) w32(q + 4 * g, w);
                if (!f->uni[g] && g) continue;
                unsigned l, a = gplace(t, g, &l);
                if (k == 2) memcpy(q + w, d + t->glyf + a, l);
                w += (l + 3) & ~3u;
            }
            if (k == 6) w32(q + 4 * t->nglyphs, w);
        } else memcpy(q, d + src[k], len[k]);
        if (k == 3) { headat = at; w32(q + 8, 0); w16(q + 50, 1); }     /* (long places) */
        unsigned sum = 0, pad = (len[k] + 3) & ~3u;
        for (unsigned j = 0; j < pad; j += 4) sum += g32(q + j);
        memcpy(r, want[k], 4);
        w32(r + 4, sum);
        w32(r + 8, at);
        w32(r + 12, len[k]);
        at += pad;
    }
    unsigned sum = 0;
    for (unsigned j = 0; j < at; j += 4) sum += g32(o + j);
    w32(o + headat + 8, 0xB1B0AFBAu - sum);
    *n = at;
    return o;
}
static void font_out(struct pdfw *p, struct font *f, int fi)
{
    const struct ttf *t = &f->t;
    char tag[8];
    unsigned n = 0, k = 0;
    struct buf b = { 0, 0, 0, 0 };
    for (int i = 0; i < 6; i++) tag[i] = (char)('A' + (fi * 7 + i * 5 + 25) % 26);
    tag[6] = 0;
    parts(f);
    obj(p, f->obj);
    say(p, "<< /Type /Font /Subtype /Type0 /BaseFont /%s+%s /Encoding /Identity-H /DescendantFonts [%d 0 R] /ToUnicode %d 0 R >>\nendobj\n",
        tag, f->name, f->obj + 1, f->obj + 4);
    bstr(&b, "[");
    for (unsigned g = 0; g < t->nglyphs; g++) {
        int a = 0, l;
        char s[32];
        if (!f->uni[g] && g) continue;
        ttf_hmetrics(t, g, &a, &l);
        snprintf(s, sizeof s, "%u [%d]%s", g, (int)((long)a * 1000 / t->upem), ++k % 8 ? " " : "\n");
        bstr(&b, s);
    }
    bstr(&b, "]");
    obj(p, f->obj + 1);
    say(p, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /%s+%s /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> "
           "/FontDescriptor %d 0 R /CIDToGIDMap /Identity /W ", tag, f->name, f->obj + 2);
    if (!b.err) put(p, b.p, b.n);
    say(p, " >>\nendobj\n");
    int x0 = 0, y0 = t->desc, x1 = t->upem, y1 = t->asc;
#define EM(v) ((int)((long)(v) * 1000 / t->upem))
    obj(p, f->obj + 2);
    say(p, "<< /Type /FontDescriptor /FontName /%s+%s /Flags %d /FontBBox [%d %d %d %d] /ItalicAngle 0 /Ascent %d /Descent %d /CapHeight %d "
           "/StemV 80 /FontFile2 %d 0 R >>\nendobj\n", tag, f->name, t->fixed ? 5 : 4, EM(x0), EM(y0), EM(x1), EM(y1), EM(t->asc), EM(t->desc), EM(t->asc), f->obj + 3);
    u8 *o = subset(f, &n);
    if (o) {
        char l1[40];
        snprintf(l1, sizeof l1, "/Length1 %u ", n);
        stream(p, f->obj + 3, l1, o, n);
        free(o);
    } else p->err = p->err ? p->err : -ENOMEM;
    b.n = 0;
    bstr(&b, "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
             "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n");
    for (unsigned g = 0; g < t->nglyphs; ) {
        unsigned c = 0, e = g;
        char s[40];
        for (; e < t->nglyphs && c < 100; e++) c += f->uni[e] && f->uni[e] != 0xFFFF;
        if (c) {
            snprintf(s, sizeof s, "%u beginbfchar\n", c);
            bstr(&b, s);
            for (; g < e; g++) if (f->uni[g] && f->uni[g] != 0xFFFF) { snprintf(s, sizeof s, "<%04X> <%04X>\n", g, f->uni[g]); bstr(&b, s); }
            bstr(&b, "endbfchar\n");
        }
        g = e;
    }
    bstr(&b, "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
    if (b.err) p->err = p->err ? p->err : b.err;
    else stream(p, f->obj + 4, "", b.p, b.n);
    free(b.p);
}
int pw_end(struct pdfw *p)
{
    page_end(p);
    for (int i = 0; i < p->nfont; i++) font_out(p, &p->f[i], i);
    if (!p->err) {
        obj(p, 1);
        say(p, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
        obj(p, 2);
        say(p, "<< /Type /Pages /Count %d /Kids [", p->npage);
        for (int i = 0; i < p->npage; i++) say(p, "%d 0 R%s", p->page[i], i % 10 == 9 ? "\n" : " ");
        say(p, "] >>\nendobj\n");
        obj(p, 3);
        say(p, "<< /Producer (Zenith Office) /Title <FEFF");
        for (int i = 0, n = (int)strlen(p->title); i < n; ) { unsigned c = u8next(p->title, n, &i); if (c < 0x10000) say(p, "%04X", c); }
        say(p, "> >>\nendobj\n");
        unsigned at = p->pos;
        say(p, "xref\n0 %d\n0000000000 65535 f \n", p->nobj + 1);
        for (int i = 1; i <= p->nobj; i++) say(p, "%010u 00000 n \n", p->off[i]);
        say(p, "trailer\n<< /Size %d /Root 1 0 R /Info 3 0 R >>\nstartxref\n%u\n%%%%EOF\n", p->nobj + 1, at);
    }
    int r = p->err;
    for (int i = 0; i < p->nfont; i++) free(p->f[i].uni);
    free(p->off);
    free(p->page);
    free(p->c.p);
    free(p);
    return r;
}
