/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's sheets in files (fx.h): Sheet's own, FORM ZSHT (docs/d127-office.md, "As built", has the
 * chunks), and CSV/TSV. Everything read is untrusted: each length and number is checked, a formula's byte code runs
 * only after fx_check. */
#include "fx.h"
#include "iff.h"

#define ID_ZSHT IFF_ID('Z', 'S', 'H', 'T')
#define ID_HEAD IFF_ID('H', 'E', 'A', 'D')
#define ID_FMTS IFF_ID('F', 'M', 'T', 'S')
#define ID_STYL IFF_ID('S', 'T', 'Y', 'L')
#define ID_SHET IFF_ID('S', 'H', 'E', 'T')
#define ID_COLW IFF_ID('C', 'O', 'L', 'W')
#define ID_CELS IFF_ID('C', 'E', 'L', 'S')
#define ID_HIDE IFF_ID('H', 'I', 'D', 'E')
#define ID_HCOL IFF_ID('H', 'C', 'O', 'L')
#define ID_FILT IFF_ID('F', 'I', 'L', 'T')
#define ID_CHRT IFF_ID('C', 'H', 'R', 'T')
#define ID_PAGE IFF_ID('P', 'A', 'G', 'E')
#define ID_RULE IFF_ID('R', 'U', 'L', 'E')
#define ID_MERG IFF_ID('M', 'E', 'R', 'G')
#define ID_ROWH IFF_ID('R', 'O', 'W', 'H')
#define ID_NAMS IFF_ID('N', 'A', 'M', 'S')
#define ID_CLIP IFF_ID('C', 'L', 'I', 'P')
#define VERSION 1

const char *bk_why = "";
int bk_left;                            /* formulas of the last file kept as their values only */

