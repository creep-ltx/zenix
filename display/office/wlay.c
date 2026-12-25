/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's lines and pages (wdoc.h; DESIGN D127, docs/d127-office.md 20.2-20.3): text measured in the fonts'
 * own numbers (1/1000 point along a line, twips down the page), lines broken first-fit, paragraphs put on pages. The
 * screen, the PDF and the tests all walk the same lines. */
#include "wdoc.h"

#define MP 50                           /* 1/1000 points a twip */
int wl_ext(unsigned cp)
{
    if (cp >= 0x100 && cp < 0x530) return (int)cp - 0x100;
    if (cp >= 0x2000 && cp < 0x2300) return 0x430 + (int)cp - 0x2000;
    return -1;
}
void wl_init(struct wlay *l, struct wdoc *d)
{
    memset(l, 0, sizeof *l);
    l->d = d;
    wl_reset(l);
}
static void metrics_free(struct wlay *l)
{
    for (int i = 0; i < l->nm; i++) free(l->m[i]);
    free(l->m);
    l->m = 0;
    l->nm = 0;
}
void wl_free(struct wlay *l) { metrics_free(l); }
void wl_reset(struct wlay *l)
{
    struct wdoc *d = l->d;
    metrics_free(l);
    for (int i = 0; i < d->np; i++) wd_lines_free(d->p[i]);
    d->paged = 0;
    d->npg = 1;                         /* (wd_new made room for it) */
    d->pg[0].p = 0;
    d->pg[0].line = 0;
    l->textw = d->su.pw - d->su.ml - d->su.mr;
    if (l->textw < 720) l->textw = 720;
}
int wl_bodyh(const struct wlay *l)
{
    int h = l->d->su.ph - l->d->su.mt - l->d->su.mb;
    return h < 720 ? 720 : h;
}
const struct wmetric *wl_metric(struct wlay *l, int cs)
{
    struct wdoc *d = l->d;
    if (cs < 0 || cs >= d->ncs) cs = 0;
    if (cs >= l->nm) {
        int n = d->ncs + 8;
        struct wmetric **m = realloc(l->m, (unsigned)n * sizeof *m);
        if (!m) return 0;
        memset(m + l->nm, 0, (unsigned)(n - l->nm) * sizeof *m);
        l->m = m;
        l->nm = n;
    }
    if (l->m[cs]) return l->m[cs];
    const struct wcs *c = &d->cs[cs];
    struct wmetric *m = malloc(sizeof *m);
    if (!m) return 0;
    int fam = l->family && c->font < d->nfont ? l->family(d->font[c->font]) : 0;
    int fi = (fam == 1 ? WFA_MONO : fam == 2 ? WFA_SERIF : WFA_SANS) + ((c->flags & WC_BOLD) != 0);
    /* the face, read when first wanted; one that is not there: its upright one, else the sans */
#define FACE(i) (l->face[i] ? l->face[i] : l->want ? l->want(l, (i)) : 0)
    const struct wface *f = FACE(fi);
    if (!f && (fi & 1) && fi != WFA_SANS_B) f = FACE(fi & ~1);
    if (!f && (c->flags & WC_BOLD)) f = FACE(WFA_SANS_B);
    if (!f) f = l->face[WFA_SANS];
    int size = (c->size < 2 ? 2 : c->size > 800 ? 800 : c->size) * 500;
    if (c->flags & (WC_SUPER | WC_SUB)) size = size * 3 / 5;
    m->f = f;
    m->size = size;
    int up = f->upem ? f->upem : 1000;
    m->asc = f->asc * (size / MP) / up;
    m->desc = -f->desc * (size / MP) / up;
    m->lineh = (f->asc - f->desc + f->gap) * (size / MP) / up;
    for (int i = 0; i < 224; i++) m->adv[i] = (int)((unsigned)f->lat[i] * (unsigned)size / (unsigned)up);
    l->m[cs] = m;
    return m;
}
int wl_adv(const struct wmetric *m, unsigned cp)
{
    if (cp >= 0x20 && cp < 0x100) return m->adv[cp - 0x20];
    if (cp < 0x20) return 0;
    int e = wl_ext(cp);
    unsigned u = e >= 0 && m->f->ext && m->f->ext[e] ? m->f->ext[e] : m->f->other;
    return (int)(u * (unsigned)m->size / (m->f->upem ? m->f->upem : 1000u));
}
int wl_colw(const struct wlay *l, const struct wpara *p)
{
    if (p->tb) {
        const struct wtable *t = wd_table(l->d, p->tb);
        if (t && p->col < t->ncol) { int w = t->colw[p->col] - 2 * 100; return w < 200 ? 200 : w; }       /* (5 points of room each side) */
    }
    return l->textw;
}
static void indents(const struct wlay *l, const struct wpara *p, int *left, int *first, int *avail)
{
    const struct wpf *f = &l->d->pf[p->pf];
    int le = f->left + (f->list ? f->level * 360 : 0), ri = f->right, fi = f->first, w = wl_colw(l, p);
    if (le < 0) le = 0;
    if (ri < 0) ri = 0;
    if (le + fi < 0) fi = -le;
    if (w - le - ri < 360) { le = 0; ri = 0; fi = 0; }  /* (indents wider than the column: none) */
    if (w - le - ri - fi < 360) fi = 0;
    if (f->list) fi = 0;                /* (a list's first line begins where the others do: its label hangs before it) */
    *left = le * MP;
    *first = fi * MP;
    *avail = (w - le - ri) * MP;
}
static int tab_next(const struct wpf *f, int xa)         /* the stop after xa (1/1000 point from the column's left) */
{
    for (int i = 0; i < f->ntab; i++) {
        int t = (f->tab[i] & 0x3FFF) * MP;
        if (t > xa + 200) return t;
    }
    int t = (xa / (720 * MP) + 1) * (720 * MP);
    return t;
}
/* an object's size on the line: no wider than the line */
static void obj_size(const struct wlay *l, unsigned n, int avail, int *w, int *h)
{
    const struct wdoc *d = l->d;
    int ow = n >= 1 && n <= (unsigned)d->nobj ? d->obj[n - 1].w : 200, oh = n >= 1 && n <= (unsigned)d->nobj ? d->obj[n - 1].h : 200;
    if (ow < 20) ow = 20;
    if (oh < 20) oh = 20;
    if (ow * MP > avail) { oh = (int)((long long)oh * (avail / MP) / ow); ow = avail / MP; if (oh < 20) oh = 20; }
    int most = wl_bodyh(l);
    if (oh > most) { ow = (int)((long long)ow * most / oh); oh = most; }
    *w = ow * MP;
    *h = oh;
}

