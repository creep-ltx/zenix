/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's document: the text store and undo (wdoc.h; DESIGN D127, docs/d127-office.md 20.1). */
#include "wdoc.h"

/* ================================================================ UTF-8 */
unsigned wd_utf8(const char *s, int n, int *len)
{
    const u8 *p = (const u8 *)s;
    unsigned c = p[0];
    int k = c < 0x80 ? 1 : c < 0xC2 ? 0 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF5 ? 4 : 0;
    if (!k || k > n) { *len = 1; return 0xFFFD; }
    if (k == 1) { *len = 1; return c; }
    c &= 0xFFu >> (k + 1);
    for (int i = 1; i < k; i++) {
        if ((p[i] & 0xC0) != 0x80) { *len = 1; return 0xFFFD; }
        c = c << 6 | (p[i] & 0x3F);
    }
    *len = k;
    return c;
}
int wd_put8(char *o, unsigned c)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F)); return 3; }
    o[0] = (char)(0xF0 | (c >> 18 & 7)); o[1] = (char)(0x80 | (c >> 12 & 0x3F)); o[2] = (char)(0x80 | (c >> 6 & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}
unsigned wd_lower(unsigned c)
{
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F)) return c | 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c + (c & 1);
    return c;
}

/* ================================================================ paragraphs */
/* a paragraph whose lines could not be made (no memory) shows as this one empty line: every paragraph that is laid
 * out has a line, whatever happens */
const struct wline wd_noline = { 0, 0, 0, 200, 240, 0, 1, 0 };
void wd_lines_free(struct wpara *p)
{
    if (p->ln != &wd_noline) free((void *)p->ln);
    p->ln = 0;
    p->nl = 0;
}
static void pfree(struct wpara *p)
{
    if (!p) return;
    wd_lines_free(p);
    free(p->t); free(p->r); free(p);
}
static struct wpara *pnew(int cap, int rcap)
{
    struct wpara *p = calloc(1, sizeof *p);
    if (!p) return 0;
    cap = cap < 8 ? 8 : cap;
    rcap = rcap < 2 ? 2 : rcap;
    p->t = malloc((unsigned)cap);
    p->r = malloc((unsigned)rcap * sizeof *p->r);
    if (!p->t || !p->r) { pfree(p); return 0; }
    p->cap = (u16)cap;
    p->rcap = (u16)rcap;
    p->nr = 1;
    p->r[0].at = 0;
    p->r[0].cs = 0;
    return p;
}
static int proom(struct wpara *p, int n, int nr)       /* room for n bytes and nr runs in all */
{
    if (n > p->cap) {
        int c = n + (n >> 2) + 16;
        if (c > 65535) c = 65535;
        char *t = realloc(p->t, (unsigned)c);
        if (!t) return -ENOMEM;
        p->t = t;
        p->cap = (u16)c;
    }
    if (nr > p->rcap) {
        int c = nr + 4;
        struct wrun *r = realloc(p->r, (unsigned)c * sizeof *r);
        if (!r) return -ENOMEM;
        p->r = r;
        p->rcap = (u16)c;
    }
    return 0;
}
int wd_run(const struct wpara *p, int o)
{
    int lo = 0, hi = p->nr - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) >> 1;
        if (p->r[m].at <= o) lo = m; else hi = m - 1;
    }
    return lo;
}
/* runs put in order: none empty, no two alike beside each other */
static void pnorm(struct wpara *p)
{
    int k = 0;
    for (int i = 0; i < p->nr; i++) {
        int end = i + 1 < p->nr ? p->r[i + 1].at : p->n;
        if (p->r[i].at >= end && !(i == p->nr - 1 && k == 0)) continue;     /* (empty; an empty paragraph keeps its last) */
        if (k && p->r[k - 1].cs == p->r[i].cs) continue;
        p->r[k] = p->r[i];
        k++;
    }
    p->nr = (u16)k;
    p->r[0].at = 0;
}
static void pdirty(struct wpara *p)
{
    wd_lines_free(p);
    p->spell = 0;
}
/* bytes o0..o1 taken out (room is never needed) */
static void pcut(struct wpara *p, int o0, int o1)
{
    if (o1 <= o0) return;
    int cs0 = p->r[wd_run(p, o0)].cs, k = 0, d = o1 - o0;
    for (int i = 0; i < p->nr; i++) {
        int at = p->r[i].at;
        if (at > o0 && at < o1) at = o1;        /* (begins inside: what is left of it begins at the cut) */
        if (at >= o1) at -= d;
        if (k && p->r[k - 1].at == at) k--;     /* (the one before is empty now) */
        p->r[k].at = (u16)at;
        p->r[k].cs = p->r[i].cs;
        k++;
    }
    p->nr = (u16)k;
    memmove(p->t + o0, p->t + o1, (unsigned)(p->n - o1));
    p->n = (u16)(p->n - d);
    if (!p->n) { p->nr = 1; p->r[0].cs = (u16)cs0; }
    pnorm(p);
}
/* text with its runs put in at o (room is there: proom(p->n + n, p->nr + nr + 1)) */
static void pins(struct wpara *p, int o, const char *t, int n, const struct wrun *r, int nr)
{
    if (!n) {
        if (!p->n && nr) p->r[0].cs = r[0].cs;  /* (an empty piece into an empty paragraph: its style) */
        return;
    }
    if (!p->n) {
        memcpy(p->t, t, (unsigned)n);
        memcpy(p->r, r, (unsigned)nr * sizeof *r);
        p->n = (u16)n;
        p->nr = (u16)nr;
        pnorm(p);
        return;
    }
    int k = wd_run(p, o), cs = p->r[k].cs, h = o > p->r[k].at ? k + 1 : k, tail = p->nr - (k + 1);
    /* the runs before o, the new ones, the rest of the run o is in, the runs after it */
    memmove(p->r + h + nr + 1, p->r + k + 1, (unsigned)tail * sizeof *r);
    for (int i = 0; i < tail; i++) p->r[h + nr + 1 + i].at = (u16)(p->r[h + nr + 1 + i].at + n);
    for (int i = 0; i < nr; i++) { p->r[h + i].at = (u16)(o + r[i].at); p->r[h + i].cs = r[i].cs; }
    p->r[h + nr].at = (u16)(o + n);
    p->r[h + nr].cs = (u16)cs;
    p->nr = (u16)(h + nr + 1 + tail);
    memmove(p->t + o + n, p->t + o, (unsigned)(p->n - o));
    memcpy(p->t + o, t, (unsigned)n);
    p->n = (u16)(p->n + n);
    pnorm(p);
}
/* p's bytes o0..o1 as a piece's paragraph (malloc's) -> 0, -ENOMEM */
static int psub(const struct wpara *p, int o0, int o1, struct wfpara *f)
{
    int k0 = wd_run(p, o0), k1 = o1 > o0 ? wd_run(p, o1 - 1) : k0, nr = k1 - k0 + 1;
    memset(f, 0, sizeof *f);
    f->t = malloc((unsigned)(o1 - o0) + 1);
    f->r = malloc((unsigned)nr * sizeof *f->r);
    if (!f->t || !f->r) { free(f->t); free(f->r); f->t = 0; f->r = 0; return -ENOMEM; }
    memcpy(f->t, p->t + o0, (unsigned)(o1 - o0));
    f->n = (u16)(o1 - o0);
    for (int i = 0; i < nr; i++) {
        int at = p->r[k0 + i].at - o0;
        f->r[i].at = (u16)(at < 0 ? 0 : at);
        f->r[i].cs = p->r[k0 + i].cs;
    }
    f->nr = (u16)nr;
    f->ps = p->ps; f->pf = p->pf; f->tb = p->tb; f->row = p->row; f->col = p->col;
    return 0;
}
void wd_frag_free(struct wfrag *f)
{
    if (!f) return;
    for (int i = 0; i < f->n; i++) { free(f->p[i].t); free(f->p[i].r); }
    free(f->p);
    f->p = 0;
    f->n = 0;
}

