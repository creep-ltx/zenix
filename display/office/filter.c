/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's rows that are not shown (fx.h): hidden by hand, or by a filter on a row of headings. A sheet has one
 * bit a row, and none at all while every row is shown. A row is a filter's when it lies in the filter's area and some
 * column of it has a condition: the files of other programs tell the two apart no better. */
#include "fx.h"

/* ================================================================ texts, each once */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static unsigned hash(const char *s, int n)      /* (what is equal without case has the same one; a date's: its year) */
{
    unsigned h = 5381;
    if (n > 5 && s[0] == 1) n = 5;
    for (int i = 0; i < n; i++) if (!((u8)s[i] & 0x80)) h = h * 33 + (unsigned)lower(s[i]);
    return h ^ h >> 11;
}
static int equal(const char *a, int an, const char *b, int bn)
{
    struct val x, y;
    if (an && bn && a[0] == 1 && b[0] == 1) { int n = an < bn ? an : bn; return !memcmp(a, b, (size_t)n); }     /* (a month has all its days) */
    if (an == bn && !memcmp(a, b, (size_t)an)) return 1;
    v_str(&x, a, an);
    v_str(&y, b, bn);
    return !fx_cmp(&x, &y);
}
int fk_find(const struct fkeys *k, const char *s, int n)
{
    if (!k->nslot) return -1;
    for (unsigned h = hash(s, n) & (unsigned)(k->nslot - 1); k->slot[h]; h = (h + 1) & (unsigned)(k->nslot - 1)) {
        int i = k->slot[h] - 1;
        if (equal(k->text + k->at[i], k->at[i + 1] - k->at[i] - 1, s, n)) return i;
    }
    return -1;
}
int fk_add(struct fkeys *k, const char *s, int n)
{
    int i = fk_find(k, s, n);
    if (i >= 0) return i;
    if (k->n * 2 >= k->nslot) {         /* twice the room, everyone put in again */
        int m = k->nslot ? k->nslot * 2 : 64;
        int *slot = calloc((size_t)m, sizeof *slot), *at = realloc(k->at, (size_t)(m / 2 + 2) * sizeof *at);
        if (at) k->at = at;
        if (!slot || !at) { free(slot); return -ENOMEM; }
        free(k->slot);
        k->slot = slot;
        k->nslot = m;
        if (!k->n) at[0] = 0;
        for (int j = 0; j < k->n; j++) {
            unsigned h = hash(k->text + at[j], at[j + 1] - at[j] - 1) & (unsigned)(m - 1);
            while (slot[h]) h = (h + 1) & (unsigned)(m - 1);
            slot[h] = j + 1;
        }
    }
    int l = k->at[k->n];
    if (l + n + 1 > k->cap) {
        int c = l + n + 1 + l / 2 + 256;
        char *t = realloc(k->text, (size_t)c);
        if (!t) return -ENOMEM;
        k->text = t;
        k->cap = c;
    }
    memcpy(k->text + l, s, (size_t)n);
    k->text[l + n] = 0;
    unsigned h = hash(s, n) & (unsigned)(k->nslot - 1);
    while (k->slot[h]) h = (h + 1) & (unsigned)(k->nslot - 1);
    k->at[++k->n] = l + n + 1;
    k->slot[h] = k->n;
    return k->n - 1;
}
void fk_free(struct fkeys *k) { free(k->text); free(k->at); free(k->slot); memset(k, 0, sizeof *k); }
/* a cell as a filter's list has it: the text it shows, a date "\1yyyy-mm-dd", "" an empty one -> its length, in *s */
int fl_key(const struct book *b, const struct cell *c, char t[FL_KEY], const char **s)
{
    *s = t;
    t[0] = 0;
    if (!c || c->v.t == VT_EMPTY) return 0;
    if (c->v.t == VT_STR) { *s = c->v.s; return c->v.len < FL_KEY ? c->v.len : FL_KEY - 1; }
    if (c->v.t == VT_NUM && !c->v.neg) {
        const char *f = b->fmt[b->style[c->style].fmt];
        if (c->v.m && nf_isdate(f) && (strchr(f, 'y') || strchr(f, 'Y') || strchr(f, 'd') || strchr(f, 'D'))) {
            t[0] = 1;
            return 1 + nf_format("yyyy-mm-dd", &c->v, b->point, t + 1, FL_KEY - 1, 0);
        }
    }
    return bk_shown(b, c, t, FL_KEY, 0);
}

