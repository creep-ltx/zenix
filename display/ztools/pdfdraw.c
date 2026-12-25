/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf: a page's content interpreted (DESIGN D71 12.5; ISO 32000-1 sections 8 and 9): the graphics state, paths
 * (curves flattened), fills and strokes, rectangle clips, colours (grey, RGB, CMYK, ICC by its components, indexed,
 * separations as grey), text (simple and Type0 fonts, embedded TrueType through display/ttf, the others in a fallback
 * TrueType font placed by the PDF's own widths), images (8-bit and 1-bit, indexed, DCT through the caller's decoder),
 * Form XObjects; into the display list pdfrast.c draws. The page's text and boxes are collected for find. */
#include "pdfint.h"

const char *pdf_font_sans, *pdf_font_mono, *pdf_font_serif;
unsigned *(*pdf_jpeg)(const u8 *d, u32 n, int w, int h);

/* ---- the display list ---- */
int pdl_add(struct pdl *d, const struct pitem *it)
{
    if (d->nit == d->cap) {
        u32 nc = d->cap ? d->cap * 2 : 256;
        if (nc > 400000) return -ENOMEM;
        struct pitem *q = realloc(d->it, nc * sizeof *q);
        if (!q) return -ENOMEM;
        d->it = q;
        d->cap = nc;
    }
    d->it[d->nit++] = *it;
    return 0;
}
int pdl_pt(struct pdl *d, s32 x, s32 y)
{
    if (d->npt + 2 > d->ptcap) {
        u32 nc = d->ptcap ? d->ptcap * 2 : 1024;
        if (nc > 4000000) return -ENOMEM;
        s32 *q = realloc(d->pt, nc * sizeof *q);
        if (!q) return -ENOMEM;
        d->pt = q;
        d->ptcap = nc;
    }
    d->pt[d->npt++] = x;
    d->pt[d->npt++] = y;
    return 0;
}
void pdl_note(struct pdl *d, const char *w)
{
    if (strstr(d->notes, w)) return;
    u32 l = strlen(d->notes);
    snprintf(d->notes + l, sizeof d->notes - l, "%s%s", l ? ", " : "", w);
}
const char *pdl_notes(struct pdl *d) { return d->notes; }
void pfont_free(struct pfont *f) { free(f->data); free(f->cidgid); free(f->w); free(f->wr); free(f->tu); free(f); }
void pdl_free(struct pdl *d)
{
    if (!d) return;
    for (u32 i = 0; i < d->nit; i++) if (d->it[i].kind == IT_IMAGE) free(d->it[i].im.px);
    for (struct pfont *f = d->fonts, *n; f; f = n) { n = f->next; pfont_free(f); }
    extern void prast_free(struct pdl *d);
    prast_free(d);
    free(d->it);
    free(d->pt);
    free(d);
}
void ptext_free(struct ptext *t) { free(t->ch); free(t->x); free(t->y); free(t->w); free(t->h); memset(t, 0, sizeof *t); }
static void text_add(struct ptext *t, unsigned ch, s32 x, s32 y, s32 w, s32 h)
{
    if (!t || ch > 0xFFFF) return;
    if (t->n == t->cap) {
        u32 nc = t->cap ? t->cap * 2 : 512;
        if (nc > 200000) return;
        u16 *c = realloc(t->ch, nc * 2);
        if (c) t->ch = c;
        s32 *a = c ? realloc(t->x, nc * 4) : 0;
        if (a) t->x = a;
        s32 *b = a ? realloc(t->y, nc * 4) : 0;
        if (b) t->y = b;
        s32 *e = b ? realloc(t->w, nc * 4) : 0;
        if (e) t->w = e;
        s32 *f = e ? realloc(t->h, nc * 4) : 0;
        if (f) t->h = f;
        if (!f) return;
        t->cap = nc;
    }
    t->ch[t->n] = (u16)ch; t->x[t->n] = x; t->y[t->n] = y; t->w[t->n] = w; t->h[t->n] = h;
    t->n++;
}

/* ---- the fallback fonts: read once, kept ---- */
static struct ttf fb[3];
static u8 *fbd[3];
static int fbtried[3];
const struct ttf *pdf_fallback(int k)
{
    if (k < 0 || k > 2) k = 0;
    if (!fbtried[k]) {
        fbtried[k] = 1;
        const char *path = k == 1 ? pdf_font_mono : k == 2 ? pdf_font_serif : pdf_font_sans;
        if (!path && k) return pdf_fallback(0);
        int fd = path ? sys_open(path, O_RDONLY) : -1;
        struct ustat st;
        if (fd >= 0 && sys_fstat(fd, &st) == 0 && st.size < TTF_MAXFILE && (fbd[k] = malloc(st.size + 1))) {
            if (sys_read(fd, fbd[k], st.size) != (int)st.size || ttf_open(&fb[k], fbd[k], st.size)) { free(fbd[k]); fbd[k] = 0; }
        }
        if (fd >= 0) sys_close(fd);
    }
    return fbd[k] ? &fb[k] : k ? pdf_fallback(0) : 0;
}

