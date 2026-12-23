/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's sheets (fx.h): cells kept 32 of a column at a time only where something is, who reads whom (an
 * index by tiles of 16 rows and 8 columns), recalculation of what changed in dependency order with a stack of its
 * own on the heap, and a log of steps for undo and redo: every change goes through swap(), which keeps what was
 * there, so undoing is the same operation again. */
#include "fx.h"

#define TR 4                            /* a tile: 16 rows, 8 columns */
#define TC 3
#define WIDE 64                         /* an area over more tiles than this is kept in one list instead */
struct tile { struct tile *next; struct form **f; int tr; u16 tc; u8 sh; int n, cap; };

enum { U_CELL, U_LINES, U_COLW, U_SHEET, U_NAME };
struct uent {                           /* one change: what was there before */
    struct uent *next;
    u8 kind, sh, col;
    u16 c, style;
    int r, n;
    struct val v;
    union { struct form *f; struct sheet *s; char *name; };
};
struct ustep { struct ustep *next; const char *what; struct uent *e; };

/* ================================================================ cells */
struct cell *bk_cell(const struct book *b, int sh, int r, int c)
{
    if (sh >= b->nsh) return 0;
    const struct sheet *s = b->sh[sh];
    if (c >= s->ncol) return 0;
    const struct column *k = &s->col[c];
    int i = (int)((unsigned)r / CHUNK);
    if (i >= k->n || !k->ch[i]) return 0;
    return &k->ch[i]->c[(unsigned)r % CHUNK];
}
static struct chunk *chunk_of(const struct book *b, int sh, int r, int c) { return b->sh[sh]->col[c].ch[r / CHUNK]; }
struct cell *bk_make(struct book *b, int sh, int r, int c)
{
    struct sheet *s = b->sh[sh];
    if (c >= s->ncol) {
        int n = (c | 7) + 1;
        struct column *k = realloc(s->col, (size_t)n * sizeof *k);
        if (!k) return 0;
        memset(k + s->ncol, 0, (size_t)(n - s->ncol) * sizeof *k);
        s->col = k;
        s->ncol = n;
    }
    struct column *k = &s->col[c];
    int i = r / CHUNK;
    if (i >= k->n) {
        int n = i + 1 + i / 4;
        struct chunk **p = realloc(k->ch, (size_t)n * sizeof *p);
        if (!p) return 0;
        memset(p + k->n, 0, (size_t)(n - k->n) * sizeof *p);
        k->ch = p;
        k->n = n;
    }
    if (!k->ch[i] && !(k->ch[i] = calloc(1, sizeof *k->ch[i]))) return 0;
    return &k->ch[i]->c[r % CHUNK];
}
static int filled(const struct cell *c) { return c->v.t != VT_EMPTY || c->f || c->style; }
static void val_free(struct val *v) { if (v->t == VT_STR) free((void *)v->s); v_empty(v); }
static int val_dup(struct val *o, const struct val *v)  /* a copy with a text of its own */
{
    *o = *v;
    if (v->t != VT_STR) return 0;
    char *t = malloc((size_t)v->len + 1);
    if (!t) { v_err(o, E_MEM); return -ENOMEM; }
    memcpy(t, v->s, (size_t)v->len);
    t[v->len] = 0;
    o->s = t;
    return 0;
}
void bk_extent(const struct book *b, int sh, int *rows, int *cols)
{
    const struct sheet *s = b->sh[sh];
    *rows = *cols = 0;
    for (int c = 0; c < s->ncol; c++)
        for (int i = s->col[c].n - 1; i >= 0; i--) {
            const struct chunk *k = s->col[c].ch[i];
            int j = CHUNK - 1;
            if (!k || !k->used) continue;
            while (j >= 0 && !filled(&k->c[j])) j--;
            if (j < 0) continue;
            if (i * CHUNK + j + 1 > *rows) *rows = i * CHUNK + j + 1;
            *cols = c + 1;
            break;
        }
}

/* ================================================================ who reads whom */
static unsigned hash(int sh, int tr, int tc) { return (unsigned)(tr + tc * 37 + sh * 101) & 511; }
static struct tile *tile_at(const struct book *b, int sh, int tr, int tc)
{
    struct tile *t = b->tile[hash(sh, tr, tc)];
    while (t && (t->tr != tr || t->tc != tc || t->sh != sh)) t = t->next;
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
static int index_form(struct book *b, struct form *f, int add)
{
    int r = 0;
    for (int i = 0; i < f->len; i += fx_toklen(f->code + i)) {
        const u8 *t = f->code + i;
        struct area a;
        if ((t[0] != OP_REF && t[0] != OP_REFR && t[0] != OP_AREA) || !fx_area(t, f->sheet, &a)) continue;
        int r0 = a.r0 >> TR, r1 = a.r1 >> TR, c0 = a.c0 >> TC, c1 = a.c1 >> TC;
        if ((r1 - r0 + 1) > WIDE || (c1 - c0 + 1) > WIDE || (r1 - r0 + 1) * (c1 - c0 + 1) > WIDE) {
            if (add) { if (add_to(&b->wide, &b->nwide, &b->cwide, f)) r = -ENOMEM; }
            else del_from(b->wide, &b->nwide, f);
            continue;
        }
        for (int c = c0; c <= c1; c++)
            for (int k = r0; k <= r1; k++) {
                struct tile *q = tile_at(b, a.sh, k, c);
                if (!q) {
                    if (!add) continue;
                    if (!(q = calloc(1, sizeof *q))) { r = -ENOMEM; continue; }
                    q->tr = k;
                    q->tc = (u16)c;
                    q->sh = (u8)a.sh;
                    unsigned h = hash(a.sh, k, c);
                    q->next = b->tile[h];
                    b->tile[h] = q;
                }
                if (add) { if (add_to(&q->f, &q->n, &q->cap, f)) r = -ENOMEM; }
                else del_from(q->f, &q->n, f);
            }
    }
    if (r) b->err = r;
    return r;
}
static void index_clear(struct book *b)
{
    for (int i = 0; i < 512; i++)
        while (b->tile[i]) { struct tile *t = b->tile[i]; b->tile[i] = t->next; free(t->f); free(t); }
    b->nwide = 0;
}
static void each_form(struct book *b, void (*fn)(struct book *, struct form *))
{
    for (int s = 0; s < b->nsh; s++)
        for (int c = 0; c < b->sh[s]->ncol; c++)
            for (int i = 0; i < b->sh[s]->col[c].n; i++) {
                struct chunk *k = b->sh[s]->col[c].ch[i];
                if (k) for (int j = 0; j < CHUNK; j++) if (k->c[j].f) fn(b, k->c[j].f);
            }
}
static void index_one(struct book *b, struct form *f) { index_form(b, f, 1); }
void bk_reindex(struct book *b) { index_clear(b); each_form(b, index_one); }

static void dirty_on(struct book *b, struct form *f)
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
static void dirty_off(struct book *b, struct form *f)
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
    for (int i = 0; i < f->len; i += fx_toklen(f->code + i)) {
        const u8 *t = f->code + i;
        struct area a;
        if (t[0] < OP_REF || t[0] > OP_AREA || !fx_area(t, f->sheet, &a)) continue;
        if (r >= a.r0 && r <= a.r1 && c >= a.c0 && c <= a.c1 && a.sh == sh) return 1;
    }
    return 0;
}
/* the readers of a cell, their readers ... join the list (the list itself is the queue) */
static void spread(struct book *b, int sh, int r, int c)
{
    struct form *q = b->dirty_end;
    for (;;) {
        struct tile *t = tile_at(b, sh, r >> TR, c >> TC);
        if (t) for (int i = 0; i < t->n; i++) if (!(t->f[i]->flags & FF_DIRTY) && reads(t->f[i], sh, r, c)) dirty_on(b, t->f[i]);
        for (int i = 0; i < b->nwide; i++) if (!(b->wide[i]->flags & FF_DIRTY) && reads(b->wide[i], sh, r, c)) dirty_on(b, b->wide[i]);
        q = q ? q->next : b->dirty;
        if (!q) return;
        sh = q->sheet;
        r = (int)q->row;
        c = q->col;
    }
}

