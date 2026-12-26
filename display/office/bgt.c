/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget's document (bgt.h): the lists and their undo, the sums, recurring items, rules, typed days and
 * amounts, the file. */
#include "bgt.h"
#include "iff.h"

const char *const bg_kind[BA_N] = { "Bank", "Cash", "Savings", "Card" };
static const u8 bg_size[BO_N] = { sizeof(struct bg_txn), sizeof(struct bg_acct), sizeof(struct bg_cat), sizeof(struct bg_bud),
                                  sizeof(struct bg_rec), sizeof(struct bg_rule), sizeof(struct bg_bank), sizeof(struct bg_goal) };
static const int bg_max[BO_N] = { BG_TXNS, BG_ACCTS, BG_CATS, 60000, 2000, 4000, 200, 100 };

/* ================================================================ the lists, and their undo */
enum { A_ADD, A_DEL, A_SET };
struct bg_op { u8 obj, act; int at; unsigned data; };   /* data: the element's bytes in the blob (ADD: room for them) */
struct bg_step { const char *what; unsigned op0, blob0, serial, before; };

static int room(void **p, unsigned *cap, unsigned need, unsigned size)
{
    if (need <= *cap) return 0;
    unsigned c = *cap ? *cap + *cap / 2 : 16;
    if (c < need) c = need;
    void *q = realloc(*p, (size_t)c * size);
    if (!q) return -ENOMEM;
    *p = q;
    *cap = c;
    return 0;
}
static void *el(const struct budget *b, int o, int at) { return (char *)b->a[o].p + (size_t)at * bg_size[o]; }
static int raw_ins(struct budget *b, int o, int at, const void *rec)
{
    struct bg_arr *a = &b->a[o];
    unsigned cap = (unsigned)a->cap;
    if (a->n >= bg_max[o]) return -ENOSPC;
    if (room(&a->p, &cap, (unsigned)a->n + 1, bg_size[o])) return -ENOMEM;
    a->cap = (int)cap;
    memmove(el(b, o, at + 1), el(b, o, at), (size_t)(a->n - at) * bg_size[o]);
    memcpy(el(b, o, at), rec, bg_size[o]);
    a->n++;
    return 0;
}
static void raw_del(struct budget *b, int o, int at)
{
    struct bg_arr *a = &b->a[o];
    memmove(el(b, o, at), el(b, o, at + 1), (size_t)(a->n - at - 1) * bg_size[o]);
    a->n--;
}
static void forget(struct budget *b)
{
    b->nop = b->nblob = 0;
    b->nstep = b->tstep = 0;
}
/* a change noted (the element's bytes kept, or room for them) -> 0; no memory: the steps are forgotten, the change is made */
static void note(struct budget *b, int o, int act, int at, const void *old)
{
    if (!b->in) { if (b->tstep) { forget(b); b->state = ++b->serial; } return; }     /* (outside a step: nothing before it can be undone) */
    if (b->err) return;
    if (room((void **)&b->op, &b->cop, b->nop + 1, sizeof *b->op) || room((void **)&b->blob, &b->cblob, b->nblob + bg_size[o], 1)) {
        b->err = -ENOMEM;
        return;
    }
    struct bg_op *p = &b->op[b->nop++];
    p->obj = (u8)o;
    p->act = (u8)act;
    p->at = at;
    p->data = b->nblob;
    if (old) memcpy(b->blob + b->nblob, old, bg_size[o]);
    b->nblob += bg_size[o];
}
static int ins(struct budget *b, int o, int at, const void *rec)
{
    int r = raw_ins(b, o, at, rec);
    if (r) return r;
    note(b, o, A_ADD, at, 0);
    b->gen++;
    return 0;
}
static void del(struct budget *b, int o, int at)
{
    note(b, o, A_DEL, at, el(b, o, at));
    raw_del(b, o, at);
    b->gen++;
}
static void set(struct budget *b, int o, int at, const void *rec)
{
    note(b, o, A_SET, at, el(b, o, at));
    memcpy(el(b, o, at), rec, bg_size[o]);
    b->gen++;
}
void bg_begin(struct budget *b, const char *what)
{
    if (b->in++) return;
    b->err = 0;
    if (b->nstep < b->tstep) {          /* what was undone is gone */
        b->nop = b->step[b->nstep].op0;
        b->nblob = b->step[b->nstep].blob0;
        b->tstep = b->nstep;
    }
    unsigned c = (unsigned)b->cstep;
    if (room((void **)&b->step, &c, (unsigned)b->nstep + 1, sizeof *b->step)) { b->err = -ENOMEM; return; }
    b->cstep = (int)c;
    struct bg_step *s = &b->step[b->nstep];
    s->what = what;
    s->op0 = b->nop;
    s->blob0 = b->nblob;
}
int bg_end(struct budget *b)
{
    if (!b->in || --b->in) return 0;
    if (b->err) {                       /* done, but not to be undone: nothing before it either (their places moved) */
        forget(b);
        b->state = ++b->serial;
        return b->err;
    }
    struct bg_step *s = &b->step[b->nstep];
    if (s->op0 == b->nop) return 0;     /* nothing changed */
    s->before = b->state;
    s->serial = b->state = ++b->serial;
    b->tstep = ++b->nstep;
    return 0;
}
static void flip(struct budget *b, struct bg_op *p)     /* the change taken back; p is then the change to make it again */
{
    u8 t[sizeof(struct bg_cat) > sizeof(struct bg_goal) ? sizeof(struct bg_cat) : sizeof(struct bg_goal)];
    unsigned n = bg_size[p->obj];
    u8 *d = b->blob + p->data;
    if (p->act == A_ADD) {
        memcpy(d, el(b, p->obj, p->at), n);
        raw_del(b, p->obj, p->at);
        p->act = A_DEL;
    } else if (p->act == A_DEL) {
        raw_ins(b, p->obj, p->at, d);   /* (its room is there: it was taken out of it) */
        p->act = A_ADD;
    } else {
        memcpy(t, el(b, p->obj, p->at), n);
        memcpy(el(b, p->obj, p->at), d, n);
        memcpy(d, t, n);
    }
}
const char *bg_undo(struct budget *b)
{
    if (b->in || !b->nstep) return 0;
    struct bg_step *s = &b->step[--b->nstep];
    unsigned end = b->nstep + 1 < b->tstep ? s[1].op0 : b->nop;
    for (unsigned i = end; i-- > s->op0; ) flip(b, &b->op[i]);
    b->state = s->before;
    b->gen++;
    return s->what;
}
const char *bg_redo(struct budget *b)
{
    if (b->in || b->nstep >= b->tstep) return 0;
    struct bg_step *s = &b->step[b->nstep++];
    unsigned end = b->nstep < b->tstep ? s[1].op0 : b->nop;
    for (unsigned i = s->op0; i < end; i++) flip(b, &b->op[i]);
    b->state = s->serial;
    b->gen++;
    return s->what;
}

unsigned bg_put_note(struct budget *b, const char *s)
{
    unsigned n = s ? (unsigned)strlen(s) : 0;
    if (!n) return 0;
    if (n > BG_NOTE) { n = BG_NOTE; while (n && ((u8)s[n] & 0xC0) == 0x80) n--; }
    if (room((void **)&b->notes, &b->cnotes, b->nnotes + n + 1, 1)) { b->err = -ENOMEM; return 0; }
    unsigned at = b->nnotes;
    memcpy(b->notes + at, s, n);
    b->notes[at + n] = 0;
    b->nnotes += n + 1;
    return at;
}