/* ================================================================ the columns' conditions */
struct fcol *fl_new(int col, int kind, const char *const *t, int n)
{
    int len = 0, k = 0;
    for (int i = 0; t && i < n; i++) len += (int)strlen(t[i]) + 1;
    struct fcol *f = malloc(sizeof *f + (size_t)len);
    if (!f) return 0;
    memset(f, 0, sizeof *f);
    f->col = (u16)col;
    f->kind = (u8)kind;
    f->n = (u16)n;
    f->len = len;
    for (int i = 0; t && i < n; i++) { strcpy(f->t + k, t[i]); k += (int)strlen(t[i]) + 1; }
    return f;
}
static struct fcol *col_dup(const struct fcol *c)
{
    struct fcol *f = malloc(sizeof *f + (size_t)c->len);
    if (f) { memcpy(f, c, sizeof *f + (size_t)c->len); f->next = 0; }
    return f;
}
void fl_free(struct filter *f)
{
    if (!f) return;
    while (f->col) { struct fcol *c = f->col; f->col = c->next; free(c); }
    free(f);
}
struct filter *fl_dup(const struct filter *f, int but)      /* without the condition of column `but` */
{
    struct filter *o = malloc(sizeof *o);
    if (!o) return 0;
    *o = *f;
    o->col = 0;
    struct fcol **p = &o->col;
    for (const struct fcol *c = f->col; c; c = c->next) {
        if (c->col == but) continue;
        if (!(*p = col_dup(c))) { fl_free(o); return 0; }
        p = &(*p)->next;
    }
    return o;
}
const struct fcol *fl_col(const struct filter *f, int c)
{
    const struct fcol *k = f ? f->col : 0;
    while (k && k->col != c) k = k->next;
    return k;
}
/* the least (bottom: the largest) number that is among the first n of the column -> how many there are */
static int edge(const struct book *b, int sh, const struct filter *f, const struct fcol *c, struct dec *d)
{
    int all = 0, k = 0, n = c->n;
    for (int r = f->r0 + 1; r <= f->r1; r++) { const struct cell *q = bk_cell(b, sh, r, c->col); all += q && q->v.t == VT_NUM; }
    if (c->top & FT_PERCENT) n = (int)((long long)all * n / 100);
    if (n < 1) n = 1;
    if (n > all) n = all;
    if (n > 2000) n = 2000;
    struct dec *v = n ? malloc((size_t)n * sizeof *v) : 0;
    if (!v) return n ? -ENOMEM : 0;
    int s = c->top & FT_BOTTOM ? 1 : -1;        /* v: the best n so far, the worst of them last */
    for (int r = f->r0 + 1; r <= f->r1; r++) {
        const struct cell *q = bk_cell(b, sh, r, c->col);
        if (!q || q->v.t != VT_NUM) continue;
        int i = k;
        if (k == n && dec_cmp(&v[n - 1], &q->v.d) != s) continue;
        if (k < n) k++; else i--;
        for (; i > 0 && dec_cmp(&v[i - 1], &q->v.d) == s; i--) v[i] = v[i - 1];
        v[i] = q->v.d;
    }
    *d = v[n - 1];
    free(v);
    return n;
}
/* the rows of f that one condition does not let through, into the bits */
static int sift(const struct book *b, int sh, const struct filter *f, const struct fcol *c, unsigned *hid)
{
    char t[FL_KEY];
    const char *s;
    struct fkeys k;
    struct crit q[2];
    struct dec d;
    int n = 0, r = 0;
    memset(&k, 0, sizeof k);
    if (c->kind == FK_LIST) {
        const char *p = c->t;
        for (int i = 0; i < c->n && r >= 0; i++, p += strlen(p) + 1) r = fk_add(&k, p, (int)strlen(p));
    } else if (c->kind == FK_COND) {
        const char *p = c->t;
        for (int i = 0; i < c->n && i < 2; i++, p += strlen(p) + 1) fx_crit(p, (int)strlen(p), '.', &q[n++]);
    } else r = n = edge(b, sh, f, c, &d);
    int last = r < 0 ? 0 : f->r1;
    for (int i = f->r0 + 1; i <= last; i++) {
        unsigned *w = &hid[(unsigned)i >> 5], m = 1u << (i & 31);
        if (*w & m) continue;
        const struct cell *x = bk_cell(b, sh, i, c->col);
        struct val v;
        int ok;
        if (c->kind == FK_LIST) { int l = fl_key(b, x, t, &s); ok = fk_find(&k, s, l) >= 0; }
        else if (c->kind == FK_COND) {
            if (x) v = x->v; else v_empty(&v);
            ok = !n || fx_crit_ok(&q[0], &v);
            if (n > 1) ok = c->both ? ok && fx_crit_ok(&q[1], &v) : ok || fx_crit_ok(&q[1], &v);
        } else ok = n && x && x->v.t == VT_NUM && dec_cmp(&x->v.d, &d) != (c->top & FT_BOTTOM ? 1 : -1);
        if (!ok) *w |= m;
    }
    fk_free(&k);
    return r < 0 ? r : 0;
}

