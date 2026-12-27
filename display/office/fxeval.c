/* SPDX-License-Identifier: GPL-2.0-only */
/* The formula engine's machine (fx.h): a formula's byte code run on a stack of values, the operators and the
 * conversions between numbers, texts and yes/no, as Excel's. */
#include "fxin.h"

#define COLD __attribute__((cold, noinline))    /* (small, not fast: most formulas have no lists) */

/* ---- memory until the formula ends ---- */
struct tmpblk { struct tmpblk *next; unsigned n, cap; };
void *fx_tmp(struct book *b, unsigned n)
{
    n = (n + 7) & ~7u;
    if (!b->tmp || b->tmp->cap - b->tmp->n < n) {
        unsigned cap = n > 2000 ? n : 2000;
        struct tmpblk *t = malloc(sizeof *t + 8 + cap);
        if (!t) return 0;
        t->next = b->tmp;
        t->n = 0;
        t->cap = cap;
        b->tmp = t;
    }
    char *p = (char *)(b->tmp + 1) + b->tmp->n;
    b->tmp->n += n;
    return p;
}
void fx_tmp_reset(struct book *b)       /* (one block kept: most formulas need none, a few one) */
{
    while (b->tmp && (b->tmp->next || b->tmp->cap > 2000)) {
        struct tmpblk *t = b->tmp;
        b->tmp = t->next;
        free(t);
    }
    if (b->tmp) b->tmp->n = 0;
    if (b->scrows > 256 || b->scr > 32) fx_scr_free(b);
    b->scr = 0;
}
void fx_tmp_free(struct book *b)
{
    while (b->tmp) { struct tmpblk *t = b->tmp; b->tmp = t->next; free(t); }
    fx_scr_free(b);
}
COLD void fx_scr_free(struct book *b)        /* (its texts are the formula's, in the memory above) */
{
    struct sheet *s = b->sh[FX_SCR];
    if (!s) return;
    for (int c = 0; c < s->ncol; c++) {
        for (int i = 0; i < s->col[c].n; i++) free(s->col[c].ch[i]);
        free(s->col[c].ch);
    }
    free(s->col);
    free(s);
    b->sh[FX_SCR] = 0;
    b->scr = b->scrows = 0;
}

/* ---- conversions ---- */
void v_str(struct val *v, const char *s, int n)
{
    v->m = 0;
    v->s = s;
    v->len = (short)(n > FX_STR ? FX_STR : n);
    v->neg = 0;
    v->t = VT_STR;
}
int fx_decerr(int e) { return e == DEC_DIV0 ? E_DIV0 : e ? E_NUM : 0; }
static int err_of(struct val *v, int e) { v_err(v, e); return e; }
void fx_deref(struct fxctx *x, struct val *v)
{
    struct area a;
    if (v->t != VT_AREA) return;
    if (!fx_area(v->p, x->sh, &a)) { v_err(v, E_REF); return; }
    if (a.sh == FX_SCR && (a.r0 != a.r1 || a.c0 != a.c1)) { v_err(v, E_VALUE); return; }        /* (which of them?) */
    int r = a.r0, c = a.c0;             /* an area where one value is wanted: the one on the formula's row or column */
    if (a.r0 != a.r1) { r = x->r; if (r < a.r0 || r > a.r1) { v_err(v, E_VALUE); return; } }
    if (a.c0 != a.c1) { c = x->c; if (c < a.c0 || c > a.c1) { v_err(v, E_VALUE); return; } }
    const struct cell *k = bk_cell(x->b, a.sh, r, c);
    if (!k) v_empty(v);
    else if (fx_dirty(x, k)) v_err(v, E_CYCLE);
    else *v = k->v;
}
int fx_num(struct fxctx *x, struct val *v)
{
    if (v->t == VT_AREA) fx_deref(x, v);
    switch (v->t) {
    case VT_NUM: return 0;
    case VT_EMPTY: case VT_MISS: v_int(v, 0); return 0;
    case VT_BOOL: v_int(v, v->i); return 0;
    case VT_ERR: return v->i;
    case VT_STR: {
        struct val n;
        nf_input(v->s, v->len, x->b->point, &n);
        if (n.t != VT_NUM) return err_of(v, E_VALUE);
        *v = n;
        return 0;
    }
    }
    return err_of(v, E_VALUE);
}
int fx_strv(struct fxctx *x, struct val *v)
{
    if (v->t == VT_AREA) fx_deref(x, v);
    switch (v->t) {
    case VT_STR: return 0;
    case VT_EMPTY: case VT_MISS: v_str(v, "", 0); return 0;
    case VT_BOOL: if (v->i) v_str(v, "TRUE", 4); else v_str(v, "FALSE", 5); return 0;
    case VT_ERR: return v->i;
    case VT_NUM: {
        char *t = fx_tmp(x->b, 40);
        if (!t) return err_of(v, E_MEM);
        v_str(v, t, dec_text(&v->d, 15, x->b->point, t));
        return 0;
    }
    }
    return err_of(v, E_VALUE);
}
int fx_boolv(struct fxctx *x, struct val *v)
{
    if (v->t == VT_AREA) fx_deref(x, v);
    switch (v->t) {
    case VT_BOOL: return 0;
    case VT_NUM: v_bool(v, v->m != 0); return 0;
    case VT_EMPTY: case VT_MISS: v_bool(v, 0); return 0;
    case VT_ERR: return v->i;
    case VT_STR:
        if (v->len == 4 && (v->s[0] | 32) == 't' && (v->s[1] | 32) == 'r' && (v->s[2] | 32) == 'u' && (v->s[3] | 32) == 'e') { v_bool(v, 1); return 0; }
        if (v->len == 5 && (v->s[0] | 32) == 'f' && (v->s[1] | 32) == 'a' && (v->s[2] | 32) == 'l' && (v->s[3] | 32) == 's' && (v->s[4] | 32) == 'e') { v_bool(v, 0); return 0; }
    }
    return err_of(v, E_VALUE);
}