/* ================================================================ text */
int bg_fold(const u8 *s, int *step)
{
    int c = s[0];
    *step = 1;
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c == 0xC2 || c == 0xC3) && (s[1] & 0xC0) == 0x80) {
        int u = (c & 3) << 6 | (s[1] & 63);
        *step = 2;
        return u >= 0xC0 && u <= 0xDE && u != 0xD7 ? u + 32 : u;
    }
    return c;
}
static int same_n(const char *a, const char *b, int n)  /* the first n bytes of b are a's beginning, without case */
{
    const u8 *p = (const u8 *)a, *q = (const u8 *)b, *e = q + n;
    while (q < e) {
        int i, j, x = bg_fold(p, &i), y = bg_fold(q, &j);
        if (!x || x != y) return 0;
        p += i;
        q += j;
    }
    return 1;
}
int bg_has(const char *text, const char *what)
{
    /* what, without its case, once; then the text walked with a look at the first character only (a document of
     * 10000 notes is looked through at each search) */
    short w[96];
    int n = 0, st;
    for (const u8 *q = (const u8 *)what; *q && n < 96; q += st) w[n++] = (short)bg_fold(q, &st);
    if (!n) return 1;
    for (const u8 *p = (const u8 *)text; *p; ) {
        int c = *p < 0x80 ? (*p >= 'A' && *p <= 'Z' ? *p + 32 : *p) : bg_fold(p, &st);
        const u8 *next = p + (*p < 0x80 ? 1 : st);
        if (c == w[0]) {
            const u8 *q = next;
            int k = 1;
            for (; k < n && *q && bg_fold(q, &st) == w[k]; k++) q += st;
            if (k == n) return 1;
        }
        p = next;
    }
    return 0;
}
static int name_ok(char o[BG_NAME], const char *s)      /* trimmed, cut at a whole character -> its length */
{
    while (*s == ' ') s++;
    int n = (int)strlen(s);
    while (n && s[n - 1] == ' ') n--;
    if (n > BG_NAME - 1) { n = BG_NAME - 1; while (n && ((u8)s[n] & 0xC0) == 0x80) n--; }
    memset(o, 0, BG_NAME);
    for (int i = 0; i < n; i++) o[i] = (u8)s[i] < ' ' ? ' ' : s[i];
    return n;
}
/* a list of names (the first field of each element, a `used` byte after it): the one called so, else the one
 * beginning so when it is the only one or the first */
static int find(const struct budget *b, int o, const char *name, int n)
{
    int first = 0;
    while (n && *name == ' ') name++, n--;
    while (n && name[n - 1] == ' ') n--;
    if (!n) return 0;
    for (int i = 1; i < BG_N(b, o); i++) {
        const char *s = el(b, o, i);
        if (!s[BG_NAME] || !same_n(s, name, n)) continue;
        if (!s[n]) return i;
        if (!first) first = i;
    }
    return first;
}
int bg_acct_find(const struct budget *b, const char *name, int n) { return find(b, BO_ACCT, name, n); }
int bg_cat_find(const struct budget *b, const char *name, int n)
{
    int r = find(b, BO_CAT, name, n), of, k = 0;
    while (k < n && name[k] != '/') k++;
    if (r || k == n || !(of = find(b, BO_CAT, name, k))) return r;
    for (name += k + 1, n -= k + 1; n && *name == ' '; ) name++, n--;  /* CATEGORY/ITEM: among its items only */
    while (n && name[n - 1] == ' ') n--;
    for (int i = 1; n && i < BG_N(b, BO_CAT); i++) {
        const struct bg_cat *c = &BG_CAT(b)[i];
        if (!c->used || c->of != of || !same_n(c->name, name, n)) continue;
        if (!c->name[n]) return i;
        if (!r) r = i;
    }
    return r;
}
static int name_free(const struct budget *b, int o, const char *name, int but)
{
    for (int i = 1; i < BG_N(b, o); i++) {
        const char *s = el(b, o, i);
        if (i != but && s[BG_NAME] && strlen(s) == strlen(name) && same_n(s, name, (int)strlen(name))) return 0;
    }
    return 1;
}