/* ================================================================ the tables */
static int grow(void *pp, int n, int *cap, unsigned sz)
{
    if (n < *cap) return 0;
    int c = *cap ? *cap * 2 : 8;
    void *q = realloc(*(void **)pp, (unsigned)c * sz);
    if (!q) return -ENOMEM;
    *(void **)pp = q;
    *cap = c;
    return 0;
}
int wd_cs(struct wdoc *d, const struct wcs *c)
{
    for (int i = d->ncs - 1; i >= 0; i--)
        if (d->cs[i].font == c->font && d->cs[i].flags == c->flags && d->cs[i].size == c->size && d->cs[i].col == c->col && d->cs[i].hi == c->hi) return i;
    if (d->ncs >= 65000 || grow(&d->cs, d->ncs, &d->ccap, sizeof *c)) { d->nomem = 1; return -ENOMEM; }
    d->cs[d->ncs] = *c;
    return d->ncs++;
}
int wd_pf(struct wdoc *d, const struct wpf *f)
{
    struct wpf g = *f;
    g.pad = 0;
    if (g.ntab > WD_TABS) g.ntab = WD_TABS;
    for (int i = g.ntab; i < WD_TABS; i++) g.tab[i] = 0;
    for (int i = d->npf - 1; i >= 0; i--)
        if (!memcmp(&d->pf[i], &g, sizeof g)) return i;
    if (d->npf >= 65000 || grow(&d->pf, d->npf, &d->pcap, sizeof g)) { d->nomem = 1; return -ENOMEM; }
    d->pf[d->npf] = g;
    return d->npf++;
}
int wd_font(struct wdoc *d, const char *name)
{
    for (int i = 0; i < d->nfont; i++)
        if (!strcmp(d->font[i], name)) return i;
    if (d->nfont >= WD_FONTS || !name[0]) return 0;
    snprintf(d->font[d->nfont], sizeof d->font[0], "%s", name);
    return d->nfont++;
}
int wd_style(struct wdoc *d, const char *name)
{
    for (int i = 0; i < d->nst; i++)
        if (!strcmp(d->st[i].name, name)) return i;
    return -1;
}
int wd_obj(struct wdoc *d, int kind, int w, int h, const u8 *data, unsigned len)
{
    if (d->nobj >= 4000) return -ENOMEM;
    struct wobj *o = realloc(d->obj, (unsigned)(d->nobj + 1) * sizeof *o);
    if (!o) return -ENOMEM;
    d->obj = o;
    o += d->nobj;
    memset(o, 0, sizeof *o);
    if (!(o->data = malloc(len ? len : 1))) return -ENOMEM;
    memcpy(o->data, data, len);
    o->kind = (u8)kind; o->w = (u16)w; o->h = (u16)h; o->len = len;
    return ++d->nobj;
}
struct wtable *wd_table(struct wdoc *d, int id)
{
    for (int i = 0; i < d->ntab; i++)
        if (d->tab[i].id == id) return &d->tab[i];
    return 0;
}
int wd_table_new(struct wdoc *d, int ncol, const u16 *colw)
{
    if (ncol < 1 || ncol > 63 || d->ntab >= 60000) return -EINVAL;
    struct wtable *t = realloc(d->tab, (unsigned)(d->ntab + 1) * sizeof *t);
    if (!t) return -ENOMEM;
    d->tab = t;
    t += d->ntab;
    if (!(t->colw = malloc((unsigned)ncol * sizeof *t->colw))) return -ENOMEM;
    memcpy(t->colw, colw, (unsigned)ncol * sizeof *t->colw);
    t->ncol = (u16)ncol;
    int id = 1;
    for (int i = 0; i < d->ntab; i++) if (d->tab[i].id >= id) id = d->tab[i].id + 1;
    t->id = (u16)id;
    d->ntab++;
    return id;
}