/* ---- comparing ---- */
static int fold(const u8 *s, int n, int *k)     /* the next character, lower case (Latin letters too) */
{
    int c = s[*k];
    (*k)++;
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c == 0xC3 && *k < n) {          /* U+00C0..DE: A with grave .. Thorn, less the multiplication sign */
        int d = s[(*k)++];
        if (d >= 0x80 && d <= 0x9E && d != 0x97) d += 32;
        return 0xC300 | d;
    }
    return c < 0x80 ? c : 0xC300 | c;
}
static void r15(struct dec *d)          /* numbers compare as they show: 15 digits (1/3*3 is 1) */
{
    if (d->m >> 49) { int n = dec_ndig(d->m); if (n > 15) dec_round(d, 15 - n - d->e, 0); }
}
int fx_cmp(const struct val *a, const struct val *b)
{
    struct val x = *a, y = *b;
    if (x.t == VT_EMPTY || x.t == VT_MISS) {
        if (y.t == VT_STR) v_str(&x, "", 0);
        else if (y.t == VT_BOOL) v_bool(&x, 0);
        else v_int(&x, 0);
    }
    if (y.t == VT_EMPTY || y.t == VT_MISS) {
        if (x.t == VT_STR) v_str(&y, "", 0);
        else if (x.t == VT_BOOL) v_bool(&y, 0);
        else v_int(&y, 0);
    }
    if (x.t != y.t) return x.t < y.t ? -1 : 1;          /* numbers < texts < yes/no: VT_*'s order */
    if (x.t == VT_NUM) { r15(&x.d); r15(&y.d); return dec_cmp(&x.d, &y.d); }
    if (x.t == VT_STR) {
        int i = 0, j = 0;
        while (i < x.len && j < y.len) {
            int c = fold((const u8 *)x.s, x.len, &i), d = fold((const u8 *)y.s, y.len, &j);
            if (c != d) return c < d ? -1 : 1;
        }
        return i < x.len ? 1 : j < y.len ? -1 : 0;
    }
    return x.i < y.i ? -1 : x.i > y.i;
}

/* a sum that all but cancels, of numbers already rounded, is 0 (as Excel's: 1/3*3-1) */
static void snap(struct val *r, const struct dec *a, const struct dec *b)
{
    if (!r->m || !(a->m >> 53 || b->m >> 53)) return;
    if (dec_ndig(r->m) + r->d.e < dec_ndig(b->m) + b->e - 15) v_int(r, 0);
}
static struct val st[FX_STACK];
#ifdef __mc68000__                      /* (12 bytes a line: shifts, a 68030 multiplies in 28-44 cycles) */
_Static_assert(sizeof(struct fndef) == 12, "FNDEF_AT");
#define FNDEF_AT(i) (((unsigned)(i) << 2) + ((unsigned)(i) << 3))
#else
#define FNDEF_AT(i) ((unsigned)(i) * sizeof(struct fndef))
#endif