/* ================================================================ a sheet's bits */
int bk_nhid(const struct sheet *s, int r0, int r1)      /* how many of the rows r0 .. r1 are not shown */
{
    int n = 0;
    for (int r = r0; r <= r1 && r < s->nhid; r++) {
        if (!(r & 31) && !s->hid[r >> 5]) { r |= 31; continue; }
        n += bk_ishid(s, r);
    }
    return n;
}
int bk_nfiltered(const struct book *b, const struct area *a)
{
    const struct sheet *s = b->sh[a->sh];
    if (!s->nhid || !s->flt || !s->flt->col) return 0;
    int r0 = a->r0 > s->flt->r0 ? a->r0 : s->flt->r0 + 1;
    return bk_nhid(s, r0, a->r1 < s->flt->r1 ? a->r1 : s->flt->r1);
}
static unsigned *bits_dup(const struct sheet *s, int rows, int *n)      /* a copy, with room for `rows` rows */
{
    int m = (rows > s->nhid ? rows + 31 : s->nhid) & ~31;
    unsigned *w = calloc((size_t)m / 32 + 1, sizeof *w);
    if (w && s->nhid) memcpy(w, s->hid, (size_t)s->nhid / 8);
    *n = m;
    return w;
}
/* the sheet's bits are these from now on (undoable); all of them 0: none are kept */
static int bits_set(struct book *b, int sh, unsigned *w, int n)
{
    int any = 0;
    while (n && !w[n / 32 - 1]) n -= 32;
    any = n;
    if (!any) { free(w); w = 0; }
    return bk_swap_hid(b, sh, w, n);
}
int bk_keep_hid(struct book *b, int sh)
{
    int n;
    if (!b->sh[sh]->nhid) return 0;
    unsigned *w = bits_dup(b->sh[sh], 0, &n);
    return w ? bk_swap_hid(b, sh, w, n) : (b->err = -ENOMEM);
}
int bk_hide(struct book *b, int sh, int r0, int r1, int on)
{
    int n;
    if (r0 < 0 || r1 >= FX_ROWS || r1 < r0) return b->err = -EINVAL;
    if (!on && r0 >= b->sh[sh]->nhid) return 0;
    if (on && r1 - r0 >= FX_ROWS - 1) return b->err = -EINVAL;  /* (nothing would be left) */
    unsigned *w = bits_dup(b->sh[sh], on ? r1 + 1 : 0, &n);
    if (!w) return b->err = -ENOMEM;
    for (int r = r0; r <= r1 && r < n; r++) if (on) w[r >> 5] |= 1u << (r & 31); else w[r >> 5] &= ~(1u << (r & 31));
    return bits_set(b, sh, w, n);
}
int bk_rawhide(struct sheet *s, int r0, int r1)         /* a file's: no undo -> 0, -ENOMEM */
{
    if (r1 >= FX_ROWS - 1) r1 = FX_ROWS - 2;    /* (a last row there always is) */
    if (r1 < r0) return 0;
    if (r1 >= s->nhid) {
        int m = (r1 + 32) & ~31, k = s->nhid / 32;
        if (k < 8 || (m / 32 & ~15) != (k & ~15)) {     /* (room for 512 rows at a time) */
            unsigned *w = realloc(s->hid, (size_t)((m / 32 | 15) + 1) * 4);
            if (!w) return -ENOMEM;
            s->hid = w;
        }
        memset(s->hid + k, 0, (size_t)(m / 32 - k) * 4);
        s->nhid = m;
    }
    for (int r = r0; r <= r1; r++) {
        if (!(r & 31) && r1 - r >= 31) { s->hid[r >> 5] = ~0u; r += 31; continue; }
        s->hid[r >> 5] |= 1u << (r & 31);
    }
    return 0;
}
static int sums_up(const struct cell *k)        /* a SUBTOTAL: a line below the data, not of it */
{
    for (int i = 0; k && k->f && i < k->f->len; i += fx_toklen(k->f->code + i))
        if (k->f->code[i] == OP_FN && fx_fn[k->f->code[i + 1]].flags & FNF_HID) return 1;
    return 0;
}
static int data_end(const struct book *b, int sh, int r1, int c0, int c1)       /* the data from r1 on: its last row */
{
    int rows, cols;
    bk_extent(b, sh, &rows, &cols);
    for (; r1 + 1 < rows; r1++) {
        int any = 0;
        for (int c = c0; c <= c1; c++) {
            const struct cell *k = bk_cell(b, sh, r1 + 1, c);
            if (sums_up(k)) return r1;
            any |= k && k->v.t != VT_EMPTY;
        }
        if (!any) break;
    }
    return r1;
}
/* f (taken over) is the sheet's filter from now on, its rows found; 0: none, all its rows are shown again */
int bk_filter(struct book *b, int sh, struct filter *f)
{
    struct sheet *s = b->sh[sh];
    const struct filter *o = s->flt;
    int n, e = 0;
    if (f) f->r1 = data_end(b, sh, f->r1, f->c0, f->c1);
    unsigned *w = bits_dup(s, f && f->col ? f->r1 + 1 : 0, &n);
    if (!w) { fl_free(f); return b->err = -ENOMEM; }
    if (o && o->col) for (int r = o->r0 + 1; r <= o->r1 && r < n; r++) w[r >> 5] &= ~(1u << (r & 31));
    if (f && f->col) {
        for (int r = f->r0 + 1; r <= f->r1; r++) w[r >> 5] &= ~(1u << (r & 31));
        for (const struct fcol *c = f->col; c && !e; c = c->next) e = sift(b, sh, f, c, w);
    }
    if (e) { free(w); fl_free(f); return b->err = e; }
    if (bk_swap_flt(b, sh, f)) { free(w); return b->err; }
    return bits_set(b, sh, w, n);
}
/* the area a filter gets: the block around a cell, or the rows chosen; without a last line of SUBTOTALs */
int bk_filter_area(const struct book *b, const struct area *a, struct area *o)
{
    *o = *a;
    if (a->r0 == a->r1) bk_block(b, a->sh, a->r0, a->c0, o);
    else {
        int rows, cols;
        bk_extent(b, a->sh, &rows, &cols);
        if (o->r1 >= rows) o->r1 = rows - 1;
        if (o->c1 >= cols) o->c1 = cols - 1;
    }
    for (int k = 0; o->r1 > o->r0 && !k; ) {
        for (int c = o->c0; c <= o->c1 && !k; c++) k = sums_up(bk_cell(b, o->sh, o->r1, c)) ? 2 : 0;
        if (!k) break;
        k = 0;
        o->r1--;
    }
    return o->r1 > o->r0 && o->c1 >= o->c0;
}
/* rows or columns go in or out: the filter as it is after -> 0, 1 when a condition went with its column */
int bk_filter_lines(struct book *b, int sh, int col, int at, int n)
{
    const struct filter *o = b->sh[sh]->flt;
    if (!o) return 0;
    int x0 = col ? o->c0 : o->r0, x1 = col ? o->c1 : o->r1, y0 = x0, y1 = x1, k = -n, max = col ? FX_COLS : FX_ROWS, lost = 0;
    if (n > 0) {
        if (x0 >= at) y0 += n;
        if (x1 >= at) y1 += n;
        if (y1 >= max) y1 = max - 1;
    } else {
        if (x0 >= at) y0 = x0 < at + k ? at : x0 - k;
        if (x1 >= at) y1 = x1 < at + k ? at - 1 : x1 - k;
        if (!col && x0 >= at && x0 < at + k) y1 = y0 - 1;       /* (its headings: no filter without them) */
    }
    if (y1 < y0 + !col) { bk_filter(b, sh, 0); return 0; }
    if (y0 == x0 && y1 == x1) { if (!col) return 0; }
    struct filter *f = fl_dup(o, -1);
    if (!f) { b->err = -ENOMEM; return 0; }
    if (col) { f->c0 = y0; f->c1 = y1; } else { f->r0 = y0; f->r1 = y1; }
    for (struct fcol **p = &f->col; col && *p; ) {
        struct fcol *c = *p;
        if (n < 0 && c->col >= at && c->col < at + k) { *p = c->next; free(c); lost = 1; continue; }
        if (c->col >= at) c->col = (u16)(c->col + n);
        p = &c->next;
    }
    bk_swap_flt(b, sh, f);
    return lost;
}