static void styles_default(struct wdoc *d)
{
    static const struct { const char *n; u8 kind, size, bold, before, after, next, keep; } S[] = {
        { "Body", WSK_BODY, 22, 0, 0, 6, 0, 0 }, { "Title", WSK_TITLE, 52, 1, 0, 12, 0, 1 }, { "Heading 1", WSK_H1, 36, 1, 16, 6, 0, 1 },
        { "Heading 2", WSK_H2, 28, 1, 12, 4, 0, 1 }, { "Heading 3", WSK_H3, 24, 1, 10, 4, 0, 1 }, { "List", WSK_LIST, 22, 0, 0, 3, 5, 0 } };
    d->nst = 0;
    for (unsigned i = 0; i < sizeof S / sizeof *S; i++) {
        struct wcs c = { 0, (u8)(S[i].bold ? WC_BOLD : 0), S[i].size, 0, 0 };
        struct wpf f;
        memset(&f, 0, sizeof f);
        f.before = (u16)(S[i].before * 20);
        f.after = (u16)(S[i].after * 20);
        f.line = 115;
        f.flags = (u8)(S[i].keep ? WP_KEEP : 0);
        if (S[i].kind == WSK_TITLE) f.align = WA_CENTRE;
        if (S[i].kind == WSK_LIST) { f.list = WL_BULLET; f.left = 360; f.first = -360; }
        struct wstyle *s = &d->st[d->nst++];
        memset(s, 0, sizeof *s);
        strcpy(s->name, S[i].n);
        s->cs = (u16)wd_cs(d, &c);
        s->pf = (u16)wd_pf(d, &f);
        s->next = S[i].next;
        s->kind = S[i].kind;
    }
}
struct wdoc *wd_new(void)
{
    struct wdoc *d = calloc(1, sizeof *d);
    if (!d) return 0;
    strcpy(d->font[0], "Go");
    d->nfont = 1;
    styles_default(d);
    d->su.pw = 11906; d->su.ph = 16838;         /* A4 */
    d->su.ml = d->su.mr = d->su.mt = d->su.mb = 1417;   /* 2.5 cm */
    d->su.hd = d->su.fd = 709;
    d->su.first = 1;
    strcpy(d->su.lang, "en");
    d->p = malloc(16 * sizeof *d->p);
    d->pg = calloc(16, sizeof *d->pg);      /* (a first page there always is) */
    struct wpara *p = pnew(0, 0);
    if (!d->p || !d->pg || !p || d->nomem) { pfree(p); wd_free(d); return 0; }
    d->pgcap = 16;
    d->npg = 1;
    d->cap = 16;
    d->p[0] = p;
    d->np = 1;
    p->ps = 0;
    p->pf = d->st[0].pf;
    p->r[0].cs = d->st[0].cs;
    return d;
}
static void undo_free(struct wundo *u);
void wd_free(struct wdoc *d)
{
    if (!d) return;
    wd_forget(d);
    for (int i = 0; i < d->np; i++) pfree(d->p[i]);
    for (int i = 0; i < d->nobj; i++) free(d->obj[i].data);
    for (int i = 0; i < d->ntab; i++) free(d->tab[i].colw);
    free(d->p); free(d->cs); free(d->pf); free(d->obj); free(d->tab); free(d->pg);
    free(d);
}