static void one(struct iffw *w, const struct cell *c)
{
    iw_16(w, c->style);
    iw_8(w, (unsigned)c->v.t | (c->f ? 0x80 : 0) | (c->v.t == VT_NUM && c->v.neg ? 0x40 : 0));
    switch (c->v.t) {
    case VT_NUM: iw_32(w, (unsigned)(c->v.m >> 32)); iw_32(w, (unsigned)c->v.m); iw_16(w, (unsigned)c->v.d.e); break;
    case VT_STR: iw_16(w, (unsigned)c->v.len); iw_put(w, c->v.s, (unsigned)c->v.len); break;
    case VT_BOOL: case VT_ERR: iw_8(w, (unsigned)c->v.i); break;
    }
    if (c->f) { iw_16(w, c->f->len); iw_put(w, c->f->code, c->f->len); }
}
int bk_pack(struct book *b, u8 **out)
{
    struct iffw w;
    iw_begin(&w, ID_ZSHT);
    iw_chunk(&w, ID_HEAD);
    iw_16(&w, VERSION);
    iw_16(&w, (unsigned)b->nsh);
    iw_8(&w, (unsigned)b->point);
    iw_8(&w, 0);
    if (b->clip) { iw_chunk(&w, ID_CLIP); iw_32(&w, b->clip); }
    if (b->nnm) {                       /* the names: each its text, its sheet and corners */
        iw_chunk(&w, ID_NAMS);
        for (int i = 0; i < b->nnm; i++) {
            const struct aname *k = &b->nm[i];
            unsigned n = (unsigned)strlen(k->s);
            int v[5] = { k->a.sh, k->a.r0, k->a.c0, k->a.r1, k->a.c1 };
            iw_8(&w, n);
            iw_put(&w, k->s, n);
            for (int j = 0; j < 5; j++) iw_32(&w, (unsigned)v[j]);
        }
    }
    iw_chunk(&w, ID_FMTS);              /* the format codes after the built-in ones */
    for (int i = FMT_N; i < b->nfmt; i++) {
        unsigned n = (unsigned)strlen(b->fmt[i]);
        if (n > 255) n = 255;
        iw_8(&w, n);
        iw_put(&w, b->fmt[i], n);
    }
    iw_chunk(&w, ID_STYL);              /* 12 bytes each, from number 1 */
    for (int i = 1; i < b->nstyle; i++) {
        const struct style *s = &b->style[i];
        iw_16(&w, s->fmt);
        iw_8(&w, s->align);
        iw_8(&w, s->flags);
        iw_32(&w, s->fg);
        iw_32(&w, s->bg);
    }
    for (int s = 0; s < b->nsh; s++) {
        const struct sheet *h = b->sh[s];
        unsigned n = (unsigned)strlen(h->name);
        iw_chunk(&w, ID_SHET);
        iw_8(&w, n);
        iw_put(&w, h->name, n);
        int v[8] = { h->cr, h->cc, h->ar, h->ac, h->top, h->left, h->fr, h->fc };
        for (int i = 0; i < 8; i++) iw_32(&w, (unsigned)v[i]);
        iw_chunk(&w, ID_COLW);
        for (int c = 0; c < h->ncolw; c++) if (h->colw[c] & ~CW_HID) { iw_16(&w, (unsigned)c); iw_16(&w, h->colw[c] & ~(unsigned)CW_HID); }
        for (int c = 0, e, any = 0; c < h->ncolw; c = e) {      /* columns not shown: from, to */
            for (e = c + 1; e < h->ncolw && bk_chid(h, e) == bk_chid(h, c); e++) ;
            if (!bk_chid(h, c)) continue;
            if (!any++) iw_chunk(&w, ID_HCOL);
            iw_16(&w, (unsigned)c); iw_16(&w, (unsigned)e - 1);
        }
        for (int r = 0, e, any = 0; r < h->nrowh; r = e) {      /* heights set by hand: first row, how many, lines */
            int n = bk_hand(h, r);
            for (e = r + 1; e < h->nrowh && bk_hand(h, e) == n; e++) ;
            if (!n) continue;
            if (!any++) iw_chunk(&w, ID_ROWH);
            iw_32(&w, (unsigned)r); iw_32(&w, (unsigned)(e - r)); iw_16(&w, (unsigned)n);
        }
        if (h->nhid) {                  /* the rows not shown: 32 of them a word, the first one its lowest bit */
            iw_chunk(&w, ID_HIDE);
            for (int i = 0; i < h->nhid / 32; i++) iw_32(&w, h->hid[i]);
        }
        if (h->flt) {                   /* the filter's corners, then each condition */
            iw_chunk(&w, ID_FILT);
            iw_32(&w, (unsigned)h->flt->r0); iw_32(&w, (unsigned)h->flt->c0); iw_32(&w, (unsigned)h->flt->r1); iw_32(&w, (unsigned)h->flt->c1);
            for (const struct fcol *c = h->flt->col; c; c = c->next) {
                iw_16(&w, c->col); iw_8(&w, c->kind); iw_8(&w, c->both); iw_8(&w, c->top); iw_8(&w, 0); iw_16(&w, c->n); iw_32(&w, (unsigned)c->len);
                iw_put(&w, c->t, (unsigned)c->len);
            }
        }
        if (h->pr) {                    /* how it is printed: the area, the heading rows, the margins, the flags */
            const struct pageset *p = h->pr;
            int v[6] = { p->r0, p->c0, p->r1, p->c1, p->h0, p->h1 };
            iw_chunk(&w, ID_PAGE);
            for (int i = 0; i < 6; i++) iw_32(&w, (unsigned)v[i]);
            iw_8(&w, p->mm);
            iw_8(&w, p->flags);
        }
        if (h->nmg) iw_chunk(&w, ID_MERG);      /* cells that are one: first row and column, last ones */
        for (int i = 0; i < 4 * h->nmg; i++) iw_32(&w, (unsigned)h->mg[i / 4][i & 3]);
        if (h->rules) iw_chunk(&w, ID_RULE);    /* colours by a condition: each its area, its two colours, the condition */
        for (int i = 0; h->rules && i < h->rules->n; i++) {
            const struct crule *k = &h->rules->v[i];
            unsigned n = (unsigned)strlen(k->t);
            iw_32(&w, (unsigned)k->a.r0); iw_32(&w, (unsigned)k->a.c0); iw_32(&w, (unsigned)k->a.r1); iw_32(&w, (unsigned)k->a.c1);
            iw_32(&w, k->fg); iw_32(&w, k->bg);
            iw_8(&w, n);
            iw_put(&w, k->t, n);
        }
        for (int i = 0; i < h->nch; i++) {      /* a chart: its kind, flags, series, the title, the code */
            const struct chart *c = h->ch[i];
            if (!c) continue;
            iw_chunk(&w, ID_CHRT);
            iw_8(&w, c->kind); iw_8(&w, c->flags); iw_8(&w, c->nser); iw_8(&w, c->tlen); iw_16(&w, c->len);
            iw_put(&w, c->d, c->tlen);
            iw_put(&w, ch_code(c), c->len);
        }
        iw_chunk(&w, ID_CELS);          /* runs down the columns: column, first row, how many, the cells */
        for (int c = 0; c < h->ncol; c++)
            for (int i = 0; i < h->col[c].n; i++) {
                const struct chunk *k = h->col[c].ch[i];
                if (!k || !k->used) continue;
                for (int j = 0; j < CHUNK; ) {
                    int e = j;
#define FILLED(x) ((x)->v.t != VT_EMPTY || (x)->f || (x)->style)
                    while (e < CHUNK && FILLED(&k->c[e])) e++;
                    if (e == j) { j++; continue; }
                    iw_16(&w, (unsigned)c);
                    iw_32(&w, (unsigned)(i * CHUNK + j));
                    iw_16(&w, (unsigned)(e - j));
                    for (; j < e; j++) one(&w, &k->c[j]);
                }
            }
    }
    int n = iw_end(&w);
    *out = w.p;
    return n;
}