int fx_waits(struct fxctx *x, const u8 *p)
{
    struct area a;
    if (!fx_area(p, x->sh, &a) || a.sh >= x->b->nsh) return 0;
    const struct sheet *s = x->b->sh[a.sh];
    int c = a.c0, r = a.r0;
    if (x->hp == p) { r = x->hr; c = x->hc; }
    for (; c <= a.c1 && c < s->ncol; c++, r = a.r0) {
        const struct column *k = &s->col[c];
        for (int i = r / CHUNK; r <= a.r1 && i < k->n; i++, r = i * CHUNK) {
            const struct chunk *h = k->ch[i];
            if (!h || !h->dirty) continue;
            for (; r <= a.r1 && r / CHUNK == i; r++) {
                if (!fx_dirty(x, &h->c[r % CHUNK])) continue;
                x->hp = p;
                x->hr = r;
                x->hc = c;
                return 1;
            }
        }
    }
    return 0;
}
fx_part *(*fx_load)(void);
static void more(struct fxctx *x, int fn, struct val *a, int n, struct val *out)      /* a function of the part's */
{
    static fx_part *part;
    if (!part && fx_load) part = fx_load();
    if (part) part(fn - FN_MORE, x, a, n, out);
    else v_err(out, E_NAME);
}
/* ---- the operators ---- */
static inline __attribute__((always_inline)) void arith(int op, struct val *a, const struct val *c)     /* two numbers */
{
    int e;
    switch (op) {
    case OP_ADD: case OP_SUB: {
        struct dec was = a->d;
        e = op == OP_ADD ? dec_add(&a->d, &c->d) : dec_sub(&a->d, &c->d);
        if ((unsigned)((was.m | c->m) >> 32) >> 21) snap(a, &was, &c->d);
        break;
    }
    case OP_MUL: e = dec_mul(&a->d, &c->d); break;
    case OP_DIV: e = dec_div(&a->d, &c->d); break;
    default:
        if (!a->m && !c->m) e = DEC_DOMAIN;
        else e = dec_pow(&a->d, &c->d);
    }
    if (e) v_err(a, fx_decerr(e));
}
static void binop(struct fxctx *x, int op, struct val *a, struct val *c)        /* a op c -> a */
{
    int e;
    if (op <= OP_POW) {
        if ((e = fx_num(x, a)) || (e = fx_num(x, c))) v_err(a, e);
        else arith(op, a, c);
        return;
    }
    if (op == OP_CAT) {
        if ((e = fx_strv(x, a)) || (e = fx_strv(x, c))) { v_err(a, e); return; }
        int n = a->len + c->len;
        char *t = n > FX_STR ? 0 : fx_tmp(x->b, (unsigned)n + 1);
        if (!t) { v_err(a, n > FX_STR ? E_VALUE : E_MEM); return; }
        memcpy(t, a->s, (size_t)a->len);
        memcpy(t + a->len, c->s, (size_t)c->len);
        t[n] = 0;
        v_str(a, t, n);
        return;
    }
    fx_deref(x, a);
    fx_deref(x, c);
    if (a->t == VT_ERR) return;
    if (c->t == VT_ERR) { *a = *c; return; }
    int k = fx_cmp(a, c);
    v_bool(a, op == OP_EQ ? k == 0 : op == OP_NE ? k != 0 : op == OP_LT ? k < 0 : op == OP_GT ? k > 0 : op == OP_LE ? k <= 0 : k >= 0);
}
COLD static void unop(struct fxctx *x, int op, struct val *a)
{
    int e = fx_num(x, a);
    if (e) v_err(a, e);
    else if (!a->m) ;
    else if (op == OP_NEG) a->neg ^= 1;
    else a->d.e = (short)(a->d.e - 2);
}
static void call(struct fxctx *x, int fn, struct val *a, int n, struct val *out)
{
    const struct fndef *f = (const struct fndef *)((const char *)fx_fn + FNDEF_AT(fn));
    int e = 0;
    if (!(f->flags & FNF_ERR))
        for (int k = 0; k < n && !e; k++) if (a[k].t == VT_ERR) e = a[k].i;
    v_empty(out);
    if (e) v_err(out, e);
    else if (f->fn) f->fn(x, a, n, out);
    else more(x, fn, a, n, out);
}