/* ================================================================ recalculation */
struct frame { struct form *f; int r; u16 pc, c; };     /* a formula waiting for one it reads: where the look was */
static struct frame *fr;
static int nfr, cfr;
static int frame(struct form *f)
{
    if (nfr == cfr) {
        int c = cfr ? cfr * 2 : 32;
        struct frame *p = realloc(fr, (size_t)c * sizeof *p);
        if (!p) return -ENOMEM;
        fr = p;
        cfr = c;
    }
    fr[nfr++] = (struct frame){ f, -1, 0, 0 };
    f->flags |= FF_BUSY;
    return 0;
}
static void cycle(const struct form *f)         /* met again: everyone from it up is in the loop */
{
    int i = nfr - 1;
    while (i >= 0 && fr[i].f != f) i--;
    for (; i >= 0 && i < nfr; i++) fr[i].f->flags |= FF_CYCLE;
}
/* the next formula the top frame reads that is not computed yet -> it, 0: all are */
static struct form *waits(struct book *b, struct frame *t)
{
    const struct form *f = t->f;
    for (; t->pc < f->len; t->pc = (u16)(t->pc + fx_toklen(f->code + t->pc)), t->r = -1) {
        const u8 *p = f->code + t->pc;
        struct area a;
        if (p[0] < OP_REF || p[0] > OP_AREA || !fx_area(p, f->sheet, &a) || a.sh >= b->nsh) continue;
        const struct sheet *s = b->sh[a.sh];
        int c = a.c0, r = a.r0;
        if (t->r >= 0) { r = t->r; c = t->c; }
        for (; c <= a.c1 && c < s->ncol; c++, r = a.r0) {
            const struct column *k = &s->col[c];
            while (r <= a.r1 && r / CHUNK < k->n) {
                const struct chunk *h = k->ch[r / CHUNK];
                if (!h || !h->dirty) { r = (r / CHUNK + 1) * CHUNK; continue; }
                struct form *g = h->c[r % CHUNK].f;
                if (g && g->flags & FF_DIRTY) {
                    if (g->flags & FF_BUSY) cycle(g);
                    else { t->r = r; t->c = (u16)c; return g; }
                }
                r++;
            }
        }
    }
    return 0;
}
static int same(const struct val *a, const struct val *b)
{
    if (a->t != b->t) return 0;
    if (a->t == VT_NUM) return a->m == b->m && a->d.e == b->d.e && a->neg == b->neg;
    if (a->t == VT_STR) return a->len == b->len && !memcmp(a->s, b->s, (size_t)a->len);
    return a->t == VT_EMPTY || a->i == b->i;
}
static int compute(struct book *b, struct form *first)
{
    nfr = 0;
    if (frame(first)) return -ENOMEM;
    while (nfr) {
        struct frame *t = &fr[nfr - 1];
        struct form *g = waits(b, t), *f = t->f;
        if (g) {
            if (!frame(g)) continue;
            while (nfr) fr[--nfr].f->flags &= (u8)~(FF_BUSY | FF_CYCLE);        /* (they stay waiting: said) */
            return -ENOMEM;
        }
        struct val v;
        if (f->flags & FF_CYCLE) v_err(&v, E_CYCLE);
        else {
            struct fxctx x = { b, f->sheet, (int)f->row, f->col };
            fx_eval(&x, f->code, f->len, &v);
        }
        b->evals++;
        if (!same(&v, &f->cell->v)) {
            struct val o;
            val_dup(&o, &v);            /* (no memory: the cell says #MEM!) */
            val_free(&f->cell->v);
            f->cell->v = o;
            if (b->touch) b->touch(b, f->sheet, (int)f->row, f->col);
        }
        fx_tmp_reset(b);
        dirty_off(b, f);
        f->flags &= (u8)~(FF_BUSY | FF_CYCLE);
        nfr--;
    }
    return 0;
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
    if (f->flags & FF_VOL && !(f->flags & FF_DIRTY)) { dirty_on(b, f); spread(b, f->sheet, (int)f->row, f->col); }
}
int bk_recalc_all(struct book *b, int only_volatile)
{
    each_form(b, only_volatile ? volatile_on : dirty_on);
    return bk_recalc(b);
}

void bk_settled(struct book *b) { while (b->dirty) dirty_off(b, b->dirty); }