/* the runs of cells: most of a document, so read from where they lie, a cell's length tested once */
FAST static int cells(struct book *b, int sh, struct iffr *r, int nsheets)
{
    const u8 *p = r->p, *end = r->end;
    while (p < end) {
        if (end - p < 8) return -EINVAL;
        int c = (int)gu16(p), row = (int)gu32(p + 2), n = (int)gu16(p + 6);
        struct chunk *h = 0;
        p += 8;
        if (c >= FX_COLS || row < 0 || row >= FX_ROWS || n > FX_ROWS - row) return -EINVAL;
        for (; n > 0; n--, row++) {
            if (end - p < 3) return -EINVAL;
            unsigned st = gu16(p), t = p[2];
            p += 3;
            if (!h || !((unsigned)row % CHUNK)) {
                if (!bk_make(b, sh, row, c)) return -ENOMEM;
                h = chunk_of(b, sh, row, c);
            }
            struct cell *k = CELL_AT(h, (unsigned)row % CHUNK);
            if (k->v.t != VT_EMPTY || k->f || k->style) return -EINVAL;         /* (a cell given twice) */
            switch (t & 7) {
            case VT_EMPTY: break;
            case VT_NUM: {
                if (end - p < 10) return -EINVAL;
                u64 m = (u64)gu32(p) << 32 | gu32(p + 4);
                int e = (short)gu16(p + 8);
                p += 10;
                if (m >= 1000000000000000000ULL || e > DEC_EMAX || e < -DEC_EMAX - 18) return -EINVAL;
                k->v.m = m;
                k->v.d.e = (short)(m ? e : 0);
                k->v.neg = m && t & 0x40;
                break;
            }
            case VT_STR: {
                int l = end - p < 2 ? -1 : (int)gu16(p);
                if (l < 0 || l > FX_STR || end - p - 2 < l) return -EINVAL;
                char *s = malloc((size_t)l + 1);
                if (!s) return -ENOMEM;
                memcpy(s, p + 2, (size_t)l);
                s[l] = 0;
                p += 2 + l;
                v_str(&k->v, s, l);
                break;
            }
            case VT_BOOL: case VT_ERR:
                if (p == end || ((t & 7) == VT_ERR && (!*p || *p >= E_N))) return -EINVAL;
                k->v.i = (t & 7) == VT_ERR ? *p : *p != 0;
                p++;
                break;
            default: return -EINVAL;
            }
            k->v.t = (u8)(t & 7);
            if (t & 0x80) {
                int l = end - p < 2 ? -1 : (int)gu16(p);
                if (l < 0 || end - p - 2 < l) return -EINVAL;
                p += 2;
                if (fx_check(p, l, nsheets)) bk_left++;         /* (a later Sheet's: its value stays) */
                else if (!bk_form(k, sh, row, c, p, l, fx_volatile != 0)) return -ENOMEM;
                p += l;
            }
            if (st < (unsigned)b->nstyle) k->style = (u16)st;
            if (k->v.t != VT_EMPTY || k->f || k->style) h->used++;
        }
    }
    r->p = p;
    return 0;
}
static int filter(struct sheet *h, struct iffr *r)
{
    int v[4];
    for (int i = 0; i < 4; i++) v[i] = (int)ir_32(r);
    if (r->err || h->flt || v[0] < 0 || v[1] < 0 || v[2] <= v[0] || v[3] < v[1] || v[2] >= FX_ROWS || v[3] >= FX_COLS) return -EINVAL;
    if (!(h->flt = calloc(1, sizeof *h->flt))) return -ENOMEM;
    h->flt->r0 = v[0]; h->flt->c0 = v[1]; h->flt->r1 = v[2]; h->flt->c1 = v[3];
    struct fcol **p = &h->flt->col;
    while (r->p < r->end) {
        struct fcol k = { 0, 0, 0, 0, 0, 0, 0 }, *c;
        k.col = (u16)ir_16(r); k.kind = (u8)ir_8(r); k.both = (u8)(ir_8(r) != 0); k.top = (u8)ir_8(r); ir_8(r); k.n = (u16)ir_16(r); k.len = (int)ir_32(r);
        const u8 *t = r->err || k.len < 0 ? 0 : ir_get(r, (unsigned)k.len);
        if (!t || k.col < v[1] || k.col > v[3]) return -EINVAL;
        int n = 0;
        for (int i = 0; i < k.len; i++) n += !t[i];
        if (k.kind == FK_TOP ? k.len : n != k.n || (k.len && t[k.len - 1])) return -EINVAL;
        if (k.kind < FK_LIST || k.kind > FK_TOP || (k.kind == FK_COND && (k.n < 1 || k.n > 2)) || fl_col(h->flt, k.col)) continue;    /* (a later Sheet's) */
        if (!(c = malloc(sizeof *c + (size_t)k.len))) return -ENOMEM;
        memcpy(c, &k, sizeof k);
        memcpy(c->t, t, (size_t)k.len);
        *p = c;
        p = &c->next;
    }
    return 0;
}
struct book *bk_unpack(const u8 *p, unsigned n)
{
    struct iffr f, k;
    unsigned id;
    int sh = -1, e = 0, nsheets = 0, cut;
    bk_why = "This is not a Sheet document";
    bk_left = 0;
    if (ir_begin(&f, p, n, ID_ZSHT)) return 0;
    struct book *b = bk_new();
    if (!b) { bk_why = "Not enough memory"; return 0; }
    while (!e && (id = ir_next(&f, &k))) {
        if (id == ID_HEAD) {
            unsigned v = ir_16(&k);
            nsheets = (int)ir_16(&k);
            b->point = ir_8(&k) == ',' ? ',' : '.';
            if (!v || nsheets < 1 || nsheets > FX_SHEETS) e = -EINVAL;
        } else if (!nsheets) {
            if (id == ID_FMTS || id == ID_STYL || id == ID_SHET || id == ID_CELS) e = -EINVAL;      /* (nothing before the head) */
        } else if (id == ID_FMTS) {
            for (int i = FMT_N; k.p < k.end && !e; i++) {
                char t[256];
                unsigned m = ir_8(&k);
                const u8 *s = ir_get(&k, m);
                if (!s) { e = -EINVAL; break; }
                for (unsigned j = 0; j < m; j++) t[j] = s[j] ? (char)s[j] : ' ';
                t[m] = 0;
                e = bk_addfmt(b, t, i);
            }
        } else if (id == ID_NAMS) {
            while (k.p < k.end && !e) {
                char t[32];
                unsigned m = ir_8(&k);
                const u8 *s = m && m < 32 ? ir_get(&k, m) : 0;
                struct area a;
                int *v[5] = { &a.sh, &a.r0, &a.c0, &a.r1, &a.c1 };
                if (!s) { e = -EINVAL; break; }
                memcpy(t, s, m);
                t[m] = 0;
                for (int i = 0; i < 5; i++) *v[i] = (int)ir_32(&k);
                e = k.err || a.sh >= nsheets || strlen(t) != m ? -EINVAL : bk_rawname(b, t, &a);
            }
        } else if (id == ID_CLIP) {
            b->clip = ir_32(&k);
        } else if (id == ID_STYL) {
            while (k.p < k.end && !e) {
                struct style s;
                s.fmt = (u16)ir_16(&k);
                s.align = (u8)(ir_8(&k) & 3);
                s.flags = (u8)ir_8(&k);
                s.fg = ir_32(&k);
                s.bg = ir_32(&k);
                if (k.err || s.fmt >= b->nfmt) { e = -EINVAL; break; }
                e = bk_addstyle(b, &s);
            }
        } else if (id == ID_SHET) {
            char t[32];
            unsigned m = ir_8(&k);
            const u8 *s = m && m < 32 ? ir_get(&k, m) : 0;
            if (!s || ++sh >= nsheets) { e = -EINVAL; break; }
            memcpy(t, s, m);
            t[m] = 0;
            struct sheet *h;
            if (sh) { if (bk_sheet_add(b, t, sh) < 0) { e = b->err; break; } }
            else if (bk_rename(b, 0, t)) { e = b->err; break; }
            h = b->sh[sh];
            int *v[8] = { &h->cr, &h->cc, &h->ar, &h->ac, &h->top, &h->left, &h->fr, &h->fc };
            for (int i = 0; i < 8; i++) {
                int x = (int)ir_32(&k), most = i & 1 ? FX_COLS : FX_ROWS;
                *v[i] = x < 0 || x >= most ? 0 : x;
            }
            if (h->fr > 200) h->fr = 0;
            if (h->fc > 50) h->fc = 0;
        } else if (id == ID_COLW && sh >= 0) {
            while (k.p < k.end && !e) {
                int c = (int)ir_16(&k), w = (int)ir_16(&k);
                if (k.err || c >= FX_COLS) e = -EINVAL;
                else e = bk_colw(b, sh, c, w > 2000 ? 2000 : w);
            }
        } else if (id == ID_HCOL && sh >= 0) {
            while (k.p < k.end && !e) {
                int c = (int)ir_16(&k), to = (int)ir_16(&k);
                if (k.err || c > to || to >= FX_COLS) e = -EINVAL;
                for (; !e && c <= to; c = c + BK_HIDEMAX) e = bk_hidecols(b, sh, c, to - c < BK_HIDEMAX ? to : c + BK_HIDEMAX - 1, 1);
            }
        } else if (id == ID_ROWH && sh >= 0) {
            while (k.p < k.end && !e) {
                int r = (int)ir_32(&k), n = (int)ir_32(&k), v = (int)ir_16(&k);
                if (k.err || r < 0 || r >= FX_ROWS || n < 1 || n > FX_ROWS - r || !v) { e = -EINVAL; break; }
                if (v > RH_MAX) v = RH_MAX;
                e = bk_rawrowh(b->sh[sh], r + n - 1, v | RH_HAND);      /* (the room once) */
                for (int i = 0; i < n - 1 && !e; i++) b->sh[sh]->rowh[r + i] = (u8)(v | RH_HAND);
            }
        } else if (id == ID_HIDE && sh >= 0) {
            struct sheet *h = b->sh[sh];
            unsigned n = (unsigned)(k.end - k.p) / 4;
            if (h->hid || !n || n > FX_ROWS / 32) { e = -EINVAL; break; }
            if (!(h->hid = malloc(n * 4))) { e = -ENOMEM; break; }
            for (unsigned i = 0; i < n; i++) h->hid[i] = ir_32(&k);
            if (n == FX_ROWS / 32 && h->hid[n - 1] == ~0u) h->hid[n - 1] = ~0u >> 1;     /* (a last row there always is) */
            h->nhid = (int)n * 32;
        } else if (id == ID_FILT && sh >= 0) { e = filter(b->sh[sh], &k);
        } else if (id == ID_MERG && sh >= 0) {
            while (k.p < k.end && !e) {
                int m[4];
                for (int i = 0; i < 4; i++) m[i] = (int)ir_32(&k);
                e = k.err ? -EINVAL : bk_rawmerge(b->sh[sh], m);
                if (e == -ENOSPC) { bk_left++; e = 0; break; }
            }
        } else if (id == ID_RULE && sh >= 0) {
            while (k.p < k.end && !e) {
                struct area a = { sh, 0, 0, 0, 0 };
                char t[CR_TEXT];
                a.r0 = (int)ir_32(&k); a.c0 = (int)ir_32(&k); a.r1 = (int)ir_32(&k); a.c1 = (int)ir_32(&k);
                unsigned fg = ir_32(&k), bg = ir_32(&k), m = ir_8(&k);
                const u8 *s = m < CR_TEXT ? ir_get(&k, m) : 0;
                if (!s || k.err) { e = -EINVAL; break; }
                memcpy(t, s, m);
                t[m] = 0;
                e = bk_rawrule(b, &a, t, fg, bg);
            }
        } else if (id == ID_PAGE && sh >= 0) {
            struct pageset p;
            int *v[6] = { &p.r0, &p.c0, &p.r1, &p.c1, &p.h0, &p.h1 };
            for (int i = 0; i < 6; i++) *v[i] = (int)ir_32(&k);
            p.mm = (u8)ir_8(&k);
            p.flags = (u8)(ir_8(&k) & (PS_SIDE | PS_LETTER | PS_FULL));
            if (k.err || b->sh[sh]->pr || !ps_ok(&p)) { e = -EINVAL; break; }
            if (!(b->sh[sh]->pr = malloc(sizeof p))) { e = -ENOMEM; break; }
            *b->sh[sh]->pr = p;
        } else if (id == ID_CHRT && sh >= 0) {
            unsigned kind = ir_8(&k), fl = ir_8(&k), ns = ir_8(&k), tl = ir_8(&k), n = ir_16(&k);
            const u8 *t = ir_get(&k, tl), *c = ir_get(&k, n);
            if (!t || !c) { e = -EINVAL; break; }
            if (kind < CH_COLUMN || kind > CH_POINTS || ch_check(c, (int)n, (int)ns, nsheets)) { bk_left++; continue; }     /* (a later Sheet's) */
            struct chart *q = ch_new((int)kind, (int)fl, (const char *)t, (int)tl, c, (int)n, (int)ns);
            if (q) for (unsigned i = 0; i < tl; i++) if (q->d[i] < ' ') q->d[i] = ' ';
            e = q ? bk_rawchart(b->sh[sh], q) : -ENOMEM;
        } else if (id == ID_CELS && sh >= 0) e = cells(b, sh, &k, nsheets);
    }
    cut = f.err;
    if (!e && (cut || sh < 0 || sh != nsheets - 1)) e = -EINVAL;
    if (e) {
        bk_why = e == -ENOMEM ? "Not enough memory for this document" : "The document is damaged";
        bk_free(b);
        return 0;
    }
    bk_forget(b);
    b->err = 0;
    bk_settled(b);
    bk_reindex(b);
    if (b->err) { bk_why = "Not enough memory for this document"; bk_free(b); return 0; }
    b->edits = b->saved = 0;
    bk_why = "";
    return b;
}

