/* SPDX-License-Identifier: GPL-2.0-only */
/* The formula engine's functions (fx.h), as Excel's by name and by what they answer. The table's order is the byte
 * code's numbers: only added to. */
#include "fxin.h"

void fx_r16(struct dec *d)          /* before cutting to whole numbers: 0.99...9 of 18 nines is 1 */
{
    if (d->e < 0 && d->m >> 53) { int k = dec_ndig(d->m); if (k > 16) dec_round(d, 16 - k - d->e, 0); }
}
int fx_whole(const struct val *v) { struct dec d = v->d; fx_r16(&d); return dec_trunc(&d); }

/* ================================================================ all the values of the arguments */
void fx_each_init(struct each *e, struct fxctx *x, struct val *a, int n) { e->x = x; e->a = a; e->n = n; e->k = 0; e->in = 0; }
/* the next value (the empty ones of areas skipped) -> 0 at the end; e->in: it is an area's cell */
const struct val *fx_each_next(struct each *e)
{
    for (;;) {
        if (e->in) {
            while (e->c <= e->ar.c1) {
                const struct sheet *s = e->x->b->sh[e->ar.sh];
                if (e->c >= s->ncol) break;
                const struct column *col = &s->col[e->c];
                while (e->r <= e->ar.r1) {
                    int ci = e->r / CHUNK;
                    if (ci >= col->n) break;
                    const struct chunk *ch = col->ch[ci];
                    if (!ch || !ch->used) { e->r = (ci + 1) * CHUNK; continue; }
                    const struct val *v = &ch->c[e->r % CHUNK].v;
                    e->r++;
                    if (v->t != VT_EMPTY) return v;
                }
                e->c++;
                e->r = e->ar.r0;
            }
            e->in = 0;
        }
        if (e->k >= e->n) return 0;
        struct val *v = &e->a[e->k++];
        if (v->t == VT_AREA) {
            if (!fx_area(v->p, e->x->sh, &e->ar) || fx_waits(e->x, v->p)) { v_err(&e->one, E_REF); return &e->one; }
            e->in = 1;
            e->r = e->ar.r0;
            e->c = e->ar.c0;
            continue;
        }
        return v;
    }
}
/* the next number for a sum -> 1, 0 the end, -E_* an error. An area's texts and yes/no are not counted, an argument's
 * are converted */
int fx_each_num(struct each *e, struct val *o)
{
    const struct val *v;
    while ((v = fx_each_next(e))) {
        if (v->t == VT_NUM) { *o = *v; return 1; }
        if (v->t == VT_ERR) return -v->i;
        if (e->in || v->t == VT_EMPTY) continue;
        *o = *v;
        int r = fx_num(e->x, o);
        return r ? -r : 1;
    }
    return 0;
}
/* an area's numbers added: the shortest way, down the columns -> 0, -E_*; *k counts them */
static int add_area(struct fxctx *x, const struct val *v, struct dec *sum, int *k)
{
    struct area a;
    if (v->p[0] == OP_REFR) {           /* one cell */
        fx_ref(v->p + 1, x->sh, &a.sh, &a.r0, &a.c0);
        const struct cell *q = a.sh < 0 ? 0 : bk_cell(x->b, a.sh, a.r0, a.c0);
        if (!q) return a.sh < 0 ? -E_REF : 0;
        if (fx_dirty(x, q)) return -E_CYCLE;
        if (q->v.t == VT_ERR) return -q->v.i;
        return q->v.t != VT_NUM ? 0 : (++*k, dec_add(sum, &q->v.d) ? -E_NUM : 0);
    }
    if (!fx_area(v->p, x->sh, &a) || (x->hp == v->p && fx_waits(x, v->p))) return -E_REF;      /* (waited here before: looked at first) */
    const struct sheet *s = x->b->sh[a.sh];
    if (a.r0 == a.r1) {                 /* cells beside each other: one of each column */
        int i = (int)((unsigned)a.r0 / CHUNK), o = bk_off[(unsigned)a.r0 % CHUNK], m = (a.c1 < s->ncol ? a.c1 : s->ncol - 1) - a.c0;
        for (const struct column *col = &s->col[a.c0]; m >= 0; m--, col++) {
            const struct chunk *h = i < col->n ? col->ch[i] : 0;
            if (!h) continue;
#ifdef __mc68000__
            const struct cell *q = (const struct cell *)((const char *)h->c + o);
#else
            const struct cell *q = &h->c[(unsigned)a.r0 % CHUNK];
            (void)o;
#endif
            if (h->dirty && fx_dirty(x, q)) return -E_CYCLE;
            if (q->v.t == VT_NUM) { ++*k; if (dec_add_in(sum, &q->v.d)) return -E_NUM; }
            else if (q->v.t == VT_ERR) return -q->v.i;
        }
        return 0;
    }
    int i0 = (int)((unsigned)a.r0 / CHUNK), i1 = (int)((unsigned)a.r1 / CHUNK), n = (a.c1 < s->ncol ? a.c1 : s->ncol - 1) - a.c0;
    for (const struct column *col = &s->col[a.c0]; n >= 0; n--, col++)
        for (int i = i0; i <= i1 && i < col->n; i++) {
            const struct chunk *h = col->ch[i];
            if (!h || !h->used) continue;
            if (h->dirty && fx_waits(x, v->p)) return -E_CYCLE;
            const struct cell *q = CELL_AT(h, i == i0 ? (unsigned)a.r0 % CHUNK : 0), *e = CELL_AT(h, i == i1 ? (unsigned)a.r1 % CHUNK : CHUNK - 1);
            for (; q <= e; q++) {
                if (q->v.t == VT_NUM) { ++*k; if (dec_add_in(sum, &q->v.d)) return -E_NUM; }
                else if (q->v.t == VT_ERR) return -q->v.i;
            }
        }
    return 0;
}
int fx_area_of(struct fxctx *x, const struct val *v, struct area *a) { return v->t == VT_AREA && fx_area(v->p, x->sh, a); }
void fx_at(struct fxctx *x, const struct area *a, int r, int c, struct val *v)
{
    const struct cell *k = bk_cell(x->b, a->sh, a->r0 + r, a->c0 + c);
    if (!k) v_empty(v);
    else if (fx_dirty(x, k)) v_err(v, E_CYCLE);
    else *v = k->v;
}
/* the rows of an area worth looking at: past the sheet's last one they are all empty */
int fx_rows_used(struct fxctx *x, const struct area *a)
{
    int most = 0;
    const struct sheet *s = x->b->sh[a->sh];
    for (int c = a->c0; c <= a->c1 && c < s->ncol; c++) if (s->col[c].n * CHUNK > most) most = s->col[c].n * CHUNK;
    int r = (a->r1 < most ? a->r1 + 1 : most) - a->r0;
    return r < 0 ? 0 : r;
}

