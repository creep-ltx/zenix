/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's charts, what a document keeps of them (fx.h): a kind, a title, and references written as a formula's
 * byte code: the cells it lies on, then for each series its name, its labels and its values. So rows put in, cells moved
 * and sheets taken out change a chart as they change a formula. Drawing, making and moving them is a part (chart.h). */
#include "fx.h"

/* the series' colours, in an order that keeps neighbours apart for colour-blind eyes too */
const unsigned ch_hue[8] = { 0x2A78D6, 0xEB6834, 0x1BAF7A, 0xEDA100, 0xE87BA4, 0x008300, 0x6250D6, 0xE34948 };

struct chart *ch_new(int kind, int flags, const char *title, int tlen, const u8 *code, int len, int nser)
{
    if (tlen > 255) for (tlen = 255; tlen && ((u8)title[tlen] & 0xC0) == 0x80; tlen--) ;
    struct chart *c = malloc(sizeof *c + (size_t)(tlen + 1 + len));
    if (!c) return 0;
    c->kind = (u8)kind;
    c->flags = (u8)flags;
    c->nser = (u8)nser;
    c->tlen = (u8)tlen;
    c->len = (u16)len;
    memcpy(c->d, title, (size_t)tlen);
    c->d[tlen] = 0;
    memcpy(c->d + tlen + 1, code, (size_t)len);
    return c;
}
int ch_check(const u8 *p, int len, int nser, int nsheets)       /* a file's code */
{
    int i = 0, n = 0;
    if (nser < 1 || nser > CH_SERIES || len > CH_CODE) return -EINVAL;
    for (; i < len && n < 1 + 3 * nser; n++) {
        int o = p[i], k = n ? (n - 1) % 3 : 3, ok = o == OP_AREA || (k < 3 && (o == OP_REF || (k < 2 && o == OP_MISS) || (!k && o == OP_STR)));
        if (!ok || (o == OP_STR && len - i < 2)) return -EINVAL;
        int t = fx_toklen(p + i);
        if (t > len - i || fx_check(p + i, t, nsheets)) return -EINVAL;
        i += t;
    }
    return i == len && n == 1 + 3 * nser && p[3] == FXS_OWN ? 0 : -EINVAL;
}
const u8 *ch_ser(const struct chart *c, int k, const u8 *tok[3])        /* series k's name, labels, values */
{
    const u8 *p = ch_code(c);
    p += fx_toklen(p);
    for (int i = 0; i < 3 * k; i++) p += fx_toklen(p);
    for (int i = 0; i < 3; i++) { tok[i] = p; p += fx_toklen(p); }
    return p;
}
int ch_place(const struct chart *c, struct area *a) { return fx_area(ch_code(c), 0, a); }
int ch_ref(u8 *p, int own, const struct area *a)
{
    int two = a->r0 != a->r1 || a->c0 != a->c1;
    p[0] = two ? OP_AREA : OP_REF;
    pu16(p + 1, (unsigned)a->c0);
    pu32(p + 3, (unsigned)a->r0 | (a->sh == own ? 0 : (unsigned)(a->sh + 1) << 24));
    if (!two) return 7;
    pu16(p + 7, (unsigned)a->c1);
    pu32(p + 9, (unsigned)a->r1);
    return 13;
}
int ch_reads(const struct chart *c, int own, int sh, int r, int col)
{
    const u8 *p = ch_code(c), *e = p + c->len;
    for (p += fx_toklen(p); p < e; p += fx_toklen(p)) {
        struct area a;
        if (p[0] >= OP_REF && p[0] <= OP_AREA && fx_area(p, own, &a) && a.sh == sh && r >= a.r0 && r <= a.r1 && col >= a.c0 && col <= a.c1) return 1;
    }
    return 0;
}

/* ================================================================ in a book */
void bk_charts_extent(const struct sheet *s, int *rows, int *cols)      /* what lies under charts counts as used */
{
    for (int i = 0; i < s->nch; i++) {
        struct area a;
        if (!s->ch[i] || !ch_place(s->ch[i], &a)) continue;
        if (a.r1 >= *rows) *rows = a.r1 + 1;
        if (a.c1 >= *cols) *cols = a.c1 + 1;
    }
}
int bk_rawchart(struct sheet *s, struct chart *c)       /* a file's, straight in (taken over) -> 0, -errno */
{
    struct chart **p = s->nch < CH_SHEET ? realloc(s->ch, (size_t)(s->nch + 1) * sizeof *p) : 0;
    if (!p) { free(c); return s->nch < CH_SHEET ? -ENOMEM : -E2BIG; }
    s->ch = p;
    p[s->nch++] = c;
    return 0;
}
/* the charts' references changed as the formulas' are */
void bk_charts_rewrite(struct book *b, int (*fn)(u8 *code, int len, int own))
{
    for (int s = 0; s < b->nsh; s++)
        for (int i = 0; i < b->sh[s]->nch && !b->err; i++) {
            const struct chart *o = b->sh[s]->ch[i];
            struct chart *c = o ? ch_new(o->kind, o->flags, ch_title(o), o->tlen, ch_code(o), o->len, o->nser) : 0;
            if (!c) { if (o) b->err = -ENOMEM; continue; }
            u8 *p = (u8 *)ch_code(c);
            if (!fn(p, c->len, s)) { free(c); continue; }
            if (p[3] == FXS_GONE) { free(c); c = 0; }           /* (all it lay on is taken out: so is it) */
            else if (p[3] != FXS_OWN) memcpy(p, ch_code(o), 13);        /* (its cells went to another sheet: it stays) */
            bk_chart(b, s, i, c);
        }
}