/* ---- lists (d127-office.md 28): areas of the sheet FX_SCR, each in columns of its own from row 0 ---- */
COLD static struct cell *scr_cell(struct book *b, int r, int c)      /* 0: no memory */
{
    struct cell *k = bk_make(b, FX_SCR, r, c);
    if (k) b->sh[FX_SCR]->col[c].ch[r / CHUNK]->used = 1;
    return k;
}
COLD static int scr_new(struct book *b, int rows, int cols, struct val *v)   /* an empty area there -> its first column, -1: no memory */
{
    u8 *p = fx_tmp(b, 13);
    struct sheet *s = b->sh[FX_SCR];
    if (!s) s = b->sh[FX_SCR] = calloc(1, sizeof *s);
    if (!p || !s || cols > FX_COLS - b->scr) return -1;
    int c0 = b->scr;
    b->scr += cols;
    for (int c = c0; c < b->scr && c < s->ncol; c++)
        for (int i = 0; i < s->col[c].n; i++) if (s->col[c].ch[i]) memset(s->col[c].ch[i], 0, sizeof *s->col[c].ch[i]);
    if (rows > b->scrows) b->scrows = rows;
    p[0] = OP_AREA;
    pu16(p + 1, (unsigned)c0);
    pu32(p + 3, (unsigned)(FX_SCR + 1) << 24);
    pu16(p + 7, (unsigned)(b->scr - 1));
    pu32(p + 9, (unsigned)(rows - 1));
    v_empty(v);
    v->p = p;
    v->t = VT_AREA;
    return c0;
}
COLD static void list(struct fxctx *x, const u8 *p, struct val *out)         /* OP_LIST */
{
    int n = 0, end = 2 + p[1], cols = p[2], c0;
    for (int i = 3; i < end; i += fx_toklen(p + i)) n += p[i] != OP_NEG;
    if ((c0 = scr_new(x->b, n / cols, cols, out)) < 0) { v_err(out, E_MEM); return; }
    for (int i = 3, k = 0; i < end; k++) {
        int neg = p[i] == OP_NEG;
        const u8 *q = p + (i += neg);
        struct cell *o = scr_cell(x->b, k / cols, c0 + k % cols);
        if (!o) { v_err(out, E_MEM); return; }
        struct val *v = &o->v;
        i += fx_toklen(q);
        switch (q[0]) {
        case OP_INT: v_int(v, (int)gu16(q + 1)); break;
        case OP_NUM: v_int(v, 0); v->m = (u64)gu32(q + 1) << 32 | gu32(q + 5); v->d.e = (short)gu16(q + 9); break;
        case OP_STR: v_str(v, (const char *)q + 2, q[1]); break;
        case OP_BOOL: v_bool(v, q[1]); break;
        default: v_err(v, q[1]);
        }
        if (neg && v->m) v->neg = 1;
    }
}
/* a list where one value is wanted; all: any area of more than a cell */
static inline int many(const struct val *v, int all)
{
    return v->t == VT_AREA && v->p[0] == OP_AREA && (all || v->p[3] == FX_SCR + 1);
}
static inline int one_value(const struct fndef *f, int k)       /* the function's argument k is one value */
{
    if (!(f->flags & FNF_REF)) return 1;
    if (k > 2 && f->flags & FNF_SN) return (k & 1) == !!(f->flags & FNF_S1);
    return k < 3 && f->flags & (FNF_S0 << k);
}
/* an operator (op) or a function (OP_FN, fn) for each value of the lists among its arguments: a list again. A list of one
 * row or column goes with every row or column of the others; where one ends before the others, #N/A */