/* ================================================================ sums */
static int total(struct fxctx *x, struct val *a, int n, struct val *out)        /* -> how many, -1: out is an error */
{
    int k = 0;
    v_int(out, 0);
    for (int i = 0; i < n; i++) {
        int e;
        if (a[i].t == VT_AREA) e = add_area(x, &a[i], &out->d, &k);
        else if (a[i].t == VT_EMPTY) continue;
        else if (!(e = -fx_num(x, &a[i]))) { k++; e = dec_add(&out->d, &a[i].d) ? -E_NUM : 0; }
        if (e) { v_err(out, -e); return -1; }
    }
    return k;
}
FN(f_sum) { total(x, a, n, out); }
FN(f_product)
{
    struct each e;
    struct val v;
    int r, any = 0;
    v_int(out, 1);
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) { any = 1; if ((r = dec_mul(&out->d, &v.d))) ERR(E_NUM); }
    if (r < 0) v_err(out, -r);
    else if (!any) v_int(out, 0);
}
FN(f_average)
{
    int k = total(x, a, n, out);
    if (!k) ERR(E_DIV0);
    if (k < 0) return;
    struct dec d = dec_of(k);
    DONE(dec_div(&out->d, &d));
}
static void minmax(struct fxctx *x, struct val *a, int n, struct val *out, int s)
{
    struct each e;
    struct val v;
    int r, any = 0;
    v_int(out, 0);
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) if (!any++ || dec_cmp(&v.d, &out->d) == s) *out = v;
    if (r < 0) v_err(out, -r);
}
FN(f_min) { minmax(x, a, n, out, -1); }
FN(f_max) { minmax(x, a, n, out, 1); }
FN(f_count)
{
    struct each e;
    const struct val *v;
    int k = 0;
    fx_each_init(&e, x, a, n);
    while ((v = fx_each_next(&e))) {
        if (v->t == VT_NUM) k++;
        else if (!e.in && v->t != VT_ERR) { struct val t = *v; if (!fx_num(x, &t)) k++; }
    }
    v_int(out, k);
}
FN(f_counta)
{
    struct each e;
    int k = 0;
    fx_each_init(&e, x, a, n);
    while (fx_each_next(&e)) k++;
    v_int(out, k);
}
/* SUBTOTAL(what, areas): 1-11 pass over the rows a filter hides, 101-111 over all that are not shown; cells that are
 * SUBTOTALs themselves are not counted twice */
FN(f_subtotal)
{
    struct each e;
    const struct val *v;
    struct dec sum = dec_of(0), mean = sum, d;
    int k = 0, any = 0, all, what;
    if (a[0].t == VT_ERR) ERR(a[0].i);
    int er = fx_num(x, &a[0]);
    if (er) ERR(er);
    what = all = fx_whole(&a[0]);
    if (all > 100) what -= 100;
    if (what < 1 || what > 11) ERR(E_VALUE);
    for (int i = 1; i < n; i++) if (a[i].t != VT_AREA) ERR(a[i].t == VT_ERR ? a[i].i : E_VALUE);
    v_int(out, what == 6);
    for (int pass = what == 7 || what == 8 || what == 10 || what == 11 ? 0 : 1; pass < 2; pass++) {
        k = any = 0;
        fx_each_init(&e, x, a + 1, n - 1);
        while ((v = fx_each_next(&e))) {
            if (x->stop) return;
            if (!e.in) ERR(v->i);
            const struct sheet *s = x->b->sh[e.ar.sh];
            const struct cell *q = (const struct cell *)v;      /* (its value comes first) */
            if (s->nhid && (all > 100 ? bk_ishid(s, e.r - 1) : bk_filtered(s, e.r - 1))) continue;
            if (q->f) {
                int own = 0;
                for (int i = 0; i < q->f->len && !own; i += fx_toklen(q->f->code + i)) own = q->f->code[i] == OP_FN && fx_fn[q->f->code[i + 1]].flags & FNF_HID;
                if (own) continue;
            }
            any++;
            if (v->t == VT_ERR && what != 2 && what != 3) ERR(v->i);
            if (v->t != VT_NUM) continue;
            k++;
            if (!pass) { if (dec_add(&sum, &v->d)) ERR(E_NUM); continue; }
            switch (what) {
            case 4: case 5: if (k == 1 || dec_cmp(&v->d, &out->d) == (what == 4 ? 1 : -1)) *out = *v; break;
            case 6: if (dec_mul(&out->d, &v->d)) ERR(E_NUM); break;
            case 1: case 9: if (dec_add(&out->d, &v->d)) ERR(E_NUM); break;
            case 7: case 8: case 10: case 11:
                d = v->d;
                if (dec_sub(&d, &mean) || dec_mul(&d, &d) || dec_add(&out->d, &d)) ERR(E_NUM);
            }
        }
        d = dec_of(k);
        if (!pass && k) { mean = sum; dec_div(&mean, &d); }
    }
    switch (what) {
    case 1: if (!k) ERR(E_DIV0); DONE(dec_div(&out->d, &d)); break;
    case 2: v_int(out, k); break;
    case 3: v_int(out, any); break;
    case 6: if (!k) v_int(out, 0); break;
    case 7: case 8: case 10: case 11:
        d = dec_of(k - (what == 7 || what == 10));
        if (!d.m || !k) ERR(E_DIV0);
        dec_div(&out->d, &d);
        if (what < 9) dec_sqrt(&out->d);
    }
}
FN(f_countblank)
{
    struct area r;
    struct each e;
    const struct val *v;
    if (!fx_area_of(x, &a[0], &r)) ERR(E_VALUE);
    (void)n;
    v_int(out, r.r1 - r.r0 + 1);
    struct dec w = dec_of(r.c1 - r.c0 + 1);
    dec_mul(&out->d, &w);
    int k = 0;
    fx_each_init(&e, x, a, 1);
    while ((v = fx_each_next(&e))) if (v->t != VT_STR || v->len) k++;
    w = dec_of(k);
    dec_sub(&out->d, &w);
}
FN(f_sumproduct)
{
    struct area r[32], *q = r;
    if (n > 32) ERR(E_VALUE);
    for (int i = 0; i < n; i++) {
        if (a[i].t != VT_AREA) r[i] = (struct area){ -1, 0, 0, 0, 0 };          /* (one value) */
        else if (!fx_area_of(x, &a[i], &r[i])) ERR(E_REF);
        if (r[i].r1 - r[i].r0 != q->r1 - q->r0 || r[i].c1 - r[i].c0 != q->c1 - q->c0) ERR(E_VALUE);
    }
    int rows = q->sh < 0 ? 1 : fx_rows_used(x, q);
    v_int(out, 0);
    for (int c = 0; c <= q->c1 - q->c0; c++)
        for (int k = 0; k < rows; k++) {
            struct val p, v;
            if (q->sh < 0) p = a[0]; else fx_at(x, q, k, c, &p);
            for (int i = 1; i < n && p.t == VT_NUM; i++) {
                if (r[i].sh < 0) v = a[i]; else fx_at(x, &r[i], k, c, &v);
                if (v.t == VT_NUM) { if (dec_mul(&p.d, &v.d)) ERR(E_NUM); }
                else p = v;
            }
            if (p.t == VT_ERR) ERR(p.i);
            if (p.t == VT_NUM && dec_add(&out->d, &p.d)) ERR(E_NUM);
        }
}
/* the numbers in order: heap sort (no recursion, no worst case) */
static void sift(struct dec *v, int i, int n)
{
    for (;;) {
        int k = 2 * i + 1;
        if (k >= n) return;
        if (k + 1 < n && dec_cmp(&v[k + 1], &v[k]) > 0) k++;
        if (dec_cmp(&v[k], &v[i]) <= 0) return;
        struct dec t = v[i];
        v[i] = v[k];
        v[k] = t;
        i = k;
    }
}
/* the arguments' numbers in the formula's memory, as they come -> 0: none (*err 0), or *err */
struct dec *fx_numbers(struct fxctx *x, struct val *a, int n, int *count, int *err)
{
    struct each e;
    struct val v;
    int k = 0, r;
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) k++;
    *err = r < 0 ? -r : 0;
    *count = k;
    if (r < 0 || !k) return 0;
    struct dec *t = k > 100000 ? 0 : fx_tmp(x->b, (unsigned)k * sizeof *t);
    if (!t) { *err = E_MEM; return 0; }
    k = 0;
    fx_each_init(&e, x, a, n);
    while (fx_each_num(&e, &v) > 0) t[k++] = v.d;
    return t;
}
struct dec *fx_sorted(struct fxctx *x, struct val *a, int n, int *count, int *err)
{
    struct dec *t = fx_numbers(x, a, n, count, err);
    int k = *count;
    if (!t) return 0;
    for (int i = k / 2 - 1; i >= 0; i--) sift(t, i, k);
    for (int i = k - 1; i > 0; i--) { struct dec s = t[0]; t[0] = t[i]; t[i] = s; sift(t, 0, i); }
    return t;
}
FN(f_median)
{
    int k, e;
    struct dec *t = fx_sorted(x, a, n, &k, &e);
    if (!t) ERR(e ? e : E_NUM);
    out->d = t[k / 2];
    out->t = VT_NUM;
    if (!(k & 1)) { struct dec h = { 5, -1, 0, 0 }; dec_add(&out->d, &t[k / 2 - 1]); dec_mul(&out->d, &h); }
}
static void nth(struct fxctx *x, struct val *a, struct val *out, int large)
{
    int k, e;
    INT(1, i);
    struct dec *t = fx_sorted(x, a, 1, &k, &e);
    if (!t) ERR(e ? e : E_NUM);
    if (i < 1 || i > k) ERR(E_NUM);
    out->d = t[large ? k - i : i - 1];
    out->t = VT_NUM;
}
FN(f_large) { (void)n; nth(x, a, out, 1); }
FN(f_small) { (void)n; nth(x, a, out, 0); }