/* ================================================================ accounts, categories, budgets */
static int amount_ok(s64 a) { return a > -BG_AMAX && a < BG_AMAX; }
int bg_acct_set(struct budget *b, int id, const char *name, int kind, s64 open)
{
    struct bg_acct a;
    if (!bg_acct_ok(b, id)) return -ENOENT;
    if (!name_ok(a.name, name) || kind < 0 || kind >= BA_N || !amount_ok(open)) return -EINVAL;
    if (!name_free(b, BO_ACCT, a.name, id)) return -EEXIST;
    a.used = 1;
    a.kind = (u8)kind;
    a.open = open;
    set(b, BO_ACCT, id, &a);
    return id;
}
int bg_acct_add(struct budget *b, const char *name, int kind, s64 open)
{
    struct bg_acct a;
    if (!name_ok(a.name, name) || kind < 0 || kind >= BA_N || !amount_ok(open)) return -EINVAL;
    if (!name_free(b, BO_ACCT, a.name, 0)) return -EEXIST;
    a.used = 1;
    a.kind = (u8)kind;
    a.open = open;
    int id = BG_N(b, BO_ACCT), r = ins(b, BO_ACCT, id, &a);
    return r ? r : id;
}
int bg_acct_del(struct budget *b, int id)
{
    if (!bg_acct_ok(b, id)) return -ENOENT;
    const struct bg_txn *t = BG_TXN(b);
    for (int i = 0; i < BG_N(b, BO_TXN); i++) if (t[i].acct == id || t[i].to == id) return -EBUSY;
    const struct bg_rec *r = BG_REC(b);
    for (int i = 0; i < BG_N(b, BO_REC); i++) if (r[i].acct == id || r[i].to == id) return -EBUSY;
    for (int i = BG_N(b, BO_BANK); i-- > 0; ) if (BG_BANK(b)[i].acct == id) del(b, BO_BANK, i);
    for (int i = BG_N(b, BO_GOAL); i-- > 0; ) if (BG_GOAL(b)[i].acct == id) del(b, BO_GOAL, i);
    struct bg_acct a = BG_ACCT(b)[id];
    a.used = 0;
    set(b, BO_ACCT, id, &a);
    return 0;
}
int bg_cat_set(struct budget *b, int id, const char *name, int kind, s64 budget)
{
    struct bg_cat c;
    if (!bg_cat_ok(b, id)) return -ENOENT;
    if (!name_ok(c.name, name) || (kind != BC_EXPENSE && kind != BC_INCOME) || budget < 0 || !amount_ok(budget)) return -EINVAL;
    if (!name_free(b, BO_CAT, c.name, id)) return -EEXIST;
    c.used = 1;
    c.of = BG_CAT(b)[id].of;
    c.open = BG_CAT(b)[id].open;
    c.kind = c.of ? BG_CAT(b)[c.of].kind : (u8)kind;    /* (an item is of its category's kind) */
    c.budget = budget;
    set(b, BO_CAT, id, &c);
    for (int i = 1; i < BG_N(b, BO_CAT); i++) {
        struct bg_cat k = BG_CAT(b)[i];
        if (k.used && k.of == id && k.kind != c.kind) { k.kind = c.kind; set(b, BO_CAT, i, &k); }
    }
    return id;
}
int bg_cat_items(const struct budget *b, int id)
{
    int n = 0;
    for (int i = 1; id && i < BG_N(b, BO_CAT); i++) n += BG_CAT(b)[i].used && BG_CAT(b)[i].of == id;
    return n;
}
int bg_cat_may(const struct budget *b, int id, int of)
{
    if (id && !bg_cat_ok(b, id)) return -ENOENT;
    if (!of) return 0;
    if (!bg_cat_ok(b, of)) return -ENOENT;
    return of == id || BG_CAT(b)[of].of || bg_cat_items(b, id) ? -EINVAL : 0;      /* (one level: no items of an item) */
}
int bg_cat_put(struct budget *b, int id, int of)
{
    int r = id ? bg_cat_may(b, id, of) : -ENOENT;
    if (r) return r;
    struct bg_cat c = BG_CAT(b)[id];
    if (c.of == of) return id;
    c.of = (u16)of;
    c.open = 0;
    if (of) c.kind = BG_CAT(b)[of].kind;
    set(b, BO_CAT, id, &c);
    return id;
}
s64 bg_cat_total(const struct budget *b, const s64 *sums, int id)
{
    s64 v = sums[id];
    if (id && !BG_CAT(b)[id].of) for (int i = 1; i < BG_N(b, BO_CAT); i++) if (BG_CAT(b)[i].of == id && BG_CAT(b)[i].used) v += sums[i];
    return v;
}
int bg_cat_add(struct budget *b, const char *name, int kind, s64 budget)
{
    struct bg_cat c;
    if (!name_ok(c.name, name) || (kind != BC_EXPENSE && kind != BC_INCOME) || budget < 0 || !amount_ok(budget)) return -EINVAL;
    if (!name_free(b, BO_CAT, c.name, 0)) return -EEXIST;
    c.used = 1;
    c.kind = (u8)kind;
    c.of = c.open = 0;
    c.budget = budget;
    int id = BG_N(b, BO_CAT), r = ins(b, BO_CAT, id, &c);
    return r ? r : id;
}
int bg_cat_del(struct budget *b, int id)
{
    if (!bg_cat_ok(b, id)) return -ENOENT;
    for (int i = 0; i < BG_N(b, BO_TXN); i++)
        if (BG_TXN(b)[i].cat == id) { struct bg_txn t = BG_TXN(b)[i]; t.cat = 0; set(b, BO_TXN, i, &t); }
    for (int i = 0; i < BG_N(b, BO_REC); i++)
        if (BG_REC(b)[i].cat == id) { struct bg_rec r = BG_REC(b)[i]; r.cat = 0; set(b, BO_REC, i, &r); }
    for (int i = BG_N(b, BO_RULE); i-- > 0; ) if (BG_RULE(b)[i].cat == id) del(b, BO_RULE, i);
    for (int i = BG_N(b, BO_BUD); i-- > 0; ) if (BG_BUD(b)[i].cat == id) del(b, BO_BUD, i);
    for (int i = 1; i < BG_N(b, BO_CAT); i++) if (BG_CAT(b)[i].used && BG_CAT(b)[i].of == id) bg_cat_put(b, i, 0);      /* (its items stay, on their own) */
    struct bg_cat c = BG_CAT(b)[id];
    c.used = 0;
    c.of = c.open = 0;
    set(b, BO_CAT, id, &c);
    return 0;
}
static int bud_at(const struct budget *b, int cat, int ym, int *found)  /* (kept by category, then month) */
{
    const struct bg_bud *u = BG_BUD(b);
    int lo = 0, hi = BG_N(b, BO_BUD);
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (u[m].cat < cat || (u[m].cat == cat && u[m].ym < ym)) lo = m + 1;
        else hi = m;
    }
    *found = lo < BG_N(b, BO_BUD) && u[lo].cat == cat && u[lo].ym == ym;
    return lo;
}
int bg_bud_own(const struct budget *b, int cat, int ym) { int f; bud_at(b, cat, ym, &f); return f; }
s64 bg_budget(const struct budget *b, int cat, int ym)
{
    s64 v = bg_bud_typed(b, cat, ym);
    if (v || !bg_cat_ok(b, cat) || BG_CAT(b)[cat].of || bg_bud_own(b, cat, ym)) return v;
    for (int i = 1; i < BG_N(b, BO_CAT); i++) if (BG_CAT(b)[i].of == cat && BG_CAT(b)[i].used) v += bg_bud_typed(b, i, ym);
    return v;
}
s64 bg_bud_typed(const struct budget *b, int cat, int ym)
{
    int f, i = bud_at(b, cat, ym, &f);
    return f ? BG_BUD(b)[i].amt : bg_cat_ok(b, cat) ? BG_CAT(b)[cat].budget : 0;
}
int bg_bud_set(struct budget *b, int cat, int ym, s64 amt, int on)
{
    int f, i = bud_at(b, cat, ym, &f);
    struct bg_bud u = { (u16)cat, (u16)ym, amt };
    if (!bg_cat_ok(b, cat) || ym < 1901 * 12 || ym >= 10000 * 12 || amt < 0 || !amount_ok(amt)) return -EINVAL;
    if (!on) { if (f) del(b, BO_BUD, i); return 0; }
    if (f) { set(b, BO_BUD, i, &u); return 0; }
    return ins(b, BO_BUD, i, &u);
}

/* ================================================================ transactions */
int bg_first(const struct budget *b, int day)
{
    const struct bg_txn *t = BG_TXN(b);
    int lo = 0, hi = BG_N(b, BO_TXN);
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (t[m].day < day) lo = m + 1;
        else hi = m;
    }
    return lo;
}
static int txn_ok(const struct budget *b, const struct bg_txn *t)
{
    return t->day >= BG_DAY0 && t->day <= BG_DAY1 && amount_ok(t->amt) && bg_acct_ok(b, t->acct) && (!t->cat || bg_cat_ok(b, t->cat)) &&
           (!t->to || (bg_acct_ok(b, t->to) && t->to != t->acct));
}
static int txn_put(struct budget *b, struct bg_txn *t)
{
    int at = bg_first(b, t->day + 1);   /* after the day's others */
    if (t->to) t->cat = 0;              /* (a transfer is neither income nor expense) */
    t->flags &= (u8)~BT_TMP;
    int r = ins(b, BO_TXN, at, t);
    return r ? r : at;
}
int bg_txn_add(struct budget *b, const struct bg_txn *t, const char *note)
{
    struct bg_txn x = *t;
    if (!txn_ok(b, t)) return -EINVAL;
    x.note = bg_put_note(b, note);
    if (b->err) return b->err;
    return txn_put(b, &x);
}
int bg_txn_set(struct budget *b, int i, const struct bg_txn *t, const char *note)
{
    struct bg_txn x = *t;
    if (i < 0 || i >= BG_N(b, BO_TXN)) return -ENOENT;
    if (!txn_ok(b, t)) return -EINVAL;
    const struct bg_txn *o = &BG_TXN(b)[i];
    x.note = note && !strcmp(note, bg_note(b, o->note)) ? o->note : bg_put_note(b, note);
    if (b->err) return b->err;
    if (x.day == o->day) {
        if (x.to) x.cat = 0;
        set(b, BO_TXN, i, &x);
        return i;
    }
    del(b, BO_TXN, i);
    return txn_put(b, &x);
}
int bg_txn_del(struct budget *b, int i)
{
    if (i < 0 || i >= BG_N(b, BO_TXN)) return -ENOENT;
    del(b, BO_TXN, i);
    return 0;
}
void bg_sums(const struct budget *b, int day0, int day1, s64 *cat, s64 tot[2])
{
    const struct bg_txn *t = BG_TXN(b);
    int n = BG_N(b, BO_TXN), nc = BG_N(b, BO_CAT);
    if (cat) memset(cat, 0, (size_t)(nc ? nc : 1) * sizeof *cat);
    tot[0] = tot[1] = 0;
    for (int i = bg_first(b, day0); i < n && t[i].day <= day1; i++) {
        if (t[i].to) continue;
        if (cat) cat[t[i].cat < nc ? t[i].cat : 0] += t[i].amt;
        tot[t[i].amt < 0] += t[i].amt;
    }
}
void bg_balances(const struct budget *b, int upto, s64 *acct)
{
    const struct bg_txn *t = BG_TXN(b);
    int n = BG_N(b, BO_TXN), na = BG_N(b, BO_ACCT);
    memset(acct, 0, BG_ACCTS * sizeof *acct);
    for (int i = 1; i < na; i++) acct[i] = BG_ACCT(b)[i].open;
    for (int i = 0; i < n && t[i].day <= upto; i++) {
        acct[t[i].acct & (BG_ACCTS - 1)] += t[i].amt;
        if (t[i].to) acct[t[i].to & (BG_ACCTS - 1)] -= t[i].amt;
    }
}