/* ================================================================ CSV */
int csv_guess(const char *p, unsigned n)
{
    static const char seps[4] = { ',', ';', '\t', '|' };
    int best = ',', bestn = 0;
    if (n > 4096) n = 4096;
    for (int s = 0; s < 4; s++) {       /* the one that comes as often on every line of the start */
        int first = -1, k = 0, q = 0, lines = 0, same = 1;
        for (unsigned i = 0; i < n; i++) {
            if (p[i] == '"') q = !q;
            else if (!q && p[i] == seps[s]) k++;
            else if (!q && p[i] == '\n') {
                if (first < 0) first = k;
                else if (k != first && lines < 20) same = 0;
                lines++;
                k = 0;
            }
        }
        if (first < 0) first = k;
        int score = first * (same ? 4 : 1);
        if (score > bestn) { best = seps[s]; bestn = score; }
    }
    return best;
}
static int utf8ok(const u8 *p, unsigned n)
{
    for (unsigned i = 0; i < n; ) {
        int c = p[i++], k = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (k < 0) return 0;
        while (k-- > 0) if (i >= n || (p[i++] & 0xC0) != 0x80) return 0;
    }
    return 1;
}
static int plain_text(const char *s, int n)     /* 007 and a number of 20 digits stay as they are written */
{
    int i = 0, d = 0;
    if (n > 1 && s[0] == '0' && s[1] >= '0' && s[1] <= '9') return 1;
    for (; i < n; i++) if (s[i] >= '0' && s[i] <= '9') d++;
    return d > 18;
}
int csv_read(struct book *b, int sh, char *p, unsigned n, char sep)
{
    int row = 0, col = 0, r = 0, m;
    unsigned i = 0;
    char *lat = 0, point = sep == ';' ? ',' : '.';
    if (n >= 3 && (u8)p[0] == 0xEF && (u8)p[1] == 0xBB && (u8)p[2] == 0xBF) i = 3;
    if (!utf8ok((const u8 *)p + i, n - i)) {    /* Latin-1, as old programs write */
        unsigned k = 0;
        if (n > 0x3FFFFFFF || !(lat = malloc((size_t)n * 2 + 1))) return -ENOMEM;
        for (unsigned j = 0; j < n; j++) {
            u8 c = (u8)p[j];
            if (c < 0x80) lat[k++] = (char)c;
            else { lat[k++] = (char)(0xC0 | c >> 6); lat[k++] = (char)(0x80 | (c & 63)); }
        }
        p = lat;
        n = k;
        i = 0;
    }
    while (i < n && !r) {
        char *s = p + i;
        int quoted = 0;
        m = 0;
        if (p[i] == '"') {              /* (the field's text goes back over its quotes) */
            quoted = 1;
            i++;
            while (i < n) {
                if (p[i] == '"') { if (i + 1 < n && p[i + 1] == '"') i++; else { i++; break; } }
                if (m < FX_STR) s[m++] = p[i];
                i++;
            }
            while (i < n && p[i] != sep && p[i] != '\n' && p[i] != '\r') { if (m < FX_STR) s[m++] = p[i]; i++; }
        } else {
            unsigned a = i;
            while (i < n && p[i] != sep && p[i] != '\n' && p[i] != '\r') i++;
            m = (int)(i - a > FX_STR ? FX_STR : i - a);
        }
        while (m > 0 && m == FX_STR && ((u8)s[m - 1] & 0x80)) m--;      /* (a cut text ends on a whole character) */
        if (m && row < FX_ROWS && col < FX_COLS) {
            struct val v;
            int fmt = 0;
            for (int k = 0; k < m; k++) if (!s[k]) s[k] = ' ';
            if (quoted || plain_text(s, m)) v_str(&v, s, m);
            else {
                fmt = nf_input(s, m, point, &v);
                if (v.t == VT_STR && point == ',') fmt = nf_input(s, m, '.', &v);
                if (v.t == VT_STR) v_str(&v, s, m);
            }
            if (fmt) { struct style st = { 0, 0, 0, 0, 0 }; st.fmt = (u16)fmt; fmt = bk_mkstyle(b, &st); }
            r = bk_put(b, sh, row, col, &v, 0, 0, fmt > 0 ? fmt : 0);
        } else if (m && row >= FX_ROWS) r = -E2BIG;
        if (i < n && p[i] == sep) { col++; i++; if (i == n) break; continue; }
        if (i < n && p[i] == '\r') i++;
        if (i < n && p[i] == '\n') i++;
        row++;
        col = 0;
    }
    free(lat);
    return r ? r : row;
}