/* ================================================================ criteria: SUMIF and its family */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int wild(const char *p, int pn, const char *s, int sn)     /* * and ? and ~*, the whole text, without case */
{
    int i = 0, j = 0, star = -1, back = 0;
    while (j < sn) {
        if (i < pn && p[i] == '*') { star = ++i; back = j; continue; }
        int lit = i + 1 < pn && p[i] == '~', c = i < pn ? (u8)p[i + lit] : -1;
        if (i < pn && ((!lit && c == '?') || lower(c) == lower((u8)s[j]))) {
            i += 1 + lit;
            j++;
            while (c == '?' && !lit && j < sn && ((u8)s[j] & 0xC0) == 0x80) j++;
            continue;
        }
        if (star < 0) return 0;
        i = star;
        j = ++back;
    }
    while (i < pn && p[i] == '*') i++;
    return i == pn;
}
static int has_wild(const char *s, int n) { for (int i = 0; i < n; i++) if (s[i] == '*' || s[i] == '?' || s[i] == '~') return 1; return 0; }
void fx_crit(const char *s, int n, char point, struct crit *c)
{
    int k = 0;
    c->op = OP_EQ;
    c->wild = 0;
    if (n > 1 && s[0] == '<' && s[1] == '>') { c->op = OP_NE; k = 2; }
    else if (n > 1 && s[0] == '<' && s[1] == '=') { c->op = OP_LE; k = 2; }
    else if (n > 1 && s[0] == '>' && s[1] == '=') { c->op = OP_GE; k = 2; }
    else if (n && s[0] == '<') { c->op = OP_LT; k = 1; }
    else if (n && s[0] == '>') { c->op = OP_GT; k = 1; }
    else if (n && s[0] == '=') k = 1;
    nf_input(s + k, n - k, point, &c->v);
    if (c->v.t == VT_STR) c->wild = has_wild(c->v.s, c->v.len);
    if (n == k) v_empty(&c->v);
}
static void crit_make(struct fxctx *x, struct val *v, struct crit *c)
{
    fx_deref(x, v);
    if (v->t == VT_STR) { fx_crit(v->s, v->len, x->b->point, c); return; }
    c->op = OP_EQ;
    c->wild = 0;
    c->v = *v;
}
int fx_crit_ok(const struct crit *c, const struct val *v)
{
    if (c->v.t == VT_EMPTY) return c->op == OP_NE ? v->t != VT_EMPTY : v->t == VT_EMPTY || (v->t == VT_STR && !v->len);
    int same = v->t == c->v.t;
    if (c->op == OP_EQ || c->op == OP_NE) {
        int eq = same && (c->wild ? wild(c->v.s, c->v.len, v->s, v->len) : v->t == VT_ERR ? v->i == c->v.i : !fx_cmp(v, &c->v));
        return eq == (c->op == OP_EQ);
    }
    if (!same || v->t == VT_ERR) return 0;
    int k = fx_cmp(v, &c->v);
    return c->op == OP_LT ? k < 0 : c->op == OP_GT ? k > 0 : c->op == OP_LE ? k <= 0 : k >= 0;
}
/* the cells where every (area, criterion) of a[] holds: counted, and sum's cells there added. what: 0 count, 1 sum, 2 mean */
static void ifs(struct fxctx *x, struct val *sum, struct val *a, int pairs, int what, struct val *out)
{
    struct area ar[32], sa = { 0, 0, 0, 0, 0 }, *q = ar;
    struct crit c[32];
    int k = 0, needall = 0;
    if (pairs < 1 || pairs > 32) ERR(E_VALUE);
    for (int i = 0; i < pairs; i++) {
        if (!fx_area_of(x, &a[2 * i], &ar[i])) ERR(E_VALUE);
        if (ar[i].r1 - ar[i].r0 != q->r1 - q->r0 || ar[i].c1 - ar[i].c0 != q->c1 - q->c0) ERR(E_VALUE);
        crit_make(x, &a[2 * i + 1], &c[i]);
        struct val none;
        v_empty(&none);
        if (!i && fx_crit_ok(&c[0], &none)) needall = 1;       /* (empty cells count: every row is looked at) */
    }
    if (sum && !fx_area_of(x, sum, &sa)) ERR(E_VALUE);
    int rows = fx_rows_used(x, q);
    v_int(out, 0);
    if (needall && !what && pairs == 1) {   /* the empty rows below: counted without a look */
        struct dec w = dec_of(q->r1 - q->r0 + 1 - rows), h = dec_of(q->c1 - q->c0 + 1);
        dec_mul(&w, &h);
        dec_add(&out->d, &w);
    }
    for (int cc = 0; cc <= q->c1 - q->c0; cc++)
        for (int r = 0; r < rows; r++) {
            struct val v;
            int ok = 1;
            for (int i = 0; i < pairs && ok; i++) { fx_at(x, &ar[i], r, cc, &v); ok = fx_crit_ok(&c[i], &v); }
            if (!ok) continue;
            if (what) {
                if (sa.r0 + r >= FX_ROWS || sa.c0 + cc >= FX_COLS) continue;
                fx_at(x, &sa, r, cc, &v);
                if (v.t == VT_ERR) ERR(v.i);
                if (v.t != VT_NUM) continue;
                if (dec_add(&out->d, &v.d)) ERR(E_NUM);
            }
            k++;
        }
    struct dec d = dec_of(k);
    if (!what) dec_add(&out->d, &d);
    if (what == 2) { int e = dec_div(&out->d, &d); if (e || !k) v_err(out, E_DIV0); }
}
FN(f_countif) { (void)n; ifs(x, 0, a, 1, 0, out); }
FN(f_countifs) { if (n & 1) ERR(E_VALUE); ifs(x, 0, a, n / 2, 0, out); }
FN(f_sumif) { ifs(x, n > 2 ? &a[2] : &a[0], a, 1, 1, out); }
FN(f_averageif) { ifs(x, n > 2 ? &a[2] : &a[0], a, 1, 2, out); }
FN(f_sumifs) { if (!(n & 1)) ERR(E_VALUE); ifs(x, &a[0], a + 1, n / 2, 1, out); }
FN(f_averageifs) { if (!(n & 1)) ERR(E_VALUE); ifs(x, &a[0], a + 1, n / 2, 2, out); }