/* ================================================================ recurring items */
int bg_occ(const struct bg_rec *r, unsigned k)
{
    int y, m, d, e = r->every ? r->every : 1;
    if (k > 100000) return 0;           /* (so everything below fits an int) */
    if (r->unit == BU_WEEK) { int v = r->start + 7 * e * (int)k; return v > BG_DAY1 ? 0 : v; }
    bg_ymd(r->start, &y, &m, &d);
    int mm = y * 12 + m - 1 + (r->unit == BU_YEAR ? 12 : 1) * e * (int)k;
    if (mm >= 9999 * 12) return 0;
    y = mm / 12;
    m = mm % 12 + 1;
    if (d > bg_mdays(y, m)) d = bg_mdays(y, m);         /* the 31st: a shorter month's last day */
    return bg_day(y, m, d);
}
static int rec_ok(const struct budget *b, const struct bg_rec *r)
{
    return r->start >= BG_DAY0 && r->start <= BG_DAY1 && (!r->end || (r->end >= BG_DAY0 && r->end <= BG_DAY1)) && amount_ok(r->amt) &&
           bg_acct_ok(b, r->acct) && (!r->cat || bg_cat_ok(b, r->cat)) && (!r->to || (bg_acct_ok(b, r->to) && r->to != r->acct)) &&
           r->unit >= BU_WEEK && r->unit <= BU_YEAR && r->every >= 1 && r->every <= 99;
}
int bg_rec_add(struct budget *b, const struct bg_rec *r, const char *note)
{
    struct bg_rec x = *r;
    if (!rec_ok(b, r)) return -EINVAL;
    x.note = bg_put_note(b, note);
    if (x.to) x.cat = 0;
    if (b->err) return b->err;
    int at = BG_N(b, BO_REC), e = ins(b, BO_REC, at, &x);
    return e ? e : at;
}
int bg_rec_set(struct budget *b, int i, const struct bg_rec *r, const char *note)
{
    struct bg_rec x = *r;
    if (i < 0 || i >= BG_N(b, BO_REC)) return -ENOENT;
    if (!rec_ok(b, r)) return -EINVAL;
    x.note = bg_put_note(b, note);
    if (x.to) x.cat = 0;
    if (b->err) return b->err;
    set(b, BO_REC, i, &x);
    return i;
}
int bg_rec_del(struct budget *b, int i)
{
    if (i < 0 || i >= BG_N(b, BO_REC)) return -ENOENT;
    del(b, BO_REC, i);
    return 0;
}
int bg_due(struct budget *b, int today)
{
    int made = 0;
    for (int i = 0; i < BG_N(b, BO_REC); i++) {
        struct bg_rec r = BG_REC(b)[i];
        int k = 0, d;
        if (!rec_ok(b, &r)) continue;
        for (; k < BG_DUE && (d = bg_occ(&r, r.n)) && d <= today && (!r.end || d <= r.end); k++) {
            struct bg_txn t = { d, r.amt, r.note, r.cat, r.acct, r.to, BT_AUTO };
            if (txn_put(b, &t) < 0) return made;
            r.n++;
            made++;
        }
        if (k) set(b, BO_REC, i, &r);
    }
    return made;
}

/* ================================================================ rules */
int bg_rule_for(const struct budget *b, const char *note)
{
    const struct bg_rule *r = BG_RULE(b);
    int best = 0, len = 0;
    for (int i = 0; i < BG_N(b, BO_RULE); i++) {
        int n = (int)strlen(r[i].text);
        if (n > len && bg_cat_ok(b, r[i].cat) && bg_has(note, r[i].text)) { best = r[i].cat; len = n; }
    }
    return best;
}
static int rule_at(const struct budget *b, const char *text)
{
    for (int i = 0; i < BG_N(b, BO_RULE); i++)
        if (strlen(BG_RULE(b)[i].text) == strlen(text) && same_n(BG_RULE(b)[i].text, text, (int)strlen(text))) return i;
    return -1;
}
int bg_rule_set(struct budget *b, int i, const char *text, int cat)
{
    struct bg_rule r;
    if (i < 0 || i >= BG_N(b, BO_RULE)) return -ENOENT;
    if (!name_ok(r.text, text) || !bg_cat_ok(b, cat)) return -EINVAL;
    int k = rule_at(b, r.text);
    if (k >= 0 && k != i) return -EEXIST;
    r.cat = (u16)cat;
    set(b, BO_RULE, i, &r);
    return i;
}
int bg_rule_add(struct budget *b, const char *text, int cat)
{
    struct bg_rule r;
    if (!name_ok(r.text, text) || !bg_cat_ok(b, cat)) return -EINVAL;
    int i = rule_at(b, r.text);
    r.cat = (u16)cat;
    if (i >= 0) { set(b, BO_RULE, i, &r); return i; }
    i = BG_N(b, BO_RULE);
    int e = ins(b, BO_RULE, i, &r);
    return e ? e : i;
}
int bg_rule_del(struct budget *b, int i)
{
    if (i < 0 || i >= BG_N(b, BO_RULE)) return -ENOENT;
    del(b, BO_RULE, i);
    return 0;
}
/* the note's first two words that say who was paid: not the words every line of a bank begins with, nothing with a
 * digit in it; words beside each other only, so the rule's text is in the note as it stands */