/* ---- glyph names and encodings (for the text and the fallback fonts) ---- */
static const u16 winansi[32] = { 0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039,
                                 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC,
                                 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
static const struct { const char *n; u16 u; } names[] = {
    { "space", 32 }, { "exclam", 33 }, { "quotedbl", 34 }, { "numbersign", 35 }, { "dollar", 36 }, { "percent", 37 },
    { "ampersand", 38 }, { "quotesingle", 39 }, { "quoteright", 0x2019 }, { "parenleft", 40 }, { "parenright", 41 },
    { "asterisk", 42 }, { "plus", 43 }, { "comma", 44 }, { "hyphen", 45 }, { "period", 46 }, { "slash", 47 },
    { "zero", 48 }, { "one", 49 }, { "two", 50 }, { "three", 51 }, { "four", 52 }, { "five", 53 }, { "six", 54 },
    { "seven", 55 }, { "eight", 56 }, { "nine", 57 }, { "colon", 58 }, { "semicolon", 59 }, { "less", 60 },
    { "equal", 61 }, { "greater", 62 }, { "question", 63 }, { "at", 64 }, { "bracketleft", 91 }, { "backslash", 92 },
    { "bracketright", 93 }, { "asciicircum", 94 }, { "underscore", 95 }, { "grave", 96 }, { "quoteleft", 0x2018 },
    { "braceleft", 123 }, { "bar", 124 }, { "braceright", 125 }, { "asciitilde", 126 }, { "bullet", 0x2022 },
    { "endash", 0x2013 }, { "emdash", 0x2014 }, { "quotedblleft", 0x201C }, { "quotedblright", 0x201D },
    { "ellipsis", 0x2026 }, { "fi", 0xFB01 }, { "fl", 0xFB02 }, { "copyright", 0xA9 }, { "registered", 0xAE },
    { "degree", 0xB0 }, { "section", 0xA7 }, { "paragraph", 0xB6 }, { "adieresis", 0xE4 }, { "odieresis", 0xF6 },
    { "aring", 0xE5 }, { "Adieresis", 0xC4 }, { "Odieresis", 0xD6 }, { "Aring", 0xC5 }, { "udieresis", 0xFC },
    { "Udieresis", 0xDC }, { "eacute", 0xE9 }, { "egrave", 0xE8 }, { "agrave", 0xE0 }, { "ccedilla", 0xE7 },
    { "germandbls", 0xDF }, { "minus", 0x2212 }, { "multiply", 0xD7 }, { "divide", 0xF7 }, { "nbspace", 0xA0 },
    { "trademark", 0x2122 }, { "euro", 0x20AC }, { "sterling", 0xA3 }, { "yen", 0xA5 }, { "cent", 0xA2 },
};
static unsigned name_uni(const char *n)
{
    if (n[0] && !n[1]) return (u8)n[0];
    if (!strncmp(n, "uni", 3) && strlen(n) >= 7) { unsigned v = 0; for (int i = 3; i < 7; i++) { int c = n[i]; v = v * 16 + (unsigned)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); } return v; }
    if (n[0] == 'u' && strlen(n) >= 5 && strlen(n) <= 7) { unsigned v = 0; for (int i = 1; n[i]; i++) { int c = n[i]; v = v * 16 + (unsigned)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); } return v; }
    for (u32 i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(names[i].n, n)) return names[i].u;
    return 0;
}
static int cmpu32(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
/* a ToUnicode CMap's bfchar and bfrange (the first code point of each) */
static void tounicode(struct pdf *p, struct pfont *f, struct pobj *s)
{
    u32 n;
    u8 *b = pdf_stream(p, s, &n);
    if (!b) return;
    struct plex l = { p, b, n, 0, 0 };
    struct pobj o, a[3];
    u32 cap = 0;
    int mode = 0;
    while (plex_obj(&l, &o, 0)) {
        if (o.t == PO_OP) {
            if (o.s.len == 11 && !memcmp(o.s.s, "beginbfchar", 11)) mode = 2;
            else if (o.s.len == 12 && !memcmp(o.s.s, "beginbfrange", 12)) mode = 3;
            else if (o.s.len >= 5 && !memcmp(o.s.s, "endbf", 5)) mode = 0;
            continue;
        }
        if (!mode) continue;
        a[0] = o;
        int ok = 1;
        for (int k = 1; k < mode && ok; k++) ok = plex_obj(&l, &a[k], 1);
        if (!ok) break;
        if (a[0].t != PO_STR || a[0].s.len > 2) continue;
        u32 c0 = 0, c1;
        for (u32 j = 0; j < a[0].s.len; j++) c0 = c0 << 8 | (u8)a[0].s.s[j];
        c1 = c0;
        struct pobj *dst = &a[1];
        if (mode == 3) {
            if (a[1].t != PO_STR) continue;
            c1 = 0;
            for (u32 j = 0; j < a[1].s.len && j < 2; j++) c1 = c1 << 8 | (u8)a[1].s.s[j];
            dst = &a[2];
            if (c1 < c0 || c1 - c0 > 0xFFFF) continue;
        }
        for (u32 c = c0; c <= c1 && f->ntu < 70000; c++) {
            u32 u = 0;
            if (dst->t == PO_STR && dst->s.len >= 2) u = (u32)((u8)dst->s.s[0] << 8 | (u8)dst->s.s[1]) + (c - c0);
            else if (dst->t == PO_ARR && c - c0 < dst->n && dst->a[c - c0].t == PO_STR && dst->a[c - c0].s.len >= 2)
                u = (u32)((u8)dst->a[c - c0].s.s[0] << 8 | (u8)dst->a[c - c0].s.s[1]);
            if (!u) continue;
            if (f->ntu == cap) {
                u32 nc = cap ? cap * 2 : 128;
                u32 *q = realloc(f->tu, nc * 8);
                if (!q) goto done;
                f->tu = q;
                cap = nc;
            }
            f->tu[2 * f->ntu] = c;
            f->tu[2 * f->ntu + 1] = u;
            f->ntu++;
        }
    }
done:
    free(b);
    /* sorted by code, for the search (a CMap is mostly in order: insertion sort of pairs) */
    for (u32 i = 1; i < f->ntu; i++)
        for (u32 j = i; j > 0 && f->tu[2 * (j - 1)] > f->tu[2 * j]; j--) {
            u32 t0 = f->tu[2 * j], t1 = f->tu[2 * j + 1];
            f->tu[2 * j] = f->tu[2 * (j - 1)]; f->tu[2 * j + 1] = f->tu[2 * (j - 1) + 1];
            f->tu[2 * (j - 1)] = t0; f->tu[2 * (j - 1) + 1] = t1;
        }
    (void)cmpu32;
}
static unsigned code_uni(const struct pfont *f, u32 code)
{
    u32 lo = 0, hi = f->ntu;
    while (lo < hi) {
        u32 m = (lo + hi) / 2, c = f->tu[2 * m];
        if (c == code) return f->tu[2 * m + 1];
        if (c < code) lo = m + 1; else hi = m;
    }
    return f->cid ? 0 : code < 256 ? f->uni[code] : 0;
}
/* an embedded TrueType whose cmap the reader refuses (subsets often have none, or only the symbol one): its glyphs
 * by number, a (3,0) format-4 cmap set up here after the same checks */
static int ttf_nocmap(struct ttf *t, const u8 *d, u32 n)
{
    const char *why = ttf_open(t, d, n);
    if (!why) return 1;
    if (!t->glyf || !t->hmtx || !t->loca || !t->nglyphs) return 0;
    t->cmapfmt = 0xFFFF;                /* (ttf_index finds nothing) */
    u32 num = (u32)(d[4] << 8 | d[5]);
    for (u32 i = 0; i < num && 12 + 16 * i + 16 <= n; i++) {
        const u8 *e = d + 12 + 16 * i;
        if (memcmp(e, "cmap", 4)) continue;
        u32 o = (u32)e[8] << 24 | (u32)e[9] << 16 | (u32)e[10] << 8 | e[11];
        u32 l = (u32)e[12] << 24 | (u32)e[13] << 16 | (u32)e[14] << 8 | e[15];
        if (o > n || l > n - o || l < 4) break;
        u32 ns = (u32)(d[o + 2] << 8 | d[o + 3]);
        for (u32 k = 0; k < ns && 4 + 8 * k + 8 <= l; k++) {
            const u8 *s = d + o + 4 + 8 * k;
            u32 so = (u32)s[4] << 24 | (u32)s[5] << 16 | (u32)s[6] << 8 | s[7];
            if (s[0] != 0 || s[1] != 3 || s[2] != 0 || s[3] != 0) {
                if (!(s[0] == 0 && s[1] == 3 && s[3] == 0)) continue;
            }
            if (so > l - 14) continue;
            const u8 *st = d + o + so;
            u32 fmt = (u32)(st[0] << 8 | st[1]), sl = (u32)(st[2] << 8 | st[3]);
            if (fmt != 4 || sl > l - so || sl < 16) continue;
            u32 seg = (u32)(st[6] << 8 | st[7]) / 2;
            if (16 + 8 * seg > sl) continue;
            t->cmap = o + so;
            t->cmapn = sl;
            t->cmapfmt = 4;
            return 1;
        }
    }
    return 1;
}
static struct pfont *font_load(struct pdf *p, struct pdl *dl, struct pobj *fd)
{
    for (struct pfont *f = dl->fonts; f; f = f->next) if (f->dict == fd) return f;
    struct pfont *f = calloc(1, sizeof *f);
    if (!f) return 0;
    f->dict = fd;
    f->next = dl->fonts;
    dl->fonts = f;
    struct pobj *st = pdf_dget(p, fd, "Subtype"), *desc = fd;
    if (pdf_isname(st, "Type3")) { f->type3 = 1; pdl_note(dl, "Type3 fonts left out"); return f; }
    f->dw = 1000;
    if (pdf_isname(st, "Type0")) {
        struct pobj *ds = pdf_dget(p, fd, "DescendantFonts");
        desc = ds && ds->t == PO_ARR && ds->n ? pdf_res(p, &ds->a[0]) : 0;
        f->cid = 1;
        struct pobj *enc = pdf_dget(p, fd, "Encoding");
        if (!pdf_isname(enc, "Identity-H") && !pdf_isname(enc, "Identity-V")) pdl_note(dl, "a CMap other than Identity read as Identity");
        f->dw = pdf_int(pdf_dget(p, desc, "DW"), 1000);
        struct pobj *w = pdf_dget(p, desc, "W");
        u32 cap = 0;
        for (u32 i = 0; w && w->t == PO_ARR && i + 1 < w->n;) {
            struct pobj *a = pdf_res(p, &w->a[i]), *b = pdf_res(p, &w->a[i + 1]);
            int c0 = pdf_int(a, -1);
            if (c0 < 0) break;
            u32 add = b && b->t == PO_ARR ? b->n : 1;
            if (f->nwr + add > cap) {
                u32 nc = cap ? cap * 2 : 64;
                while (nc < f->nwr + add) nc *= 2;
                if (nc > 100000) break;
                u32 *q = realloc(f->wr, nc * 12);
                if (!q) break;
                f->wr = q;
                cap = nc;
            }
            if (b && b->t == PO_ARR) {
                for (u32 k = 0; k < b->n; k++) {
                    u32 *r = f->wr + 3 * f->nwr++;
                    r[0] = r[1] = (u32)c0 + k;
                    r[2] = (u32)pdf_int(pdf_res(p, &b->a[k]), f->dw);
                }
                i += 2;
            } else if (i + 2 < w->n) {
                u32 *r = f->wr + 3 * f->nwr++;
                r[0] = (u32)c0;
                r[1] = (u32)pdf_int(b, c0);
                r[2] = (u32)pdf_int(pdf_res(p, &w->a[i + 2]), f->dw);
                i += 3;
            } else break;
        }
        struct pobj *cg = pdf_dget(p, desc, "CIDToGIDMap");
        if (cg && cg->t == PO_STREAM) {
            u32 n;
            u8 *m = pdf_stream(p, cg, &n);
            if (m && (f->cidgid = malloc(n / 2 * 2 + 2))) {
                f->ncidgid = n / 2;
                for (u32 i = 0; i < n / 2; i++) f->cidgid[i] = (u16)(m[2 * i] << 8 | m[2 * i + 1]);
            }
            free(m);
        }
    } else {
        f->first = pdf_int(pdf_dget(p, fd, "FirstChar"), 0);
        struct pobj *w = pdf_dget(p, fd, "Widths");
        if (w && w->t == PO_ARR && f->first >= 0 && f->first < 256 && (f->w = malloc(w->n * 2 + 2))) {
            f->nw = w->n > 256 ? 256 : w->n;
            for (int i = 0; i < f->nw; i++) f->w[i] = (u16)pdf_int(pdf_res(p, &w->a[i]), 0);
        }
        /* the encoding: the base, then Differences */
        struct pobj *enc = pdf_dget(p, fd, "Encoding"), *base = enc && enc->t == PO_DICT ? pdf_dget(p, enc, "BaseEncoding") : enc;
        for (int c = 0; c < 256; c++) f->uni[c] = (u16)(c >= 32 && c < 127 ? c : c >= 160 ? c : 0);
        if (!pdf_isname(base, "MacRomanEncoding"))
            for (int c = 128; c < 160; c++) f->uni[c] = winansi[c - 128];
        if (pdf_isname(base, "StandardEncoding") || !base) { f->uni[0x27] = 0x2019; f->uni[0x60] = 0x2018; f->uni[0x27] = '\''; }
        struct pobj *dif = enc && enc->t == PO_DICT ? pdf_dget(p, enc, "Differences") : 0;
        int code = 0;
        for (u32 i = 0; dif && dif->t == PO_ARR && i < dif->n; i++) {
            struct pobj *e = pdf_res(p, &dif->a[i]);
            if (e && e->t == PO_NUM) code = pdf_int(e, 0);
            else if (e && e->t == PO_NAME && code >= 0 && code < 256) f->uni[code++] = (u16)name_uni(e->s.s);
        }
    }
    struct pobj *fdesc = pdf_dget(p, desc, "FontDescriptor");
    int flags = pdf_int(pdf_dget(p, fdesc, "Flags"), 0);
    f->symbolic = (flags & 4) != 0 && !(flags & 32);
    f->fallback_mono = (flags & 1) != 0;
    if (!f->nw && !f->cid) f->dw = pdf_int(pdf_dget(p, fdesc, "MissingWidth"), f->fallback_mono ? 600 : 500);
    struct pobj *tu = pdf_dget(p, fd, "ToUnicode");
    if (tu && tu->t == PO_STREAM) tounicode(p, f, tu);
    struct pobj *ff = pdf_dget(p, fdesc, "FontFile2");
    if (ff && ff->t == PO_STREAM) {
        u32 n;
        u8 *d = pdf_stream(p, ff, &n);
        if (d && ttf_nocmap(&f->t, d, n)) { f->data = d; f->have = 1; f->embedded = 1; }
        else free(d);
    } else if (pdf_dget(p, fdesc, "FontFile") || pdf_dget(p, fdesc, "FontFile3"))
        pdl_note(dl, "Type1 and CFF fonts drawn in a standin");
    if (!f->have) {
        struct pobj *bn = pdf_dget(p, desc, "BaseFont");
        const char *b = bn && bn->t == PO_NAME ? bn->s.s : "";
        int mono = f->fallback_mono || strstr(b, "Courier") || strstr(b, "Mono");
        int serif = strstr(b, "Times") || strstr(b, "Serif") || (flags & 2);
        const struct ttf *t = pdf_fallback(mono ? 1 : serif ? 2 : 0);
        if (t) { f->t = *t; f->have = 1; }
    }
    return f;
}
static unsigned glyph_of(const struct pfont *f, u32 code, unsigned uni)
{
    if (!f->have) return 0;
    if (f->cid) {
        if (!f->embedded) return uni ? ttf_index(&f->t, uni) : 0;
        if (f->cidgid) return code < f->ncidgid ? f->cidgid[code] : 0;
        return code < f->t.nglyphs ? code : 0;
    }
    unsigned g = 0;
    if (f->embedded) {
        /* (a subset's cmap is often the symbol one, 0xF000 + the code, whatever the flags say) */
        if (!f->symbolic && uni) g = ttf_index(&f->t, uni);
        if (!g) g = ttf_index(&f->t, 0xF000 + code);
        if (!g) g = ttf_index(&f->t, code);
        if (!g && uni) g = ttf_index(&f->t, uni);
        if (!g && f->t.cmapfmt == 0xFFFF) g = code < f->t.nglyphs ? code : 0;   /* (no cmap: codes are glyphs) */
        return g;
    }
    return uni ? ttf_index(&f->t, uni) : 0;
}
static int width_of(const struct pfont *f, u32 code)
{
    if (f->cid) {
        for (u32 i = 0; i < f->nwr; i++) if (code >= f->wr[3 * i] && code <= f->wr[3 * i + 1]) return (int)f->wr[3 * i + 2];
        return f->dw;
    }
    if (f->w && (int)code >= f->first && (int)code < f->first + f->nw) return f->w[code - (u32)f->first];
    if (f->have && !f->embedded) {      /* (a standard font with no widths: the stand-in's own) */
        int adv, lsb;
        unsigned g = ttf_index(&f->t, f->uni[code & 255]);
        if (g && !ttf_hmetrics(&f->t, g, &adv, &lsb)) return adv * 1000 / f->t.upem;
    }
    return f->dw;
}

/* ---- the interpreter ---- */
struct gs {
    s32 m[6];                           /* the CTM: user space to device pixels, 16.16 */
    unsigned fill, stroke;              /* 0xAARRGGBB */
    s32 lw;                             /* line width, user units 16.16 */
    struct pfont *font;
    s32 fs, tc, tw, th, tl, rise;       /* font size, spacings, horizontal scale (16.16, 1.0 = 0x10000), leading, rise */
    int mode;                           /* text render mode */
    int fcs, scs;                       /* the colour spaces' components (fill, stroke; 0: a pattern) */
    struct pobj *fidx, *sidx;           /* an Indexed space's (base components in high bits) */
    s32 cx0, cy0, cx1, cy1;             /* the clip, device pixels */
    u8 fa, sa;                          /* opacities 0-255 */
};
#define MAXQ 32
struct interp {
    struct pdf *p;
    struct pdl *dl;
    struct ptext *tx;
    struct gs g[MAXQ];
    int gi;
    s32 tm[6], tlm[6];
    s32 cpx, cpy, spx, spy;             /* the path's current point and its start (device 1/16 px) */
    u32 pstart;                         /* the path's first point in the list */
    int pathn, clipnext, clipeo;
    int depth;
    u32 ops;
};
static void mat_mul(s32 *r, const s32 *a, const s32 *b)  /* r = a x b (a applied first) */
{
    s32 t[6];
    t[0] = fxmul(a[0], b[0]) + fxmul(a[1], b[2]);
    t[1] = fxmul(a[0], b[1]) + fxmul(a[1], b[3]);
    t[2] = fxmul(a[2], b[0]) + fxmul(a[3], b[2]);
    t[3] = fxmul(a[2], b[1]) + fxmul(a[3], b[3]);
    t[4] = fxmul(a[4], b[0]) + fxmul(a[5], b[2]) + b[4];
    t[5] = fxmul(a[4], b[1]) + fxmul(a[5], b[3]) + b[5];
    memcpy(r, t, sizeof t);
}
static void xform(const s32 *m, s32 x, s32 y, s32 *ox, s32 *oy)   /* user 16.16 -> device 1/16 px */
{
    s64 X = ((s64)x * m[0] + (s64)y * m[2]) / 65536 + m[4], Y = ((s64)x * m[1] + (s64)y * m[3]) / 65536 + m[5];
    X = X > 0x7FFFFFFFLL ? 0x7FFFFFFFLL : X < -0x7FFFFFFFLL ? -0x7FFFFFFFLL : X;
    Y = Y > 0x7FFFFFFFLL ? 0x7FFFFFFFLL : Y < -0x7FFFFFFFLL ? -0x7FFFFFFFLL : Y;
    *ox = (s32)(X >> 12);
    *oy = (s32)(Y >> 12);
}
static u32 isqrt64(u64 v) { u64 r = 0, b = 1ULL << 62; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (u32)r; }
static s32 mscale(const s32 *m)          /* the CTM's size: the root of its determinant, 16.16 */
{
    s64 det = (s64)m[0] * m[3] - (s64)m[1] * m[2];
    if (det < 0) det = -det;
    return (s32)isqrt64((u64)det);
}
static unsigned rgb(s32 r, s32 g, s32 b)        /* 16.16 0..1 each -> 0xFFRRGGBB */
{
    int R = r <= 0 ? 0 : r >= 0x10000 ? 255 : r >> 8, G = g <= 0 ? 0 : g >= 0x10000 ? 255 : g >> 8, B = b <= 0 ? 0 : b >= 0x10000 ? 255 : b >> 8;
    return 0xFF000000u | (unsigned)R << 16 | (unsigned)G << 8 | (unsigned)B;
}
static unsigned cmyk(s32 c, s32 m, s32 y, s32 k)
{
    return rgb(fxmul(0x10000 - c, 0x10000 - k), fxmul(0x10000 - m, 0x10000 - k), fxmul(0x10000 - y, 0x10000 - k));
}
static unsigned colour_of(const s32 *v, int n)
{
    if (n == 1) return rgb(v[0], v[0], v[0]);
    if (n == 3) return rgb(v[0], v[1], v[2]);
    if (n == 4) return cmyk(v[0], v[1], v[2], v[3]);
    return 0xFF808080u;
}
/* a colour space's components (1, 3, 4; 0 a pattern; -1 indexed with *idx set) */
static int cs_comps(struct interp *I, struct pobj *res, struct pobj *cs, struct pobj **idx)
{
    struct pdf *p = I->p;
    *idx = 0;
    cs = pdf_res(p, cs);
    if (cs && cs->t == PO_NAME) {
        const char *n = cs->s.s;
        if (!strcmp(n, "DeviceGray") || !strcmp(n, "G") || !strcmp(n, "CalGray")) return 1;
        if (!strcmp(n, "DeviceRGB") || !strcmp(n, "RGB") || !strcmp(n, "CalRGB")) return 3;
        if (!strcmp(n, "DeviceCMYK") || !strcmp(n, "CMYK")) return 4;
        if (!strcmp(n, "Pattern")) return 0;
        struct pobj *d = pdf_dget(p, pdf_dget(p, res, "ColorSpace"), n);
        if (d && d != cs && I->depth < 8) { I->depth++; int r = cs_comps(I, res, d, idx); I->depth--; return r; }
        return 1;
    }
    if (cs && cs->t == PO_ARR && cs->n) {
        struct pobj *k = pdf_res(p, &cs->a[0]);
        if (pdf_isname(k, "ICCBased") && cs->n > 1) { int n = pdf_int(pdf_dget(p, &cs->a[1], "N"), 3); return n == 1 || n == 4 ? n : 3; }
        if ((pdf_isname(k, "Indexed") || pdf_isname(k, "I")) && cs->n >= 4) { *idx = cs; return -1; }
        if (pdf_isname(k, "Separation") || pdf_isname(k, "DeviceN")) return 5;    /* (a tint: drawn as grey) */
        if (pdf_isname(k, "Pattern")) return 0;
        if (pdf_isname(k, "CalRGB") || pdf_isname(k, "Lab")) return 3;
        if (pdf_isname(k, "CalGray")) return 1;
    }
    return 1;
}
static unsigned with_alpha(unsigned c, int a) { return (c & 0xFFFFFF) | (unsigned)a << 24; }

static void moveto(struct interp *I, s32 x, s32 y)
{
    if (I->pathn) pdl_pt(I->dl, PMARK, PMARK);
    pdl_pt(I->dl, x, y);
    I->cpx = I->spx = x; I->cpy = I->spy = y;
    I->pathn++;
}
static void lineto(struct interp *I, s32 x, s32 y)
{
    if (!I->pathn) moveto(I, I->cpx, I->cpy);
    pdl_pt(I->dl, x, y);
    I->cpx = x; I->cpy = y;
    I->pathn++;
}
static void curveto(struct interp *I, s32 x1, s32 y1, s32 x2, s32 y2, s32 x3, s32 y3)
{
    s32 x0 = I->cpx, y0 = I->cpy;
    s32 len = (x1 > x0 ? x1 - x0 : x0 - x1) + (y1 > y0 ? y1 - y0 : y0 - y1) + (x2 > x1 ? x2 - x1 : x1 - x2) +
              (y2 > y1 ? y2 - y1 : y1 - y2) + (x3 > x2 ? x3 - x2 : x2 - x3) + (y3 > y2 ? y3 - y2 : y2 - y3);
    int n = len / (16 * 3);             /* a segment of about 3 pixels */
    if (n < 2) n = 2;
    if (n > 64) n = 64;
    for (int i = 1; i <= n; i++) {
        s64 t = ((s64)i << 16) / n, u = 65536 - t;
        s64 a = u * u / 65536 * u / 65536, b = 3 * u * u / 65536 * t / 65536, c = 3 * u * t / 65536 * t / 65536, d = t * t / 65536 * t / 65536;
        lineto(I, (s32)((a * x0 + b * x1 + c * x2 + d * x3) >> 16), (s32)((a * y0 + b * y1 + c * y2 + d * y3) >> 16));
    }
}
static void bbox_of(struct pdl *d, u32 from, s32 *x0, s32 *y0, s32 *x1, s32 *y1)
{
    *x0 = *y0 = 0x7FFFFFFF; *x1 = *y1 = -0x7FFFFFFF;
    for (u32 i = from; i + 1 < d->npt; i += 2) {
        if (d->pt[i] == PMARK) continue;
        if (d->pt[i] < *x0) *x0 = d->pt[i];
        if (d->pt[i] > *x1) *x1 = d->pt[i];
        if (d->pt[i + 1] < *y0) *y0 = d->pt[i + 1];
        if (d->pt[i + 1] > *y1) *y1 = d->pt[i + 1];
    }
}
static void emit_fill(struct interp *I, u32 from, unsigned colour, int eo)
{
    struct pdl *d = I->dl;
    struct gs *g = &I->g[I->gi];
    if (d->npt <= from + 4) return;
    s32 x0, y0, x1, y1;
    bbox_of(d, from, &x0, &y0, &x1, &y1);
    struct pitem it;
    memset(&it, 0, sizeof it);
    it.kind = IT_FILL;
    it.rule = (u8)eo;
    it.colour = colour;
    it.y0 = (y0 >> 4) > g->cy0 ? y0 >> 4 : g->cy0;
    it.y1 = ((y1 + 15) >> 4) < g->cy1 ? (y1 + 15) >> 4 : g->cy1;
    it.cx0 = g->cx0; it.cy0 = g->cy0; it.cx1 = g->cx1; it.cy1 = g->cy1;
    if (it.y0 >= it.y1 || (x1 >> 4) < g->cx0 || (x0 >> 4) >= g->cx1) return;
    it.f.first = from;
    it.f.n = (d->npt - from) / 2;
    pdl_add(d, &it);
}
/* the path's segments as quads of the line's width, squares at the joins (dashes and caps: plain) */
static void stroke(struct interp *I)
{
    struct pdl *d = I->dl;
    struct gs *g = &I->g[I->gi];
    s32 hw = fxmul(g->lw, mscale(g->m)) >> 13;  /* half the width, 1/16 px */
    if (hw < 8) hw = 8;                         /* (a hairline: a pixel) */
    u32 end = d->npt, from = end;
    s32 px = PMARK, py = 0;
    for (u32 i = I->pstart; i + 1 < end; i += 2) {
        s32 x = d->pt[i], y = d->pt[i + 1];
        if (x == PMARK) { px = PMARK; continue; }
        if (px != PMARK && (x != px || y != py)) {
            s64 dx = x - px, dy = y - py;
            u32 len = isqrt64((u64)(dx * dx + dy * dy));
            if (len) {
                s32 nx = (s32)(-dy * hw / len), ny = (s32)(dx * hw / len);
                pdl_pt(d, PMARK, PMARK);
                pdl_pt(d, px + nx, py + ny); pdl_pt(d, x + nx, y + ny); pdl_pt(d, x - nx, y - ny); pdl_pt(d, px - nx, py - ny);
                pdl_pt(d, PMARK, PMARK);        /* a square at the end (the join to the next one) */
                pdl_pt(d, x - hw, y + hw); pdl_pt(d, x + hw, y + hw); pdl_pt(d, x + hw, y - hw); pdl_pt(d, x - hw, y - hw);
            }
        }
        px = x; py = y;
    }
    /* (every quad and square turns the same way, a rotation keeps it: "nonzero" makes their union) */
    if (d->npt > from) emit_fill(I, from, with_alpha(g->stroke, g->sa), 0);
}
static void paint(struct interp *I, int fill, int strk, int eo)
{
    struct gs *g = &I->g[I->gi];
    u32 from = I->pstart, end = I->dl->npt;
    if (fill && g->fcs) emit_fill(I, from, with_alpha(g->fill, g->fa), eo);
    else if (fill && !g->fcs) { pdl_note(I->dl, "patterns drawn grey"); emit_fill(I, from, with_alpha(0xFF999999u, g->fa), eo); }
    if (strk) {
        if (fill) {                      /* (the fill keeps its points; the stroke's quads follow them) */
            I->pstart = from;
            stroke(I);
        } else stroke(I);
    }
    (void)end;
    if (I->clipnext) {                   /* W n: the clip becomes the path's box (a rectangle's exactly) */
        s32 x0, y0, x1, y1;
        bbox_of(I->dl, from, &x0, &y0, &x1, &y1);
        if (x0 <= x1) {
            x0 >>= 4; y0 >>= 4; x1 = (x1 + 15) >> 4; y1 = (y1 + 15) >> 4;
            if (x0 > g->cx0) g->cx0 = x0;
            if (y0 > g->cy0) g->cy0 = y0;
            if (x1 < g->cx1) g->cx1 = x1;
            if (y1 < g->cy1) g->cy1 = y1;
            if (I->pathn > 6) pdl_note(I->dl, "clips drawn as boxes");
        }
        I->clipnext = 0;
    }
    /* the points of a painted path stay (the items point at them); a new path starts after them */
    if (!fill && !strk) I->dl->npt = from;
    I->pstart = I->dl->npt;
    I->pathn = 0;
}

static int isws_c(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0; }
static void run(struct interp *I, const u8 *b, u32 n, struct pobj *res);
static void do_image(struct interp *I, struct pobj *s, struct pobj *res, int inl, const u8 *ib, u32 ibn);
static void xobject(struct interp *I, struct pobj *res, const char *name)
{
    struct pdf *p = I->p;
    struct pobj *x = pdf_dget(p, pdf_dget(p, res, "XObject"), name);
    if (!x || x->t != PO_STREAM) return;
    struct pobj *st = pdf_dget(p, x, "Subtype");
    if (pdf_isname(st, "Image")) { do_image(I, x, res, 0, 0, 0); return; }
    if (!pdf_isname(st, "Form") || I->depth > 8 || I->gi >= MAXQ - 1) return;
    u32 len;
    u8 *c = pdf_stream(p, x, &len);
    if (!c) return;
    I->g[I->gi + 1] = I->g[I->gi];
    I->gi++;
    struct gs *g = &I->g[I->gi];
    struct pobj *m = pdf_dget(p, x, "Matrix");
    if (m && m->t == PO_ARR && m->n == 6) {
        s32 mm[6];
        for (int i = 0; i < 6; i++) mm[i] = pdf_num(pdf_res(p, &m->a[i]), i == 0 || i == 3 ? 0x10000 : 0);
        mat_mul(g->m, mm, g->m);
    }
    struct pobj *r = pdf_dget(p, x, "Resources");
    I->depth++;
    run(I, c, len, r ? r : res);
    I->depth--;
    I->gi--;
    free(c);
}
/* an image into its place: its unit square through the CTM, axis-aligned (a rotated image drawn on its box) */
static void do_image(struct interp *I, struct pobj *s, struct pobj *res, int inl, const u8 *ib, u32 ibn)
{
    struct pdf *p = I->p;
    struct gs *g = &I->g[I->gi];
    s32 xs[4], ys[4];
    xform(g->m, 0, 0, &xs[0], &ys[0]); xform(g->m, 0x10000, 0, &xs[1], &ys[1]);
    xform(g->m, 0, 0x10000, &xs[2], &ys[2]); xform(g->m, 0x10000, 0x10000, &xs[3], &ys[3]);
    s32 x0 = xs[0], x1 = xs[0], y0 = ys[0], y1 = ys[0];
    for (int i = 1; i < 4; i++) { if (xs[i] < x0) x0 = xs[i]; if (xs[i] > x1) x1 = xs[i]; if (ys[i] < y0) y0 = ys[i]; if (ys[i] > y1) y1 = ys[i]; }
    int dx = x0 >> 4, dy = y0 >> 4, dw = (x1 - x0 + 15) >> 4, dh = (y1 - y0 + 15) >> 4;
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > 4000 || dh > 4000 || dx + dw <= g->cx0 || dx >= g->cx1 || dy + dh <= g->cy0 || dy >= g->cy1) return;
    int flipx = xs[1] < xs[0], flipy = ys[2] > ys[0];   /* (image space's y goes up: device y down: flipped) */
    int iw = pdf_int(pdf_dget(p, s, inl ? "W" : "Width"), 0), ih = pdf_int(pdf_dget(p, s, inl ? "H" : "Height"), 0);
    if (!iw) iw = pdf_int(pdf_dget(p, s, "Width"), 0);
    if (!ih) ih = pdf_int(pdf_dget(p, s, "Height"), 0);
    if (iw <= 0 || ih <= 0 || iw > 20000 || ih > 20000) return;
    int mask = pdf_dget(p, s, inl ? "IM" : "ImageMask") && pdf_dget(p, s, inl ? "IM" : "ImageMask")->v;
    if (inl && !mask) mask = pdf_dget(p, s, "ImageMask") && pdf_dget(p, s, "ImageMask")->v;
    int bpc = mask ? 1 : pdf_int(pdf_dget(p, s, inl ? "BPC" : "BitsPerComponent"), 8);
    if (inl && !pdf_dget(p, s, "BPC")) bpc = pdf_int(pdf_dget(p, s, "BitsPerComponent"), bpc);
    struct pobj *csn = pdf_dget(p, s, inl ? "CS" : "ColorSpace"), *idx = 0;
    if (inl && !csn) csn = pdf_dget(p, s, "ColorSpace");
    int nc = mask ? 1 : cs_comps(I, res, csn, &idx);
    if (nc == 5) nc = 1;
    unsigned *px = malloc((u32)dw * (u32)dh * 4);
    if (!px) return;
    u32 len = 0;
    u8 *d = inl ? (u8 *)ib : pdf_stream(p, s, &len);
    if (inl) len = ibn;
    int dct = !inl && !strcmp(p->why, "DCTDecode");
    if (inl) {
        struct pobj *f = pdf_dget(p, s, "F");
        if (!f) f = pdf_dget(p, s, "Filter");
        if (f) { pdl_note(I->dl, "filtered inline images left out"); free(px); return; }
    }
    int ok = 0;
    if (d && dct) {
        unsigned *j = pdf_jpeg ? pdf_jpeg(d, len, dw, dh) : 0;
        if (j) { memcpy(px, j, (u32)dw * (u32)dh * 4); free(j); ok = 1; }
        else pdl_note(I->dl, "a JPEG picture not decoded");
    } else if (d && p->why[0] && !inl) pdl_note(I->dl, "JPX, JBIG2 and fax pictures left out");
    else if (d && (bpc == 8 || bpc == 1 || bpc == 4 || bpc == 2) && (nc >= 1 || idx)) {
        int comps = idx ? 1 : nc, base = 0;
        const u8 *lut = 0;
        u32 lutn = 0;
        u8 *lutbuf = 0;
        if (idx) {                      /* Indexed: base, hival, lookup */
            struct pobj *bs = 0;
            base = cs_comps(I, res, &idx->a[1], &bs);
            if (base < 1 || base > 4) base = 3;
            struct pobj *lk = pdf_res(p, &idx->a[3]);
            if (lk && lk->t == PO_STR) { lut = (const u8 *)lk->s.s; lutn = lk->s.len; }
            else if (lk && lk->t == PO_STREAM) { lutbuf = pdf_stream(p, lk, &lutn); lut = lutbuf; }
        }
        u32 row = ((u32)iw * (u32)comps * (u32)bpc + 7) / 8;
        struct pobj *dec = pdf_dget(p, s, inl ? "D" : "Decode");
        int inv = mask ? dec && dec->t == PO_ARR && dec->n >= 1 && pdf_int(pdf_res(p, &dec->a[0]), 0) == 1 : 0;
        if ((u64)row * (u32)ih <= len) {
            for (int y = 0; y < dh; y++) {
                int sy = (int)((u32)y * (u32)ih / (u32)dh);
                if (flipy) sy = ih - 1 - sy;
                const u8 *r = d + (u32)sy * row;
                for (int x = 0; x < dw; x++) {
                    int sx = (int)((u32)x * (u32)iw / (u32)dw);
                    if (flipx) sx = iw - 1 - sx;
                    s32 v[4] = { 0, 0, 0, 0 };
                    unsigned c;
                    if (mask) {
                        int bit = (r[sx >> 3] >> (7 - (sx & 7))) & 1;
                        c = bit == inv ? with_alpha(g->fill, 255) : 0;   /* (0 = painted, by default) */
                    } else {
                        for (int k = 0; k < comps; k++) {
                            u32 bi = ((u32)sx * (u32)comps + (u32)k) * (u32)bpc;
                            int val = bpc == 8 ? r[bi >> 3] : (r[bi >> 3] >> (8 - bpc - (bi & 7))) & ((1 << bpc) - 1);
                            v[k] = idx ? val : (s32)((u32)val * 0x10000 / (u32)((1 << bpc) - 1));
                        }
                        if (idx) {
                            u32 o = (u32)v[0] * (u32)base;
                            s32 b[4] = { 0, 0, 0, 0 };
                            for (int k = 0; k < base; k++) b[k] = o + (u32)k < lutn ? (s32)lut[o + (u32)k] * 257 : 0;
                            c = colour_of(b, base);
                        } else c = colour_of(v, comps);
                    }
                    px[(u32)y * (u32)dw + (u32)x] = c;
                }
            }
            ok = 1;
        }
        free(lutbuf);
    } else if (d) pdl_note(I->dl, "a picture of 16 bits a component left out");
    if (!inl) free(d);
    if (!ok) { free(px); return; }
    struct pitem it;
    memset(&it, 0, sizeof it);
    it.kind = IT_IMAGE;
    it.y0 = dy > g->cy0 ? dy : g->cy0;
    it.y1 = dy + dh < g->cy1 ? dy + dh : g->cy1;
    it.cx0 = g->cx0; it.cy0 = g->cy0; it.cx1 = g->cx1; it.cy1 = g->cy1;
    it.im.px = px; it.im.w = dw; it.im.h = dh; it.im.x = dx; it.im.y = dy;
    it.colour = (unsigned)g->fa << 24;
    if (pdl_add(I->dl, &it)) free(px);
}
/* a string shown: each code's glyph placed, the text matrix moved by its width */
static void show(struct interp *I, const struct pobj *s)
{
    struct gs *g = &I->g[I->gi];
    struct pfont *f = g->font;
    if (!f || s->t != PO_STR) return;
    s32 trm[6];
    for (u32 i = 0; i < s->s.len;) {
        u32 code = (u8)s->s.s[i++];
        if (f->cid && i < s->s.len) code = code << 8 | (u8)s->s.s[i++];
        int w = width_of(f, code);
        unsigned uni = code_uni(f, code);
        /* the glyph's matrix: [fs*th 0 0 fs 0 rise] x Tm x CTM */
        s32 a[6] = { fxmul(g->fs, g->th), 0, 0, g->fs, 0, g->rise };
        mat_mul(trm, a, I->tm);
        mat_mul(trm, trm, g->m);
        s32 x, y;
        xform(trm, 0, 0, &x, &y);
        s32 em = (s32)(isqrt64((u64)((s64)trm[2] * trm[2] + (s64)trm[3] * trm[3]))), emx = (s32)(isqrt64((u64)((s64)trm[0] * trm[0] + (s64)trm[1] * trm[1])));
        if (trm[1] || trm[2]) {
            s32 b1 = trm[1] < 0 ? -trm[1] : trm[1], b0 = trm[0] < 0 ? -trm[0] : trm[0];
            if (b1 > b0 / 8) pdl_note(I->dl, "turned text drawn level");
        }
        int ch = uni ? (int)uni : code < 128 ? (int)code : '?';
        if (g->mode != 3 && g->mode != 7 && !f->type3 && f->have && em > 0x2000 && em < FX(1200)) {
            unsigned gid = glyph_of(f, code, uni);
            if (gid && y >= g->cy0 * 16 - (em >> 12) && y < g->cy1 * 16 + (em >> 11)) {
                struct pitem it;
                memset(&it, 0, sizeof it);
                it.kind = IT_GLYPH;
                it.colour = with_alpha(g->mode == 1 ? g->stroke : g->fill, g->fa);
                it.g.font = f;
                it.g.gid = (u16)gid;
                it.g.em64 = em >> 10;
                it.g.emx64 = emx >> 10;
                it.g.x = x;
                it.g.y = y;
                s32 top = (y >> 4) - (em >> 16) - 2, bot = (y >> 4) + (em >> 17) + 2;
                it.y0 = top > g->cy0 ? top : g->cy0;
                it.y1 = bot < g->cy1 ? bot : g->cy1;
                it.cx0 = g->cx0; it.cy0 = g->cy0; it.cx1 = g->cx1; it.cy1 = g->cy1;
                if (it.y0 < it.y1 && it.g.em64 >= 64) pdl_add(I->dl, &it);
            }
        }
        s32 adv = fxmul(fxmul(FX(w) / 1000, g->fs) + g->tc + (code == 32 && !f->cid ? g->tw : 0), g->th);
        if (I->tx) {
            s32 ex, ey;
            s32 m2[6] = { trm[0], trm[1], trm[2], trm[3], trm[4], trm[5] };
            xform(m2, FX(w) / 1000, 0, &ex, &ey);
            text_add(I->tx, (unsigned)ch, x >> 4, (y >> 4) - (em >> 16), (ex - x) >> 4 > 0 ? (ex - x) >> 4 : 1, em >> 16 > 0 ? em >> 16 : 1);
        }
        I->tm[4] += fxmul(adv, I->tm[0]);
        I->tm[5] += fxmul(adv, I->tm[1]);
    }
}
static void text_newline(struct interp *I, s32 tx, s32 ty)
{
    s32 t[6] = { 0x10000, 0, 0, 0x10000, tx, ty };
    mat_mul(I->tlm, t, I->tlm);
    memcpy(I->tm, I->tlm, sizeof I->tm);
    if (I->tx && I->tx->n && I->tx->ch[I->tx->n - 1] != '\n') text_add(I->tx, '\n', 0, 0, 0, 0);
}
static void gstate(struct interp *I, struct pobj *res, const char *name)
{
    struct pdf *p = I->p;
    struct pobj *e = pdf_dget(p, pdf_dget(p, res, "ExtGState"), name);
    struct gs *g = &I->g[I->gi];
    if (!e) return;
    struct pobj *v;
    if ((v = pdf_dget(p, e, "LW"))) g->lw = pdf_num(v, g->lw);
    if ((v = pdf_dget(p, e, "ca"))) { s32 a = pdf_num(v, 0x10000); g->fa = (u8)(a >= 0x10000 ? 255 : a <= 0 ? 0 : a >> 8); }
    if ((v = pdf_dget(p, e, "CA"))) { s32 a = pdf_num(v, 0x10000); g->sa = (u8)(a >= 0x10000 ? 255 : a <= 0 ? 0 : a >> 8); }
    if ((v = pdf_dget(p, e, "SMask")) && !pdf_isname(v, "None")) pdl_note(I->dl, "soft masks left out");
    if ((v = pdf_dget(p, e, "Font")) && v->t == PO_ARR && v->n == 2) {
        g->font = font_load(p, I->dl, pdf_res(p, &v->a[0]));
        g->fs = pdf_num(pdf_res(p, &v->a[1]), g->fs);
    }
}
#define NUM(k) pdf_num(&st[sp - (k)], 0)
static void run(struct interp *I, const u8 *b, u32 n, struct pobj *res)
{
    struct pdf *p = I->p;
    struct plex l = { p, b, n, 0, 0 };
    /* the operands in the heap: a form inside a form is this function again, and its frame was 2,240 bytes with them
     * (audit 2026-12-24, desktop-03: nine forms deep on a 16 KB stack) */
    struct pobj *st = malloc(sizeof *st * (MAXQ + 8 + 64)), *kv = st + MAXQ + 8;     /* (kv: an inline image's dict) */
    int sp = 0;
    struct pobj o;
    if (!st) { pdl_note(I->dl, "no memory for a part of the page"); return; }
    while (plex_obj(&l, &o, 0)) {
        if (++I->ops > 2000000) { pdl_note(I->dl, "a content of over 2 million operations cut"); break; }
        if (o.t != PO_OP) {
            if (sp < MAXQ + 8) st[sp++] = o;
            else { memmove(st, st + 1, sizeof st[0] * (MAXQ + 7)); st[MAXQ + 7] = o; }
            continue;
        }
        struct gs *g = &I->g[I->gi];
        char op[4] = { 0, 0, 0, 0 };
        if (o.s.len > 3) { sp = 0; continue; }
        memcpy(op, o.s.s, o.s.len);
        s32 x, y, x1, y1, x2, y2;
        switch ((u8)op[0] << 16 | (u8)op[1] << 8 | (u8)op[2]) {
        case 'q' << 16: if (I->gi < MAXQ - 1) { I->g[I->gi + 1] = *g; I->gi++; } break;
        case 'Q' << 16: if (I->gi > 0) I->gi--; break;
        case 'c' << 16 | 'm' << 8:
            if (sp >= 6) { s32 m[6]; for (int i = 0; i < 6; i++) m[i] = NUM(6 - i); mat_mul(g->m, m, g->m); }
            break;
        case 'w' << 16: if (sp >= 1) g->lw = NUM(1); break;
        case 'm' << 16: if (sp >= 2) { xform(g->m, NUM(2), NUM(1), &x, &y); moveto(I, x, y); } break;
        case 'l' << 16: if (sp >= 2) { xform(g->m, NUM(2), NUM(1), &x, &y); lineto(I, x, y); } break;
        case 'c' << 16:
            if (sp >= 6) { xform(g->m, NUM(6), NUM(5), &x1, &y1); xform(g->m, NUM(4), NUM(3), &x2, &y2); xform(g->m, NUM(2), NUM(1), &x, &y);
                           curveto(I, x1, y1, x2, y2, x, y); }
            break;
        case 'v' << 16:
            if (sp >= 4) { xform(g->m, NUM(4), NUM(3), &x2, &y2); xform(g->m, NUM(2), NUM(1), &x, &y); curveto(I, I->cpx, I->cpy, x2, y2, x, y); }
            break;
        case 'y' << 16:
            if (sp >= 4) { xform(g->m, NUM(4), NUM(3), &x1, &y1); xform(g->m, NUM(2), NUM(1), &x, &y); curveto(I, x1, y1, x, y, x, y); }
            break;
        case 'h' << 16: if (I->pathn) lineto(I, I->spx, I->spy); break;
        case 'r' << 16 | 'e' << 8:
            if (sp >= 4) {
                s32 rx = NUM(4), ry = NUM(3), rw = NUM(2), rh = NUM(1);
                xform(g->m, rx, ry, &x, &y); moveto(I, x, y);
                xform(g->m, rx + rw, ry, &x, &y); lineto(I, x, y);
                xform(g->m, rx + rw, ry + rh, &x, &y); lineto(I, x, y);
                xform(g->m, rx, ry + rh, &x, &y); lineto(I, x, y);
                lineto(I, I->spx, I->spy);
            }
            break;
        case 'f' << 16: case 'F' << 16: paint(I, 1, 0, 0); break;
        case 'f' << 16 | '*' << 8: paint(I, 1, 0, 1); break;
        case 'S' << 16: paint(I, 0, 1, 0); break;
        case 's' << 16: if (I->pathn) lineto(I, I->spx, I->spy); paint(I, 0, 1, 0); break;
        case 'B' << 16: paint(I, 1, 1, 0); break;
        case 'B' << 16 | '*' << 8: paint(I, 1, 1, 1); break;
        case 'b' << 16: if (I->pathn) lineto(I, I->spx, I->spy); paint(I, 1, 1, 0); break;
        case 'b' << 16 | '*' << 8: if (I->pathn) lineto(I, I->spx, I->spy); paint(I, 1, 1, 1); break;
        case 'n' << 16: paint(I, 0, 0, 0); break;
        case 'W' << 16: case 'W' << 16 | '*' << 8: I->clipnext = 1; break;
        case 'g' << 16: if (sp >= 1) { g->fill = rgb(NUM(1), NUM(1), NUM(1)); g->fcs = 1; } break;
        case 'G' << 16: if (sp >= 1) { g->stroke = rgb(NUM(1), NUM(1), NUM(1)); g->scs = 1; } break;
        case 'r' << 16 | 'g' << 8: if (sp >= 3) { g->fill = rgb(NUM(3), NUM(2), NUM(1)); g->fcs = 3; } break;
        case 'R' << 16 | 'G' << 8: if (sp >= 3) { g->stroke = rgb(NUM(3), NUM(2), NUM(1)); g->scs = 3; } break;
        case 'k' << 16: if (sp >= 4) { g->fill = cmyk(NUM(4), NUM(3), NUM(2), NUM(1)); g->fcs = 4; } break;
        case 'K' << 16: if (sp >= 4) { g->stroke = cmyk(NUM(4), NUM(3), NUM(2), NUM(1)); g->scs = 4; } break;
        case 'c' << 16 | 's' << 8: case 'C' << 16 | 'S' << 8:
            if (sp >= 1) {
                struct pobj *ix;
                int k = cs_comps(I, res, &st[sp - 1], &ix);
                if (op[0] == 'c') { g->fcs = k; g->fidx = ix; g->fill = k == 4 ? 0xFF000000u : 0xFF000000u; }
                else { g->scs = k; g->sidx = ix; g->stroke = 0xFF000000u; }
            }
            break;
        case 's' << 16 | 'c' << 8: case 's' << 16 | 'c' << 8 | 'n': case 'S' << 16 | 'C' << 8: case 'S' << 16 | 'C' << 8 | 'N': {
            int fillc = op[0] == 's', k = fillc ? g->fcs : g->scs, nn = 0;
            s32 v[4];
            for (int i = sp - 1; i >= 0 && nn < 4 && st[i].t == PO_NUM; i--) nn++;
            for (int i = 0; i < nn; i++) v[i] = pdf_num(&st[sp - nn + i], 0);
            unsigned c;
            if (k == 0) { c = 0xFF999999u; }
            else if (k == 5 || (k >= 1 && nn == 1 && k != -1)) { s32 t = nn ? 0x10000 - v[0] : 0; c = k == 5 ? rgb(t, t, t) : colour_of(v, 1); }
            else if (k == -1) {
                struct pobj *ix = fillc ? g->fidx : g->sidx, *bs = 0;
                int base = ix ? cs_comps(I, res, &ix->a[1], &bs) : 3;
                struct pobj *lk = ix ? pdf_res(p, &ix->a[3]) : 0;
                u32 o2 = nn ? (u32)(v[0] >> 16) * (u32)base : 0;
                s32 b[4] = { 0, 0, 0, 0 };
                if (lk && lk->t == PO_STR) for (int q = 0; q < base && q < 4; q++) b[q] = o2 + (u32)q < lk->s.len ? (s32)(u8)lk->s.s[o2 + (u32)q] * 257 : 0;
                c = colour_of(b, base);
            } else c = colour_of(v, nn == k ? k : nn);
            if (fillc) { g->fill = c; if (!g->fcs) g->fcs = 1, pdl_note(I->dl, "patterns drawn grey"); }
            else g->stroke = c;
            break;
        }
        case 'g' << 16 | 's' << 8: if (sp >= 1 && st[sp - 1].t == PO_NAME) gstate(I, res, st[sp - 1].s.s); break;
        case 'B' << 16 | 'T' << 8:
            I->tm[0] = I->tm[3] = I->tlm[0] = I->tlm[3] = 0x10000;
            I->tm[1] = I->tm[2] = I->tm[4] = I->tm[5] = I->tlm[1] = I->tlm[2] = I->tlm[4] = I->tlm[5] = 0;
            break;
        case 'E' << 16 | 'T' << 8: break;
        case 'T' << 16 | 'f' << 8:
            if (sp >= 2 && st[sp - 2].t == PO_NAME) {
                g->font = font_load(p, I->dl, pdf_dget(p, pdf_dget(p, res, "Font"), st[sp - 2].s.s));
                g->fs = NUM(1);
            }
            break;
        case 'T' << 16 | 'c' << 8: if (sp >= 1) g->tc = NUM(1); break;
        case 'T' << 16 | 'w' << 8: if (sp >= 1) g->tw = NUM(1); break;
        case 'T' << 16 | 'z' << 8: if (sp >= 1) g->th = NUM(1) / 100; break;
        case 'T' << 16 | 'L' << 8: if (sp >= 1) g->tl = NUM(1); break;
        case 'T' << 16 | 's' << 8: if (sp >= 1) g->rise = NUM(1); break;
        case 'T' << 16 | 'r' << 8: if (sp >= 1) g->mode = pdf_int(&st[sp - 1], 0); break;
        case 'T' << 16 | 'd' << 8: if (sp >= 2) text_newline(I, NUM(2), NUM(1)); break;
        case 'T' << 16 | 'D' << 8: if (sp >= 2) { g->tl = -NUM(1); text_newline(I, NUM(2), NUM(1)); } break;
        case 'T' << 16 | 'm' << 8:
            if (sp >= 6) {
                for (int i = 0; i < 6; i++) I->tlm[i] = NUM(6 - i);
                memcpy(I->tm, I->tlm, sizeof I->tm);
                if (I->tx && I->tx->n && I->tx->ch[I->tx->n - 1] != '\n') text_add(I->tx, '\n', 0, 0, 0, 0);
            }
            break;
        case 'T' << 16 | '*' << 8: text_newline(I, 0, -g->tl); break;
        case 'T' << 16 | 'j' << 8: if (sp >= 1) show(I, &st[sp - 1]); break;
        case '\'' << 16: if (sp >= 1) { text_newline(I, 0, -g->tl); show(I, &st[sp - 1]); } break;
        case '"' << 16: if (sp >= 3) { g->tw = NUM(3); g->tc = NUM(2); text_newline(I, 0, -g->tl); show(I, &st[sp - 1]); } break;
        case 'T' << 16 | 'J' << 8:
            if (sp >= 1 && st[sp - 1].t == PO_ARR) {
                struct pobj *a = &st[sp - 1];
                for (u32 i = 0; i < a->n; i++) {
                    if (a->a[i].t == PO_STR) show(I, &a->a[i]);
                    else if (a->a[i].t == PO_NUM) {
                        s32 k = pdf_num(&a->a[i], 0);
                        s32 adv = fxmul(-fxmul(k / 1000, g->fs), g->th);
                        if (I->tx && g->font && -k > 200 * 0x10000 && I->tx->n && I->tx->ch[I->tx->n - 1] != ' ')
                            text_add(I->tx, ' ', 0, 0, 0, 0);
                        I->tm[4] += fxmul(adv, I->tm[0]);
                        I->tm[5] += fxmul(adv, I->tm[1]);
                    }
                }
            }
            break;
        case 'D' << 16 | 'o' << 8: if (sp >= 1 && st[sp - 1].t == PO_NAME) xobject(I, res, st[sp - 1].s.s); break;
        case 'B' << 16 | 'I' << 8: {     /* an inline image: its dict up to ID, its data up to EI */
            struct pobj *dict = pdf_alloc(p, sizeof *dict);
            int k = 0;
            struct pobj t;
            while (plex_obj(&l, &t, 0) && !(t.t == PO_OP && t.s.len == 2 && !memcmp(t.s.s, "ID", 2)) && k < 64)
                if ((k & 1) || t.t == PO_NAME) kv[k++] = t;     /* (a key that is no name: left out with its value) */
            u32 ds = l.i + 1, de = ds;
            while (de + 2 < n && !(isws_c(b[de]) && b[de + 1] == 'E' && b[de + 2] == 'I' && (de + 3 >= n || isws_c(b[de + 3])))) de++;
            if (dict && k >= 2) {
                dict->t = PO_DICT;
                dict->n = (u16)(k / 2);
                dict->a = pdf_alloc(p, (u32)(k & ~1) * sizeof *dict->a);
                if (dict->a) { memcpy(dict->a, kv, (u32)(k & ~1) * sizeof *dict->a); do_image(I, dict, res, 1, b + ds, de - ds); }
            }
            l.i = de + 3 < n ? de + 3 : n;
            break;
        }
        case 's' << 16 | 'h' << 8: pdl_note(I->dl, "shadings left out"); break;
        default: break;
        }
        sp = 0;
    }
    free(st);
}

