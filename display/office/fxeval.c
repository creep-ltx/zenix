/* SPDX-License-Identifier: GPL-2.0-only */
/* The formula engine's machine (fx.h): a formula's byte code run on a stack of values, the operators and the
 * conversions between numbers, texts and yes/no, as Excel's. */
#include "fx.h"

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
}
void fx_tmp_free(struct book *b)
{
    while (b->tmp) { struct tmpblk *t = b->tmp; b->tmp = t->next; free(t); }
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
void fx_eval(struct fxctx *x, const u8 *code, int len, struct val *out)
{
    struct book *b = x->b;
    struct val *sp = st;                /* the next free place */
    for (int i = 0; i < len;) {
        const u8 *p = code + i;
        int op = p[0];
        if (op >= OP_ADD && op <= OP_GE) {
            struct val *a = sp - 2, *c = sp - 1;
            int e = 0;
            sp--;
            i++;
            if (op <= OP_POW) {
                if (a->t != VT_NUM && (e = fx_num(x, a))) { v_err(a, e); continue; }
                if (c->t != VT_NUM && (e = fx_num(x, c))) { v_err(a, e); continue; }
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
                continue;
            }
            if (op == OP_CAT) {
                if ((e = fx_strv(x, a)) || (e = fx_strv(x, c))) { v_err(a, e); continue; }
                int n = a->len + c->len;
                char *t = n > FX_STR ? 0 : fx_tmp(b, (unsigned)n + 1);
                if (!t) { v_err(a, n > FX_STR ? E_VALUE : E_MEM); continue; }
                memcpy(t, a->s, (size_t)a->len);
                memcpy(t + a->len, c->s, (size_t)c->len);
                t[n] = 0;
                v_str(a, t, n);
                continue;
            }
            fx_deref(x, a);
            fx_deref(x, c);
            if (a->t == VT_ERR) continue;
            if (c->t == VT_ERR) { *a = *c; continue; }
            int k = fx_cmp(a, c);
            v_bool(a, op == OP_EQ ? k == 0 : op == OP_NE ? k != 0 : op == OP_LT ? k < 0 : op == OP_GT ? k > 0 :
                      op == OP_LE ? k <= 0 : k >= 0);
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
        case OP_NEG: case OP_PLUS: case OP_PCT: {
            struct val *a = sp - 1;
            i++;
            if (op == OP_PLUS) break;
            int e = fx_num(x, a);
            if (e) { v_err(a, e); break; }
            if (!a->m) break;
            if (op == OP_NEG) a->neg ^= 1;
            else a->d.e = (short)(a->d.e - 2);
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
            int e = 0;
            if (!(f->flags & FNF_ERR))
                for (int k = 0; k < n && !e; k++) if (a[k].t == VT_ERR) e = a[k].i;
            v_empty(&r);
            if (e) v_err(&r, e);
            else if (f->fn) f->fn(x, a, n, &r);
            else more(x, p[1], a, n, &r);
            if (x->stop) return;
            *sp++ = r;
            break;
        }
        case OP_XFN: sp -= p[1]; v_err(sp++, E_NAME); i += 3 + p[2]; break;
        default: v_err(out, E_VALUE); return;           /* (never: the code is checked) */
        }
    }
    fx_deref(x, &st[0]);
    if (st[0].t == VT_MISS) v_empty(&st[0]);
    if (st[0].t == VT_EMPTY) v_int(&st[0], 0);          /* (=A1 of an empty cell is 0) */
    *out = st[0];
}