/* ================================================================ places */
struct wpos wd_end(const struct wdoc *d) { struct wpos e = { d->np - 1, d->p[d->np - 1]->n }; return e; }
int wd_cmp(struct wpos a, struct wpos b) { return a.p != b.p ? (a.p < b.p ? -1 : 1) : a.o < b.o ? -1 : a.o > b.o; }
static struct wpos clamp(const struct wdoc *d, struct wpos a)
{
    if (a.p < 0) { a.p = 0; a.o = 0; }
    if (a.p >= d->np) return wd_end(d);
    if (a.o < 0) a.o = 0;
    if (a.o > d->p[a.p]->n) a.o = d->p[a.p]->n;
    return a;
}
struct wpos wd_next(const struct wdoc *d, struct wpos a)
{
    const struct wpara *p = d->p[a.p];
    if (a.o >= p->n) { if (a.p + 1 < d->np) { a.p++; a.o = 0; } return a; }
    a.o++;
    while (a.o < p->n && ((u8)p->t[a.o] & 0xC0) == 0x80) a.o++;
    return a;
}
struct wpos wd_prev(const struct wdoc *d, struct wpos a)
{
    const struct wpara *p = d->p[a.p];
    if (a.o <= 0) { if (a.p > 0) { a.p--; a.o = d->p[a.p]->n; } return a; }
    a.o--;
    while (a.o > 0 && ((u8)p->t[a.o] & 0xC0) == 0x80) a.o--;
    return a;
}
int wd_cs_at(const struct wdoc *d, struct wpos a)
{
    const struct wpara *p = d->p[a.p];
    int k = wd_run(p, a.o > 0 ? a.o - 1 : 0), cs = p->r[k].cs;
    if (d->cs[cs].flags & WC_OBJ) {     /* (never a picture's: the text's beside it, else the paragraph style's) */
        for (int i = 0; i < p->nr; i++) if (!(d->cs[p->r[i].cs].flags & WC_OBJ)) return p->r[i].cs;
        return d->st[p->ps].cs;
    }
    return cs;
}