/* ================================================================ colours by a condition */
static struct crules *rules_new(const struct crules *o, int more)       /* a copy with room for more */
{
    int n = o ? o->n : 0;
    struct crules *k = malloc(sizeof *k + (size_t)(n + more) * sizeof *k->v);
    if (!k) return 0;
    k->n = n;
    if (n) memcpy(k->v, o->v, (size_t)n * sizeof *k->v);
    return k;
}
static void rules_ready(struct crules *k) { for (int i = 0; i < k->n; i++) fx_crit(k->v[i].t, (int)strlen(k->v[i].t), '.', &k->v[i].q); }     /* (a condition's text lies in its rule) */
const struct style *bk_look(const struct book *b, int sh, int r, int c, const struct cell *k, struct style *room)
{
    const struct crules *u = b->sh[sh]->rules;
    const struct style *s = &b->style[k ? k->style : 0];
    static const struct val none;
    for (int i = 0; u && i < u->n; i++) {
        const struct crule *q = &u->v[i];
        if (r < q->a.r0 || r > q->a.r1 || c < q->a.c0 || c > q->a.c1 || !fx_crit_ok(&q->q, k ? &k->v : &none)) continue;
        *room = *s;
        if (q->fg) room->fg = q->fg;
        if (q->bg) room->bg = q->bg;
        return room;
    }
    return s;
}
int bk_rule(struct book *b, const struct area *a, const char *t, unsigned fg, unsigned bg)
{
    static const char ops[][3] = { [OP_EQ - OP_EQ] = "=", [OP_NE - OP_EQ] = "<>", [OP_LT - OP_EQ] = "<", [OP_GT - OP_EQ] = ">", [OP_LE - OP_EQ] = "<=", [OP_GE - OP_EQ] = ">=" };
    const struct crules *o = b->sh[a->sh]->rules;
    struct crule n;
    struct crules *k;
    memset(&n, 0, sizeof n);
    n.a = *a;
    n.fg = fg;
    n.bg = bg;
    if (*t) {
        struct crit q;
        char d[40];
        fx_crit(t, (int)strlen(t), b->point, &q);       /* (its number as a file has it) */
        if (q.v.t == VT_NUM) dec_text(&q.v.d, 15, '.', d);
        int m = snprintf(n.t, sizeof n.t, "%s%s", ops[q.op - OP_EQ], q.v.t == VT_NUM ? d : t + (q.op == OP_NE || q.op == OP_LE || q.op == OP_GE ? 2 : q.op != OP_EQ || *t == '='));
        if (m >= (int)sizeof n.t) return b->err = -E2BIG;
        if (o && o->n >= CR_MAX) return b->err = -ENOSPC;
    } else if (!o) return 0;
    if (!(k = rules_new(o, 1))) return b->err = -ENOMEM;
    int had = k->n;
    k->n = 0;
    for (int i = 0; i < had; i++) {     /* (the same condition again: the new colour only) */
        const struct crule *q = &o->v[i];
        int gone = *t ? !memcmp(&q->a, a, sizeof *a) && !strcmp(q->t, n.t) : q->a.r0 <= a->r1 && q->a.r1 >= a->r0 && q->a.c0 <= a->c1 && q->a.c1 >= a->c0;
        if (!gone) k->v[k->n++] = *q;
    }
    if (!*t && k->n == had) { free(k); return 0; }
    if (*t) { memmove(k->v + 1, k->v, (size_t)k->n++ * sizeof n); k->v[0] = n; }
    if (!k->n) { free(k); k = 0; }
    else rules_ready(k);
    return bk_swap_rules(b, a->sh, k);
}
int bk_rawrule(struct book *b, const struct area *a, const char *t, unsigned fg, unsigned bg)
{
    struct crules *o = b->sh[a->sh]->rules;
    if ((o && o->n >= CR_MAX) || a->r0 < 0 || a->c0 < 0 || a->r1 < a->r0 || a->c1 < a->c0 || a->r1 >= FX_ROWS || a->c1 >= FX_COLS || strlen(t) >= CR_TEXT || !*t) return -EINVAL;
    struct crules *k = rules_new(o, 1);
    if (!k) return -ENOMEM;
    memset(&k->v[k->n], 0, sizeof k->v[0]);
    k->v[k->n].a = *a;
    k->v[k->n].fg = fg;
    k->v[k->n].bg = bg;
    strcpy(k->v[k->n++].t, t);
    rules_ready(k);
    free(o);
    b->sh[a->sh]->rules = k;
    return 0;
}
int bk_rule_lines(struct book *b, int sh, int col, int at, int n)
{
    const struct crules *o = b->sh[sh]->rules;
    int any = 0;
    if (!o || b->err) return 0;
    struct crules *k = rules_new(o, 0);
    if (!k) return b->err = -ENOMEM;
    k->n = 0;
    for (int i = 0; i < o->n; i++) {
        struct crule q = o->v[i];
        if (col) bk_span(&q.a.c0, &q.a.c1, at, n, FX_COLS);
        else bk_span(&q.a.r0, &q.a.r1, at, n, FX_ROWS);
        any |= memcmp(&q.a, &o->v[i].a, sizeof q.a);
        if ((col ? q.a.c1 : q.a.r1) >= 0) k->v[k->n++] = q;
    }
    if (!any) { free(k); return 0; }
    if (!k->n) { free(k); k = 0; }
    else rules_ready(k);
    return bk_swap_rules(b, sh, k);
}