/* ================================================================ one change, and what was there */
static void form_free(struct form *f) { free(f); }
static void unhook(struct book *b, struct form *f) { dirty_off(b, f); index_form(b, f, 0); f->cell = 0; }
static void hook(struct book *b, struct form *f, struct cell *c, int sh, int r, int col)
{
    f->cell = c;
    f->sheet = (u8)sh;
    f->row = (unsigned)r;
    f->col = (u16)col;
    f->flags &= FF_VOL;
    index_form(b, f, 1);
    dirty_on(b, f);
}
/* the cell's contents and the entry's change places; its readers wait for a computation */
static int swap(struct book *b, struct uent *e)
{
    int sh = e->sh, r = e->r, c = e->c, had, has;
    struct cell *k = bk_make(b, sh, r, c);
    if (!k) return -ENOMEM;
    struct chunk *h = chunk_of(b, sh, r, c);
    struct cell o = *k;
    had = filled(k);
    if (o.f) unhook(b, o.f);
    int moved = o.f || e->f || !same(&o.v, &e->v);
    k->v = e->v;
    k->f = e->f;
    k->style = e->style;
    e->v = o.v;
    e->f = o.f;
    e->style = o.style;
    has = filled(k);
    h->used = (u8)(h->used + has - had);
    if (k->f) hook(b, k->f, k, sh, r, c);
    if (moved) spread(b, sh, r, c);
    if (b->touch) b->touch(b, sh, r, c);
    if (!h->used) { b->sh[sh]->col[c].ch[r / CHUNK] = 0; free(h); }
    return 0;
}
static void uent_free(struct uent *e)
{
    if (e->kind == U_CELL) { val_free(&e->v); form_free(e->f); }
    else if (e->kind == U_NAME) free(e->name);
    else if (e->kind == U_SHEET && e->s) {
        struct sheet *s = e->s;
        for (int c = 0; c < s->ncol; c++) {
            for (int i = 0; i < s->col[c].n; i++)
                if (s->col[c].ch[i]) {
                    for (int j = 0; j < CHUNK; j++) { val_free(&s->col[c].ch[i]->c[j].v); form_free(s->col[c].ch[i]->c[j].f); }
                    free(s->col[c].ch[i]);
                }
            free(s->col[c].ch);
        }
        free(s->col);
        free(s->colw);
        free(s->rowh);
        free(s);
    }
    free(e);
}
static void step_free(struct ustep *u)
{
    while (u) {
        struct ustep *n = u->next;
        while (u->e) { struct uent *e = u->e; u->e = e->next; uent_free(e); }
        free(u);
        u = n;
    }
}
void bk_forget(struct book *b) { step_free(b->undo); step_free(b->redo); b->undo = b->redo = 0; b->nundo = 0; }
static void lines_now(struct book *b, int sh, int col, int at, int n);
static int lines_room(struct book *b, int sh, int col, int at, int n);
static int sheet_now(struct book *b, struct uent *e);
static int apply(struct book *b, struct uent *e)        /* the change made, e now holds the way back */
{
    switch (e->kind) {
    case U_CELL: return swap(b, e);
    case U_LINES: {
        int r = lines_room(b, e->sh, e->col, e->r, e->n);
        if (r) return r;
        lines_now(b, e->sh, e->col, e->r, e->n);
        e->n = -e->n;
        return 0;
    }
    case U_COLW: {
        struct sheet *s = b->sh[e->sh];
        if (e->c >= s->ncolw) {
            int n = (e->c | 15) + 1;
            u16 *w = realloc(s->colw, (size_t)n * sizeof *w);
            if (!w) return -ENOMEM;
            memset(w + s->ncolw, 0, (size_t)(n - s->ncolw) * sizeof *w);
            s->colw = w;
            s->ncolw = n;
        }
        int o = s->colw[e->c];
        s->colw[e->c] = (u16)e->n;
        e->n = o;
        return 0;
    }
    case U_NAME: {
        char o[32];
        memcpy(o, b->sh[e->sh]->name, 32);
        memcpy(b->sh[e->sh]->name, e->name, 32);
        memcpy(e->name, o, 32);
        return 0;
    }
    case U_SHEET: return sheet_now(b, e);
    }
    return 0;
}
/* a change of the step being made: done now, its way back first in the step's list. e is taken over */
static int change(struct book *b, struct uent *e)
{
    int r = apply(b, e);
    if (r) { b->err = r; uent_free(e); return r; }
    if (b->cur) { e->next = b->cur->e; b->cur->e = e; }
    else uent_free(e);
    return 0;
}
static struct uent *ent(struct book *b, int kind, int sh, int r, int c)
{
    struct uent *e = calloc(1, sizeof *e);
    if (!e) { b->err = -ENOMEM; return 0; }
    e->kind = (u8)kind;
    e->sh = (u8)sh;
    e->r = r;
    e->c = (u16)c;
    return e;
}
int bk_begin(struct book *b, const char *what)
{
    b->err = 0;
    b->cur = calloc(1, sizeof *b->cur);
    if (!b->cur) return b->err = -ENOMEM;
    b->cur->what = what;
    return 0;
}
int bk_end(struct book *b)
{
    int r = b->err, e;
    struct ustep *u = b->cur;
    b->cur = 0;
    if (u && u->e) {
        u->next = b->undo;
        b->undo = u;
        b->nundo++;
        step_free(b->redo);
        b->redo = 0;
        b->edits++;
    } else step_free(u);
    e = bk_recalc(b);
    return r ? r : e;
}
static const char *back(struct book *b, struct ustep **from, struct ustep **to)
{
    struct ustep *u = *from;
    if (!u) return 0;
    *from = u->next;
    struct uent *e = u->e, *done = 0;
    b->err = 0;
    while (e) {                         /* the last change first; the way back again in the other order */
        struct uent *n = e->next;
        int r = apply(b, e);
        if (r) b->err = r;
        e->next = done;
        done = e;
        e = n;
    }
    u->e = done;
    u->next = *to;
    *to = u;
    int r = bk_recalc(b);
    if (r) b->err = r;
    return u->what;
}
const char *bk_undo(struct book *b) { const char *w = back(b, &b->undo, &b->redo); if (w) { b->edits--; b->nundo--; } return w; }
const char *bk_redo(struct book *b) { const char *w = back(b, &b->redo, &b->undo); if (w) { b->edits++; b->nundo++; } return w; }