/* ================================================================ the one change */
int wd_copy(const struct wdoc *d, struct wpos a, struct wpos b, struct wfrag *out)
{
    a = clamp(d, a); b = clamp(d, b);
    out->n = 0;
    if (!(out->p = calloc((unsigned)(b.p - a.p + 1), sizeof *out->p))) return -ENOMEM;
    for (int i = a.p; i <= b.p; i++) {
        const struct wpara *p = d->p[i];
        if (psub(p, i == a.p ? a.o : 0, i == b.p ? b.o : p->n, &out->p[out->n])) { wd_frag_free(out); return -ENOMEM; }
        out->n++;
    }
    return 0;
}
static void changed(struct wdoc *d, int first)
{
    if (first < d->paged) d->paged = first;
    if (first < d->changed_from) d->changed_from = first;
}
int wd_replace(struct wdoc *d, struct wpos a, struct wpos b, const struct wfrag *in, struct wfrag *out, struct wpos *end)
{
    static const struct wfpara none;
    a = clamp(d, a); b = clamp(d, b);
    if (wd_cmp(a, b) > 0) { struct wpos t = a; a = b; b = t; }
    int n = in && in->n ? in->n : 1;
    const struct wfpara *in0 = in && in->n ? &in->p[0] : &none;
    struct wpara *pa = d->p[a.p], *pb = d->p[b.p];
    int tail = pb->n - b.o, r;
    if (a.o + in0->n + (n == 1 ? tail : 0) > WD_PARA || (n > 1 && in->p[n - 1].n + tail > WD_PARA)) return -E2BIG;
    if (out) { out->p = 0; out->n = 0; if ((r = wd_copy(d, a, b, out)) < 0) return r; }
    if (n == 1 && a.p == b.p) {         /* inside one paragraph: where typing goes */
        if (proom(pa, pa->n + in0->n, pa->nr + in0->nr + 2)) goto nomem;
        pcut(pa, a.o, b.o);
        pins(pa, a.o, in0->t, in0->n, in0->r, in0->nr);
        pdirty(pa);
        changed(d, a.p);
        if (end) { end->p = a.p; end->o = a.o + in0->n; }
        d->edits++;
        return 0;
    }
    /* everything that needs memory first: the tail, the new paragraphs, room in the first and in the list */
    struct wfpara T;
    struct wpara **np = 0;
    if (psub(pb, b.o, pb->n, &T)) goto nomem;
    if (n > 1 && !(np = calloc((unsigned)(n - 1), sizeof *np))) { free(T.t); free(T.r); goto nomem; }
    int ok = !proom(pa, a.o + in0->n + (n == 1 ? T.n : 0), pa->nr + in0->nr + T.nr + 3);
    for (int i = 1; i < n && ok; i++) {
        const struct wfpara *f = &in->p[i];
        int last = i == n - 1;
        struct wpara *q = np[i - 1] = pnew(f->n + (last ? T.n : 0) + 8, f->nr + (last ? T.nr : 0) + 3);
        if (!q) { ok = 0; break; }
        q->ps = (u16)(f->ps < d->nst ? f->ps : 0);
        q->pf = (u16)(f->pf < d->npf ? f->pf : 0);
        q->tb = f->tb; q->row = f->row; q->col = f->col;
        q->r[0].cs = f->nr ? f->r[0].cs : pa->r[0].cs;
        pins(q, 0, f->t, f->n, f->r, f->nr);
        if (last && T.n) pins(q, q->n, T.t, T.n, T.r, T.nr);   /* (an empty rest never gives its style) */
    }
    int gone = b.p - a.p, grow_by = n - 1 - gone;
    if (ok && d->np + grow_by > d->cap) {
        int c = d->np + grow_by + (d->np >> 2) + 16;
        struct wpara **q = realloc(d->p, (unsigned)c * sizeof *q);
        if (q) { d->p = q; d->cap = c; } else ok = 0;
    }
    if (!ok) {
        for (int i = 1; i < n && np; i++) pfree(np[i - 1]);
        free(np); free(T.t); free(T.r);
        goto nomem;
    }
    pcut(pa, a.o, pa->n);
    pins(pa, a.o, in0->t, in0->n, in0->r, in0->nr);
    if (n == 1 && T.n) pins(pa, pa->n, T.t, T.n, T.r, T.nr);
    pdirty(pa);
    for (int i = a.p + 1; i <= b.p; i++) pfree(d->p[i]);
    memmove(d->p + a.p + n, d->p + b.p + 1, (unsigned)(d->np - b.p - 1) * sizeof *d->p);
    for (int i = 1; i < n; i++) d->p[a.p + i] = np[i - 1];
    d->np += grow_by;
    if (end) { end->p = a.p + n - 1; end->o = n == 1 ? a.o + in0->n : in->p[n - 1].n; }
    free(np); free(T.t); free(T.r);
    changed(d, a.p);
    d->edits++;
    return 0;
nomem:
    if (out) wd_frag_free(out);
    d->nomem = 1;
    return -ENOMEM;
}

int wd_frag_text(struct wfrag *f, const char *t, int n, int cs, int ps, int pf)
{
    int lines = 1, k = 0;
    for (int i = 0; i < n; i++) lines += t[i] == '\n';
    f->n = 0;
    if (!(f->p = calloc((unsigned)lines, sizeof *f->p))) return -ENOMEM;
    for (int i = 0; i <= n; i++) {
        if (i < n && t[i] != '\n') continue;
        struct wfpara *q = &f->p[f->n];
        int len = i - k;
        if (len && t[i - 1] == '\r') len--;
        if (len > WD_PARA) len = WD_PARA;
        q->t = malloc((unsigned)len + 1);
        q->r = malloc(sizeof *q->r);
        if (!q->t || !q->r) { free(q->t); free(q->r); wd_frag_free(f); return -ENOMEM; }
        int m = 0;
        for (int j = 0; j < len; j++) {         /* (what a text line has that a paragraph may not: other control characters) */
            u8 c = (u8)t[k + j];
            if (c >= 0x20 || c == '\t') q->t[m++] = (char)c;
        }
        q->n = (u16)m;
        q->nr = 1;
        q->r[0].at = 0;
        q->r[0].cs = (u16)cs;
        q->ps = (u16)ps;
        q->pf = (u16)pf;
        f->n++;
        k = i + 1;
    }
    return 0;
}
char *wd_plain(const struct wfrag *f, int *len)
{
    unsigned n = 1;
    for (int i = 0; i < f->n; i++) n += f->p[i].n + 1u;
    char *t = malloc(n);
    if (!t) return 0;
    n = 0;
    for (int i = 0; i < f->n; i++) {
        if (i) t[n++] = '\n';
        for (int j = 0; j < f->p[i].n; j++) {
            u8 c = (u8)f->p[i].t[j];
            if (c == 0xEF && j + 2 < f->p[i].n && (u8)f->p[i].t[j + 1] == 0xBF && (u8)f->p[i].t[j + 2] == 0xBC) { j += 2; continue; }  /* (a picture: nothing) */
            t[n++] = (char)(c == WD_BREAK ? '\n' : c);
        }
    }
    t[n] = 0;
    *len = (int)n;
    return t;
}