int bg_rule_key(const char *note, char key[BG_NAME])
{
    static const char *const dull[] = { "kortköp", "köp", "kortkop", "kop", "autogiro", "betalning", "swish", "överföring", "overforing", "reservation",
                                        "card", "purchase", "payment", "bg", "pg", "till", "från", "fran", "visa", "mastercard", "via", "to", "from", 0 };
    const char *p = note;
    int n = 0, words = 0;
    key[0] = 0;
    while (*p && words < 2) {
        while (*p == ' ' || *p == '\t') p++;
        const char *w = p;
        int digit = 0, letters = 0;
        for (; *p && *p != ' ' && *p != '\t'; p++) {
            if (*p >= '0' && *p <= '9') digit = 1;
            else if ((u8)*p >= 0x80 || ((*p | 32) >= 'a' && (*p | 32) <= 'z')) letters++;
        }
        int len = (int)(p - w), skip = digit || letters < 2;
        for (int i = 0; !skip && dull[i]; i++) if ((int)strlen(dull[i]) == len && same_n(w, dull[i], len)) skip = 1;
        if (skip) { if (words) break; continue; }
        if (n + len + 2 > BG_NAME) break;
        if (words) key[n++] = ' ';
        for (int i = 0; i < len; ) {    /* in small letters, as the rules' list shows them */
            int st, c = bg_fold((const u8 *)w + i, &st);
            if (st == 2) { key[n++] = (char)(0xC0 | c >> 6); key[n++] = (char)(0x80 | (c & 63)); }
            else key[n++] = (char)c;
            i += st;
        }
        words++;
    }
    key[n] = 0;
    return n >= 3 ? n : (key[0] = 0);
}
int bg_learn(struct budget *b, int i, int cat, char key[BG_NAME])
{
    int more = 0;
    key[0] = 0;
    if (i < 0 || i >= BG_N(b, BO_TXN) || !bg_cat_ok(b, cat)) return 0;
    struct bg_txn t = BG_TXN(b)[i];
    if (!(t.flags & BT_BANK) || t.to || !bg_rule_key(bg_note(b, t.note), key)) return 0;
    if (bg_rule_add(b, key, cat) < 0) { key[0] = 0; return 0; }
    for (int k = 0; k < BG_N(b, BO_TXN); k++) {
        struct bg_txn o = BG_TXN(b)[k];
        if (k == i || o.cat || o.to || !(o.flags & BT_BANK) || bg_rule_for(b, bg_note(b, o.note)) != cat) continue;
        o.cat = (u16)cat;
        set(b, BO_TXN, k, &o);
        more++;
    }
    return more;
}
int bg_apply_rules(struct budget *b)
{
    int n = 0;
    if (!BG_N(b, BO_RULE)) return 0;
    for (int k = 0; k < BG_N(b, BO_TXN); k++) {
        struct bg_txn o = BG_TXN(b)[k];
        int c;
        if (o.cat || o.to || !(c = bg_rule_for(b, bg_note(b, o.note)))) continue;
        o.cat = (u16)c;
        set(b, BO_TXN, k, &o);
        n++;
    }
    return n;
}

void bg_bank_put(struct budget *b, int i, const struct bg_bank *k)      /* i < 0: a new one (the list full: the oldest goes) */
{
    if (i >= 0) { if (BG_BANK(b)[i].acct != k->acct) set(b, BO_BANK, i, k); return; }
    if (BG_N(b, BO_BANK) >= bg_max[BO_BANK]) del(b, BO_BANK, 0);
    ins(b, BO_BANK, BG_N(b, BO_BANK), k);
}

/* ================================================================ savings goals */
static int goal_ok(const struct budget *b, struct bg_goal *g, const struct bg_goal *in)
{
    *g = *in;
    return name_ok(g->name, in->name) && in->want > 0 && amount_ok(in->want) && bg_acct_ok(b, in->acct) && (!in->by || (in->by >= BG_DAY0 && in->by <= BG_DAY1));
}
int bg_goal_add(struct budget *b, const struct bg_goal *in)
{
    struct bg_goal g;
    if (!goal_ok(b, &g, in)) return -EINVAL;
    int i = BG_N(b, BO_GOAL), e = ins(b, BO_GOAL, i, &g);
    return e ? e : i;
}
int bg_goal_set(struct budget *b, int i, const struct bg_goal *in)
{
    struct bg_goal g;
    if (i < 0 || i >= BG_N(b, BO_GOAL)) return -ENOENT;
    if (!goal_ok(b, &g, in)) return -EINVAL;
    set(b, BO_GOAL, i, &g);
    return i;
}
int bg_goal_del(struct budget *b, int i)
{
    if (i < 0 || i >= BG_N(b, BO_GOAL)) return -ENOENT;
    del(b, BO_GOAL, i);
    return 0;
}

/* ================================================================ days */
int bg_mdays(int y, int m)
{
    static const u8 d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && !(y % 4) && (y % 100 || !(y % 400)) ? 29 : d[(m - 1) % 12];
}
int bg_day(int y, int m, int d)         /* days since 1899-12-30 (Sheet's, right from March 1900 on) */
{
    y += (m - 1) / 12;
    m = (m - 1) % 12 + 1;
    if (m <= 2) y--;
    int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468 + 25569;
}
void bg_ymd(int day, int *y, int *m, int *d)
{
    int z = day - 25569 + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365,
        doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yoe + era * 400 + (*m <= 2);
}
int bg_datetext(int day, char o[12])
{
    int y, m, d;
    bg_ymd(day, &y, &m, &d);
    return snprintf(o, 12, "%04d-%02d-%02d", y, m, d);
}
static int ymd_ok(int y, int m, int d, int *day)
{
    if (y < 100) y += 2000;
    if (y < 1901 || y > 9999 || m < 1 || m > 12 || d < 1 || d > bg_mdays(y, m)) return 0;
    *day = bg_day(y, m, d);
    return 1;
}
/* up to three numbers with one kind of sign between them -> how many; len[]: their digits */
int bg_dateparts(const char *s, int n, int v[3], int len[3], char *sep)
{
    int k = 0, i = 0;
    *sep = 0;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\r')) n--;
    while (i < n && s[i] == ' ') i++;
    if (i < n && s[i] == '"' && n > i + 1 && s[n - 1] == '"') i++, n--;
    for (; k < 3; k++) {
        int d = 0, x = 0;
        while (i < n && s[i] >= '0' && s[i] <= '9' && d < 9) { x = x * 10 + s[i++] - '0'; d++; }
        if (!d) return 0;
        v[k] = x;
        len[k] = d;
        if (i == n) return k + 1;
        if (k == 2) {                   /* a time after the day: passed over */
            if (s[i] == ' ' || s[i] == 'T') return 3;
            return 0;
        }
        if ((s[i] != '-' && s[i] != '/' && s[i] != '.') || (*sep && s[i] != *sep)) return 0;
        *sep = s[i++];
    }
    return 0;
}
int bg_filedate(const char *s, int n, int order, int *day)
{
    int v[3], len[3], k;
    char sep;
    if (!(k = bg_dateparts(s, n, v, len, &sep))) return 0;
    if (k == 1 && len[0] == 8) return ymd_ok(v[0] / 10000, v[0] / 100 % 100, v[0] % 100, day);
    if (k != 3) return 0;
    if (len[0] == 4) return ymd_ok(v[0], v[1], v[2], day);
    if (len[0] > 2 || len[1] > 2 || (len[2] != 2 && len[2] != 4)) return 0;
    return order == 0 ? ymd_ok(v[0], v[1], v[2], day) : order == 1 ? ymd_ok(v[2], v[1], v[0], day) : ymd_ok(v[2], v[0], v[1], day);
}
int bg_date(const char *s, int n, int today, int *day)
{
    int v[3], len[3], k, y, m, d;
    char sep;
    bg_ymd(today, &y, &m, &d);
    while (n && *s == ' ') s++, n--;
    while (n && s[n - 1] == ' ') n--;
    if (!n) { *day = today; return 1; }
    if (!(k = bg_dateparts(s, n, v, len, &sep))) return 0;
    if (k == 1) {
        if (len[0] == 8) return ymd_ok(v[0] / 10000, v[0] / 100 % 100, v[0] % 100, day);
        if (len[0] == 6) return ymd_ok(v[0] / 10000, v[0] / 100 % 100, v[0] % 100, day);
        if (len[0] == 4) return ymd_ok(y, v[0] / 100, v[0] % 100, day);
        return len[0] <= 2 && ymd_ok(y, m, v[0], day);
    }
    if (k == 2) return sep == '-' ? ymd_ok(y, v[0], v[1], day) : ymd_ok(y, v[1], v[0], day);        /* 12-24; 24/12, 24.12 */
    if (len[0] == 4 || sep == '-') return len[0] >= 2 && ymd_ok(v[0], v[1], v[2], day);
    return ymd_ok(v[2], v[1], v[0], day);
}