/* ================================================================ what the program asks for */
static u8 scratch[FX_CODE];             /* a formula being made (never two at once) */
static struct form *form_new(const u8 *code, int len, int vol)
{
    struct form *f = malloc(sizeof *f + (size_t)len);
    if (!f) return 0;
    memset(f, 0, sizeof *f);
    f->len = (u16)len;
    f->flags = vol ? FF_VOL : 0;
    memcpy(f->code, code, (size_t)len);
    return f;
}
static int is_vol(const u8 *code, int len)
{
    for (int i = 0; i < len; i += fx_toklen(code + i)) if (code[i] == OP_FN && fx_fn[code[i + 1]].flags & FNF_VOL) return 1;
    return 0;
}
int bk_set(struct book *b, int sh, int r, int c, const struct val *v, const u8 *code, int len, int style)
{
    if (sh < 0 || sh >= b->nsh || r < 0 || r >= FX_ROWS || c < 0 || c >= FX_COLS) return b->err = -EINVAL;
    const struct cell *k = bk_cell(b, sh, r, c);
    struct uent *e = ent(b, U_CELL, sh, r, c);
    if (!e) return -ENOMEM;
    e->style = style >= 0 ? (u16)style : k ? k->style : 0;
    int err = 0;
    if (v) err = val_dup(&e->v, v);
    if (code && !err && !(e->f = form_new(code, len, is_vol(code, len)))) err = -ENOMEM;
    if (err) { uent_free(e); return b->err = err; }
    if (!k && e->v.t == VT_EMPTY && !e->f && !e->style) { uent_free(e); return 0; }
    return change(b, e);
}
int bk_put(struct book *b, int sh, int r, int c, const struct val *v, const u8 *code, int len, int style)
{
    struct cell *k = bk_make(b, sh, r, c);
    if (!k) return -ENOMEM;
    if (filled(k)) return -EINVAL;      /* (a cell given twice) */
    if (val_dup(&k->v, v)) { v_empty(&k->v); return -ENOMEM; }
    if (code) {
        if (!(k->f = form_new(code, len, is_vol(code, len)))) { val_free(&k->v); return -ENOMEM; }
        k->f->cell = k;
        k->f->sheet = (u8)sh;
        k->f->row = (unsigned)r;
        k->f->col = (u16)c;
    }
    k->style = (u16)style;
    if (filled(k)) chunk_of(b, sh, r, c)->used++;
    return 0;
}
int bk_style(struct book *b, int sh, int r, int c, int style)
{
    const struct cell *k = bk_cell(b, sh, r, c);
    if ((k ? k->style : 0) == style) return 0;
    struct val v;
    v_empty(&v);
    return bk_set(b, sh, r, c, k ? &k->v : &v, k && k->f ? k->f->code : 0, k && k->f ? k->f->len : 0, style);
}
static int with_fmt(struct book *b, int style, int fmt)         /* the style with this number format */
{
    struct style s = b->style[style];
    s.fmt = (u16)fmt;
    return bk_mkstyle(b, &s);
}
/* a sum or difference with one date in it is a date */
static int date_sum(const struct book *b, const u8 *code, int len, int sh)
{
    int dates = 0;
    for (int i = 0; i < len; i += fx_toklen(code + i)) {
        int op = code[i], s, r, c;
        if (op == OP_REF) {
            fx_ref(code + i + 1, sh, &s, &r, &c);
            const struct cell *k = s >= 0 ? bk_cell(b, s, r, c) : 0;
            if (k && nf_isdate(b->fmt[b->style[k->style].fmt])) dates++;
        } else if (op != OP_INT && op != OP_NUM && op != OP_ADD && op != OP_SUB && op != OP_PAREN) return 0;
    }
    return dates == 1;
}
int bk_input(struct book *b, int sh, int r, int c, const char *t)
{
    u8 *code = scratch;
    const struct cell *k = bk_cell(b, sh, r, c);
    int style = k ? k->style : 0, n = (int)strlen(t), fmt = FMT_GENERAL;
    struct val v;
    v_empty(&v);
    if (t[0] == '=' && n > 1 && b->style[style].fmt != FMT_TEXT) {
        int vol, len = fx_compile(b, t + 1, code, FX_CODE, &vol);
        if (len < 0) return len;
        if (len > 3 && code[len - 3] == OP_FN) {        /* (a date's function shows as a date) */
            const char *f = fx_fn[code[len - 2]].name;
            if (!strcmp(f, "TODAY") || !strcmp(f, "DATE") || !strcmp(f, "EDATE") || !strcmp(f, "EOMONTH") || !strcmp(f, "DATEVALUE")) fmt = FMT_DATE;
            else if (!strcmp(f, "NOW")) fmt = FMT_DATETIME;
            else if (!strcmp(f, "TIME")) fmt = FMT_TIME;
        } else if (len == 3 && code[0] == OP_FN) fmt = !strcmp(fx_fn[code[1]].name, "TODAY") ? FMT_DATE : !strcmp(fx_fn[code[1]].name, "NOW") ? FMT_DATETIME : 0;
        if (!fmt && date_sum(b, code, len, sh)) fmt = FMT_DATE;
        if (fmt && b->style[style].fmt == FMT_GENERAL && (fmt = with_fmt(b, style, fmt)) >= 0) style = fmt;
        return bk_set(b, sh, r, c, k ? &k->v : &v, code, len, style);
    }
    if (n > FX_STR) { fx_errtext = "The text is too long (32767 bytes at most)"; fx_errpos = FX_STR; return -EINVAL; }
    if (t[0] == '\'') v_str(&v, t + 1, n - 1);
    else if (b->style[style].fmt == FMT_TEXT && n) v_str(&v, t, n);
    else fmt = nf_input(t, n, b->point, &v);
    if (fmt && b->style[style].fmt == FMT_GENERAL && (fmt = with_fmt(b, style, fmt)) >= 0) style = fmt;
    return bk_set(b, sh, r, c, &v, 0, 0, style);
}
/* the area cut to the used part of its sheet */
static struct area used(const struct book *b, const struct area *a)
{
    struct area u = *a;
    int rows, cols;
    bk_extent(b, a->sh, &rows, &cols);
    if (u.r1 >= rows) u.r1 = rows - 1;
    if (u.c1 >= cols) u.c1 = cols - 1;
    return u;
}
int bk_clear(struct book *b, const struct area *a)
{
    struct area u = used(b, a);
    for (int c = u.c0; c <= u.c1; c++)
        for (int r = u.r0; r <= u.r1; r++) {
            const struct cell *k = bk_cell(b, u.sh, r, c);
            if (!k) { r |= CHUNK - 1; continue; }
            if (k->v.t != VT_EMPTY || k->f) if (bk_set(b, u.sh, r, c, 0, 0, 0, -1)) return b->err;
        }
    return 0;
}
int bk_colw(struct book *b, int sh, int c, int w)
{
    struct uent *e = ent(b, U_COLW, sh, 0, c);
    if (!e) return -ENOMEM;
    e->n = w;
    return change(b, e);
}