/* ================================================================ undo */
enum { U_REPL, U_PARA, U_DOC };
struct pattr { u16 ps, pf, tb; u8 row, col; };
struct wundo {
    struct wundo *next;
    u8 kind, typing;
    int group;
    struct wpos a, end;
    struct wfrag old;
    int first, n;
    struct pattr *pa;
    struct wsetup *su;
    struct wstyle *st;
    int nst;
};
static void undo_free(struct wundo *u)
{
    while (u) {
        struct wundo *n = u->next;
        wd_frag_free(&u->old);
        free(u->pa); free(u->su); free(u->st);
        free(u);
        u = n;
    }
}
void wd_forget(struct wdoc *d)
{
    undo_free(d->undo); undo_free(d->redo);
    d->undo = d->redo = 0;
}
void wd_begin(struct wdoc *d) { d->group++; }
static struct wundo *step(struct wdoc *d, int kind)
{
    struct wundo *u = calloc(1, sizeof *u);
    if (!u) {                           /* the oldest half of the steps given up for it */
        int n = 0, k = 0;
        for (struct wundo *q = d->undo; q; q = q->next) n++;
        for (struct wundo *q = d->undo; q; q = q->next) if (++k == n / 2 + 1) { undo_free(q->next); q->next = 0; break; }
        if (!(u = calloc(1, sizeof *u))) { d->nomem = 1; return 0; }
    }
    u->kind = (u8)kind;
    u->group = d->group;
    undo_free(d->redo);
    d->redo = 0;
    u->next = d->undo;
    d->undo = u;
    return u;
}
int wd_edit(struct wdoc *d, struct wpos a, struct wpos b, const struct wfrag *in, struct wpos *end)
{
    struct wfrag old;
    struct wpos e;
    a = clamp(d, a); b = clamp(d, b);
    if (wd_cmp(a, b) > 0) { struct wpos t = a; a = b; b = t; }
    int r = wd_replace(d, a, b, in, &old, &e);
    if (r < 0) return r;
    struct wundo *u = step(d, U_REPL);
    if (u) { u->a = a; u->end = e; u->old = old; } else wd_frag_free(&old);
    if (end) *end = e;
    return 0;
}
int wd_type(struct wdoc *d, struct wpos a, const char *t, int n, int cs, struct wpos *end)
{
    struct wundo *u = d->undo;
    struct wrun r = { 0, (u16)cs };
    struct wfpara fp = { (char *)t, &r, (u16)n, 1, 0, 0, 0, 0, 0 };
    struct wfrag f = { 1, &fp };
    a = clamp(d, a);
    if (u && u->kind == U_REPL && u->typing && u->typing < 60 && u->group == d->group && !wd_cmp(u->end, a) && !d->redo && d->p[a.p]->n) {
        struct wpos e;                  /* another letter of the same step */
        int rr = wd_replace(d, a, a, &f, 0, &e);
        if (rr < 0) return rr;
        u->end = e;
        u->typing++;
        if (end) *end = e;
        return 0;
    }
    int rr = wd_edit(d, a, a, &f, end);
    if (!rr && d->undo && d->undo->kind == U_REPL) d->undo->typing = 1;
    return rr;
}
int wd_looks(struct wdoc *d, struct wpos a, struct wpos b, const struct wcs *set0, unsigned mask)
{
    struct wfrag f;
    struct wcs own = *set0, *set = &own;        /* (it may be one of the table's, which moves when it grows) */
    int r = wd_copy(d, a, b, &f);
    if (r < 0) return r;
    for (int i = 0; i < f.n; i++)
        for (int k = 0; k < f.p[i].nr; k++) {
            struct wcs c = d->cs[f.p[i].r[k].cs];
            if (c.flags & WC_OBJ) continue;
            if (mask & WM_FONT) c.font = set->font;
            if (mask & WM_SIZE) c.size = set->size;
            if (mask & WM_COL) c.col = set->col;
            if (mask & WM_HI) c.hi = set->hi;
            static const struct { u16 m; u8 f; } B[] = { { WM_BOLD, WC_BOLD }, { WM_ITALIC, WC_ITALIC }, { WM_UNDER, WC_UNDER }, { WM_STRIKE, WC_STRIKE },
                                                         { WM_SUPER, WC_SUPER }, { WM_SUB, WC_SUB } };
            for (unsigned j = 0; j < sizeof B / sizeof *B; j++)
                if (mask & B[j].m) c.flags = (u8)((c.flags & ~B[j].f) | (set->flags & B[j].f));
            int n = wd_cs(d, &c);
            if (n < 0) { wd_frag_free(&f); return n; }
            f.p[i].r[k].cs = (u16)n;
        }
    r = wd_edit(d, a, b, &f, 0);
    wd_frag_free(&f);
    return r;
}
static void pattr_swap(struct wdoc *d, struct wundo *u)
{
    for (int i = 0; i < u->n && u->first + i < d->np; i++) {
        struct wpara *p = d->p[u->first + i];
        struct pattr o = { p->ps, p->pf, p->tb, p->row, p->col };
        p->ps = u->pa[i].ps; p->pf = u->pa[i].pf; p->tb = u->pa[i].tb; p->row = u->pa[i].row; p->col = u->pa[i].col;
        u->pa[i] = o;
        pdirty(p);
    }
    changed(d, u->first);
    d->edits++;
}
int wd_para_set(struct wdoc *d, int first, int last, int ps, const struct wpf *f0, unsigned mask)
{
    struct wpf own, *f = 0;
    if (f0) { own = *f0; f = &own; }    /* (it may be one of the table's, which moves when it grows) */
    if (first < 0) first = 0;
    if (last >= d->np) last = d->np - 1;
    if (last < first) return 0;
    int n = last - first + 1;
    struct pattr *pa = malloc((unsigned)n * sizeof *pa);
    if (!pa) return -ENOMEM;
    for (int i = 0; i < n; i++) {
        const struct wpara *p = d->p[first + i];
        struct wpf g = d->pf[p->pf];
        if (f) {
            if (mask & WF_ALIGN) g.align = f->align;
            if (mask & WF_LIST) g.list = f->list;
            if (mask & WF_LEVEL) g.level = f->level;
            if (mask & WF_LEFT) g.left = f->left;
            if (mask & WF_RIGHT) g.right = f->right;
            if (mask & WF_FIRST) g.first = f->first;
            if (mask & WF_BEFORE) g.before = f->before;
            if (mask & WF_AFTER) g.after = f->after;
            if (mask & WF_LINE) g.line = f->line;
            if (mask & WF_TABS) { g.ntab = f->ntab; memcpy(g.tab, f->tab, sizeof g.tab); }
            if (mask & WF_KEEP) g.flags = (u8)((g.flags & ~WP_KEEP) | (f->flags & WP_KEEP));
            if (mask & WF_PAGE) g.flags = (u8)((g.flags & ~WP_PAGE) | (f->flags & WP_PAGE));
        }
        int k = wd_pf(d, &g);
        if (k < 0) { free(pa); return k; }
        pa[i].ps = (u16)(ps >= 0 && ps < d->nst ? ps : p->ps);
        pa[i].pf = (u16)k;
        pa[i].tb = p->tb; pa[i].row = p->row; pa[i].col = p->col;
    }
    struct wundo *u = step(d, U_PARA);
    if (!u) { free(pa); return -ENOMEM; }
    u->first = first; u->n = n; u->pa = pa;
    u->a.p = first; u->a.o = 0;
    pattr_swap(d, u);
    return 0;
}
int wd_row_shift(struct wdoc *d, int first, int last, int delta)
{
    if (first < 0) first = 0;
    if (last >= d->np) last = d->np - 1;
    if (last < first) return 0;
    int n = last - first + 1;
    struct pattr *pa = malloc((unsigned)n * sizeof *pa);
    if (!pa) return -ENOMEM;
    for (int i = 0; i < n; i++) {
        const struct wpara *p = d->p[first + i];
        int r = p->row + delta;
        pa[i].ps = p->ps; pa[i].pf = p->pf; pa[i].tb = p->tb; pa[i].col = p->col;
        pa[i].row = (u8)(r < 0 ? 0 : r > 255 ? 255 : r);
    }
    struct wundo *u = step(d, U_PARA);
    if (!u) { free(pa); return -ENOMEM; }
    u->first = first; u->n = n; u->pa = pa;
    u->a.p = first; u->a.o = 0;
    pattr_swap(d, u);
    return 0;
}
static void doc_swap(struct wdoc *d, struct wundo *u)
{
    struct wsetup s = d->su;
    struct wstyle st[WD_STYLES];
    int n = d->nst;
    memcpy(st, d->st, sizeof st);
    d->su = *u->su;
    memcpy(d->st, u->st, sizeof st);
    d->nst = u->nst;
    *u->su = s;
    memcpy(u->st, st, sizeof st);
    u->nst = n;
    changed(d, 0);
    d->changed_from = -1;               /* (everything: the view measures anew) */
    d->edits++;
}
int wd_setup(struct wdoc *d, const struct wsetup *s)
{
    struct wsetup *su = malloc(sizeof *su);
    struct wstyle *st = malloc(sizeof d->st);
    struct wundo *u = su && st ? step(d, U_DOC) : 0;
    if (!u) { free(su); free(st); return -ENOMEM; }
    *su = d->su;
    memcpy(st, d->st, sizeof d->st);
    u->su = su; u->st = st; u->nst = d->nst;
    if (s) d->su = *s;
    changed(d, 0);
    d->changed_from = -1;
    d->edits++;
    return 0;
}
static int back(struct wdoc *d, struct wundo **from, struct wundo **to, struct wpos *at)
{
    struct wundo *u = *from;
    if (!u) return 0;
    int g = u->group;
    while ((u = *from) != 0 && u->group == g) {
        *from = u->next;
        if (u->kind == U_REPL) {
            struct wfrag now;
            struct wpos e;
            if (wd_replace(d, u->a, u->end, &u->old, &now, &e) < 0) { *from = u; return 0; }
            wd_frag_free(&u->old);
            u->old = now;
            u->end = e;
            if (at) *at = e;
        } else if (u->kind == U_PARA) {
            pattr_swap(d, u);
            if (at) { at->p = u->first; at->o = 0; }
        } else
            doc_swap(d, u);
        u->typing = 0;
        u->next = *to;
        *to = u;
    }
    return 1;
}
int wd_undo(struct wdoc *d, struct wpos *at) { int r = back(d, &d->undo, &d->redo, at); if (at) *at = clamp(d, *at); return r; }
int wd_redo(struct wdoc *d, struct wpos *at) { int r = back(d, &d->redo, &d->undo, at); if (at) *at = clamp(d, *at); return r; }