/* ================================================================ amounts */
int bg_amount(const char *s, int n, int decimals, char point, s64 *out, int *sign)
{
    char t[40];
    int k = 0, neg = 0, plus = 0, last = -1, npt = 0, ncm = 0, done = 0;
    for (int i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c == 0xC2 && i + 1 < n && (u8)s[i + 1] == 0xA0) { i++; continue; }         /* a space that does not break */
        if (c == 0xE2 && i + 2 < n && (u8)s[i + 1] == 0x80 && ((u8)s[i + 2] == 0xAF || (u8)s[i + 2] == 0x89 || ((u8)s[i + 2] >= 0x90 && (u8)s[i + 2] <= 0x95))) {
            if ((u8)s[i + 2] >= 0x90 && (u8)s[i + 2] <= 0x95) { if (k) return 0; neg = 1; }     /* a dash for a minus; else a thin space */
            i += 2;
            continue;
        }
        if (c == 0xE2 && i + 2 < n && (u8)s[i + 1] == 0x88 && (u8)s[i + 2] == 0x92) { if (k) return 0; neg = 1; i += 2; continue; }   /* the minus sign */
        if (c == 0xA0 || c == ' ' || c == '\t' || c == '\'' || c == '"' || c == '\r') continue;
        if (c == '-') { if (k) { if (i + 1 == n || s[i + 1] == ' ') { neg = 1; continue; } return 0; } neg = 1; continue; }   /* (100- is a bank's way too) */
        if (c == '+') { if (k) return 0; plus = 1; continue; }
        if (c >= '0' && c <= '9') { if (k >= 38 || done) return 0; t[k++] = (char)c; continue; }
        if (c == '.' || c == ',') {
            if (k >= 38) return 0;
            if (c == '.') npt++; else ncm++;
            last = k;
            t[k++] = (char)c;
            continue;
        }
        /* a currency's name before or after: letters only, and ":-" */
        if (c == ':' && i + 1 < n && s[i + 1] == '-') { i++; continue; }
        if ((c | 32) >= 'a' && (c | 32) <= 'z') { done = k > 0; continue; }
        if (c == 0xC3 && i + 1 < n) { i++; done = k > 0; continue; }     /* (öre) */
        return 0;
    }
    if (!k) return 0;
    /* which sign is the decimal one: the last, unless its kind comes twice, or it alone has three digits after it
     * and is not the document's */
    char dp = 0;
    if (last >= 0) {
        char c = t[last];
        int times = c == '.' ? npt : ncm, after = k - 1 - last;
        if (times == 1 && !(npt && ncm) && after == 3 && c != point && last > 0 && last <= 3) dp = 0;
        else if (times == 1) dp = c;
    }
    unsigned long long v = 0;
    int frac = -1, round = 0, digits = 0;
    for (int i = 0; i < k; i++) {
        char c = t[i];
        if (c == '.' || c == ',') {
            if (c != dp || i != last) { if (frac >= 0) return 0; continue; }    /* between thousands */
            frac = 0;
            continue;
        }
        if (frac >= 0) {
            if (frac == decimals) { if (!round) round = c >= '5' ? 2 : 1; continue; }
            frac++;
        }
        if (++digits > 15) return 0;
        v = v * 10 + (unsigned)(c - '0');
    }
    if (!digits) return 0;
    for (int i = frac < 0 ? 0 : frac; i < decimals; i++) v *= 10;
    if (round == 2) v++;
    if (v >= (unsigned long long)BG_AMAX) return 0;
    *out = neg ? -(s64)v : (s64)v;
    if (sign) *sign = neg ? -1 : plus;
    return 1;
}
int bg_money(s64 a, int decimals, char point, int thousands, char o[40])
{
    char t[24];
    int n = 0, k = 0, neg = a < 0;
    unsigned long long v = neg ? (unsigned long long)-a : (unsigned long long)a;
    unsigned lo;
    /* nine digits at a time: the 68k divides 32 bits itself, 64 by a call */
    do {
        if (v >> 32) { unsigned long long q = v / 1000000000u; lo = (unsigned)(v - q * 1000000000u); v = q; for (int i = 0; i < 9; i++) { t[n++] = (char)('0' + lo % 10); lo /= 10; } }
        else { lo = (unsigned)v; v = 0; do { t[n++] = (char)('0' + lo % 10); lo /= 10; } while (lo); }
    } while (v);
    while (n <= decimals) t[n++] = '0';
    if (neg) o[k++] = '-';
    for (int i = n; i-- > 0; ) {
        o[k++] = t[i];
        if (i == decimals && decimals) o[k++] = point;
        else if (thousands && i > decimals && !((i - decimals) % 3)) o[k++] = ' ';
    }
    o[k] = 0;
    return k;
}

/* ================================================================ the document */
static const struct { const char *name; u8 kind; } usual_cat[] = {
    { "Salary", BC_INCOME }, { "Child allowance", BC_INCOME }, { "Other income", BC_INCOME },
    { "Rent and housing", 0 }, { "Electricity and heating", 0 }, { "Food", 0 }, { "Eating out", 0 }, { "Car and fuel", 0 },
    { "Bus and train", 0 }, { "Phone and internet", 0 }, { "Subscriptions", 0 }, { "Insurance", 0 }, { "Loans and interest", 0 },
    { "Health and pharmacy", 0 }, { "Children", 0 }, { "Clothes", 0 }, { "Home and garden", 0 }, { "Leisure", 0 }, { "Travel", 0 },
    { "Gifts", 0 }, { "Other", 0 } };