static int cells_text(const struct book *b, const struct area *a, char sep, const char *eol, int full, char **out)
{
    struct iffw w;                      /* (its growing buffer) */
    char *t = malloc(BK_EDITMAX), point = b->point;
    if (full && sep == ';') ((struct book *)b)->point = ',';   /* (such files have decimal commas) */
    memset(&w, 0, sizeof w);
    *out = 0;
    if (!t) { ((struct book *)b)->point = point; return -ENOMEM; }
    int first = 1;
    for (int r = a->r0; r <= a->r1; r++) {
        if (!full && bk_filtered(b->sh[a->sh], r)) continue;
        if (!full && !first) iw_put(&w, eol, (unsigned)strlen(eol));
        first = 0;
        for (int c = a->c0; c <= a->c1; c++) {
            const struct cell *k = bk_cell(b, a->sh, r, c);
            if (c > a->c0) iw_8(&w, (u8)sep);
            if (!k || k->v.t == VT_EMPTY) continue;
            int n;
            const char *s = t;
            if (k->v.t == VT_STR) { s = k->v.s; n = k->v.len; }
            else if (full && k->v.t == VT_NUM) { struct cell x = *k; x.f = 0; n = bk_edit_text(b, &x, t, BK_EDITMAX); }
            else n = bk_shown(b, k, t, 1000, 0);
            int q = 0;
            for (int i = 0; i < n && !q; i++) q = s[i] == sep || s[i] == '"' || s[i] == '\n' || s[i] == '\r';
            if (n && (s[0] == ' ' || s[n - 1] == ' ')) q = full;
            if (k->v.t == VT_STR && full && !q) {       /* a text that would be read as a number keeps its quotes */
                struct val v;
                nf_input(s, n, sep == ';' ? ',' : '.', &v);
                q = v.t != VT_STR;
            }
            if (!q) { iw_put(&w, s, (unsigned)n); continue; }
            iw_8(&w, '"');
            for (int i = 0; i < n; i++) { if (s[i] == '"') iw_8(&w, '"'); iw_8(&w, (u8)s[i]); }
            iw_8(&w, '"');
        }
        if (full) iw_put(&w, eol, (unsigned)strlen(eol));
    }
    free(t);
    ((struct book *)b)->point = point;
    unsigned len = w.n;
    iw_8(&w, 0);
    if (w.err || len > 0x7FFFFFFF) { free(w.p); return -ENOMEM; }
    *out = (char *)w.p;
    return (int)len;
}
int csv_write(const struct book *b, int sh, char sep, char **out)
{
    struct area a = { sh, 0, 0, 0, 0 };
    int rows, cols;
    bk_extent(b, sh, &rows, &cols);
    a.r1 = rows - 1;
    a.c1 = cols - 1;
    return cells_text(b, &a, sep, "\r\n", 1, out);
}
int bk_tsv(const struct book *b, const struct area *a, char **out)
{
    struct area u = *a;
    int rows, cols;
    bk_extent(b, a->sh, &rows, &cols);
    if (u.r1 >= rows) u.r1 = rows > u.r0 ? rows - 1 : u.r0;
    if (u.c1 >= cols) u.c1 = cols > u.c0 ? cols - 1 : u.c0;
    return cells_text(b, &u, '\t', "\n", 0, out);
}