/* ================================================================ yes and no */
static void logic(struct fxctx *x, struct val *a, int n, struct val *out, int what)     /* 0 and, 1 or, 2 xor */
{
    struct each e;
    const struct val *v;
    int all = 1, any = 0, odd = 0, k = 0;
    fx_each_init(&e, x, a, n);
    while ((v = fx_each_next(&e))) {
        struct val t = *v;
        if (t.t == VT_ERR) ERR(t.i);
        if (e.in && t.t == VT_STR) continue;
        int r = fx_boolv(x, &t);
        if (r) ERR(r);
        k++;
        all &= t.i;
        any |= t.i;
        odd ^= t.i;
    }
    if (!k) ERR(E_VALUE);
    v_bool(out, what == 0 ? all : what == 1 ? any : odd);
}
FN(f_and) { logic(x, a, n, out, 0); }
FN(f_or) { logic(x, a, n, out, 1); }
FN(f_xor) { logic(x, a, n, out, 2); }
FN(f_not) { (void)n; int e = fx_boolv(x, &a[0]); if (e) ERR(e); v_bool(out, !a[0].i); }
FN(f_true) { UNUSED; v_bool(out, 1); }
FN(f_false) { UNUSED; v_bool(out, 0); }
FN(f_na) { UNUSED; v_err(out, E_NA); }
FN(f_ifs)
{
    for (int i = 0; i + 1 < n; i += 2) {
        int e = fx_boolv(x, &a[i]);
        if (e) ERR(e);
        if (a[i].i) { *out = a[i + 1]; return; }
    }
    v_err(out, E_NA);
}
FN(f_switch)
{
    fx_deref(x, &a[0]);
    if (a[0].t == VT_ERR) { *out = a[0]; return; }
    int i = 1;
    for (; i + 1 < n; i += 2) {
        fx_deref(x, &a[i]);
        if (a[i].t != VT_ERR && !fx_cmp(&a[0], &a[i])) { *out = a[i + 1]; return; }
    }
    if (i < n) *out = a[i];
    else v_err(out, E_NA);
}
FN(f_choose)
{
    if (a[0].t == VT_ERR) ERR(a[0].i);
    INT(0, i);
    if (i < 1 || i >= n) ERR(E_VALUE);
    *out = a[i];
}

/* ================================================================ numbers */
static void rnd(struct fxctx *x, struct val *a, int n, struct val *out, int mode)
{
    NUM(0);
    OPT(1, p, 0);
    *out = a[0];
    if (mode) fx_r16(&out->d);
    DONE(dec_round(&out->d, p, mode));
}
FN(f_round) { rnd(x, a, n, out, 0); }
FN(f_rounddown) { rnd(x, a, n, out, 1); }
FN(f_roundup) { rnd(x, a, n, out, 2); }
FN(f_int) { rnd(x, a, n, out, 3); }
FN(f_abs) { (void)n; NUM(0); *out = a[0]; out->neg = 0; }
FN(f_sign) { (void)n; NUM(0); v_int(out, a[0].m ? (a[0].neg ? -1 : 1) : 0); }
FN(f_mod)
{
    (void)n;
    NUM(0);
    NUM(1);
    if (!a[1].m) ERR(E_DIV0);
    struct dec q = a[0].d;
    if (dec_div(&q, &a[1].d)) ERR(E_NUM);
    fx_r16(&q);
    dec_round(&q, 0, 3);
    if (dec_mul(&q, &a[1].d)) ERR(E_NUM);
    *out = a[0];
    DONE(dec_sub(&out->d, &q));
}
#define FN1(name, call) FN(name) { (void)n; NUM(0); *out = a[0]; DONE(call(&out->d)); }
FN1(f_sqrt, dec_sqrt)
FN1(f_exp, dec_exp)
FN1(f_ln, dec_ln)
FN1(f_sin, dec_sin)
FN1(f_cos, dec_cos)
FN1(f_tan, dec_tan)
FN1(f_atan, dec_atan)
static void asn(struct fxctx *x, struct val *a, struct val *out, int cosine)
{
    NUM(0);
    struct dec one = dec_of(1), r = a[0].d, h = dec_pi, two = dec_of(2);
    dec_mul(&r, &a[0].d);
    if (dec_cmp(&r, &one) > 0) ERR(E_NUM);
    dec_div(&h, &two);
    dec_sub(&one, &r);
    dec_sqrt(&one);
    *out = a[0];
    if (!one.m) { h.neg = a[0].neg; h.t = VT_NUM; out->d = h; }
    else { dec_div(&out->d, &one); dec_atan(&out->d); }
    if (cosine) { h.neg = 0; dec_sub(&h, &out->d); h.t = VT_NUM; out->d = h; }
}
FN(f_asin) { (void)n; asn(x, a, out, 0); }
FN(f_acos) { (void)n; asn(x, a, out, 1); }
FN(f_pi) { UNUSED; out->d = dec_pi; out->t = VT_NUM; }
FN(f_power) { (void)n; NUM(0); NUM(1); if (!a[0].m && !a[1].m) ERR(E_NUM); *out = a[0]; DONE(dec_pow(&out->d, &a[1].d)); }
static int exact_log(const struct dec *a, const struct dec *b, struct val *out)    /* a whole power of the base: exact */
{
    int k = dec_trunc(&out->d);
    struct dec h = { 5, -1, 0, 0 }, r = out->d;
    r.neg = 0;
    dec_add(&r, &h);
    k = out->neg ? -dec_trunc(&r) : dec_trunc(&r);
    if (k < -9999 || k > 9999) return 0;
    struct dec p = *b;
    if (dec_powi(&p, k) || dec_cmp(&p, a)) return 0;
    v_int(out, k);
    return 1;
}
FN(f_log)
{
    NUM(0);
    struct val b;
    if (n > 1) { NUM(1); b = a[1]; } else v_int(&b, 10);
    if (!b.m || b.neg) ERR(E_NUM);
    *out = a[0];
    struct dec l = b.d;
    int e = dec_ln(&out->d);
    if (!e) e = dec_ln(&l);
    if (!e) e = dec_div(&out->d, &l);
    if (e) ERR(fx_decerr(e));
    exact_log(&a[0].d, &b.d, out);
}
FN(f_log10) { (void)n; f_log(x, a, 1, out); }
static void multiple(struct fxctx *x, struct val *a, int n, struct val *out, int mode)
{
    NUM(0);
    struct val s;
    v_int(&s, 1);
    if (n > 1) { NUM(1); s = a[1]; }
    if (!s.m) { v_int(out, 0); return; }
    if (s.neg && !a[0].neg && a[0].m) ERR(E_NUM);
    s.neg = 0;                          /* (a negative step only turns the direction: Excel's old functions) */
    if (n > 1 && a[1].neg) mode = mode == 4 ? 3 : 4;
    *out = a[0];
    int e = dec_div(&out->d, &s.d);
    fx_r16(&out->d);
    if (!e) e = dec_round(&out->d, 0, mode);
    if (!e) e = dec_mul(&out->d, &s.d);
    DONE(e);
}
FN(f_ceiling) { multiple(x, a, n, out, 4); }
FN(f_floor) { multiple(x, a, n, out, 3); }
static unsigned rnd32(struct book *b)
{
    unsigned r = b->rnd ? b->rnd : 0x5EED127u;
    r ^= r << 13;
    r ^= r >> 17;
    r ^= r << 5;
    return b->rnd = r;
}
FN(f_rand)
{
    UNUSED;
    unsigned hi = rnd32(x->b) % 1000000000u, lo = rnd32(x->b) % 1000000000u;
    out->m = (u64)hi * 1000000000u + lo;
    out->d.e = -18;
    out->neg = 0;
    out->t = VT_NUM;
    dec_strip(&out->d);
}
FN(f_randbetween)
{
    INT(0, lo);
    INT(1, hi);
    if (hi < lo) ERR(E_NUM);
    struct val u;
    f_rand(x, a, n, &u);
    v_int(out, hi);
    struct dec l = dec_of(lo), one = dec_of(1);
    dec_sub(&out->d, &l);
    dec_add(&out->d, &one);
    dec_mul(&out->d, &u.d);
    dec_round(&out->d, 0, 1);
    dec_add(&out->d, &l);
}