struct budget *bg_new(int usual)
{
    static const char *const an[4] = { "Bank account", "Cash", "Savings account", "Card" };
    struct budget *b = calloc(1, sizeof *b);
    struct bg_acct a0;
    struct bg_cat c0;
    if (!b) return 0;
    memset(&a0, 0, sizeof a0);
    memset(&c0, 0, sizeof c0);
    b->decimals = 2;
    b->point = ',';
    strcpy(b->currency, "kr");
    if (!(b->notes = malloc(64))) { free(b); return 0; }
    b->cnotes = 64;
    b->notes[0] = 0;
    b->nnotes = 1;
    if (raw_ins(b, BO_ACCT, 0, &a0) || raw_ins(b, BO_CAT, 0, &c0)) { bg_free(b); return 0; }
    if (usual) {
        for (int i = 0; i < 4; i++) if (bg_acct_add(b, an[i], i, 0) < 0) { bg_free(b); return 0; }
        for (unsigned i = 0; i < sizeof usual_cat / sizeof *usual_cat; i++)
            if (bg_cat_add(b, usual_cat[i].name, usual_cat[i].kind, 0) < 0) { bg_free(b); return 0; }
    }
    b->gen = 1;
    return b;
}
void bg_free(struct budget *b)
{
    if (!b) return;
    for (int i = 0; i < BO_N; i++) free(b->a[i].p);
    free(b->notes);
    free(b->op);
    free(b->blob);
    free(b->step);
    free(b);
}

