/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's recalculation (fx.h): who reads whom (an index by tiles of 16 rows and 8 columns), and the
 * computing of what waits, in dependency order, with a stack of its own on the heap: no recursion, a loop is found.
 * This and fxeval.c are a sheet's speed: built -O2. */
#include "fx.h"

#define TR 4                            /* a tile: 16 rows, 8 columns */
#define TC 3
#define WIDE 64                         /* an area over more tiles than this is kept in one list instead */
#define O(i) (i) * 18
const u16 bk_off[CHUNK] = { O(0), O(1), O(2), O(3), O(4), O(5), O(6), O(7), O(8), O(9), O(10), O(11), O(12), O(13), O(14), O(15), O(16),
    O(17), O(18), O(19), O(20), O(21), O(22), O(23), O(24), O(25), O(26), O(27), O(28), O(29), O(30), O(31) };
#ifdef __mc68000__
_Static_assert(sizeof(struct cell) == 18, "bk_off");
#endif
struct tile { struct tile *next; const struct book *b; struct form **f; int tr; u16 tc; u8 sh; int n, cap; };

/* ================================================================ who reads whom */
static unsigned hash(int sh, int tr, int tc) { return (unsigned)(tr + tc * 37 + sh * 101) & 511; }
static struct tile *near;               /* the one found last (the next reference is in it more often than not) */
static struct tile *tile_at(const struct book *b, int sh, int tr, int tc)
{
    if (near && near->tr == tr && near->tc == tc && near->sh == sh && near->b == b) return near;
    struct tile *t = b->tile[hash(sh, tr, tc)];
    while (t && (t->tr != tr || t->tc != tc || t->sh != sh)) t = t->next;
    if (t) near = t;
    return t;
}
static int add_to(struct form ***v, int *n, int *cap, struct form *f)
{
    if (*n && (*v)[*n - 1] == f) return 0;              /* (its references come one after another) */
    if (*n == *cap) {
        int c = *cap ? *cap * 2 : 4;
        struct form **p = realloc(*v, (size_t)c * sizeof *p);
        if (!p) return -ENOMEM;
        *v = p;
        *cap = c;
    }
    (*v)[(*n)++] = f;
    return 0;
}
static void del_from(struct form **v, int *n, const struct form *f)
{
    for (int i = *n - 1; i >= 0; i--) if (v[i] == f) { v[i] = v[--*n]; }
}
static int tile_with(struct book *b, struct form *f, int sh, int tr, int tc, int add)
{
    struct tile *q = tile_at(b, sh, tr, tc);
    if (!q) {
        if (!add) return 0;
        if (!(q = calloc(1, sizeof *q))) return -ENOMEM;
        q->b = b;
        q->tr = tr;
        q->tc = (u16)tc;
        q->sh = (u8)sh;
        unsigned h = hash(sh, tr, tc);
        q->next = b->tile[h];
        b->tile[h] = q;
    }
    if (add) return add_to(&q->f, &q->n, &q->cap, f);
    del_from(q->f, &q->n, f);
    return 0;
}
int bk_index(struct book *b, struct form *f, int add)
{
    int r = 0;
    for (const u8 *t = f->code, *end = t + f->len; t < end; t += fx_toklen(t)) {
        struct area a;
        if (t[0] == OP_REF || t[0] == OP_REFR) {        /* one cell: one tile */
            unsigned x = gu32(t + 3);
            int s = (int)(x >> 24);
            if (s != FXS_GONE && tile_with(b, f, s == FXS_OWN ? f->sheet : s - 1, (int)(x & 0xFFFFFF) >> TR, (int)(gu16(t + 1) & FXR_COL) >> TC, add)) r = -ENOMEM;
            continue;
        }
        if (t[0] != OP_AREA || !fx_area(t, f->sheet, &a)) continue;
        int r0 = a.r0 >> TR, r1 = a.r1 >> TR, c0 = a.c0 >> TC, c1 = a.c1 >> TC;
        if ((r1 - r0 + 1) > WIDE || (c1 - c0 + 1) > WIDE || (r1 - r0 + 1) * (c1 - c0 + 1) > WIDE) {
            if (add) { if (add_to(&b->wide, &b->nwide, &b->cwide, f)) r = -ENOMEM; }
            else del_from(b->wide, &b->nwide, f);
            continue;
        }
        for (int c = c0; c <= c1; c++)
            for (int k = r0; k <= r1; k++) if (tile_with(b, f, a.sh, k, c, add)) r = -ENOMEM;
    }
    if (r) b->err = r;
    return r;
}
static void index_clear(struct book *b)
{
    near = 0;
    for (int i = 0; i < 512; i++)
        while (b->tile[i]) { struct tile *t = b->tile[i]; b->tile[i] = t->next; free(t->f); free(t); }
    b->nwide = 0;
}
void bk_each_form(struct book *b, void (*fn)(struct book *, struct form *))
{
    for (int s = 0; s < b->nsh; s++)
        for (int c = 0; c < b->sh[s]->ncol; c++)
            for (int i = 0; i < b->sh[s]->col[c].n; i++) {
                struct chunk *k = b->sh[s]->col[c].ch[i];
                if (k) for (int j = 0; j < CHUNK; j++) if (k->c[j].f) fn(b, k->c[j].f);
            }
}
static void index_one(struct book *b, struct form *f) { bk_index(b, f, 1); }
void bk_unindex(struct book *b) { index_clear(b); free(b->wide); b->wide = 0; b->nwide = b->cwide = 0; }
void bk_reindex(struct book *b) { index_clear(b); bk_each_form(b, index_one); }

