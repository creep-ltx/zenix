/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's sheets (fx.h): cells kept 32 of a column at a time only where something is, and a log of steps
 * for undo and redo: every change goes through swap(), which keeps what was there, so undoing is the same operation
 * again. Who reads whom and the recalculation are recalc.c's. */
#include "fx.h"

enum { U_CELL, U_LINES, U_COLW, U_SHEET, U_NAME, U_HID, U_FLT, U_CHART, U_PAGE, U_NAMES, U_RULES, U_ROWH, U_MERGE };
struct uent {                           /* one change: what was there before */
    struct uent *next;
    u8 kind, sh, col;
    u16 c, style;
    int r, n;
    struct val v;
    union { struct form *f; struct sheet *s; char *name; unsigned *hid; struct filter *flt; struct chart *ch; struct pageset *pr; struct aname *nm; struct crules *cr; int (*mg)[4]; };
};
struct ustep { struct ustep *next; const char *what; struct uent *e; unsigned was, now; };      /* the states before and after it */

/* ================================================================ cells */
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
void val_free(struct val *v) { if (v->t == VT_STR) free((void *)v->s); v_empty(v); }
int val_dup(struct val *o, const struct val *v)  /* a copy with a text of its own */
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

/* ================================================================ one change, and what was there */
static void form_free(struct form *f) { free(f); }
static void unhook(struct book *b, struct form *f) { bk_dirty_off(b, f); bk_index(b, f, 0); f->cell = 0; }
static void hook(struct book *b, struct form *f, struct cell *c, int sh, int r, int col)
{
    f->cell = c;
    f->sheet = (u8)sh;
    f->row = (unsigned)r;
    f->col = (u16)col;
    f->flags &= FF_VOL;
    bk_index(b, f, 1);
    bk_dirty_on(b, f);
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
    int moved = o.f || e->f || !val_same(&o.v, &e->v);
    k->v = e->v;
    k->f = e->f;
    k->style = e->style;
    e->v = o.v;
    e->f = o.f;
    e->style = o.style;
    has = filled(k);
    h->used = (u8)(h->used + has - had);
    if (k->f) hook(b, k->f, k, sh, r, c);
    if (moved) bk_spread(b, sh, r, c);
    if (b->touch) b->touch(b, sh, r, c);
    if (!h->used) { b->sh[sh]->col[c].ch[r / CHUNK] = 0; free(h); }
    return 0;
}
static void uent_free(struct uent *e)
{
    if (e->kind == U_CELL) { val_free(&e->v); form_free(e->f); }
    else if (e->kind == U_NAME) free(e->name);
    else if (e->kind == U_HID) free(e->hid);
    else if (e->kind == U_FLT) fl_free(e->flt);
    else if (e->kind == U_CHART) free(e->ch);
    else if (e->kind == U_PAGE) free(e->pr);
    else if (e->kind == U_NAMES) free(e->nm);
    else if (e->kind == U_RULES) free(e->cr);
    else if (e->kind == U_MERGE) free(e->mg);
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
        free(s->hid);
        fl_free(s->flt);
        free(s->pr);
        free(s->rules);
        free(s->mg);
        for (int i = 0; i < s->nch; i++) free(s->ch[i]);
        free(s->ch);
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
static void counts_shown(struct book *b, struct form *f)        /* a SUBTOTAL waits: other rows are shown */
{
    for (int i = 0; i < f->len; i += fx_toklen(f->code + i))
        if (f->code[i] == OP_FN && fx_fn[f->code[i + 1]].flags & FNF_HID) { bk_dirty_on(b, f); bk_spread(b, f->sheet, (int)f->row, f->col); return; }
}
int bk_rawrowh(struct sheet *s, int r, int v)
{
    if (r >= s->nrowh) {
        if (!v) return 0;
        int n = (r | 63) + 1;
        u8 *h = realloc(s->rowh, (size_t)n);
        if (!h) return -ENOMEM;
        memset(h + s->nrowh, 0, (size_t)(n - s->nrowh));
        s->rowh = h;
        s->nrowh = n;
    }
    s->rowh[r] = (u8)v;
    return 0;
}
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
    case U_ROWH: {
        struct sheet *s = b->sh[e->sh];
        int o = bk_hand(s, e->r), r = bk_rawrowh(s, e->r, e->n ? e->n | RH_HAND : 0);
        if (r) return r;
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
    case U_HID: {
        struct sheet *s = b->sh[e->sh];
        unsigned *o = s->hid;
        int n = s->nhid;
        s->hid = e->hid;
        s->nhid = e->n;
        e->hid = o;
        e->n = n;
        if (s->nhid != n || (n && memcmp(o, s->hid, (size_t)n / 8))) bk_each_form(b, counts_shown);
        return 0;
    }
    case U_FLT: { struct filter *o = b->sh[e->sh]->flt; b->sh[e->sh]->flt = e->flt; e->flt = o; return 0; }
    case U_RULES: { struct crules *o = b->sh[e->sh]->rules; b->sh[e->sh]->rules = e->cr; e->cr = o; return 0; }
    case U_MERGE: {
        struct sheet *s = b->sh[e->sh];
        int (*o)[4] = s->mg, n = s->nmg;
        s->mg = e->mg; s->nmg = e->n;
        e->mg = o; e->n = n;
        return 0;
    }
    case U_NAMES: { struct aname *o = b->nm; int n = b->nnm; b->nm = e->nm; b->nnm = e->n; e->nm = o; e->n = n; return 0; }
    case U_PAGE: { struct pageset *o = b->sh[e->sh]->pr; b->sh[e->sh]->pr = e->pr; e->pr = o; return 0; }
    case U_CHART: { struct chart *o = b->sh[e->sh]->ch[e->n]; b->sh[e->sh]->ch[e->n] = e->ch; e->ch = o; return 0; }
    case U_SHEET: return sheet_now(b, e);
    }
    return 0;
}
/* a change of the step being made: done now, its way back first in the step's list. e is taken over */
static int change(struct book *b, struct uent *e)
{
    int r = apply(b, e);
    if (e->kind != U_CELL && b->touch) b->touch(b, e->sh, -1, 0);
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
int bk_swap_hid(struct book *b, int sh, unsigned *w, int n)
{
    struct uent *e = ent(b, U_HID, sh, 0, 0);
    if (!e) { free(w); return b->err; }
    e->hid = w;
    e->n = n;
    return change(b, e);
}
int bk_swap_flt(struct book *b, int sh, struct filter *f)
{
    struct uent *e = f || b->sh[sh]->flt ? ent(b, U_FLT, sh, 0, 0) : 0;
    if (!e) { fl_free(f); return f || b->sh[sh]->flt ? b->err : 0; }
    e->flt = f;
    return change(b, e);
}
int ps_ok(const struct pageset *p)
{
    return p->mm >= PS_MMMIN && p->mm <= PS_MMMAX && (p->r1 < 0 || (p->r0 >= 0 && p->c0 >= 0 && p->r0 <= p->r1 && p->c0 <= p->c1 && p->r1 < FX_ROWS && p->c1 < FX_COLS)) &&
           (p->h1 < 0 || (p->h0 >= 0 && p->h0 <= p->h1 && p->h1 < FX_ROWS));
}
int ps_plain(const struct pageset *p) { return p->r1 < 0 && p->h1 < 0 && p->mm == PS_MM && !p->flags; }
int bk_page(struct book *b, int sh, const struct pageset *p)
{
    struct pageset *q = 0;
    if (p && ps_plain(p)) p = 0;
    if (!p && !b->sh[sh]->pr) return 0;
    if (p && !(q = malloc(sizeof *q))) return b->err = -ENOMEM;
    if (p) *q = *p;
    struct uent *e = ent(b, U_PAGE, sh, 0, 0);
    if (!e) { free(q); return b->err; }
    e->pr = q;
    return change(b, e);
}
/* x0 .. x1 after n lines came in (n > 0) or went out at `at`; the sheet's last line stays its end. *x1 < 0: nothing is left */
void bk_span(int *x0, int *x1, int at, int n, int max)
{
    int k = -n, end = *x1 == max - 1;
    if (*x1 < 0) return;
    if (n > 0) { if (*x0 >= at) *x0 += n; if (*x1 >= at) *x1 += n; }
    else {
        if (*x0 >= at) *x0 = *x0 < at + k ? at : *x0 - k;
        if (*x1 >= at) *x1 = *x1 < at + k ? at - 1 : *x1 - k;
    }
    if (end || *x1 >= max) *x1 = max - 1;
    if (*x0 > *x1) { *x0 = 0; *x1 = -1; }
}
int bk_swap_rules(struct book *b, int sh, struct crules *k)
{
    struct uent *e = ent(b, U_RULES, sh, 0, 0);
    if (!e) { free(k); return b->err; }
    e->cr = k;
    return change(b, e);
}
/* ---- cells that are one ---- */
static int meets(const int *m, const struct area *a) { return m[0] <= a->r1 && m[2] >= a->r0 && m[1] <= a->c1 && m[3] >= a->c0; }
static int inside(const int *m, const struct area *a) { return m[0] >= a->r0 && m[2] <= a->r1 && m[1] >= a->c0 && m[3] <= a->c1; }
const int *bk_merged(const struct sheet *s, int r, int c)
{
    for (int i = 0; i < s->nmg; i++) if (r >= s->mg[i][0] && r <= s->mg[i][2] && c >= s->mg[i][1] && c <= s->mg[i][3]) return s->mg[i];
    return 0;
}
int bk_under(const struct sheet *s, int r, int c) { const int *m = s->nmg ? bk_merged(s, r, c) : 0; return m && (m[0] != r || m[1] != c); }
void bk_merge_extent(const struct sheet *s, int *rows, int *cols)
{
    int r = *rows, c = *cols;
    for (int i = 0; i < s->nmg; i++) {
        const int *m = s->mg[i];
        if (m[0] >= r || m[1] >= c || m[2] == FX_ROWS - 1 || m[3] == FX_COLS - 1) continue;
        if (m[2] >= *rows) *rows = m[2] + 1;
        if (m[3] >= *cols) *cols = m[3] + 1;
    }
}
int bk_merges(const struct sheet *s, const struct area *a)
{
    int n = 0;
    for (int i = 0; i < s->nmg; i++) n += meets(s->mg[i], a);
    return n;
}
/* the sheet's list without those that reach into a (0: all of them), with room for more: *n are in it. 0: no memory, or too many */
static int (*mg_new(struct book *b, int sh, const struct area *a, int more, int *n))[4]
{
    const struct sheet *s = b->sh[sh];
    int (*v)[4] = 0;
    *n = 0;
    for (int i = 0; i < s->nmg; i++) *n += !a || !meets(s->mg[i], a);
    if (*n + more > MG_MAX) { b->err = -ENOSPC; return 0; }
    if (!(v = malloc((size_t)(*n + more + 1) * sizeof *v))) { b->err = -ENOMEM; return 0; }
    *n = 0;
    for (int i = 0; i < s->nmg; i++) if (!a || !meets(s->mg[i], a)) memcpy(v[(*n)++], s->mg[i], sizeof *v);
    return v;
}
static int mg_swap(struct book *b, int sh, int (*v)[4], int n)
{
    if (!v) return b->err;
    if (!n) { free(v); v = 0; }
    if (!n && !b->sh[sh]->nmg) return 0;
    struct uent *e = ent(b, U_MERGE, sh, 0, 0);
    if (!e) { free(v); return b->err; }
    e->mg = v;
    e->n = n;
    return change(b, e);
}
static void merge_lines(struct book *b, int sh, int col, int at, int n)
{
    const struct sheet *s = b->sh[sh];
    int k = 0, all, (*v)[4];
    if (!s->nmg || b->err || !(v = mg_new(b, sh, 0, 0, &all))) return;
    for (int i = 0; i < all; i++) {
        int *m = v[i];
        bk_span(&m[col], &m[col + 2], at, n, col ? FX_COLS : FX_ROWS);
        if (m[col + 2] >= 0 && (m[0] != m[2] || m[1] != m[3])) memmove(v[k++], m, sizeof *v);
    }
    if (k == s->nmg && !memcmp(v, s->mg, (size_t)k * sizeof *v)) free(v);
    else mg_swap(b, sh, v, k);
}
int bk_rawmerge(struct sheet *s, const int m[4])
{
    struct area a = { 0, m[0], m[1], m[2], m[3] };
    if (a.r0 < 0 || a.c0 < 0 || a.r1 < a.r0 || a.c1 < a.c0 || a.r1 >= FX_ROWS || a.c1 >= FX_COLS || (a.r0 == a.r1 && a.c0 == a.c1) || bk_merges(s, &a)) return -EINVAL;
    if (s->nmg >= MG_MAX) return -ENOSPC;
    if (!(s->nmg & 15)) {
        int (*v)[4] = realloc(s->mg, (size_t)(s->nmg + 16) * sizeof *v);
        if (!v) return -ENOMEM;
        s->mg = v;
    }
    memcpy(s->mg[s->nmg++], m, sizeof *s->mg);
    return 0;
}
static void page_lines(struct book *b, int sh, int col, int at, int n)
{
    if (!b->sh[sh]->pr) return;
    struct pageset p = *b->sh[sh]->pr, was = p;
    if (col) { if (p.r1 >= 0) { bk_span(&p.c0, &p.c1, at, n, FX_COLS); if (p.c1 < 0) p.r1 = -1; } }
    else { bk_span(&p.r0, &p.r1, at, n, FX_ROWS); bk_span(&p.h0, &p.h1, at, n, FX_ROWS); }
    if (memcmp(&p, &was, sizeof p)) bk_page(b, sh, &p);
}
int bk_chart(struct book *b, int sh, int at, struct chart *c)
{
    struct sheet *s = b->sh[sh];
    if (at < 0) for (at = 0; at < s->nch && s->ch[at]; at++) ;
    int r = at == s->nch ? bk_rawchart(s, 0) : 0;
    if (r) { free(c); return b->err = r; }
    struct uent *e = ent(b, U_CHART, sh, 0, 0);
    if (!e) { free(c); return b->err; }
    e->ch = c;
    e->n = at;
    return change(b, e) ? b->err : at;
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
        u->was = b->edits;
        u->now = b->edits = ++b->states;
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
        if (e->kind != U_CELL && b->touch) b->touch(b, e->sh, -1, 0);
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
const char *bk_undo(struct book *b) { const char *w = back(b, &b->undo, &b->redo); if (w) { b->edits = b->redo->was; b->nundo--; } return w; }
const char *bk_redo(struct book *b) { const char *w = back(b, &b->redo, &b->undo); if (w) { b->edits = b->undo->now; b->nundo++; } return w; }

/* ================================================================ what the program asks for */
static u8 scratch[FX_CODE];             /* a formula being made (never two at once) */
static struct form *form_new(const u8 *code, int len, int vol)
{
    struct form *f = malloc(sizeof *f + (size_t)len);
    if (!f) return 0;
    f->next = f->prev = 0;
    f->cell = 0;
    f->row = 0;
    f->col = 0;
    f->sheet = 0;
    f->len = (u16)len;
    f->flags = vol ? FF_VOL : 0;
    memcpy(f->code, code, (size_t)len);
    return f;
}
FAST static int is_vol(const u8 *code, int len)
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
struct form *bk_form(struct cell *k, int sh, int r, int c, const u8 *code, int len, int vol)
{
    struct form *f = form_new(code, len, vol < 0 ? is_vol(code, len) : vol);
    if (!f) return 0;
    f->cell = k;
    f->sheet = (u8)sh;
    f->row = (unsigned)r;
    f->col = (u16)c;
    return k->f = f;
}
int bk_put(struct book *b, int sh, int r, int c, const struct val *v, const u8 *code, int len, int style)
{
    struct cell *k = bk_make(b, sh, r, c);
    if (!k) return -ENOMEM;
    if (filled(k)) return -EINVAL;      /* (a cell given twice) */
    if (val_dup(&k->v, v)) { v_empty(&k->v); return -ENOMEM; }
    if (code && !bk_form(k, sh, r, c, code, len, -1)) { val_free(&k->v); return -ENOMEM; }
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
            if (bk_filtered(b->sh[u.sh], r)) continue;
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
int bk_hidecols(struct book *b, int sh, int c0, int c1, int on)
{
    const struct sheet *s = b->sh[sh];
    if (c0 < 0 || c1 >= FX_COLS || c1 < c0) return b->err = -EINVAL;
    if (on && c1 - c0 >= BK_HIDEMAX) return -E2BIG;
    for (int c = c0; c <= c1 && (on || c < s->ncolw) && !b->err; c++)
        if (!bk_chid(s, c) == !!on) bk_colw(b, sh, c, ((c < s->ncolw ? s->colw[c] : 0) & ~CW_HID) | (on ? CW_HID : 0));
    return b->err;
}
int bk_rowh(struct book *b, int sh, int r, int n)
{
    struct uent *e = ent(b, U_ROWH, sh, r, 0);
    if (!e) return -ENOMEM;
    e->n = n < 0 ? 0 : n > RH_MAX ? RH_MAX : n;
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
static int names_now(struct book *b, struct aname *k, int n)    /* k (malloc's) are the names from now on */
{
    struct uent *e = ent(b, U_NAMES, 0, 0, 0);
    if (!e) { free(k); return b->err; }
    e->nm = k;
    e->n = n;
    return change(b, e);
}
static void names_rewrite(struct book *b)       /* they go the way of a formula's references: a name whose cells are gone goes too */
{
    struct aname *k = b->nnm && !b->err ? malloc((size_t)b->nnm * sizeof *k) : 0;
    int n = 0, any = 0;
    if (!k) { if (b->nnm && !b->err) b->err = -ENOMEM; return; }
    for (int i = 0; i < b->nnm; i++) {
        const struct area *a = &b->nm[i].a;
        u8 t[13] = { OP_AREA };
        pu16(t + 1, (unsigned)a->c0 | FXR_CABS | FXR_RABS);
        pu32(t + 3, (unsigned)(a->sh + 1) << 24 | (unsigned)a->r0);
        pu16(t + 7, (unsigned)a->c1 | FXR_CABS | FXR_RABS);
        pu32(t + 9, (unsigned)a->r1);
        k[n] = b->nm[i];
        if (RW.fn(t, 13, 0)) { any = 1; if (!fx_area(t, 0, &k[n].a)) continue; }
        n++;
    }
    if (any) names_now(b, k, n);
    else free(k);
}
static void refs(struct book *b) { bk_each_form(b, rewrite); bk_charts_rewrite(b, RW.fn); names_rewrite(b); }
/* a name's cells become others: the formulas with it, and those that waited for it, are compiled again from their text */
static struct { struct aname *nm; int n, was; const char *s; } NN;     /* the names to be; the name's old number (-1), its text */
static void renamed(struct book *b, struct form *f)
{
    int any = 0;
    struct area a;
    if (b->err) return;
    for (int i = 0; i < f->len && !any; i += fx_toklen(f->code + i)) {
        const u8 *p = f->code + i;
        struct val x, y;
        if (p[0] == OP_NAME) { v_str(&x, (const char *)p + 2, p[1]); v_str(&y, NN.s, (int)strlen(NN.s)); any = !fx_cmp(&x, &y); }
        else if (NN.was >= 0 && p[0] >= OP_REF && p[0] <= OP_AREA && p[3] && fx_area(p, f->sheet, &a)) any = bk_name_at(b, &a) == NN.was;
    }
    if (!any) return;
    char *t = malloc(BK_EDITMAX);
    u8 *code = malloc(FX_CODE);
    int vol, sh = f->sheet, r = (int)f->row, c = f->col, n = -1;
    if (t && code && fx_text(b, f->code, f->len, t, BK_EDITMAX) > 0) {
        struct aname *o = b->nm;
        int on = b->nnm;
        b->nm = NN.nm;
        b->nnm = NN.n;
        n = fx_compile(b, t, code, FX_CODE, &vol);
        b->nm = o;
        b->nnm = on;
    }
    if (!t || !code) b->err = -ENOMEM;
    else if (n > 0) bk_set(b, sh, r, c, 0, code, n, -1);    /* (what cannot be written keeps its cells) */
    free(t);
    free(code);
}
int bk_name(struct book *b, const struct area *a, const char *s)
{
    int n = 0, was = s ? bk_name_find(b, s, (int)strlen(s)) : -1, had = bk_name_at(b, a);
    if (s && !fx_name_ok(s, (int)strlen(s))) return b->err = -EINVAL;
    if (!s && had < 0) return 0;
    if (s && had == was && had >= 0 && !strcmp(b->nm[had].s, s)) return 0;
    if (s && was < 0 && had < 0 && b->nnm >= FX_NAMES) return b->err = -ENOSPC;
    struct aname *k = malloc((size_t)(b->nnm + 1) * sizeof *k);
    if (!k) return b->err = -ENOMEM;
    for (int i = 0; i < b->nnm; i++) if (i != was && i != had) k[n++] = b->nm[i];
    if (s) { memset(&k[n], 0, sizeof k[n]); strcpy(k[n].s, s); k[n++].a = *a; }
    if (s) {
        NN.nm = k; NN.n = n; NN.was = was; NN.s = s;
        bk_each_form(b, renamed);
        if (b->err) { free(k); return b->err; }
    }
    return names_now(b, k, n);
}
int bk_rawname(struct book *b, const char *s, const struct area *a)
{
    if (!fx_name_ok(s, (int)strlen(s)) || a->sh < 0 || a->r0 < 0 || a->c0 < 0 || a->r1 < a->r0 || a->c1 < a->c0 || a->r1 >= FX_ROWS || a->c1 >= FX_COLS ||
        b->nnm >= FX_NAMES || bk_name_find(b, s, (int)strlen(s)) >= 0 || bk_name_at(b, a) >= 0) return -EINVAL;
    struct aname *k = realloc(b->nm, (size_t)(b->nnm + 1) * sizeof *k);
    if (!k) return -ENOMEM;
    b->nm = k;
    memset(&k[b->nnm], 0, sizeof *k);
    strcpy(k[b->nnm].s, s);
    k[b->nnm++].a = *a;
    return 0;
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
    if (s->nhid > at) {
        int m = (s->nhid + n + 31) & ~31;
        unsigned *h = realloc(s->hid, (size_t)m / 8);
        if (!h) return -ENOMEM;
        memset(h + s->nhid / 32, 0, (size_t)(m - s->nhid) / 8);
        s->hid = h;
        s->nhid = m;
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
    if (s->nhid > at) {
#define BIT(r) (s->hid[(r) >> 5] >> ((r) & 31) & 1)
#define PUT(r, v) (s->hid[(r) >> 5] = (s->hid[(r) >> 5] & ~(1u << ((r) & 31))) | (unsigned)(v) << ((r) & 31))
        if (n > 0) for (int r = s->nhid - 1; r >= at; r--) PUT(r, r >= at + k ? BIT(r - k) : 0);
        else for (int r = at; r < s->nhid; r++) PUT(r, r + k < s->nhid ? BIT(r + k) : 0);
        while (s->nhid && !s->hid[s->nhid / 32 - 1]) s->nhid -= 32;
        if (!s->nhid) { free(s->hid); s->hid = 0; }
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
    int lost = bk_filter_lines(b, sh, col, at, n);
    page_lines(b, sh, col, at, n);
    bk_rule_lines(b, sh, col, at, n);
    merge_lines(b, sh, col, at, n);
    if (!col && n < 0 && b->sh[sh]->nhid > at) bk_keep_hid(b, sh);      /* (what the rows were comes back at an undo) */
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
        if (!col) for (int i = at; i < at - n && i < b->sh[sh]->nrowh; i++) if (bk_hand(b->sh[sh], i)) bk_rowh(b, sh, i, 0);
    }
    A[0] = sh; A[1] = col; A[2] = at; A[3] = n;
    RW.fn = rw_lines;
    refs(b);
    if (b->err) return b->err;
    struct uent *e = ent(b, U_LINES, sh, at, 0);
    if (!e) return -ENOMEM;
    e->col = (u8)col;
    e->n = n;
    if ((r = change(b, e)) || !lost) return r;
    struct filter *f = fl_dup(b->sh[sh]->flt, -1);      /* (a condition went with its column) */
    if (f && bk_hide(b, sh, f->r0 + 1, f->r1, 0)) { fl_free(f); return b->err; }
    return f ? bk_filter(b, sh, f) : (b->err = -ENOMEM);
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
static void unclone(struct cell *s, int n)
{
    for (int i = 0; i < n; i++) { val_free(&s[i].v); form_free(s[i].f); }
    free(s);
}
/* the rows of an area that a filter leaves, from its first one: n of them (malloc's; 0: all are, or -ENOMEM in *n) */
static int *rows_left(const struct book *b, const struct area *u, int *n)
{
    int h = u->r1 - u->r0 + 1, k = 0;
    *n = h;
    if (h < 1 || !bk_nfiltered(b, u)) return 0;
    int *v = malloc((size_t)h * sizeof *v);
    if (!v) { *n = -ENOMEM; return 0; }
    for (int i = 0; i < h; i++) if (!bk_filtered(b->sh[u->sh], u->r0 + i)) v[k++] = i;
    *n = k;
    return v;
}
/* the h x w cells of u (row: its rows that are taken, 0 all), row by row, with texts and formulas of their own (malloc's; 0 and *err) */
static struct cell *clone(struct book *b, const struct book *src, const struct area *u, const int *row, int h, int w, int *err)
{
    struct cell *s = (long long)h * w < 0x7FFFFFF ? calloc((size_t)(h * w) + 1, sizeof *s) : 0;
    *err = s ? 0 : -ENOMEM;
    for (int i = 0; i < h && !*err; i++)
        for (int j = 0; j < w && !*err; j++) {
            const struct cell *k = bk_cell(src, u->sh, u->r0 + (row ? row[i] : i), u->c0 + j);
            struct cell *o = &s[i * w + j];
            if (!k) continue;
            o->style = (u16)style_from(b, src, k->style);
            *err = val_dup(&o->v, &k->v);
            if (k->f && !*err && !(o->f = form_new(k->f->code, k->f->len, 0))) *err = -ENOMEM;
        }
    if (*err && s) { unclone(s, h * w); s = 0; }
    return s;
}
int bk_copy(struct book *b, const struct book *src, const struct area *from, int sh, int r, int c, int nr, int nc)
{
    u8 *code = scratch;
    struct area u = used(src, from);
    int h = from->r1 - from->r0 + 1 - bk_nfiltered(src, from), w = from->c1 - from->c0 + 1, uh = u.r1 - u.r0 + 1, uw = u.c1 - u.c0 + 1;
    if (r + nr > FX_ROWS) nr = FX_ROWS - r;
    if (c + nc > FX_COLS) nc = FX_COLS - c;
    if (uh < 0) uh = 0;
    if (uw < 0) uw = 0;
    int err = 0, *row = rows_left(src, &u, &uh);
    if (uh < 0 || h < 1) { free(row); return b->err = h < 1 ? 0 : -ENOMEM; }
    struct cell *s = clone(b, src, &u, row, uh, uw, &err);      /* the source first: the target may lie over it */
    if (!s) { free(row); return b->err = err; }
    int pass = h == 1 && nr > 1;        /* (one row into many: the ones a filter hides are left alone) */
    struct area to = { sh, r, c, r + nr - 1, c + nc - 1 }, tu = used(b, &to);
    const struct sheet *f = src->sh[from->sh], *t = b->sh[sh];
    int one = h == 1 && w == 1;         /* (one cell goes into those that are one; more come with their own) */
    if (!one && (f->nmg || bk_merges(t, &to))) {
        int all, more = 0, (*v)[4];
        if (!row) for (int i = 0; i < f->nmg; i++) if (inside(f->mg[i], from)) more++;
        long long tiles = (long long)more * ((nr + h - 1) / h) * ((nc + w - 1) / w);
        v = mg_new(b, sh, &to, tiles > MG_MAX ? MG_MAX + 1 : (int)tiles, &all);
        for (int i = 0; v && more && i < f->nmg; i++) {
            const int *m = f->mg[i];
            if (!inside(m, from)) continue;
            for (int y = r - from->r0; m[2] + y < r + nr; y += h)
                for (int x = c - from->c0; m[3] + x < c + nc; x += w) { int *q = v[all++]; q[0] = m[0] + y; q[1] = m[1] + x; q[2] = m[2] + y; q[3] = m[3] + x; }
        }
        err = mg_swap(b, sh, v, all);
    }
    for (int j = 0; j < nc && !err; j++)
        for (int i = 0; i < nr && !err; i++) {
            int si = i % h, sj = j % w;
            const struct cell *o = si < uh && sj < uw ? &s[si * uw + sj] : 0;
            if (pass && bk_filtered(b->sh[sh], r + i)) continue;
            if (one && bk_under(t, r + i, c + j)) continue;
            if (!o || !filled(o)) {     /* an empty one empties */
                if (r + i > tu.r1 || c + j > tu.c1) { if (si >= uh && nr == h) break; continue; }
                const struct cell *k = bk_cell(b, sh, r + i, c + j);
                if (k && filled(k)) err = bk_set(b, sh, r + i, c + j, 0, 0, 0, 0);
                continue;
            }
            if (o->f) {
                memcpy(code, o->f->code, o->f->len);
                fx_offset(code, o->f->len, r + i - (u.r0 + (row ? row[si] : si)), c + j - (u.c0 + sj));
                if (src != b && fx_check(code, o->f->len, b->nsh)) err = bk_set(b, sh, r + i, c + j, &o->v, 0, 0, o->style);
                else err = bk_set(b, sh, r + i, c + j, &o->v, code, o->f->len, o->style);
            } else err = bk_set(b, sh, r + i, c + j, &o->v, 0, 0, o->style);
        }
    unclone(s, uh * uw);
    free(row);
    return err ? (b->err = err) : 0;
}
/* the rows of an area by the values of column key: numbers, texts, yes/no, errors, the empty ones last; equal ones stay
 * in their order. Its formulas go along as copies do */
int bk_sort(struct book *b, const struct area *a, int key, int down)
{
    u8 *code = scratch;
    struct area u = used(b, a);
    int h, w = u.c1 - u.c0 + 1, err;
    if (u.r1 <= u.r0 || w < 1 || key < u.c0 || key > u.c1) return 0;
    if (bk_merges(b->sh[u.sh], &u)) return b->err = -EINVAL;
    int *row = rows_left(b, &u, &h);    /* (rows a filter hides stay where they are) */
    struct cell *s = h > 0 ? clone(b, b, &u, row, h, w, &err) : 0;
    int *at = s ? malloc(2 * (size_t)h * sizeof *at) : 0, *to = at + h;
    if (!at) { if (s) unclone(s, h * w); free(row); return h ? b->err = -ENOMEM : 0; }
    for (int i = 0; i < h; i++) at[i] = i;
    for (int n = 1; n < h; n *= 2) {    /* merged: runs of n, 2n ... (no recursion) */
        for (int l = 0; l < h; l += 2 * n) {
            int i = l, m = l + n < h ? l + n : h, j = m, e = l + 2 * n < h ? l + 2 * n : h;
            for (int k = l; k < e; k++) {
                int left = j >= e;
                if (i < m && j < e) {
                    const struct val *x = &s[at[i] * w + key - u.c0].v, *y = &s[at[j] * w + key - u.c0].v;
                    if (x->t == VT_EMPTY || y->t == VT_EMPTY) left = y->t == VT_EMPTY;
                    else { int c = fx_cmp(x, y); left = down ? c >= 0 : c <= 0; }
                }
                to[k] = left ? at[i++] : at[j++];
            }
        }
        int *t = at;
        at = to;
        to = t;
    }
    for (int i = 0; i < h && !err; i++) {
        if (at[i] == i) continue;
        int ri = row ? row[i] : i, ra = row ? row[at[i]] : at[i];
        for (int j = 0; j < w && !err; j++) {
            const struct cell *o = &s[at[i] * w + j], *k = bk_cell(b, u.sh, u.r0 + ri, u.c0 + j);
            if (!filled(o) && (!k || !filled(k))) continue;
            if (o->f) {
                memcpy(code, o->f->code, o->f->len);
                fx_offset(code, o->f->len, ri - ra, 0);
            }
            err = bk_set(b, u.sh, u.r0 + ri, u.c0 + j, &o->v, o->f ? code : 0, o->f ? o->f->len : 0, o->style);
        }
    }
    free(at < to ? at : to);
    free(row);
    unclone(s, h * w);
    return err;
}
/* the block of filled cells around a cell: until an empty row and an empty column on every side */
void bk_block(const struct book *b, int sh, int r, int c, struct area *a)
{
    int rows, cols, more = 1;
    bk_extent(b, sh, &rows, &cols);
    *a = (struct area){ sh, r, c, r, c };
    while (more) {
        more = 0;
        for (int side = 0; side < 4; side++) {
            int x = side == 0 ? a->r0 - 1 : side == 1 ? a->r1 + 1 : side == 2 ? a->c0 - 1 : a->c1 + 1, any = 0;
            if (x < 0 || x >= (side < 2 ? rows : cols)) continue;
            int from = side < 2 ? a->c0 - 1 : a->r0 - 1, to = side < 2 ? a->c1 + 1 : a->r1 + 1;
            for (int i = from < 0 ? 0 : from; i <= to && !any; i++) {
                const struct cell *k = side < 2 ? bk_cell(b, sh, x, i) : bk_cell(b, sh, i, x);
                any = k && k->v.t != VT_EMPTY;
            }
            if (!any) continue;
            more = 1;
            if (side == 0) a->r0--; else if (side == 1) a->r1++; else if (side == 2) a->c0--; else a->c1++;
        }
    }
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
    const struct sheet *f = b->sh[u.sh];
    int k = 0, n, (*v)[4];              /* the areas that are one: they go along, those in the way go */
    for (int i = 0; i < f->nmg; i++) k += inside(f->mg[i], from);
    if (k || bk_merges(b->sh[sh], &to)) {
        int m[4], own = sh == u.sh, all;
        if (!(v = mg_new(b, sh, own ? 0 : &to, own ? 0 : k, &all))) return b->err;
        n = own ? 0 : all;
        for (int i = 0; i < f->nmg; i++) {
            memcpy(m, f->mg[i], sizeof m);
            if (inside(m, from)) { m[0] += dr; m[1] += dc; m[2] += dr; m[3] += dc; }
            else if (!own || meets(m, &to)) continue;
            memcpy(v[n++], m, sizeof m);
        }
        if (mg_swap(b, sh, v, n)) return b->err;
        if (!own && k) {
            if (!(v = mg_new(b, u.sh, 0, 0, &all))) return b->err;
            n = 0;
            for (int i = 0; i < all; i++) if (!inside(v[i], from)) memmove(v[n++], v[i], sizeof m);
            if (mg_swap(b, u.sh, v, n)) return b->err;
        }
    }
    AR = *from;
    A[0] = sh; A[1] = dr; A[2] = dc;
    RW.fn = rw_moved;
    refs(b);
    return b->err;
}

int bk_merge(struct book *b, const struct area *a, int on)
{
    int n, (*v)[4];
    if (!on) {
        if (!bk_merges(b->sh[a->sh], a)) return 0;
        v = mg_new(b, a->sh, a, 0, &n);
        return mg_swap(b, a->sh, v, n);
    }
    if ((a->r0 == a->r1 && a->c0 == a->c1) || a->r1 - a->r0 == FX_ROWS - 1 || a->c1 - a->c0 == FX_COLS - 1) return b->err = -EINVAL;
    if (!(v = mg_new(b, a->sh, a, 1, &n))) return b->err;
    v[n][0] = a->r0; v[n][1] = a->c0; v[n][2] = a->r1; v[n][3] = a->c1;
    struct area u = used(b, a);
    const struct cell *k = bk_cell(b, a->sh, a->r0, a->c0);
    int had = k && (k->v.t != VT_EMPTY || k->f);
    for (int r = u.r0; r <= u.r1; r++)
        for (int c = u.c0; c <= u.c1; c++) {
            k = bk_cell(b, a->sh, r, c);
            if (!k || (k->v.t == VT_EMPTY && !k->f) || (r == a->r0 && c == a->c0)) continue;
            if (!had++) {               /* the first one that says something is what it says */
                struct area one = { a->sh, r, c, r, c };
                if (bk_move(b, &one, a->sh, a->r0, a->c0)) { free(v); return b->err; }
            } else if (bk_set(b, a->sh, r, c, 0, 0, 0, -1)) { free(v); return b->err; }
        }
    return mg_swap(b, a->sh, v, n + 1);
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
                if (s->col[c].ch[i]) for (int j = 0; j < CHUNK; j++) if (s->col[c].ch[i]->c[j].f) bk_dirty_off(b, s->col[c].ch[i]->c[j].f);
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
    bk_each_form(b, bk_dirty_on);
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
    if (b->nsh && at < b->nsh) { A[0] = at; A[1] = 1; RW.fn = rw_sheets; refs(b); }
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
    refs(b);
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
int bk_fit(const struct book *b, const struct cell *k, bk_tw tw, void *ctx, int room, char *t, int cap, unsigned *colour)
{
    int f = b->style[k->style].flags, n = bk_shown(b, k, t, cap, colour);
    if (k->v.t != VT_NUM || tw(ctx, f, t, n) <= room) return n;
    if (b->style[k->style].fmt == FMT_GENERAL)
        for (int d = 9; d > 0; d--) {
            n = dec_text(&k->v.d, d, b->point, t);
            if (tw(ctx, f, t, n) <= room) {
                if (k->v.d.e >= 0 || d > 2) return n;
                break;
            }
        }
    int hw = tw(ctx, f, "#", 1);
    for (n = 0; n < cap - 1 && (n + 1) * hw <= room; n++) t[n] = '#';
    t[n] = 0;
    return n;
}
int bk_wrap(bk_tw tw, void *ctx, int flags, const char *s, int n, int room, int *show)
{
    int i = 0, w = 0;
    *show = 0;
    while (i < n && s[i] != '\n') {
        int j = i, k, v;
        while (j < n && s[j] == ' ') j++;
        for (k = j; k < n && s[k] != ' ' && s[k] != '\n'; k++) ;
        v = tw(ctx, flags, s + i, k - i);
        if (w + v > room && k > j) {
            if (*show) return j;        /* (the next line begins with the word) */
            for (k = i; k < n; k = j) { /* a word wider than the line: as many letters as go in */
                for (j = k + 1; j < n && ((u8)s[j] & 0xC0) == 0x80; j++) ;
                if ((w += tw(ctx, flags, s + k, j - k)) > room && k > i) break;
            }
            return *show = k;
        }
        w += v;
        if (k > j) *show = k;
        i = k;
    }
    return i < n ? i + 1 : n;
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
/* what (m bytes) in the n bytes of s from byte i on, without case -> its place, -1 */
int bk_textpos(const char *s, int n, const char *what, int m, int i)
{
    struct val a, b;
    v_str(&b, what, m);
    for (; m > 0 && i + m <= n; i++) {
        if (((u8)s[i] & 0xC0) == 0x80) continue;
        v_str(&a, s + i, m);
        if (!fx_cmp(&a, &b)) return i;
    }
    return -1;
}
/* What replacing looks at is the text a cell has to edit (a formula's names and numbers too), without the ' of a text
 * that looks like a number. with 0: only counted -> how many places, 0 none; -EINVAL: it would be a wrong formula or too
 * long a text, the cell is as it was; -ENOMEM */
int bk_replace(struct book *b, int sh, int r, int c, const char *what, const char *with)
{
    const struct cell *k = bk_cell(b, sh, r, c);
    int m = (int)strlen(what), w = with ? (int)strlen(with) : 0, n, i, p, o, hits = 0, e = 0;
    if (!k || (!k->f && k->v.t == VT_EMPTY) || !m) return 0;
    char *t = malloc(BK_EDITMAX);
    if (!t) return -ENOMEM;
    n = bk_edit_text(b, k, t, BK_EDITMAX);
    int from = k->f || (k->v.t == VT_STR && t[0] == '\'') ? 1 : 0;
    for (i = from; (p = bk_textpos(t, n, what, m, i)) >= 0; i = p + m) hits++;
    if (hits && with) {
        long len = n + (long)hits * (w - m);
        char *u = len < BK_EDITMAX ? malloc((unsigned)len + 1) : 0;
        if (!u) e = len < BK_EDITMAX ? -ENOMEM : -EINVAL;
        else {
            for (i = from, memcpy(u, t, (unsigned)from), o = from; (p = bk_textpos(t, n, what, m, i)) >= 0; i = p + m) {
                memcpy(u + o, t + i, (unsigned)(p - i));
                memcpy(u + o + p - i, with, (unsigned)w);
                o += p - i + w;
            }
            memcpy(u + o, t + i, (unsigned)(n - i));
            u[o + n - i] = 0;
            e = bk_input(b, sh, r, c, u);
            free(u);
        }
    }
    free(t);
    return e < 0 ? e : hits;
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
    bk_unindex(b);
    fx_tmp_free(b);
    for (int i = 0; i < b->nfmt; i++) free(b->fmt[i]);
    free(b->fmt);
    free(b->style);
    free(b->nm);
    free(b);
}