int wl_break(struct wlay *l, struct wpara *p)
{
    const struct wdoc *d = l->d;
    const struct wpf *pf = &d->pf[p->pf];
    int left, first, avail, cap = 4, nl = 0;
    struct wline *ln = malloc((unsigned)cap * sizeof *ln);
    if (!ln) goto nomem;
    indents(l, p, &left, &first, &avail);
    int o = 0, run = 0, total = 0;
    do {
        int start = o, x = 0, wns = 0, room = avail - (nl ? 0 : first), lead = left + (nl ? 0 : first);
        int asc = 0, desc = 0, lh = 0, sp = 0, spw = 0, tabs = 0, forced = 0;
        int brk = -1, b_w = 0, b_asc = 0, b_desc = 0, b_lh = 0, b_sp = 0;       /* the last place the line may end, and the line up to it */
        int end = -1;
        const struct wmetric *m = 0, *counted = 0;
        int rend = -1, isobj = 0;
        while (o < p->n) {
            if (o >= rend) {            /* another run: its font's numbers */
                while (run + 1 < p->nr && p->r[run + 1].at <= o) run++;
                rend = run + 1 < p->nr ? p->r[run + 1].at : p->n;
                if (!(m = wl_metric(l, p->r[run].cs))) goto nomem;
                isobj = d->cs[p->r[run].cs].flags & WC_OBJ;
            }
            int k = 1, a, ma = m->asc, md = m->desc, mh = m->lineh;
            unsigned cp = (u8)p->t[o];
            if (cp > 0x20 && cp < 0x7F && cp != '-') {         /* a letter of the plain kind: most of them */
                a = m->adv[cp - 0x20];
                if (x + a <= room || o == start) {
                    x += a;
                    o++;
                    wns = x;
                    spw = sp;
                    if (m != counted) { counted = m; if (ma > asc) asc = ma; if (md > desc) desc = md; if (mh > lh) lh = mh; }
                    continue;
                }
            } else if (cp >= 0x80) cp = wd_utf8(p->t + o, p->n - o, &k);
            if (cp == WD_BREAK) { o += k; end = o; forced = 1; if (ma > asc) asc = ma; if (md > desc) desc = md; if (mh > lh) lh = mh; break; }
            if (cp == ' ') {
                x += m->adv[0];
                o += k;
                sp++;
                brk = o; b_w = wns; b_asc = asc > ma ? asc : ma; b_desc = desc > md ? desc : md; b_lh = lh > mh ? lh : mh; b_sp = spw;
                if (ma > asc) asc = ma;
                if (md > desc) desc = md;
                if (mh > lh) lh = mh;
                continue;
            }
            if (cp == '\t') { a = tab_next(pf, lead + x) - (lead + x); tabs = 1; }
            else if (cp == WD_OBJ && isobj) { int oh; obj_size(l, d->cs[p->r[run].cs].col, room, &a, &oh); ma = oh; md = 0; mh = oh + 40; }
            else a = wl_adv(m, cp);
            if (x + a > room && o > start) {    /* it does not fit: the line ends at the last place it may, else here */
                if (brk > start) { end = brk; wns = b_w; asc = b_asc; desc = b_desc; lh = b_lh; spw = b_sp; }
                else end = o;
                o = end;
                run = wd_run(p, o < p->n ? o : p->n ? p->n - 1 : 0);
                break;
            }
            x += a;
            o += k;
            wns = x;
            spw = sp;
            if (ma > asc) asc = ma;
            if (md > desc) desc = md;
            if (mh > lh) lh = mh;
            if (cp == '-' && o < p->n) { brk = o; b_w = wns; b_asc = asc; b_desc = desc; b_lh = lh; b_sp = spw; }
        }
        if (end < 0) end = p->n;
        if (!lh) {                      /* an empty line: the style's that stands there */
            const struct wmetric *m = wl_metric(l, p->r[wd_run(p, start < p->n ? start : p->n ? p->n - 1 : 0)].cs);
            if (!m) goto nomem;
            asc = m->asc; desc = m->desc; lh = m->lineh;
        }
        if (nl >= cap) {
            cap *= 2;
            struct wline *q = cap > 20000 ? 0 : realloc(ln, (unsigned)cap * sizeof *ln);
            if (!q) goto nomem;
            ln = q;
        }
        int h = lh * (pf->line < 50 ? 100 : pf->line > 400 ? 400 : pf->line) / 100;
        if (h < asc + desc) h = asc + desc;
        struct wline *L = &ln[nl++];
        L->start = (u16)start;
        L->end = (u16)end;
        L->w = wns;
        L->h = (u16)(h > 65000 ? 65000 : h);
        L->asc = (u16)(asc + (h - asc - desc) / 2);
        L->nsp = (u16)(tabs ? 0 : spw);
        L->last = (u8)(forced || end >= p->n);
        L->pad = 0;
        total += L->h;
    } while (o < p->n || (p->n && nl && ln[nl - 1].last && ln[nl - 1].end == p->n && (u8)p->t[p->n - 1] == WD_BREAK && ln[nl - 1].start != p->n));
    wd_lines_free(p);
    p->ln = ln;
    p->nl = (u16)nl;
    p->h = pf->before + total + pf->after;
    return 0;
nomem:                                  /* it shows as one empty line until it is laid out again */
    free(ln);
    wd_lines_free(p);
    p->ln = &wd_noline;
    p->nl = 1;
    p->h = pf->before + wd_noline.h + pf->after;
    return -ENOMEM;
}