void bk_dirty_on(struct book *b, struct form *f)
{
    if (f->flags & FF_DIRTY) return;
    f->flags |= FF_DIRTY;
    f->next = 0;
    f->prev = b->dirty_end;
    if (b->dirty_end) b->dirty_end->next = f;
    else b->dirty = f;
    b->dirty_end = f;
    chunk_of(b, f->sheet, (int)f->row, f->col)->dirty++;
}
void bk_dirty_off(struct book *b, struct form *f)
{
    if (!(f->flags & FF_DIRTY)) return;
    f->flags &= (u8)~FF_DIRTY;
    if (f->prev) f->prev->next = f->next;
    else b->dirty = f->next;
    if (f->next) f->next->prev = f->prev;
    else b->dirty_end = f->prev;
    chunk_of(b, f->sheet, (int)f->row, f->col)->dirty--;
}
static int reads(const struct form *f, int sh, int r, int c)
{
    int own = f->sheet == sh;
    for (const u8 *t = f->code, *end = t + f->len; t < end; t += fx_toklen(t)) {
        if (t[0] < OP_REF || t[0] > OP_AREA) continue;
        unsigned x = gu32(t + 3);
        int r0 = (int)(x & 0xFFFFFF), c0 = (int)(gu16(t + 1) & FXR_COL), s = (int)(x >> 24);
        if (s ? s != sh + 1 : !own) continue;
        if (t[0] == OP_AREA) { if (r >= r0 && c >= c0 && r <= (int)gu32(t + 9) && c <= (int)(gu16(t + 7) & FXR_COL)) return 1; }
        else if (r == r0 && c == c0) return 1;
    }
    return 0;
}
/* the readers of a cell, their readers ... join the list (the list itself is the queue) */
void bk_spread(struct book *b, int sh, int r, int c)
{
    struct form *q = b->dirty_end;
    for (;;) {
        struct tile *t = tile_at(b, sh, r >> TR, c >> TC);
        if (t) {
            struct form **v = t->f;
            for (int n = t->n; n > 0; n--, v++) if (!((*v)->flags & FF_DIRTY) && reads(*v, sh, r, c)) bk_dirty_on(b, *v);
        }
        for (int i = 0; i < b->nwide; i++) if (!(b->wide[i]->flags & FF_DIRTY) && reads(b->wide[i], sh, r, c)) bk_dirty_on(b, b->wide[i]);
        q = q ? q->next : b->dirty;
        if (!q) return;
        sh = q->sheet;
        r = (int)q->row;
        c = q->col;
    }
}