COLD static void lift(struct fxctx *x, int op, int fn, const struct val *a, int n, int all, struct val *out)
{
    struct book *b = x->b;
    const struct fndef *f = &fx_fn[fn];
    int rows = 1, cols = 1, used = 1, e = 0, isref = op == OP_FN && (!strcmp(f->name, "ROW") || !strcmp(f->name, "COLUMN"));
    struct val *v = fx_tmp(b, (unsigned)(2 * n) * sizeof *v), res;      /* the arguments, and those of one round */
    struct area *ar = fx_tmp(b, (unsigned)n * sizeof *ar);
    if (!v || !ar) { v_err(out, E_MEM); return; }
    memcpy(v, a, (size_t)n * sizeof *v);
    for (int k = 0; k < n; k++) {
        ar[k].sh = -1;
        if (!many(&v[k], all) || (op == OP_FN && !one_value(f, k))) continue;
        if (!fx_area(v[k].p, x->sh, &ar[k])) { ar[k].sh = -1; v_err(&v[k], E_REF); continue; }
        if (!isref && fx_waits(x, v[k].p)) return;
        int r = ar[k].r1 - ar[k].r0 + 1, c = ar[k].c1 - ar[k].c0 + 1, u = isref ? r : fx_rows_used(x, &ar[k]);
        if (r > rows) rows = r;
        if (c > cols) cols = c;
        if (u > used) used = u;
    }
    int c0 = scr_new(b, rows, cols, &res);
    if (c0 < 0) { v_err(out, E_MEM); return; }
    /* below the last row in use every row gives the same: the last one is looked at first, and when nothing comes of it
     * (0, FALSE, "") those rows stay empty: SUMPRODUCT((A:A="x")*B:B) */
    for (int r = used < rows ? rows - 1 : 0, first = used < rows; r < rows; r = first ? 0 : r + 1, first = 0) {
        int some = 0;
        if (!first && (r + 1) * cols > 65536) { v_err(out, E_MEM); return; }
        for (int c = 0; c < cols; c++) {
            struct val *w = v + n, o;
            for (int k = 0; k < n; k++) {
                w[k] = v[k];
                if (ar[k].sh < 0) continue;
                int i = ar[k].r0 == ar[k].r1 ? 0 : r, j = ar[k].c0 == ar[k].c1 ? 0 : c;
                if (i > ar[k].r1 - ar[k].r0 || j > ar[k].c1 - ar[k].c0) { v_err(&w[k], E_NA); continue; }
                if (isref) { v_int(&w[k], 1 + (f->name[0] == 'R' ? ar[k].r0 + i : ar[k].c0 + j)); continue; }
                const struct cell *q = bk_cell(b, ar[k].sh, ar[k].r0 + i, ar[k].c0 + j);
                if (q) w[k] = q->v;
                else v_empty(&w[k]);
            }
            if (isref) o = w[0];
            else if (op == OP_FN) call(x, fn, w, n, &o);
            else { if (n == 1) unop(x, op, w); else binop(x, op, w, w + 1); o = w[0]; }
            if (x->stop) return;
            if (o.t == VT_AREA) fx_deref(x, &o);
            if (x->stop) return;
            if (o.t == VT_MISS) v_empty(&o);
            if (first) { some |= o.t == VT_NUM ? o.m != 0 : o.t == VT_STR ? o.len : o.t == VT_BOOL || o.t == VT_ERR ? o.i : 0; continue; }
            struct cell *q = scr_cell(b, r, c0 + c);
            if (!q) { e = E_MEM; break; }
            q->v = o;
        }
        if (e) { v_err(out, e); return; }
        if (first && !some) rows = used;
    }
    *out = res;
}
void fx_eval(struct fxctx *x, const u8 *code, int len, struct val *out)
{
    struct book *b = x->b;
    struct val *sp = st;                /* the next free place */
    int all = 0;                        /* OP_LIFT was before this one */
    for (int i = 0; i < len;) {
        const u8 *p = code + i;
        int op = p[0];
        if (op >= OP_ADD && op <= OP_GE) {
            struct val *a = sp - 2, *c = sp - 1;
            sp--;
            i++;
            if (op <= OP_POW && a->t == VT_NUM && c->t == VT_NUM) arith(op, a, c);
            else if ((a->t == VT_AREA || c->t == VT_AREA) && (many(a, all) || many(c, all))) {
                lift(x, op, 0, a, 2, all, a);
                if (x->stop) return;
            } else binop(x, op, a, c);
            all = 0;
            continue;
        }
        switch (op) {
        case OP_REF: {
            unsigned w = gu32(p + 3);
            int sh = (int)(w >> 24);
            i += 7;
            if (sh == FXS_GONE) { v_err(sp++, E_REF); break; }
            const struct cell *k = bk_cell(b, sh ? sh - 1 : x->sh, (int)(w & 0xFFFFFF), (int)(gu16(p + 1) & FXR_COL));
            if (!k) { v_empty(sp++); break; }
            if (fx_dirty(x, k)) return;
            *sp++ = k->v;
            break;
        }
        case OP_REFR: case OP_AREA:
            v_empty(sp);
            sp->p = p;
            (sp++)->t = VT_AREA;
            i += op == OP_AREA ? 13 : 7;
            break;
        case OP_INT:
            sp->m = gu16(p + 1);
            sp->d.e = 0;
            sp->neg = 0;
            (sp++)->t = VT_NUM;
            i += 3;
            break;
        case OP_NUM:
            sp->m = (u64)gu32(p + 1) << 32 | gu32(p + 5);
            sp->d.e = (short)gu16(p + 9);
            sp->neg = 0;
            (sp++)->t = VT_NUM;
            i += 11;
            break;
        case OP_STR: v_str(sp++, (const char *)p + 2, p[1]); i += 2 + p[1]; break;
        case OP_BOOL: v_bool(sp++, p[1]); i += 2; break;
        case OP_ERR: v_err(sp++, p[1]); i += 2; break;
        case OP_NAME: v_err(sp++, E_NAME); i += 2 + p[1]; break;
        case OP_MISS: v_empty(sp); (sp++)->t = VT_MISS; i++; break;
        case OP_PAREN: i++; break;
        case OP_LIFT: all = 1; i++; break;
        case OP_LIST: list(x, p, sp++); i += 2 + p[1]; break;
        case OP_NEG: case OP_PLUS: case OP_PCT: {
            struct val *a = sp - 1;
            i++;
            if (op == OP_PLUS) { all = 0; break; }
            if (many(a, all)) { lift(x, op, 0, a, 1, all, a); if (x->stop) return; }
            else unop(x, op, a);
            all = 0;
            break;
        }
        case OP_JZ: {
            struct val *a = --sp;
            int e = fx_boolv(x, a);
            i += 3;
            if (e) {                    /* the condition is an error: IF is it (its end is in the jump before the else) */
                v_err(sp++, e);
                i = (int)gu16(code + gu16(p + 1) - 2);
            } else if (!a->i) i = (int)gu16(p + 1);
            break;
        }
        case OP_JMP: i = (int)gu16(p + 1); break;
        case OP_JNE:
            fx_deref(x, sp - 1);
            if (sp[-1].t == VT_ERR && (p[1] == 1 || sp[-1].i == E_NA)) { sp--; i += 4; }
            else i = (int)gu16(p + 2);
            break;
        case OP_FN: {
            const struct fndef *f = (const struct fndef *)((const char *)fx_fn + FNDEF_AT(p[1]));
            int n = p[2];
            i += 3;
            if (p[1] <= FN_IFNA) {      /* (the branch not taken's end: its value is there already) */
                if (p[1] == FN_IF && n == 2) v_bool(sp++, 0);
                break;
            }
            struct val *a = sp - n, r;
            sp -= n;
            int k = 0;
            while (k < n && !(a[k].t == VT_AREA && one_value(f, k) && many(&a[k], all))) k++;
            if (k < n) lift(x, OP_FN, p[1], a, n, all, &r);
            else call(x, p[1], a, n, &r);
            all = 0;
            if (x->stop) return;
            *sp++ = r;
            break;
        }
        case OP_XFN: sp -= p[1]; v_err(sp++, E_NAME); i += 3 + p[2]; break;
        default: v_err(out, E_VALUE); return;           /* (never: the code is checked) */
        }
    }
    if (many(&st[0], 0)) {              /* a list alone: its first value */
        struct area f;
        fx_area(st[0].p, x->sh, &f);
        st[0] = bk_cell(b, f.sh, f.r0, f.c0)->v;
    }
    fx_deref(x, &st[0]);
    if (st[0].t == VT_MISS) v_empty(&st[0]);
    if (st[0].t == VT_EMPTY) v_int(&st[0], 0);          /* (=A1 of an empty cell is 0) */
    *out = st[0];
}