/* ================================================================ text */
static int chars(const char *s, int n) { int k = 0; for (int i = 0; i < n; i++) k += ((u8)s[i] & 0xC0) != 0x80; return k; }
static int skip(const char *s, int n, int k)    /* where the character k (from 0) starts */
{
    int i = 0;
    while (i < n && k > 0) { i++; while (i < n && ((u8)s[i] & 0xC0) == 0x80) i++; k--; }
    return i;
}
static char *copy(struct fxctx *x, struct val *out, int n)      /* room for a text of n bytes, set as the answer */
{
    if (n > FX_STR) { v_err(out, E_VALUE); return 0; }
    char *t = fx_tmp(x->b, (unsigned)n + 1);
    if (!t) { v_err(out, E_MEM); return 0; }
    t[n] = 0;
    v_str(out, t, n);
    return t;
}
static void part(struct fxctx *x, const struct val *s, int from, int to, struct val *out)
{
    char *t = copy(x, out, to - from);
    if (t) memcpy(t, s->s + from, (size_t)(to - from));
}
FN(f_len) { (void)n; STR(0); v_int(out, chars(a[0].s, a[0].len)); }
FN(f_left) { STR(0); OPT(1, k, 1); if (k < 0) ERR(E_VALUE); part(x, &a[0], 0, skip(a[0].s, a[0].len, k), out); }
FN(f_right)
{
    STR(0);
    OPT(1, k, 1);
    if (k < 0) ERR(E_VALUE);
    int m = chars(a[0].s, a[0].len);
    part(x, &a[0], skip(a[0].s, a[0].len, m > k ? m - k : 0), a[0].len, out);
}
FN(f_mid)
{
    (void)n;
    STR(0);
    INT(1, from);
    INT(2, k);
    if (from < 1 || k < 0) ERR(E_VALUE);
    int i = skip(a[0].s, a[0].len, from - 1);
    part(x, &a[0], i, i + skip(a[0].s + i, a[0].len - i, k), out);
}
static void casing(struct fxctx *x, struct val *a, struct val *out, int what)   /* 0 lower, 1 upper, 2 proper */
{
    STR(0);
    int m = a[0].len, word = 0;
    char *t = copy(x, out, m);
    if (!t) return;
    for (int i = 0; i < m; i++) {
        int c = (u8)a[0].s[i], two = c == 0xC3 && i + 1 < m, d = two ? (u8)a[0].s[i + 1] : c;
        int lo = two ? (d >= 0xA0 && d <= 0xBE && d != 0xB7) : (d >= 'a' && d <= 'z');
        int hi = two ? (d >= 0x80 && d <= 0x9E && d != 0x97) : (d >= 'A' && d <= 'Z');
        int up = what == 2 ? !word : what;
        if (up && lo) d -= 32;
        else if (!up && hi) d += 32;
        if (two) t[i++] = (char)c;
        t[i] = (char)d;
        word = lo || hi || c >= 0x80 || (c == '\'' && word);
    }
}
FN(f_lower) { (void)n; casing(x, a, out, 0); }
FN(f_upper) { (void)n; casing(x, a, out, 1); }
FN(f_proper) { (void)n; casing(x, a, out, 2); }
FN(f_trim)
{
    (void)n;
    STR(0);
    char *t = copy(x, out, a[0].len);
    if (!t) return;
    int k = 0;
    for (int i = 0; i < a[0].len; i++) if (a[0].s[i] != ' ' || (k && t[k - 1] != ' ')) t[k++] = a[0].s[i];
    while (k && t[k - 1] == ' ') k--;
    t[k] = 0;
    out->len = (short)k;
}
static void find(struct fxctx *x, struct val *a, int n, struct val *out, int nocase)
{
    STR(0);
    STR(1);
    OPT(2, from, 1);
    const char *s = a[1].s;
    int m = a[0].len, len = a[1].len;
    if (from < 1 || from > chars(s, len) + 1) ERR(E_VALUE);
    int w = nocase && has_wild(a[0].s, m);
    for (int i = skip(s, len, from - 1); i <= len - (w ? 0 : m); i++) {
        if (i < len && ((u8)s[i] & 0xC0) == 0x80) continue;
        int k = 0;
        if (w) {                        /* a match anywhere from here: the shortest that fits */
            for (k = 0; k <= len - i && !wild(a[0].s, m, s + i, k); k++) ;
            if (k > len - i) continue;
        } else {
            while (k < m && (nocase ? lower((u8)s[i + k]) == lower((u8)a[0].s[k]) : s[i + k] == a[0].s[k])) k++;
            if (k < m) continue;
        }
        v_int(out, chars(s, i) + 1);
        return;
    }
    v_err(out, E_VALUE);
}
FN(f_find) { find(x, a, n, out, 0); }
FN(f_search) { find(x, a, n, out, 1); }
FN(f_substitute)
{
    STR(0);
    STR(1);
    STR(2);
    OPT(3, which, 0);
    if (n > 3 && which < 1) ERR(E_VALUE);
    const struct val *s = &a[0], *o = &a[1], *r = &a[2];
    if (!o->len) { *out = *s; return; }
    for (int pass = 0, len = 0; pass < 2; pass++) {
        char *t = 0;
        if (pass && !(t = copy(x, out, len))) return;
        int k = 0, seen = 0;
        for (int i = 0; i < s->len;) {
            if (i + o->len <= s->len && !memcmp(s->s + i, o->s, (size_t)o->len) && (++seen == which || !which)) {
                if (t) memcpy(t + k, r->s, (size_t)r->len);
                k += r->len;
                i += o->len;
            } else { if (t) t[k] = s->s[i]; k++; i++; }
        }
        len = k;
    }
}
FN(f_replace)
{
    (void)n;
    STR(0);
    INT(1, from);
    INT(2, k);
    STR(3);
    if (from < 1 || k < 0) ERR(E_VALUE);
    int i = skip(a[0].s, a[0].len, from - 1), j = i + skip(a[0].s + i, a[0].len - i, k), m = a[3].len;
    char *t = copy(x, out, a[0].len - (j - i) + m);
    if (!t) return;
    memcpy(t, a[0].s, (size_t)i);
    memcpy(t + i, a[3].s, (size_t)m);
    memcpy(t + i + m, a[0].s + j, (size_t)(a[0].len - j));
}
FN(f_rept)
{
    (void)n;
    STR(0);
    INT(1, k);
    if (k < 0 || (a[0].len && k > FX_STR / a[0].len)) ERR(E_VALUE);
    char *t = copy(x, out, a[0].len * k);
    for (int i = 0; t && i < k; i++) memcpy(t + i * a[0].len, a[0].s, (size_t)a[0].len);
}
/* texts one after another, sep between; areas row by row; pass 0 counts, 1 writes */
static void join(struct fxctx *x, const struct val *sep, int noempty, struct val *a, int n, struct val *out)
{
    char *t = 0;
    int len = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass && !(t = copy(x, out, len))) return;
        int k = 0, any = 0;
        for (int i = 0; i < n; i++) {
            struct area ar = { 0, 0, 0, 0, 0 };
            int isa = a[i].t == VT_AREA, rows = 1, cols = 1;
            if (isa) {
                if (!fx_area_of(x, &a[i], &ar)) ERR(E_REF);
                rows = noempty || !sep ? fx_rows_used(x, &ar) : ar.r1 - ar.r0 + 1;
                cols = ar.c1 - ar.c0 + 1;
            }
            for (int r = 0; r < rows; r++)
                for (int c = 0; c < cols; c++) {
                    struct val v = a[i];
                    if (isa) fx_at(x, &ar, r, c, &v);
                    int e = fx_strv(x, &v);
                    if (e) ERR(e);
                    if (!v.len && noempty) continue;
                    if (any++ && sep) { if (t) memcpy(t + k, sep->s, (size_t)sep->len); k += sep->len; }
                    if (t) memcpy(t + k, v.s, (size_t)v.len);
                    k += v.len;
                    if (k > FX_STR) ERR(E_VALUE);
                }
        }
        len = k;
    }
}
FN(f_concat) { join(x, 0, 0, a, n, out); }
FN(f_textjoin)
{
    STR(0);
    int e = fx_boolv(x, &a[1]);
    if (e) ERR(e);
    join(x, &a[0], a[1].i, a + 2, n - 2, out);
}
FN(f_exact) { (void)n; STR(0); STR(1); v_bool(out, a[0].len == a[1].len && !memcmp(a[0].s, a[1].s, (size_t)a[0].len)); }
FN(f_char)
{
    (void)n;
    INT(0, c);
    if (c < 1 || c > 255) ERR(E_VALUE);
    char *t = copy(x, out, c < 128 ? 1 : 2);
    if (!t) return;
    if (c < 128) t[0] = (char)c;
    else { t[0] = (char)(0xC0 | c >> 6); t[1] = (char)(0x80 | (c & 63)); }
}
FN(f_code)
{
    (void)n;
    STR(0);
    if (!a[0].len) ERR(E_VALUE);
    int c = (u8)a[0].s[0];
    if ((c & 0xE0) == 0xC0 && a[0].len > 1) c = (c & 31) << 6 | ((u8)a[0].s[1] & 63);
    v_int(out, c);
}
FN(f_value)
{
    (void)n;
    fx_deref(x, &a[0]);
    int e = fx_num(x, &a[0]);
    if (e) ERR(e);
    *out = a[0];
}
FN(f_text)
{
    (void)n;
    STR(1);
    fx_deref(x, &a[0]);
    if (a[0].t == VT_ERR) ERR(a[0].i);
    if (a[0].t == VT_STR) { struct val v = a[0]; if (!fx_num(x, &v)) a[0] = v; }
    char code[128], *t = fx_tmp(x->b, 400);
    if (!t) ERR(E_MEM);
    if (a[1].len >= (int)sizeof code) ERR(E_VALUE);
    memcpy(code, a[1].s, (size_t)a[1].len);
    code[a[1].len] = 0;
    int k = nf_format(code, &a[0], x->b->point, t, 400, 0);
    v_str(out, t, k);
}