/* ---- every formula's references changed by fn (recorded; the cells are where they were) ---- */
static struct { int (*fn)(u8 *, int, int); struct book *b; } RW;
static int A[8];
static struct area AR;
static void rewrite(struct book *b, struct form *f)
{
    if (b->err) return;
    int i = 0, any = 0;
    for (; i < f->len && !any; i += fx_toklen(f->code + i)) any = f->code[i] >= OP_REF && f->code[i] <= OP_AREA;
    if (!any) return;
    struct uent *e = ent(b, U_CELL, f->sheet, (int)f->row, f->col);
    if (!e) return;
    if (!(e->f = form_new(f->code, f->len, f->flags & FF_VOL))) { b->err = -ENOMEM; free(e); return; }
    if (!RW.fn(e->f->code, f->len, f->sheet)) { uent_free(e); return; }
    e->style = f->cell->style;
    if (val_dup(&e->v, &f->cell->v)) { b->err = -ENOMEM; uent_free(e); return; }
    change(b, e);
}
/* (rewrite puts a new formula where the old was: the walk by chunks is not disturbed) */
static int rw_lines(u8 *c, int n, int own) { return fx_lines(c, n, own, A[0], A[1], A[2], A[3]); }
static int rw_moved(u8 *c, int n, int own) { return fx_moved(c, n, own, &AR, A[0], A[1], A[2]); }
static int rw_sheets(u8 *c, int n, int own) { (void)own; return fx_sheets(c, n, A[0], A[1]); }

/* room for the rows to go to, before anything moves (0: lines_now cannot fail) */
static int lines_room(struct book *b, int sh, int col, int at, int n)
{
    struct sheet *s = b->sh[sh];
    int rows, cols;
    if (n <= 0) return 0;
    bk_extent(b, sh, &rows, &cols);
    if (col) {
        if (cols > at && cols + n > FX_COLS) return -ENOSPC;
        if (s->ncol > at) {
            int m = s->ncol + n > FX_COLS ? FX_COLS : s->ncol + n;
            struct column *k = realloc(s->col, (size_t)m * sizeof *k);
            if (!k) return -ENOMEM;
            memset(k + s->ncol, 0, (size_t)(m - s->ncol) * sizeof *k);
            s->col = k;
            s->ncol = m;
        }
        if (s->ncolw > at) {
            int m = s->ncolw + n > FX_COLS ? FX_COLS : s->ncolw + n;
            u16 *w = realloc(s->colw, (size_t)m * sizeof *w);
            if (!w) return -ENOMEM;
            memset(w + s->ncolw, 0, (size_t)(m - s->ncolw) * sizeof *w);
            s->colw = w;
            s->ncolw = m;
        }
        return 0;
    }
    if (rows > at && rows + n > FX_ROWS) return -ENOSPC;
    for (int c = 0; c < s->ncol; c++)
        for (int r = at; r < rows; r++) {
            const struct cell *k = bk_cell(b, sh, r, c);
            if (!k) { r |= CHUNK - 1; continue; }
            if (filled(k) && !bk_make(b, sh, r + n, c)) return -ENOMEM;
        }
    if (s->nrowh > at) {
        int m = s->nrowh + n > FX_ROWS ? FX_ROWS : s->nrowh + n;
        u8 *h = realloc(s->rowh, (size_t)m);
        if (!h) return -ENOMEM;
        memset(h + s->nrowh, 0, (size_t)(m - s->nrowh));
        s->rowh = h;
        s->nrowh = m;
    }
    return 0;
}
static void carry(struct book *b, int sh, int c, int from, int to)      /* a cell to another row, as it is */
{
    struct cell *k = bk_cell(b, sh, from, c);
    if (!k || !filled(k)) return;
    struct cell *t = bk_make(b, sh, to, c);     /* (lines_room made it; going up it can only be missing with memory) */
    if (!t) { b->err = -ENOMEM; return; }
    struct chunk *h0 = chunk_of(b, sh, from, c), *h1 = chunk_of(b, sh, to, c);
    *t = *k;
    memset(k, 0, sizeof *k);
    h0->used--;
    h1->used++;
    if (t->f) {
        t->f->cell = t;
        t->f->row = (unsigned)to;
        if (t->f->flags & FF_DIRTY) { h0->dirty--; h1->dirty++; }
    }
}
static void lines_now(struct book *b, int sh, int col, int at, int n)
{
    struct sheet *s = b->sh[sh];
    int k = n < 0 ? -n : n, rows, cols;
    if (col) {
        if (s->ncol > at) {
            int m = s->ncol - at - k;   /* the columns that move */
            if (m < 0) m = 0;
            if (n > 0) {
                for (int c = s->ncol - k > at ? s->ncol - k : at; c < s->ncol; c++) free(s->col[c].ch);   /* (empty ones) */
                memmove(s->col + at + k, s->col + at, (size_t)m * sizeof *s->col);
                memset(s->col + at, 0, (size_t)(s->ncol - at - m) * sizeof *s->col);
            } else {
                for (int c = at; c < at + k && c < s->ncol; c++) {
                    for (int i = 0; i < s->col[c].n; i++) free(s->col[c].ch[i]);
                    free(s->col[c].ch);
                }
                memmove(s->col + at, s->col + at + k, (size_t)m * sizeof *s->col);
                memset(s->col + at + m, 0, (size_t)(s->ncol - at - m) * sizeof *s->col);
            }
            for (int c = at; c < s->ncol; c++)
                for (int i = 0; i < s->col[c].n; i++)
                    if (s->col[c].ch[i]) for (int j = 0; j < CHUNK; j++) if (s->col[c].ch[i]->c[j].f) s->col[c].ch[i]->c[j].f->col = (u16)c;
        }
        if (s->ncolw > at) {
            int m = s->ncolw - at - k;
            if (m < 0) m = 0;
            if (n > 0) { memmove(s->colw + at + k, s->colw + at, (size_t)m * 2); memset(s->colw + at, 0, (size_t)(s->ncolw - at - m) * 2); }
            else { memmove(s->colw + at, s->colw + at + k, (size_t)m * 2); memset(s->colw + at + m, 0, (size_t)(s->ncolw - at - m) * 2); }
        }
        return;
    }
    bk_extent(b, sh, &rows, &cols);
    for (int c = 0; c < cols; c++) {
        if (n > 0) {
            for (int r = rows - 1; r >= at; r--) {
                if (!bk_cell(b, sh, r, c)) { r &= ~(CHUNK - 1); continue; }
                carry(b, sh, c, r, r + k);
            }
        } else
            for (int r = at + k; r < rows; r++) {
                if (!bk_cell(b, sh, r, c)) { r |= CHUNK - 1; continue; }
                carry(b, sh, c, r, r - k);
            }
        for (int i = at / CHUNK; i < s->col[c].n; i++)  /* the ones left empty */
            if (s->col[c].ch[i] && !s->col[c].ch[i]->used) { free(s->col[c].ch[i]); s->col[c].ch[i] = 0; }
    }
    if (s->nrowh > at) {
        int m = s->nrowh - at - k;
        if (m < 0) m = 0;
        if (n > 0) { memmove(s->rowh + at + k, s->rowh + at, (size_t)m); memset(s->rowh + at, 0, (size_t)(s->nrowh - at - m)); }
        else { memmove(s->rowh + at, s->rowh + at + k, (size_t)m); memset(s->rowh + at + m, 0, (size_t)(s->nrowh - at - m)); }
    }
}
int bk_lines(struct book *b, int sh, int col, int at, int n)
{
    int max = col ? FX_COLS : FX_ROWS, r;
    if (!n || at < 0 || at >= max || (n < 0 ? at - n > max : n > max - at)) return b->err = -EINVAL;
    if ((r = lines_room(b, sh, col, at, n))) return b->err = r;
    if (n < 0) {                        /* what goes is kept for undo, its looks and widths too */
        struct area a = { sh, col ? 0 : at, col ? at : 0, col ? FX_ROWS - 1 : at - n - 1, col ? at - n - 1 : FX_COLS - 1 };
        a = used(b, &a);
        for (int c = a.c0; c <= a.c1; c++)
            for (int i = a.r0; i <= a.r1; i++) {
                const struct cell *k = bk_cell(b, sh, i, c);
                if (!k) { i |= CHUNK - 1; continue; }
                if (filled(k) && bk_set(b, sh, i, c, 0, 0, 0, 0)) return b->err;
            }
        if (col) for (int c = at; c < at - n && c < b->sh[sh]->ncolw; c++) if (b->sh[sh]->colw[c]) bk_colw(b, sh, c, 0);
    }
    A[0] = sh; A[1] = col; A[2] = at; A[3] = n;
    RW.fn = rw_lines;
    each_form(b, rewrite);
    if (b->err) return b->err;
    struct uent *e = ent(b, U_LINES, sh, at, 0);
    if (!e) return -ENOMEM;
    e->col = (u8)col;
    e->n = n;
    return change(b, e);
}