/* ================================================================ a line walked */
void wl_walk(struct wwalk *w, struct wlay *l, const struct wpara *p, int line)
{
    int left, first, avail;
    const struct wline *ln = &p->ln[line];
    const struct wpf *pf = &l->d->pf[p->pf];
    indents(l, p, &left, &first, &avail);
    if (!line) { left += first; avail -= first; }
    w->l = l; w->p = p; w->ln = ln;
    w->o = ln->start;
    w->extra = 0;
    int spare = avail - ln->w;
    if (spare < 0) spare = 0;
    if (pf->align == WA_CENTRE) left += spare / 2;
    else if (pf->align == WA_RIGHT) left += spare;
    else if (pf->align == WA_BOTH && !ln->last && ln->nsp) w->extra = spare / ln->nsp;
    w->x = left;
    w->first = left;
    w->run = wd_run(p, ln->start < p->n ? ln->start : p->n ? p->n - 1 : 0);
}
int wl_seg(struct wwalk *w, struct wseg *s)
{
    const struct wpara *p = w->p;
    const struct wdoc *d = w->l->d;
    int end = w->ln->end, o = w->o;
    if (o >= end) return 0;
    while (w->run + 1 < p->nr && p->r[w->run + 1].at <= o) w->run++;
    int cs = p->r[w->run].cs, lim = w->run + 1 < p->nr && p->r[w->run + 1].at < end ? p->r[w->run + 1].at : end, k;
    const struct wmetric *m = wl_metric(w->l, cs);
    unsigned cp = wd_utf8(p->t + o, end - o, &k);
    s->o = o; s->cs = cs; s->x = w->x;
    if (!m) return 0;
    if (cp == WD_BREAK) { s->kind = 3; s->n = k; s->w = 0; }
    else if (cp == '\t') { s->kind = 1; s->n = k; s->w = tab_next(&d->pf[p->pf], w->x) - w->x; }
    else if (cp == WD_OBJ && (d->cs[cs].flags & WC_OBJ)) {
        int left, first, avail, oh;
        indents(w->l, p, &left, &first, &avail);
        obj_size(w->l, d->cs[cs].col, avail - (w->ln == p->ln ? first : 0), &s->w, &oh);
        s->kind = 2; s->n = k;
    } else if (cp == ' ') {
        int n = 0, x = 0;
        while (o + n < lim && p->t[o + n] == ' ') { n++; x += m->adv[0] + w->extra; }
        s->kind = 3; s->n = n; s->w = x;
    } else {
        int n = 0, x = 0;
        while (o + n < lim) {
            unsigned c = (u8)p->t[o + n];
            if (c > 0x20 && c < 0x7F) { x += m->adv[c - 0x20]; n++; k = 1; continue; }       /* (the plain letters: most of a text) */
            cp = wd_utf8(p->t + o + n, lim - o - n, &k);
            if (cp == ' ' || cp == '\t' || cp == WD_BREAK || cp == WD_OBJ) break;
            x += wl_adv(m, cp);
            n += k;
        }
        if (!n) { n = k; }              /* (an object's character without its style: a blank) */
        s->kind = 0; s->n = n; s->w = x;
    }
    w->o = o + s->n;
    w->x += s->w;
    return 1;
}
int wl_x(struct wlay *l, const struct wpara *p, int line, int o)
{
    struct wwalk w;
    struct wseg s;
    wl_walk(&w, l, p, line);
    while (wl_seg(&w, &s)) {
        if (o >= s.o + s.n) continue;
        if (o <= s.o) return s.x;
        if (s.kind == 0) {
            const struct wmetric *m = wl_metric(l, s.cs);
            int x = s.x, k;
            for (int i = s.o; i < o && m; i += k) { unsigned c = (u8)p->t[i]; if (c > 0x20 && c < 0x7F) { x += m->adv[c - 0x20]; k = 1; } else x += wl_adv(m, wd_utf8(p->t + i, s.o + s.n - i, &k)); }
            return x;
        }
        return s.x + (s.kind == 3 && s.n ? s.w * (o - s.o) / s.n : 0);
    }
    return w.x;
}
int wl_at(struct wlay *l, const struct wpara *p, int line, int x)
{
    struct wwalk w;
    struct wseg s;
    const struct wline *ln = &p->ln[line];
    int last = ln->start;
    wl_walk(&w, l, p, line);
    while (wl_seg(&w, &s)) {
        if (s.kind == 3 && s.n && (u8)p->t[s.o] == WD_BREAK) return s.o;
        if (x >= s.x + s.w) { last = s.o + s.n; continue; }
        if (x <= s.x) return s.o;
        if (s.kind == 0) {
            const struct wmetric *m = wl_metric(l, s.cs);
            int cx = s.x, k;
            for (int i = s.o; i < s.o + s.n && m; i += k) {
                int a = wl_adv(m, wd_utf8(p->t + i, s.o + s.n - i, &k));
                if (x < cx + a / 2) return i;
                cx += a;
            }
            return s.o + s.n;
        }
        if (s.kind == 3) { int each = s.w / s.n, i = each ? (x - s.x + each / 2) / each : 0; return s.o + (i > s.n ? s.n : i); }
        return x < s.x + s.w / 2 ? s.o : s.o + s.n;
    }
    /* past the end: before the spaces that hang there, when the line goes on in the next */
    if (!ln->last) { while (last > ln->start && p->t[last - 1] == ' ') last--; }
    return last;
}
int wl_line_of(const struct wpara *p, int o, int after)
{
    for (int i = 0; i < p->nl; i++) {
        if (o < p->ln[i].end) return i;
        if (o > p->ln[i].end || i == p->nl - 1) continue;
        if (!p->ln[i].last && !after) return i;         /* (a line ended by a break: the place after it is the next line's) */
    }
    return p->nl ? p->nl - 1 : 0;
}