/* ---- the file: FORM ZBGT (docs/frozen-interfaces.md) ---- */
#define ID_ZBGT IFF_ID('Z', 'B', 'G', 'T')
static void w64(struct iffw *w, s64 v) { iw_32(w, (unsigned)((unsigned long long)v >> 32)); iw_32(w, (unsigned)v); }
static void wstr(struct iffw *w, const char *s) { unsigned n = (unsigned)strlen(s); if (n > 255) n = 255; iw_8(w, n); iw_put(w, s, n); }
int bg_pack(const struct budget *b, u8 **out)
{
    struct iffw w;
    iw_begin(&w, ID_ZBGT);
    iw_chunk(&w, IFF_ID('H', 'E', 'A', 'D'));
    iw_16(&w, 1);
    iw_8(&w, b->decimals);
    iw_8(&w, (u8)b->point);
    wstr(&w, b->currency);
    iw_chunk(&w, IFF_ID('A', 'C', 'C', 'T'));
    for (int i = 1; i < BG_N(b, BO_ACCT); i++) {
        const struct bg_acct *a = &BG_ACCT(b)[i];
        if (!a->used) continue;
        iw_8(&w, (unsigned)i);
        iw_8(&w, a->kind);
        w64(&w, a->open);
        wstr(&w, a->name);
    }
    iw_chunk(&w, IFF_ID('C', 'A', 'T', 'S'));
    for (int i = 1; i < BG_N(b, BO_CAT); i++) {
        const struct bg_cat *c = &BG_CAT(b)[i];
        if (!c->used) continue;
        iw_16(&w, (unsigned)i);
        iw_8(&w, c->kind);
        iw_8(&w, 0);
        w64(&w, c->budget);
        wstr(&w, c->name);
    }
    int any = 0;                        /* ITEM: which category is an item of which, whose items are shown (an older Budget passes over it) */
    for (int i = 1; i < BG_N(b, BO_CAT); i++) {
        const struct bg_cat *c = &BG_CAT(b)[i];
        if (!c->used || (!c->of && !c->open)) continue;
        if (!any++) iw_chunk(&w, IFF_ID('I', 'T', 'E', 'M'));
        iw_16(&w, (unsigned)i);
        iw_16(&w, c->of);
        iw_8(&w, c->open);
        iw_8(&w, 0);
    }
    if (BG_N(b, BO_BUD)) iw_chunk(&w, IFF_ID('B', 'U', 'D', 'G'));
    for (int i = 0; i < BG_N(b, BO_BUD); i++) { const struct bg_bud *u = &BG_BUD(b)[i]; iw_16(&w, u->cat); iw_16(&w, u->ym); w64(&w, u->amt); }
    iw_chunk(&w, IFF_ID('T', 'X', 'N', 'S'));
    for (int i = 0; i < BG_N(b, BO_TXN); i++) {
        const struct bg_txn *t = &BG_TXN(b)[i];
        const char *s = bg_note(b, t->note);
        unsigned n = (unsigned)strlen(s);
        iw_32(&w, (unsigned)t->day);
        w64(&w, t->amt);
        iw_16(&w, t->cat);
        iw_8(&w, t->acct);
        iw_8(&w, t->to);
        iw_8(&w, t->flags & (u8)~BT_TMP);
        iw_8(&w, n);
        iw_put(&w, s, n);
    }
    if (BG_N(b, BO_REC)) iw_chunk(&w, IFF_ID('R', 'E', 'C', 'U'));
    for (int i = 0; i < BG_N(b, BO_REC); i++) {
        const struct bg_rec *r = &BG_REC(b)[i];
        iw_32(&w, (unsigned)r->start);
        iw_32(&w, (unsigned)r->end);
        iw_32(&w, r->n);
        w64(&w, r->amt);
        iw_16(&w, r->cat);
        iw_8(&w, r->acct);
        iw_8(&w, r->to);
        iw_8(&w, r->unit);
        iw_8(&w, r->every);
        wstr(&w, bg_note(b, r->note));
    }
    if (BG_N(b, BO_RULE)) iw_chunk(&w, IFF_ID('R', 'U', 'L', 'E'));
    for (int i = 0; i < BG_N(b, BO_RULE); i++) { iw_16(&w, BG_RULE(b)[i].cat); wstr(&w, BG_RULE(b)[i].text); }
    if (BG_N(b, BO_BANK)) iw_chunk(&w, IFF_ID('B', 'A', 'N', 'K'));
    for (int i = 0; i < BG_N(b, BO_BANK); i++) { iw_32(&w, BG_BANK(b)[i].hash); iw_8(&w, BG_BANK(b)[i].acct); iw_8(&w, 0); }
    if (BG_N(b, BO_GOAL)) iw_chunk(&w, IFF_ID('G', 'O', 'A', 'L'));
    for (int i = 0; i < BG_N(b, BO_GOAL); i++) {
        const struct bg_goal *g = &BG_GOAL(b)[i];
        w64(&w, g->want);
        iw_32(&w, (unsigned)g->by);
        iw_8(&w, g->acct);
        wstr(&w, g->name);
    }
    int n = iw_end(&w);
    if (n >= 0) *out = w.p;
    return n;
}
const char *bg_why;
static s64 r64(struct iffr *r) { unsigned long long h = ir_32(r); return (s64)(h << 32 | ir_32(r)); }
static int rstr(struct iffr *r, char *o, unsigned cap)  /* a text of at most cap - 1 bytes into o -> 1; longer or cut: 0 */
{
    unsigned n = ir_8(r);
    const u8 *p = ir_get(r, n);
    if (!p || n >= cap) return 0;
    for (unsigned i = 0; i < n; i++) o[i] = p[i] < ' ' ? ' ' : (char)p[i];
    o[n] = 0;
    return 1;
}
static int more(const struct iffr *r) { return r->p < r->end && !r->err; }
static int by_day(const void *a, const void *b)
{
    const struct bg_txn *x = a, *y = b;
    return x->day != y->day ? (x->day < y->day ? -1 : 1) : x->note < y->note ? -1 : x->note > y->note;  /* (as they stood: notes go up) */
}
struct budget *bg_unpack(const u8 *p, unsigned n)
{
    struct iffr f, c;
    struct budget *b;
    unsigned id;
    char name[256];
    int head = 0, sorted = 1, last = 0;
    bg_why = "this is not a budget's file";
    if (ir_begin(&f, p, n, ID_ZBGT)) return 0;
    bg_why = "not enough memory";
    if (!(b = bg_new(0))) return 0;
#define BAD(w) do { bg_why = w; goto bad; } while (0)
    while ((id = ir_next(&f, &c))) {
        if (id == IFF_ID('H', 'E', 'A', 'D')) {
            unsigned v = ir_16(&c);
            b->decimals = (u8)ir_8(&c);
            b->point = (char)ir_8(&c);
            if (c.err || !v || b->decimals > 3 || (b->point != '.' && b->point != ',') || !rstr(&c, name, sizeof b->currency)) BAD("the file is damaged (its head)");
            if (v > 1) BAD("the file is from a later Budget");
            strcpy(b->currency, name);
            head = 1;
        } else if (!head) BAD("the file is damaged (no head)");
        else if (id == IFF_ID('A', 'C', 'C', 'T')) {
            while (more(&c)) {
                struct bg_acct a, z;
                int i = (int)ir_8(&c);
                memset(&z, 0, sizeof z);
                a.used = 1;
                a.kind = (u8)ir_8(&c);
                a.open = r64(&c);
                if (!rstr(&c, name, BG_NAME) || c.err || !i || i >= BG_ACCTS || a.kind >= BA_N || !amount_ok(a.open) || !name_ok(a.name, name) ||
                    (i < BG_N(b, BO_ACCT) && BG_ACCT(b)[i].used)) BAD("the file is damaged (an account)");
                while (BG_N(b, BO_ACCT) <= i) if (raw_ins(b, BO_ACCT, BG_N(b, BO_ACCT), &z)) BAD("not enough memory");
                BG_ACCT(b)[i] = a;
            }
        } else if (id == IFF_ID('C', 'A', 'T', 'S')) {
            while (more(&c)) {
                struct bg_cat k, z;
                int i = (int)ir_16(&c);
                memset(&z, 0, sizeof z);
                k.used = 1;
                k.kind = (u8)ir_8(&c);
                k.of = k.open = 0;
                ir_8(&c);
                k.budget = r64(&c);
                if (!rstr(&c, name, BG_NAME) || c.err || !i || i >= BG_CATS || k.kind > BC_INCOME || k.budget < 0 || !amount_ok(k.budget) || !name_ok(k.name, name) ||
                    (i < BG_N(b, BO_CAT) && BG_CAT(b)[i].used)) BAD("the file is damaged (a category)");
                while (BG_N(b, BO_CAT) <= i) if (raw_ins(b, BO_CAT, BG_N(b, BO_CAT), &z)) BAD("not enough memory");
                BG_CAT(b)[i] = k;
            }
        } else if (id == IFF_ID('I', 'T', 'E', 'M')) {
            while (more(&c)) {
                int i = (int)ir_16(&c), of = (int)ir_16(&c), open = (int)ir_8(&c);
                ir_8(&c);
                if (c.err || !bg_cat_ok(b, i) || (of && bg_cat_put(b, i, of) < 0)) BAD("the file is damaged (an item)");
                BG_CAT(b)[i].open = (u8)(open && !BG_CAT(b)[i].of);
            }
        } else if (id == IFF_ID('B', 'U', 'D', 'G')) {
            while (more(&c)) {
                int cat = (int)ir_16(&c), ym = (int)ir_16(&c);
                s64 a = r64(&c);
                if (c.err || bg_bud_set(b, cat, ym, a, 1)) BAD("the file is damaged (a month's budget)");
            }
        } else if (id == IFF_ID('T', 'X', 'N', 'S')) {
            while (more(&c)) {
                struct bg_txn t;
                t.day = (int)ir_32(&c);
                t.amt = r64(&c);
                t.cat = (u16)ir_16(&c);
                t.acct = (u8)ir_8(&c);
                t.to = (u8)ir_8(&c);
                t.flags = (u8)(ir_8(&c) & ~BT_TMP);
                if (!rstr(&c, name, BG_NOTE + 1) || c.err) BAD("the file is damaged (a transaction)");
                if (t.cat && !bg_cat_ok(b, t.cat)) t.cat = 0;
                if (!txn_ok(b, &t)) BAD("the file is damaged (a transaction)");
                if (t.to) t.cat = 0;
                t.note = bg_put_note(b, name);
                if (b->err) BAD("not enough memory");
                if (t.day < last) sorted = 0;
                last = t.day;
                int e = raw_ins(b, BO_TXN, BG_N(b, BO_TXN), &t);
                if (e) BAD(e == -ENOSPC ? "the file has more than a million transactions" : "not enough memory");
            }
        } else if (id == IFF_ID('R', 'E', 'C', 'U')) {
            while (more(&c)) {
                struct bg_rec r;
                r.start = (int)ir_32(&c);
                r.end = (int)ir_32(&c);
                r.n = ir_32(&c);
                r.amt = r64(&c);
                r.cat = (u16)ir_16(&c);
                r.acct = (u8)ir_8(&c);
                r.to = (u8)ir_8(&c);
                r.unit = (u8)ir_8(&c);
                r.every = (u8)ir_8(&c);
                if (!rstr(&c, name, BG_NOTE + 1) || c.err) BAD("the file is damaged (a recurring item)");
                if (r.cat && !bg_cat_ok(b, r.cat)) r.cat = 0;
                if (r.n > 100000 || bg_rec_add(b, &r, name) < 0) BAD("the file is damaged (a recurring item)");
            }
        } else if (id == IFF_ID('R', 'U', 'L', 'E')) {
            while (more(&c)) {
                int cat = (int)ir_16(&c);
                if (!rstr(&c, name, BG_NAME) || c.err) BAD("the file is damaged (a rule)");
                if (bg_cat_ok(b, cat) && bg_rule_add(b, name, cat) == -ENOMEM) BAD("not enough memory");
            }
        } else if (id == IFF_ID('B', 'A', 'N', 'K')) {
            while (more(&c)) {
                struct bg_bank k = { ir_32(&c), (u8)ir_8(&c) };
                ir_8(&c);
                if (c.err) BAD("the file is damaged (a bank)");
                if (bg_acct_ok(b, k.acct) && BG_N(b, BO_BANK) < bg_max[BO_BANK] && raw_ins(b, BO_BANK, BG_N(b, BO_BANK), &k)) BAD("not enough memory");
            }
        } else if (id == IFF_ID('G', 'O', 'A', 'L')) {
            while (more(&c)) {
                struct bg_goal g;
                g.want = r64(&c);
                g.by = (int)ir_32(&c);
                g.acct = (u8)ir_8(&c);
                if (!rstr(&c, g.name, BG_NAME) || c.err) BAD("the file is damaged (a goal)");
                int e = bg_goal_add(b, &g);
                if (e == -ENOMEM) BAD("not enough memory");
                if (e < 0 && e != -ENOSPC) BAD("the file is damaged (a goal)");
            }
        }
        if (c.err) BAD("the file is damaged (cut short)");
    }
    if (f.err) BAD("the file is cut short");
    if (!head) BAD("the file is damaged (no head)");
    if (!sorted) qsort(b->a[BO_TXN].p, (size_t)BG_N(b, BO_TXN), sizeof(struct bg_txn), by_day);
    b->gen++;
    b->err = 0;
    return b;
bad:
    bg_free(b);
    return 0;
}