/* ---- copies ---- */
static int style_from(struct book *b, const struct book *src, int st)
{
    if (src == b || !st || st >= src->nstyle) return src == b ? st : 0;
    struct style s = src->style[st];
    int f = bk_mkfmt(b, src->fmt[s.fmt]);
    s.fmt = (u16)(f < 0 ? 0 : f);
    f = bk_mkstyle(b, &s);
    return f < 0 ? 0 : f;
}
int bk_copy(struct book *b, const struct book *src, const struct area *from, int sh, int r, int c, int nr, int nc)
{
    u8 *code = scratch;
    struct area u = used(src, from);
    int h = from->r1 - from->r0 + 1, w = from->c1 - from->c0 + 1, uh = u.r1 - u.r0 + 1, uw = u.c1 - u.c0 + 1;
    if (r + nr > FX_ROWS) nr = FX_ROWS - r;
    if (c + nc > FX_COLS) nc = FX_COLS - c;
    if (uh < 0) uh = 0;
    if (uw < 0) uw = 0;
    struct cell *s = calloc((size_t)(uh * uw) + 1, sizeof *s);  /* the source first: the target may lie over it */
    if (!s) return b->err = -ENOMEM;
    int err = 0;
    for (int i = 0; i < uh && !err; i++)
        for (int j = 0; j < uw && !err; j++) {
            const struct cell *k = bk_cell(src, u.sh, u.r0 + i, u.c0 + j);
            struct cell *o = &s[i * uw + j];
            if (!k) continue;
            o->style = (u16)style_from(b, src, k->style);
            err = val_dup(&o->v, &k->v);
            if (k->f && !err && !(o->f = form_new(k->f->code, k->f->len, 0))) err = -ENOMEM;
        }
    struct area to = { sh, r, c, r + nr - 1, c + nc - 1 }, tu = used(b, &to);
    for (int j = 0; j < nc && !err; j++)
        for (int i = 0; i < nr && !err; i++) {
            int si = i % h, sj = j % w;
            const struct cell *o = si < uh && sj < uw ? &s[si * uw + sj] : 0;
            if (!o || !filled(o)) {     /* an empty one empties */
                if (r + i > tu.r1 || c + j > tu.c1) { if (si >= uh && h == from->r1 - from->r0 + 1 && nr == h) break; continue; }
                const struct cell *k = bk_cell(b, sh, r + i, c + j);
                if (k && filled(k)) err = bk_set(b, sh, r + i, c + j, 0, 0, 0, 0);
                continue;
            }
            if (o->f) {
                memcpy(code, o->f->code, o->f->len);
                fx_offset(code, o->f->len, r + i - (u.r0 + si), c + j - (u.c0 + sj));
                if (src != b && fx_check(code, o->f->len, b->nsh)) err = bk_set(b, sh, r + i, c + j, &o->v, 0, 0, o->style);
                else err = bk_set(b, sh, r + i, c + j, &o->v, code, o->f->len, o->style);
            } else err = bk_set(b, sh, r + i, c + j, &o->v, 0, 0, o->style);
        }
    for (int i = 0; i < uh * uw; i++) { val_free(&s[i].v); form_free(s[i].f); }
    free(s);
    return err ? (b->err = err) : 0;
}
int bk_move(struct book *b, const struct area *from, int sh, int r, int c)
{
    struct area u = used(b, from);
    int dr = r - from->r0, dc = c - from->c0, h = from->r1 - from->r0, w = from->c1 - from->c0;
    if (r < 0 || c < 0 || r + h >= FX_ROWS || c + w >= FX_COLS) return b->err = -EINVAL;
    if (!dr && !dc && sh == from->sh) return 0;
    struct area to = { sh, r, c, r + h, c + w }, tu = used(b, &to);
    for (int j = tu.c0; j <= tu.c1; j++)        /* what lies in the way goes (not the moved cells themselves) */
        for (int i = tu.r0; i <= tu.r1; i++) {
            const struct cell *k = bk_cell(b, sh, i, j);
            if (!k) { i |= CHUNK - 1; continue; }
            if (sh == from->sh && i >= from->r0 && i <= from->r1 && j >= from->c0 && j <= from->c1) continue;
            if (filled(k) && bk_set(b, sh, i, j, 0, 0, 0, 0)) return b->err;
        }
    /* away from the direction of the move, so none lands on one not moved yet */
    int ri = dr > 0 ? -1 : 1, ci = dc > 0 ? -1 : 1;
    for (int j = dc > 0 ? u.c1 : u.c0; j >= u.c0 && j <= u.c1; j += ci)
        for (int i = dr > 0 ? u.r1 : u.r0; i >= u.r0 && i <= u.r1; i += ri) {
            const struct cell *k = bk_cell(b, u.sh, i, j);
            if (!k || !filled(k)) continue;
            struct uent *e = ent(b, U_CELL, u.sh, i, j), *t = ent(b, U_CELL, sh, i + dr, j + dc);
            if (!e || !t) { free(e); free(t); return b->err; }
            /* the contents are copied, not carried: the entry that emptied the old place keeps the original */
            t->style = k->style;
            int err = val_dup(&t->v, &k->v);
            if (k->f && !err && !(t->f = form_new(k->f->code, k->f->len, k->f->flags & FF_VOL))) err = -ENOMEM;
            if (err) { uent_free(e); uent_free(t); return b->err = err; }
            if (t->f && sh != u.sh)     /* on another sheet it still reads the old one */
                for (int q = 0; q < t->f->len; q += fx_toklen(t->f->code + q))
                    if (t->f->code[q] >= OP_REF && t->f->code[q] <= OP_AREA && t->f->code[q + 3] == FXS_OWN) t->f->code[q + 3] = (u8)(u.sh + 1);
            if (change(b, e)) { uent_free(t); return b->err; }
            if (change(b, t)) return b->err;
        }
    AR = *from;
    A[0] = sh; A[1] = dr; A[2] = dc;
    RW.fn = rw_moved;
    each_form(b, rewrite);
    return b->err;
}