/* ================================================================ dates: day numbers, the time their fraction */
int fx_day_of(struct fxctx *x, struct val *v, int *day)
{
    int e = fx_num(x, v);
    if (e) return e;
    struct dec d = v->d;
    dec_round(&d, 0, 3);
    if (!dec_toint(&d, day) || *day < 0 || *day > 2958465) return E_NUM;
    return 0;
}
FN(f_date)
{
    (void)n;
    INT(0, y);
    INT(1, m);
    INT(2, d);
    if (y >= 0 && y < 1900) y += 1900;
    if (y < 0 || y > 9999 || m < -120000 || m > 120000 || d < -3000000 || d > 3000000) ERR(E_NUM);
    int r = dt_days(y, m, d);
    if (r < 0 || r > 2958465) ERR(E_NUM);
    v_int(out, r);
}
static void ymd(struct fxctx *x, struct val *a, struct val *out, int which)
{
    int v[3];
    DAY(0, d);
    dt_date(d, &v[0], &v[1], &v[2]);
    v_int(out, v[which]);
}
FN(f_year) { (void)n; ymd(x, a, out, 0); }
FN(f_month) { (void)n; ymd(x, a, out, 1); }
FN(f_day) { (void)n; ymd(x, a, out, 2); }
static int secs(const struct val *v)    /* the seconds of its day, rounded */
{
    struct dec f = v->d, w = v->d, s = dec_of(86400);
    dec_round(&w, 0, 3);
    dec_sub(&f, &w);
    dec_mul(&f, &s);
    dec_round(&f, 0, 0);
    return dec_trunc(&f) % 86400;
}
FN(f_hour) { (void)n; NUM(0); if (a[0].neg) ERR(E_NUM); v_int(out, secs(&a[0]) / 3600); }
FN(f_minute) { (void)n; NUM(0); if (a[0].neg) ERR(E_NUM); v_int(out, secs(&a[0]) / 60 % 60); }
FN(f_second) { (void)n; NUM(0); if (a[0].neg) ERR(E_NUM); v_int(out, secs(&a[0]) % 60); }
FN(f_time)
{
    (void)n;
    INT(0, h);
    INT(1, m);
    INT(2, s);
    if (h < 0 || h > 32767 || m < -32767 || m > 32767 || s < -32767 || s > 32767) ERR(E_NUM);
    int t = h * 3600 + m * 60 + s;
    if (t < 0) ERR(E_NUM);
    v_int(out, t % 86400);
    struct dec d = dec_of(86400);
    dec_div(&out->d, &d);
}
static void now(struct fxctx *x, struct val *out, int time)
{
    int d = 0, s = 0;
    if (x->b->now) x->b->now(&d, &s);
    v_int(out, d);
    if (time) { struct dec t = dec_of(s), k = dec_of(86400); dec_div(&t, &k); dec_add(&out->d, &t); }
}
FN(f_today) { UNUSED; now(x, out, 0); }
FN(f_now) { UNUSED; now(x, out, 1); }
FN(f_weekday)
{
    DAY(0, d);
    OPT(1, k, 1);
    int w = dt_weekday(d);
    if (k == 1) v_int(out, w + 1);
    else if (k == 2) v_int(out, w ? w : 7);
    else if (k == 3) v_int(out, (w + 6) % 7);
    else if (k >= 11 && k <= 17) v_int(out, (w + 7 - (k - 10) % 7) % 7 + 1);
    else ERR(E_NUM);
}
FN(f_isoweek)
{
    (void)n;
    DAY(0, d);
    int y, m, md, thu = d + 3 - (dt_weekday(d) + 6) % 7;        /* the week's Thursday: its year's week */
    dt_date(thu, &y, &m, &md);
    v_int(out, (thu - dt_days(y, 1, 1)) / 7 + 1);
}
static void months(struct fxctx *x, struct val *a, struct val *out, int end)
{
    int y, m, d, r;
    DAY(0, day);
    INT(1, k);
    if (k < -120000 || k > 120000) ERR(E_NUM);
    dt_date(day, &y, &m, &d);
    m += k;
    r = dt_days(y, m + 1, 0);           /* that month's last day */
    if (!end) { int t = dt_days(y, m, d); if (t < r) r = t; }
    if (r < 0 || r > 2958465) ERR(E_NUM);
    v_int(out, r);
}
FN(f_edate) { (void)n; months(x, a, out, 0); }
FN(f_eomonth) { (void)n; months(x, a, out, 1); }
FN(f_days) { (void)n; DAY(0, d); DAY(1, e); v_int(out, d - e); }