struct pdl *pdf_page(struct pdf *p, u32 page, s32 scale, int *w, int *h, struct ptext *t)
{
    if (page >= p->npages) return 0;
    struct pdl *d = calloc(1, sizeof *d);
    struct interp *I = calloc(1, sizeof *I);
    if (!d || !I) { free(d); free(I); return 0; }
    s32 *b = p->box[page];
    s32 bw = b[2] - b[0], bh = b[3] - b[1];
    if (bw < 0) bw = -bw;
    if (bh < 0) bh = -bh;
    int rot = p->rot[page];
    s32 W = fxmul(rot == 90 || rot == 270 ? bh : bw, scale), H = fxmul(rot == 90 || rot == 270 ? bw : bh, scale);
    d->w = (W + 0x8000) >> 16;
    d->h = (H + 0x8000) >> 16;
    if (d->w < 1) d->w = 1;
    if (d->h < 1) d->h = 1;
    if (d->w > 8000 || d->h > 8000) { free(d); free(I); snprintf(p->why, sizeof p->why, "the page is too big at this zoom"); return 0; }
    *w = d->w;
    *h = d->h;
    I->p = p;
    I->dl = d;
    I->tx = t;
    if (t) memset(t, 0, sizeof *t);
    struct gs *g = &I->g[0];
    s32 x0 = b[0] < b[2] ? b[0] : b[2], y0 = b[1] < b[3] ? b[1] : b[3], x1 = x0 + bw, y1 = y0 + bh;
    /* the CTM: the page's box onto the pixels, y down, turned by /Rotate (clockwise) */
    s32 s = scale;
    if (rot == 0) { s32 m[6] = { s, 0, 0, -s, -fxmul(x0, s), fxmul(y1, s) }; memcpy(g->m, m, sizeof m); }
    else if (rot == 90) { s32 m[6] = { 0, s, s, 0, -fxmul(y0, s), -fxmul(x0, s) }; memcpy(g->m, m, sizeof m); }
    else if (rot == 180) { s32 m[6] = { -s, 0, 0, s, fxmul(x1, s), -fxmul(y0, s) }; memcpy(g->m, m, sizeof m); }
    else { s32 m[6] = { 0, -s, -s, 0, fxmul(y1, s), fxmul(x1, s) }; memcpy(g->m, m, sizeof m); }
    g->fill = g->stroke = 0xFF000000u;
    g->fcs = g->scs = 1;
    g->lw = 0x10000;
    g->th = 0x10000;
    g->fa = g->sa = 255;
    g->cx0 = 0; g->cy0 = 0; g->cx1 = d->w; g->cy1 = d->h;
    struct pobj *c = pdf_dget(p, p->page[page], "Contents");
    struct pobj *res = p->pres[page];
    u32 nc = !c ? 0 : c->t == PO_ARR ? c->n : 1;
    /* the content's streams joined (a page may cut an operator between two) */
    u8 *all = 0;
    u32 alen = 0;
    for (u32 i = 0; i < nc; i++) {
        struct pobj *s1 = c->t == PO_ARR ? pdf_res(p, &c->a[i]) : c;
        u32 len;
        u8 *part = pdf_stream(p, s1, &len);
        if (!part) continue;
        u8 *q = realloc(all, alen + len + 1);
        if (q) { all = q; memcpy(all + alen, part, len); alen += len; all[alen++] = '\n'; }
        free(part);
    }
    if (all) run(I, all, alen, res);
    free(all);
    free(I);
    return d;
}