/* ---- sheets ---- */
static int name_ok(const char *n) { return n[0] && strlen(n) < 32 && !strchr(n, '!') && !strchr(n, '[') && !strchr(n, ']'); }
int bk_sheet_find(const struct book *b, const char *s, int n)
{
    for (int i = 0; i < b->nsh; i++) {
        struct val x, y;
        v_str(&x, b->sh[i]->name, (int)strlen(b->sh[i]->name));
        v_str(&y, s, n);
        if (!fx_cmp(&x, &y)) return i;
    }
    return -1;
}
/* the entry's sheet put in at e->n, or (none) the one there taken out into the entry */
static int sheet_now(struct book *b, struct uent *e)
{
    int at = e->n;
    if (e->s) {
        if (b->nsh >= FX_SHEETS) return -ENOSPC;
        memmove(b->sh + at + 1, b->sh + at, (size_t)(b->nsh - at) * sizeof *b->sh);
        b->sh[at] = e->s;
        b->nsh++;
        e->s = 0;
    } else {
        struct sheet *s = b->sh[at];
        for (int c = 0; c < s->ncol; c++)       /* its formulas leave the lists */
            for (int i = 0; i < s->col[c].n; i++)
                if (s->col[c].ch[i]) for (int j = 0; j < CHUNK; j++) if (s->col[c].ch[i]->c[j].f) dirty_off(b, s->col[c].ch[i]->c[j].f);
        memmove(b->sh + at, b->sh + at + 1, (size_t)(b->nsh - at - 1) * sizeof *b->sh);
        b->nsh--;
        e->s = s;
    }
    for (int k = 0; k < b->nsh; k++)
        for (int c = 0; c < b->sh[k]->ncol; c++)
            for (int i = 0; i < b->sh[k]->col[c].n; i++) {
                struct chunk *h = b->sh[k]->col[c].ch[i];
                if (h) for (int j = 0; j < CHUNK; j++) if (h->c[j].f) h->c[j].f->sheet = (u8)k;
            }
    bk_reindex(b);
    each_form(b, dirty_on);
    return b->err;
}
int bk_sheet_add(struct book *b, const char *name, int at)
{
    if (b->nsh >= FX_SHEETS) return b->err = -ENOSPC;
    if (at < 0 || at > b->nsh) at = b->nsh;
    if (!name_ok(name) || bk_sheet_find(b, name, (int)strlen(name)) >= 0) return b->err = -EINVAL;
    struct sheet *s = calloc(1, sizeof *s);
    struct uent *e = s ? ent(b, U_SHEET, 0, 0, 0) : 0;
    if (!e) { free(s); return b->err = -ENOMEM; }
    strcpy(s->name, name);
    s->fr = s->fc = 0;
    if (b->nsh && at < b->nsh) { A[0] = at; A[1] = 1; RW.fn = rw_sheets; each_form(b, rewrite); }
    e->s = s;
    e->n = at;
    int r = change(b, e);
    return r ? r : at;
}
int bk_sheet_del(struct book *b, int sh)
{
    if (b->nsh < 2 || sh < 0 || sh >= b->nsh) return b->err = -EINVAL;
    A[0] = sh; A[1] = -1;
    RW.fn = rw_sheets;
    each_form(b, rewrite);
    struct uent *e = ent(b, U_SHEET, 0, 0, 0);
    if (!e) return b->err;
    e->n = sh;
    return change(b, e);
}
int bk_rename(struct book *b, int sh, const char *name)
{
    int o = bk_sheet_find(b, name, (int)strlen(name));
    if (!name_ok(name) || (o >= 0 && o != sh)) return b->err = -EINVAL;
    struct uent *e = ent(b, U_NAME, sh, 0, 0);
    if (!e) return b->err;
    if (!(e->name = calloc(1, 32))) { free(e); return b->err = -ENOMEM; }
    strcpy(e->name, name);
    return change(b, e);
}