/* ================================================================ pages */
static int page_add(struct wdoc *d, int page, int para, int line)
{
    if (page >= d->pgcap) {
        int c = d->pgcap ? d->pgcap * 2 : 16;
        while (c <= page) c *= 2;
        struct wpage *q = realloc(d->pg, (unsigned)c * sizeof *q);
        if (!q) return -ENOMEM;
        d->pg = q;
        d->pgcap = c;
    }
    d->pg[page].p = para;
    d->pg[page].line = (u16)line;
    d->npg = page + 1;
    return 0;
}
/* the height of p's lines a..b */
static int lines_h(const struct wpara *p, int a, int b) { int h = 0; for (int i = a; i < b; i++) h += p->ln[i].h; return h; }
/* a table's row: the paragraphs of the cells beside each other. k is one of them -> the row's height (its tallest
 * cell and the room above and below), its paragraphs *s .. *e - 1; every one has its lines */
int wl_row(struct wlay *l, int k, int *s, int *e)
{
    struct wdoc *d = l->d;
    const struct wpara *p = d->p[k];
    int a = k, b = k + 1, colh[64], h = 0;
    while (a > 0 && d->p[a - 1]->tb == p->tb && d->p[a - 1]->row == p->row) a--;
    while (b < d->np && d->p[b]->tb == p->tb && d->p[b]->row == p->row) b++;
    memset(colh, 0, sizeof colh);
    for (int i = a; i < b; i++) {
        struct wpara *q = d->p[i];
        if (!q->nl && wl_break(l, q)) return -ENOMEM;
        colh[q->col & 63] += q->h;
        if (colh[q->col & 63] > h) h = colh[q->col & 63];
    }
    *s = a;
    *e = b;
    return h + 2 * WL_CELLPAD;
}
/* paragraph k put down from *page, *y on (set: its place kept, the pages' list written) -> where it ends; -ENOMEM */
static int place(struct wlay *l, int k, int *page, int *y, int set)
{
    struct wdoc *d = l->d;
    struct wpara *p = d->p[k];
    const struct wpf *f = &d->pf[p->pf];
    int body = wl_bodyh(l), pg = *page, yy = *y;
    if (p->tb) {                        /* a table's row goes down whole, with its first paragraph */
        int s, e, rowh = wl_row(l, k, &s, &e), colh[64];
        if (rowh < 0) return rowh;
        if (k != s || !set) {           /* (placed with the row's first: where the row ends) */
            const struct wpara *q = d->p[s];
            *page = k != s ? q->page : pg;
            *y = (k != s ? q->y : yy) - WL_CELLPAD + rowh;
            return 0;
        }
        if (yy + rowh > body && yy > 0) { pg++; yy = 0; if (page_add(d, pg, k, 0)) return -ENOMEM; }
        memset(colh, 0, sizeof colh);
        for (int i = s; i < e; i++) {
            struct wpara *q = d->p[i];
            q->page = (u16)(pg > 65535 ? 65535 : pg);
            q->y = yy + WL_CELLPAD + colh[q->col & 63];
            colh[q->col & 63] += q->h;
        }
        *page = pg;
        *y = yy + rowh;
        return 0;
    }
    if ((!p->nl || p->ln == &wd_noline) && wl_break(l, p)) return -ENOMEM;       /* (one there was no memory for: tried again) */
    if (set && f->list == WL_NUMBER) {
        int n = 1;
        for (int j = k - 1; j >= 0; j--) {
            const struct wpf *g = &d->pf[d->p[j]->pf];
            if (!g->list || g->level < f->level) break;
            if (g->level == f->level) { if (g->list == WL_NUMBER) n = d->p[j]->num + 1; break; }
        }
        p->num = (u16)n;
    }
    int fresh = yy == 0 && d->pg && pg < d->npg && d->pg[pg].p == k && d->pg[pg].line == 0;        /* (nothing above it on its page) */
    if (yy == 0 && k == 0) fresh = 1;
    if ((f->flags & WP_PAGE) && !fresh && k > 0) { pg++; yy = 0; if (set && page_add(d, pg, k, 0)) return -ENOMEM; fresh = 1; }
    if ((f->flags & WP_KEEP) && k + 1 < d->np && !fresh && !p->tb) {    /* a heading: with the first lines of what follows */
        int need = p->h, j = k + 1;
        for (;; j++) {                  /* (headings in a row stay together too) */
            struct wpara *q = d->p[j];
            if (!q->nl && wl_break(l, q)) return -ENOMEM;
            if (!(d->pf[q->pf].flags & WP_KEEP) || j + 1 >= d->np || j - k >= 3) { need += d->pf[q->pf].before + lines_h(q, 0, q->nl <= 3 ? q->nl : 2); break; }     /* (three lines never part) */
            need += q->h;
        }
        if (yy + need > body && need <= body) { pg++; yy = 0; if (set && page_add(d, pg, k, 0)) return -ENOMEM; fresh = 1; }
    }
    int line = 0, top = f->before;
    if (set) { p->page = (u16)(pg > 65535 ? 65535 : pg); p->y = yy; }
    for (;;) {
        int left = p->nl - line, fit = 0, h = top;
        while (fit < left && yy + h + p->ln[line + fit].h <= body) { h += p->ln[line + fit].h; fit++; }
        if (fit == left) { yy += h + f->after; break; }
        /* not all of it: never one line alone at a page's end or beginning */
        int raw = fit;
        if (left >= 2 && fit == left - 1) fit = left - 2;
        if (line == 0 && fit == 1 && left >= 2) fit = 0;
        if (fit <= 0) {
            if (yy == 0) fit = raw > 1 ? raw : 1;       /* (a page's top: what fits, a line at least) */
            else if (line == 0) {       /* the whole paragraph goes to the next page */
                pg++; yy = 0;
                if (set) { if (page_add(d, pg, k, 0)) return -ENOMEM; p->page = (u16)(pg > 65535 ? 65535 : pg); p->y = 0; }
                continue;
            } else fit = 1;
        }
        line += fit;
        pg++; yy = 0; top = 0;
        if (set && page_add(d, pg, k, line)) return -ENOMEM;
    }
    *page = pg;
    *y = yy;
    return 0;
}
int wl_paginate(struct wlay *l, int until, int budget)
{
    struct wdoc *d = l->d;
    if (d->paged > d->np) d->paged = d->np;
    if (d->paged >= d->np && d->npg) return 1;
    /* begin a paragraph before the first one whose place is not known: a heading's place depends on what follows it */
    int k = d->paged > 0 ? d->paged - 1 : 0, page = 0, y = 0;
    while (k > 0 && d->p[k]->tb && d->p[k - 1]->tb == d->p[k]->tb && d->p[k - 1]->row == d->p[k]->row) k--;      /* (a row from its first paragraph) */
    if (k > 0) {
        page = d->p[k - 1]->page;
        y = d->p[k - 1]->y;
        if (place(l, k - 1, &page, &y, 0)) return -ENOMEM;
    }
    if (!d->npg || k == 0) { if (page_add(d, 0, 0, 0)) return -ENOMEM; }
    /* the pages' list as far as it is still right */
    {
        int keep = k > 0 ? page + 1 : 1;
        if (d->npg > keep) d->npg = keep;
    }
    for (; k < d->np; k++) {
        int had = d->p[k]->nl != 0;
        if (place(l, k, &page, &y, 1)) return -ENOMEM;
        d->paged = k + 1;
        if (!had) budget--;
        if ((until >= 0 && k >= until && budget <= 0) || (until < 0 && budget <= 0)) break;
    }
    return d->paged >= d->np;
}
void wl_where(struct wlay *l, int para, int line, int *page, int *y)
{
    const struct wdoc *d = l->d;
    const struct wpara *p = d->p[para];
    int pg = p->page, base = 0, yy = p->y + d->pf[p->pf].before;
    for (int q = pg + 1; q < d->npg && d->pg[q].p == para && d->pg[q].line <= line; q++) { pg = q; base = d->pg[q].line; yy = 0; }
    if (line > p->nl) line = p->nl;
    *page = pg;
    *y = yy + lines_h(p, base, line);
}
int wl_label(struct wlay *l, const struct wpara *p, char *o)
{
    const struct wpf *f = &l->d->pf[p->pf];
    if (f->list == WL_BULLET) return wd_put8(o, f->level == 0 ? 0x2022 : 0x2013);
    if (f->list != WL_NUMBER) return 0;
    if (f->level == 1) { int n = (p->num - 1) % 26; o[0] = (char)('a' + n); o[1] = '.'; return 2; }
    return snprintf(o, 12, "%d.", p->num);
}
void wl_hf(const struct wdoc *d, int which, int page, int pages, const char *date, char *o, int cap)
{
    const char *s = d->su.hf[which];
    int n = 0;
    for (; *s && n < cap - 12; s++) {
        if (s[0] == '&' && (s[1] == 'P' || s[1] == 'N')) { n += snprintf(o + n, 12, "%d", s[1] == 'P' ? page : pages); s++; }
        else if (s[0] == '&' && s[1] == 'D') { n += snprintf(o + n, (unsigned)(cap - n) > 12 ? 12 : 1, "%.11s", date ? date : ""); s++; }
        else o[n++] = *s;
    }
    o[n] = 0;
}