/* ================================================================ looking things up */
static void place(struct fxctx *x, struct val *a, int n, struct val *out, int what)
{
    struct area r = { x->sh, x->r, x->c, x->r, x->c };
    if (n && (!fx_area_of(x, &a[0], &r) || (r.sh == FX_SCR && what < 2))) ERR(E_VALUE);
    v_int(out, what == 0 ? r.r0 + 1 : what == 1 ? r.c0 + 1 : what == 2 ? r.r1 - r.r0 + 1 : r.c1 - r.c0 + 1);
}
FN(f_row) { place(x, a, n, out, 0); }
FN(f_column) { place(x, a, n, out, 1); }
FN(f_rows) { place(x, a, n, out, 2); }
FN(f_columns) { place(x, a, n, out, 3); }
/* where v is among the k cells of a line (down a column, or along a row) of `ar`: 0 it itself, 1 the last not larger
 * (the line rises), -1 the last not smaller (it falls); 2 next larger, -2 next smaller in any order -> -1 */
static int seek(struct fxctx *x, const struct area *ar, int along, const struct val *v, int mode)
{
    int k = along ? ar->c1 - ar->c0 + 1 : fx_rows_used(x, ar), best = -1;
    struct val c, bv;
    v_empty(&bv);
    if (mode == 1 || mode == -1) {      /* in order: halved */
        int lo = 0, hi = k;
        while (lo < hi) {
            int m = (lo + hi) / 2, j = m;
            do fx_at(x, ar, along ? 0 : j, along ? j : 0, &c); while (c.t != v->t && ++j < hi);  /* (others are passed over) */
            if (j >= hi) { hi = m; continue; }
            int s = fx_cmp(&c, v) * mode;
            if (s <= 0) { best = j; lo = j + 1; }
            else hi = m;
        }
        return best;
    }
    int w = mode == 0 && v->t == VT_STR && has_wild(v->s, v->len);
    for (int i = 0; i < k; i++) {
        fx_at(x, ar, along ? 0 : i, along ? i : 0, &c);
        if (c.t != v->t) continue;
        if (w ? wild(v->s, v->len, c.s, c.len) : !fx_cmp(&c, v)) return i;
        if (mode == 0 || mode == 3) continue;
        int s = fx_cmp(&c, v);
        if ((mode == 2 ? s > 0 : s < 0) && (best < 0 || fx_cmp(&c, &bv) == (mode == 2 ? -1 : 1))) { best = i; bv = c; }
    }
    return best;
}
static void vh(struct fxctx *x, struct val *a, int n, struct val *out, int along)
{
    struct area t, line;
    fx_deref(x, &a[0]);
    if (a[0].t == VT_ERR) ERR(a[0].i);
    if (a[0].t == VT_EMPTY) v_int(&a[0], 0);
    if (!fx_area_of(x, &a[1], &t)) ERR(E_VALUE);
    INT(2, i);
    int near = 1;
    if (n > 3) { int e = fx_boolv(x, &a[3]); if (e) ERR(e); near = a[3].i; }
    if (i < 1) ERR(E_VALUE);
    if (i > (along ? t.r1 - t.r0 : t.c1 - t.c0) + 1) ERR(E_REF);
    line = t;
    if (along) line.r1 = line.r0; else line.c1 = line.c0;
    int k = seek(x, &line, along, &a[0], near);
    if (k < 0) ERR(E_NA);
    fx_at(x, &t, along ? i - 1 : k, along ? k : i - 1, out);
}
FN(f_vlookup) { vh(x, a, n, out, 0); }
FN(f_hlookup) { vh(x, a, n, out, 1); }
FN(f_match)
{
    struct area t;
    fx_deref(x, &a[0]);
    if (a[0].t == VT_ERR) ERR(a[0].i);
    if (!fx_area_of(x, &a[1], &t) || (t.r0 != t.r1 && t.c0 != t.c1)) ERR(E_NA);
    OPT(2, m, 1);
    int k = seek(x, &t, t.r0 == t.r1 && t.c0 != t.c1, &a[0], m > 0 ? 1 : m < 0 ? -1 : 0);
    if (k < 0) ERR(E_NA);
    v_int(out, k + 1);
}
FN(f_xlookup)
{
    struct area t, r;
    fx_deref(x, &a[0]);
    if (a[0].t == VT_ERR) ERR(a[0].i);
    if (!fx_area_of(x, &a[1], &t) || (t.r0 != t.r1 && t.c0 != t.c1) || !fx_area_of(x, &a[2], &r)) ERR(E_VALUE);
    OPT(4, m, 0);
    int along = t.r0 == t.r1 && t.c0 != t.c1;
    int k = seek(x, &t, along, &a[0], m == 0 ? 3 : m == 1 ? 2 : m == -1 ? -2 : 0);
    if (k < 0) { if (n > 3 && a[3].t != VT_MISS) *out = a[3]; else v_err(out, E_NA); return; }
    fx_at(x, &r, along ? 0 : k, along ? k : 0, out);
}
FN(f_index)
{
    struct area t;
    if (!fx_area_of(x, &a[0], &t)) ERR(E_VALUE);
    INT(1, r);
    OPT(2, c, -1);
    if (c < 0) { c = 1; if (n < 3 && t.r0 == t.r1) { c = r; r = 1; } else if (n < 3 && t.c0 != t.c1) c = 0; }
    if (r < 0 || c < 0) ERR(E_VALUE);
    if (r > t.r1 - t.r0 + 1 || c > t.c1 - t.c0 + 1) ERR(E_REF);
    if (r && c) { fx_at(x, &t, r - 1, c - 1, out); return; }
    u8 *p = fx_tmp(x->b, 13);           /* 0: the whole row or column, an area again */
    if (!p) ERR(E_MEM);
    if (x->hp == p) x->hp = 0;          /* (the hint is an older area's in this same memory) */
    p[0] = OP_AREA;
    pu16(p + 1, (unsigned)(c ? t.c0 + c - 1 : t.c0));
    pu32(p + 3, (unsigned)(t.sh + 1) << 24 | (unsigned)(r ? t.r0 + r - 1 : t.r0));
    pu16(p + 7, (unsigned)(c ? t.c0 + c - 1 : t.c1));
    pu32(p + 9, (unsigned)(r ? t.r0 + r - 1 : t.r1));
    out->p = p;
    out->t = VT_AREA;
}

/* ================================================================ what a value is */
static void is(struct fxctx *x, struct val *a, struct val *out, unsigned kinds)
{
    fx_deref(x, &a[0]);
    v_bool(out, (kinds >> a[0].t) & 1);
}
FN(f_isblank) { (void)n; is(x, a, out, 1u << VT_EMPTY); }
FN(f_isnumber) { (void)n; is(x, a, out, 1u << VT_NUM); }
FN(f_istext) { (void)n; is(x, a, out, 1u << VT_STR); }
FN(f_islogical) { (void)n; is(x, a, out, 1u << VT_BOOL); }
FN(f_iserror) { (void)n; is(x, a, out, 1u << VT_ERR); }
FN(f_isna) { (void)n; fx_deref(x, &a[0]); v_bool(out, a[0].t == VT_ERR && a[0].i == E_NA); }
static void parity(struct fxctx *x, struct val *a, struct val *out, int odd)
{
    NUM(0);
    struct dec h = a[0].d, two = dec_of(2);
    dec_round(&h, 0, 1);
    dec_div(&h, &two);
    dec_strip(&h);
    v_bool(out, (h.e < 0) == odd);
}
FN(f_iseven) { (void)n; parity(x, a, out, 0); }
FN(f_isodd) { (void)n; parity(x, a, out, 1); }