/* ---- looks ---- */
int bk_mkfmt(struct book *b, const char *code)
{
    for (int i = 0; i < b->nfmt; i++) if (!strcmp(b->fmt[i], code)) return i;
    char **p = b->nfmt < 60000 ? realloc(b->fmt, (size_t)(b->nfmt + 1) * sizeof *p) : 0;
    if (!p) return -ENOMEM;
    b->fmt = p;
    if (!(p[b->nfmt] = strdup(code))) return -ENOMEM;
    return b->nfmt++;
}
int bk_addfmt(struct book *b, const char *code, int at)
{
    char **p = at == b->nfmt && at < 60000 ? realloc(b->fmt, (size_t)(at + 1) * sizeof *p) : 0;
    if (!p) return -ENOMEM;
    b->fmt = p;
    if (!(p[at] = strdup(code))) return -ENOMEM;
    b->nfmt++;
    return 0;
}
int bk_addstyle(struct book *b, const struct style *s)
{
    struct style *p = b->nstyle < 60000 ? realloc(b->style, (size_t)(b->nstyle + 1) * sizeof *p) : 0;
    if (!p) return -ENOMEM;
    b->style = p;
    p[b->nstyle++] = *s;
    return 0;
}
int bk_mkstyle(struct book *b, const struct style *s)
{
    for (int i = 0; i < b->nstyle; i++) {
        const struct style *o = &b->style[i];
        if (o->fmt == s->fmt && o->align == s->align && o->flags == s->flags && o->fg == s->fg && o->bg == s->bg) return i;
    }
    struct style *p = b->nstyle < 60000 ? realloc(b->style, (size_t)(b->nstyle + 1) * sizeof *p) : 0;
    if (!p) return -ENOMEM;
    b->style = p;
    p[b->nstyle] = *s;
    return b->nstyle++;
}
int bk_shown(const struct book *b, const struct cell *c, char *o, int cap, unsigned *colour)
{
    if (!c) { o[0] = 0; if (colour) *colour = 0; return 0; }
    return nf_format(b->fmt[b->style[c->style].fmt], &c->v, b->point, o, cap, colour);
}
int bk_edit_text(const struct book *b, const struct cell *c, char *o, int cap)
{
    o[0] = 0;
    if (!c || cap < 64) return 0;
    if (c->f) {
        o[0] = '=';
        int n = fx_text(b, c->f->code, c->f->len, o + 1, cap - 1);
        if (n < 0) { o[0] = 0; return 0; }
        return n + 1;
    }
    switch (c->v.t) {
    case VT_STR: {
        struct val v;
        int k = 0;
        nf_input(c->v.s, c->v.len, b->point, &v);
        if (v.t != VT_STR || c->v.s[0] == '=' || c->v.s[0] == '\'') if (b->style[c->style].fmt != FMT_TEXT) o[k++] = '\'';
        int n = c->v.len > cap - 2 ? cap - 2 : c->v.len;
        memcpy(o + k, c->v.s, (size_t)n);
        o[k + n] = 0;
        return k + n;
    }
    case VT_NUM: {
        const char *f = b->fmt[b->style[c->style].fmt];
        if (nf_isdate(f)) {             /* as it can be typed again */
            struct dec d = c->v.d, w = d;
            int n, date = 1, time = 1;
            dec_round(&w, 0, 3);
            if (!dec_cmp(&w, &d)) time = 0;
            if (!w.m) date = 0;
            if (!c->v.neg && (date || time)) {
                n = nf_format(!time ? "yyyy-mm-dd" : date ? "yyyy-mm-dd hh:mm:ss" : "hh:mm:ss", &c->v, b->point, o, cap, 0);
                if (n > 3 && time && !strcmp(o + n - 3, ":00")) o[n -= 3] = 0;
                return n;
            }
        }
        if (c->v.m && strlen(f) && f[strlen(f) - 1] == '%') {
            struct dec d = c->v.d;
            d.e = (short)(d.e + 2);
            int n = dec_text(&d, 18, b->point, o);
            o[n] = '%';
            o[n + 1] = 0;
            return n + 1;
        }
        return dec_text(&c->v.d, 18, b->point, o);
    }
    case VT_BOOL: case VT_ERR: strcpy(o, c->v.t == VT_ERR ? fx_errname[c->v.i] : c->v.i ? "TRUE" : "FALSE"); return (int)strlen(o);
    }
    return 0;
}

/* ================================================================ the book */
struct book *bk_new(void)
{
    struct book *b = calloc(1, sizeof *b);
    if (!b) return 0;
    b->point = '.';
    struct style plain = { 0, 0, 0, 0, 0 };
    int ok = 1;
    for (int i = 0; i < FMT_N && ok; i++) ok = bk_mkfmt(b, fmt_code[i]) == i;
    if (!ok || bk_mkstyle(b, &plain) || bk_sheet_add(b, "Sheet1", -1)) { bk_free(b); return 0; }
    b->err = 0;
    return b;
}
void bk_free(struct book *b)
{
    if (!b) return;
    bk_forget(b);
    step_free(b->cur);
    b->dirty = b->dirty_end = 0;
    for (int i = 0; i < b->nsh; i++) {
        struct uent *e = calloc(1, sizeof *e);
        if (!e) break;                  /* (no memory at the very end: the process goes anyway) */
        e->kind = U_SHEET;
        e->s = b->sh[i];
        uent_free(e);
    }
    index_clear(b);
    free(b->wide);
    fx_tmp_free(b);
    for (int i = 0; i < b->nfmt; i++) free(b->fmt[i]);
    free(b->fmt);
    free(b->style);
    free(b);
}