/* ================================================================ recalculation */
struct frame { struct form *f; const u8 *hp; int hr, hc; };      /* a formula waiting for one it reads: where its look was */
static struct frame *fr;
static int nfr, cfr;
int val_same(const struct val *a, const struct val *b)
{
    if (a->t != b->t) return 0;
    if (a->t == VT_NUM) return a->m == b->m && a->d.e == b->d.e && a->neg == b->neg;
    if (a->t == VT_STR) return a->len == b->len && !memcmp(a->s, b->s, (size_t)a->len);
    return a->t == VT_EMPTY || a->i == b->i;
}
static void store(struct book *b, struct form *f, const struct val *v)
{
    struct val *o = &f->cell->v;
    b->evals++;
    if (!val_same(v, o)) {
        if (v->t == VT_STR || o->t == VT_STR) {
            struct val n;
            val_dup(&n, v);             /* (no memory: the cell says #MEM!) */
            val_free(o);
            *o = n;
        } else *o = *v;
        if (b->touch) b->touch(b, f->sheet, (int)f->row, f->col);
    }
    if (b->tmp) fx_tmp_reset(b);
    bk_dirty_off(b, f);
    f->flags &= (u8)~(FF_BUSY | FF_CYCLE);
}
/* f computed. Run into a cell that waits itself, that one is computed first and f begun again: most formulas stand
 * in the order they are computed in and are run once. No recursion: the waiting ones are frames */
static int compute(struct book *b, struct form *f)
{
    struct fxctx x;
    x.b = b;
    nfr = 0;
    x.hp = 0;
    for (;;) {
        struct val v;
        f->flags |= FF_BUSY;
        x.stop = 0;
        if (f->flags & FF_CYCLE) v_err(&v, E_CYCLE);
        else {
            x.sh = f->sheet;
            x.r = (int)f->row;
            x.c = f->col;
            fx_eval(&x, f->code, f->len, &v);
        }
        if (x.stop && !(x.stop->flags & FF_BUSY)) {
            if (nfr == cfr) {
                int c = cfr ? cfr * 2 : 32;
                struct frame *p = realloc(fr, (size_t)c * sizeof *p);
                if (!p) {               /* (they stay waiting: said) */
                    f->flags &= (u8)~(FF_BUSY | FF_CYCLE);
                    while (nfr) fr[--nfr].f->flags &= (u8)~(FF_BUSY | FF_CYCLE);
                    return -ENOMEM;
                }
                fr = p;
                cfr = c;
            }
            fr[nfr++] = (struct frame){ f, x.hp, x.hr, x.hc };
            f = x.stop;
            x.hp = 0;
            continue;
        }
        if (x.stop) {                   /* everyone from that one up to f is in the loop */
            for (int i = nfr - 1; i >= 0 && f != x.stop; i--) { fr[i].f->flags |= FF_CYCLE; if (fr[i].f == x.stop) break; }
            v_err(&v, E_CYCLE);
        }
        store(b, f, &v);
        if (!nfr) return 0;
        nfr--;
        f = fr[nfr].f;
        x.hp = fr[nfr].hp;
        x.hr = fr[nfr].hr;
        x.hc = fr[nfr].hc;
    }
}
int bk_recalc(struct book *b)
{
    int r = 0;
    while (b->dirty && !r) r = compute(b, b->dirty);
    if (cfr > 1024) { free(fr); fr = 0; cfr = 0; }
    return r;
}
static void volatile_on(struct book *b, struct form *f)
{
    if (f->flags & FF_VOL && !(f->flags & FF_DIRTY)) { bk_dirty_on(b, f); bk_spread(b, f->sheet, (int)f->row, f->col); }
}
int bk_recalc_all(struct book *b, int only_volatile)
{
    bk_each_form(b, only_volatile ? volatile_on : bk_dirty_on);
    return bk_recalc(b);
}

void bk_settled(struct book *b) { while (b->dirty) bk_dirty_off(b, b->dirty); }