/* ================================================================ counting, finding */
static int is_word(unsigned c) { return c > 0x7F ? c != 0xA0 && c != WD_OBJ && !(c >= 0x2000 && c <= 0x206F) : (c >= '0' && c <= '9') || (c | 32) >= 'a' ? (c | 32) <= 'z' || c == '_' : c == '\''; }
void wd_words(const struct wdoc *d, struct wpos a, struct wpos b, int *words, int *chars)
{
    int w = 0, c = 0;
    a = clamp(d, a); b = clamp(d, b);
    for (int i = a.p; i <= b.p; i++) {
        const struct wpara *p = d->p[i];
        int in = 0, e = i == b.p ? b.o : p->n, k;
        for (int o = i == a.p ? a.o : 0; o < e; o += k) {
            unsigned cp = wd_utf8(p->t + o, e - o, &k);
            int iw = is_word(cp);
            if (iw && !in) w++;
            in = iw;
            c++;
        }
    }
    *words = w;
    *chars = c;
}
static int match(const struct wpara *p, int o, const char *what, int wn, int nocase)
{
    int i = 0, k, m;
    while (i < wn) {
        if (o >= p->n) return 0;
        unsigned a = wd_utf8(p->t + o, p->n - o, &k), b = wd_utf8(what + i, wn - i, &m);
        if (a != b && (!nocase || wd_lower(a) != wd_lower(b))) return 0;
        o += k;
        i += m;
    }
    return o;
}
int wd_find(const struct wdoc *d, const char *what, struct wpos from, int backw, int nocase, struct wpos *at, int *len)
{
    int wn = (int)strlen(what);
    if (!wn) return 0;
    from = clamp(d, from);
    for (int i = from.p; i >= 0 && i < d->np; i += backw ? -1 : 1) {
        const struct wpara *p = d->p[i];
        int o = i == from.p ? from.o : backw ? p->n : 0, e;
        if (backw) o--;
        for (; o >= 0 && o < p->n; o += backw ? -1 : 1) {
            if (((u8)p->t[o] & 0xC0) == 0x80) continue;
            if ((e = match(p, o, what, wn, nocase)) != 0) { at->p = i; at->o = o; *len = e - o; return 1; }
        }
    }
    return 0;
}

int wd_check(const struct wdoc *d)
{
    if (d->np < 1 || d->nst < 1) return __LINE__;
    for (int i = 0; i < d->np; i++) {
        const struct wpara *p = d->p[i];
        if (!p || !p->t || !p->r || p->n > p->cap || p->nr > p->rcap || p->nr < 1 || p->r[0].at) return __LINE__;
        if (p->ps >= d->nst || p->pf >= d->npf || p->n > WD_PARA) return __LINE__;
        for (int k = 0; k < p->nr; k++) {
            if (p->r[k].cs >= d->ncs) return __LINE__;
            if (k && (p->r[k].at <= p->r[k - 1].at || p->r[k].at >= p->n || p->r[k].cs == p->r[k - 1].cs)) return __LINE__;
            if ((d->cs[p->r[k].cs].flags & WC_OBJ) && (d->cs[p->r[k].cs].col < 1 || d->cs[p->r[k].cs].col > (unsigned)d->nobj)) return __LINE__;
        }
    }
    return 0;
}