#define R FNF_REF
#define E FNF_ERR
#define V FNF_VOL
#define ANY 255
#define S0 FNF_S0
#define S1 FNF_S1
#define S2 FNF_S2
#define SN FNF_SN
const struct fndef fx_fn[] = {          /* ONLY ADDED TO: a line's place is its number in the files */
    { "IF", 2, 3, 0, 0 }, { "IFERROR", 2, 2, 0, 0 }, { "IFNA", 2, 2, 0, 0 },
    { "SUM", 1, ANY, R, f_sum }, { "AVERAGE", 1, ANY, R, f_average }, { "MIN", 1, ANY, R, f_min },
    { "MAX", 1, ANY, R, f_max }, { "COUNT", 1, ANY, R | E, f_count }, { "COUNTA", 1, ANY, R | E, f_counta },
    { "COUNTBLANK", 1, 1, R, f_countblank }, { "PRODUCT", 1, ANY, R, f_product },
    { "SUMPRODUCT", 1, ANY, R, f_sumproduct }, { "SUMIF", 2, 3, R | E | S1, f_sumif }, { "SUMIFS", 3, ANY, R | E | S2 | SN, f_sumifs },
    { "COUNTIF", 2, 2, R | E | S1, f_countif }, { "COUNTIFS", 2, ANY, R | E | S1 | SN, f_countifs },
    { "AVERAGEIF", 2, 3, R | E | S1, f_averageif }, { "AVERAGEIFS", 3, ANY, R | E | S2 | SN, f_averageifs },
    { "AND", 1, ANY, R, f_and }, { "OR", 1, ANY, R, f_or }, { "XOR", 1, ANY, R, f_xor }, { "NOT", 1, 1, 0, f_not },
    { "TRUE", 0, 0, 0, f_true }, { "FALSE", 0, 0, 0, f_false }, { "IFS", 2, ANY, E, f_ifs },
    { "SWITCH", 3, ANY, E, f_switch }, { "CHOOSE", 2, ANY, E, f_choose },
    { "ROUND", 2, 2, 0, f_round }, { "ROUNDUP", 2, 2, 0, f_roundup }, { "ROUNDDOWN", 2, 2, 0, f_rounddown },
    { "INT", 1, 1, 0, f_int }, { "TRUNC", 1, 2, 0, f_rounddown }, { "MOD", 2, 2, 0, f_mod }, { "ABS", 1, 1, 0, f_abs },
    { "SIGN", 1, 1, 0, f_sign }, { "SQRT", 1, 1, 0, f_sqrt }, { "POWER", 2, 2, 0, f_power }, { "EXP", 1, 1, 0, f_exp },
    { "LN", 1, 1, 0, f_ln }, { "LOG", 1, 2, 0, f_log }, { "LOG10", 1, 1, 0, f_log10 }, { "PI", 0, 0, 0, f_pi },
    { "SIN", 1, 1, 0, f_sin }, { "COS", 1, 1, 0, f_cos }, { "TAN", 1, 1, 0, f_tan }, { "ASIN", 1, 1, 0, f_asin },
    { "ACOS", 1, 1, 0, f_acos }, { "ATAN", 1, 1, 0, f_atan }, { "CEILING", 1, 2, 0, f_ceiling },
    { "FLOOR", 1, 2, 0, f_floor }, { "RAND", 0, 0, V, f_rand }, { "RANDBETWEEN", 2, 2, V, f_randbetween },
    { "MEDIAN", 1, ANY, R, f_median }, { "LARGE", 2, 2, R | S1, f_large }, { "SMALL", 2, 2, R | S1, f_small },
    { "LEN", 1, 1, 0, f_len }, { "LEFT", 1, 2, 0, f_left }, { "RIGHT", 1, 2, 0, f_right }, { "MID", 3, 3, 0, f_mid },
    { "UPPER", 1, 1, 0, f_upper }, { "LOWER", 1, 1, 0, f_lower }, { "PROPER", 1, 1, 0, f_proper },
    { "TRIM", 1, 1, 0, f_trim }, { "FIND", 2, 3, 0, f_find }, { "SEARCH", 2, 3, 0, f_search },
    { "SUBSTITUTE", 3, 4, 0, f_substitute }, { "REPLACE", 4, 4, 0, f_replace }, { "REPT", 2, 2, 0, f_rept },
    { "CONCATENATE", 1, ANY, 0, f_concat }, { "CONCAT", 1, ANY, R, f_concat }, { "TEXTJOIN", 3, ANY, R, f_textjoin },
    { "EXACT", 2, 2, 0, f_exact }, { "CHAR", 1, 1, 0, f_char }, { "CODE", 1, 1, 0, f_code },
    { "VALUE", 1, 1, 0, f_value }, { "TEXT", 2, 2, 0, f_text },
    { "DATE", 3, 3, 0, f_date }, { "YEAR", 1, 1, 0, f_year }, { "MONTH", 1, 1, 0, f_month }, { "DAY", 1, 1, 0, f_day },
    { "HOUR", 1, 1, 0, f_hour }, { "MINUTE", 1, 1, 0, f_minute }, { "SECOND", 1, 1, 0, f_second },
    { "TIME", 3, 3, 0, f_time }, { "TODAY", 0, 0, V, f_today }, { "NOW", 0, 0, V, f_now },
    { "WEEKDAY", 1, 2, 0, f_weekday }, { "ISOWEEKNUM", 1, 1, 0, f_isoweek }, { "EDATE", 2, 2, 0, f_edate },
    { "EOMONTH", 2, 2, 0, f_eomonth }, { "DAYS", 2, 2, 0, f_days }, { "DATEVALUE", 1, 1, 0, f_value },
    { "ROW", 0, 1, R | S0, f_row }, { "COLUMN", 0, 1, R | S0, f_column }, { "ROWS", 1, 1, R, f_rows }, { "COLUMNS", 1, 1, R, f_columns },
    { "VLOOKUP", 3, 4, R | S0 | S2, f_vlookup }, { "HLOOKUP", 3, 4, R | S0 | S2, f_hlookup }, { "MATCH", 2, 3, R | S0, f_match },
    { "XLOOKUP", 3, 5, R | S0, f_xlookup }, { "INDEX", 2, 3, R | S1 | S2, f_index },
    { "ISBLANK", 1, 1, E, f_isblank }, { "ISNUMBER", 1, 1, E, f_isnumber }, { "ISTEXT", 1, 1, E, f_istext },
    { "ISLOGICAL", 1, 1, E, f_islogical }, { "ISERROR", 1, 1, E, f_iserror }, { "ISNA", 1, 1, E, f_isna },
    { "ISEVEN", 1, 1, 0, f_iseven }, { "ISODD", 1, 1, 0, f_isodd }, { "NA", 0, 0, 0, f_na },
    { "SUBTOTAL", 2, ANY, R | E | FNF_HID, f_subtotal },
#define F(name, min, max, flags, fn) { name, min, max, flags, 0 },
#include "fxmore.def"
#undef F
};
_Static_assert(sizeof fx_fn / sizeof *fx_fn <= 256, "a function's number is a byte");
_Static_assert(FN_MORE == sizeof fx_fn / sizeof *fx_fn - (0
#define F(name, min, max, flags, fn) + 1
#include "fxmore.def"
#undef F
    ), "the part's first number");
const int fx_nfn = (int)(sizeof fx_fn / sizeof *fx_fn);
