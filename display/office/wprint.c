/* SPDX-License-Identifier: GPL-2.0-only */
/* A document of zenith-write on paper (wprint.h): the program's own lines and pages walked once more and given to the
 * PDF writer (pdfw.c), each word where the layout has it. A part of the program (/usr/lib/zenith-office/wpdf). */
#include "wprint.h"
#include "pdfw.h"

#define MP 50
static struct pdfw *P;
static struct { int fd; unsigned n; int err; u8 b[4096]; } *O;
static int flush(void)
{
    for (unsigned k = 0; k < O->n && !O->err; ) {
        int r = sys_write(O->fd, O->b + k, O->n - k);
        if (r <= 0) O->err = r ? r : -ENOSPC;
        else k += (unsigned)r;
    }
    O->n = 0;
    return O->err;
}
static int out(void *ctx, const void *p, unsigned n)
{
    const u8 *q = p;
    (void)ctx;
    while (n) {
        unsigned k = sizeof O->b - O->n;
        if (k > n) k = n;
        memcpy(O->b + O->n, q, k);
        O->n += k;
        q += k;
        n -= k;
        if (O->n == sizeof O->b && flush()) return O->err;
    }
    return 0;
}
static int fnt[WFA_N];                  /* the faces' numbers in the PDF (-1: not asked for yet) */
static char *ttf[WFA_N];
static struct wpdfjob *J;
static int font_of(const struct wmetric *m, int *fake_bold)
{
    struct wlay *l = J->l;
    int face = 0;
    for (int i = 0; i < WFA_N; i++) if (l->face[i] == m->f) { face = i; break; }
    *fake_bold = 0;
    if (fnt[face] < 0) {
        unsigned n;
        /* two faces of one file are one font */
        for (int i = 0; i < WFA_N; i++) if (i != face && fnt[i] >= 0 && J->face[i] && J->face[face] && !strcmp(J->face[i], J->face[face])) return fnt[face] = fnt[i];
        ttf[face] = J->face[face] ? zslurp(J->face[face], 4u << 20, &n) : 0;
        if (ttf[face]) fnt[face] = pw_font(P, (const u8 *)ttf[face], n, face == WFA_MONO ? "GoMono" : face == WFA_SANS_B ? "GoMedium" : face >= WFA_SERIF ? "Serif" : "Go");
        if (fnt[face] < 0) fnt[face] = face ? fnt[WFA_SANS] : -1;
    }
    return fnt[face];
}
static unsigned ink(const struct wcs *c) { return c->col ? c->col & 0xFFFFFF : 0; }
static void line_out(struct wlay *l, const struct wpara *p, int li, int x0, int y)
{
    const struct wdoc *d = l->d;
    const struct wline *ln = &p->ln[li];
    struct wwalk w;
    struct wseg s;
    int base = y + ln->asc * MP, lh = ln->h * MP, fb;
    if (!li) {
        char lab[16];
        int n = wl_label(l, p, lab);
        if (n) {
            const struct wpf *f = &d->pf[p->pf];
            const struct wmetric *m = wl_metric(l, p->r[0].cs);
            int lx = x0 + (f->left + f->level * 360 + (f->first < 0 ? f->first : -360)) * MP, fo = m ? font_of(m, &fb) : -1;
            if (fo >= 0) pw_text(P, fo, m->size, lx < x0 ? x0 : lx, base, 0, lab, n);
        }
    }
    wl_walk(&w, l, p, li);
    while (wl_seg(&w, &s)) {
        const struct wcs *c = &d->cs[s.cs];
        const struct wmetric *m = wl_metric(l, s.cs);
        int x = x0 + s.x;
        if (!m) continue;
        if (c->hi && !(c->flags & WC_OBJ)) pw_fill(P, x, y, s.w, lh, c->hi & 0xFFFFFF);
        if (s.kind == 0) {
            int fo = font_of(m, &fb), yy = base - (c->flags & WC_SUPER ? lh / 4 : 0) + (c->flags & WC_SUB ? lh / 8 : 0);
            if (fo < 0) continue;
            /* each word where the layout has it; inside it the PDF's own advances, which are the font's as the layout's are */
            pw_text(P, fo, c->flags & WC_ITALIC ? -m->size : m->size, x, yy, ink(c), p->t + s.o, s.n);
            if ((c->flags & WC_BOLD) && m->f != l->face[WFA_SANS_B] && m->f != l->face[WFA_SERIF_B])    /* (a face without a bold one: drawn twice) */
                pw_text(P, fo, c->flags & WC_ITALIC ? -m->size : m->size, x + m->size / 30, yy, ink(c), p->t + s.o, s.n);
        } else if (s.kind == 2 && J->picture && c->col >= 1 && c->col <= (unsigned)d->nobj) {
            int pw, ph;
            unsigned *px = J->picture(&d->obj[c->col - 1], &pw, &ph);
            if (px) { pw_image(P, x, base - ln->asc * MP + (lh - ln->h * MP), s.w, (int)((long long)s.w * ph / (pw ? pw : 1)), px, pw, ph); free(px); }
            else pw_fill(P, x, y, s.w, lh - 40 * MP, 0xDDDDDD);
        }
        if ((c->flags & (WC_UNDER | WC_STRIKE)) && s.kind != 2 && !(s.kind == 3 && s.o + s.n >= ln->end)) {
            int t = m->size / 16;
            if (c->flags & WC_UNDER) pw_fill(P, x, base + t * 2, s.w, t, ink(c));
            if (c->flags & WC_STRIKE) pw_fill(P, x, base - m->size / 4, s.w, t, ink(c));
        }
    }
}
static void hf_out(struct wlay *l, int page)
{
    struct wdoc *d = l->d;
    int cs = d->st[0].cs, fb;
    const struct wmetric *m = wl_metric(l, cs);
    if (!m) return;
    for (int i = 0; i < 6; i++) {
        char t[120];
        if (!d->su.hf[i][0] || (page == 0 && !d->su.first)) continue;
        wl_hf(d, i, page + 1, d->npg, J->date, t, sizeof t);
        int n = (int)strlen(t), w = 0, k, colw = (d->su.pw - d->su.ml - d->su.mr) * MP, fo = font_of(m, &fb);
        for (int o = 0; o < n; o += k) w += wl_adv(m, wd_utf8(t + o, n - o, &k));
        int x = d->su.ml * MP + (i % 3 == 0 ? 0 : i % 3 == 1 ? (colw - w) / 2 : colw - w);
        int y = i < 3 ? d->su.hd * MP + m->asc * MP : (d->su.ph - d->su.fd) * MP - m->desc * MP;
        if (fo >= 0) pw_text(P, fo, m->size, x, y, 0, t, n);
    }
}
void wp_cells(struct pdfw *P, struct wlay *l, int para, int top);
static int make(struct wpdfjob *j)
{
    struct wlay *l = j->l;
    struct wdoc *d = l->d;
    J = j;
    for (int i = 0; i < WFA_N; i++) { fnt[i] = -1; ttf[i] = 0; }
    int fb;
    const struct wmetric *m0 = wl_metric(l, d->st[0].cs);
    if (!m0 || font_of(m0, &fb) < 0) { free(ttf[0]); return -ENOENT; }
    for (int pg = 0; pg < d->npg; pg++) {
        pw_page(P, d->su.pw * MP, d->su.ph * MP);
        if (j->page) j->page(pg + 1, d->npg);
        hf_out(l, pg);
        int i = d->pg[pg].p, line = d->pg[pg].line, end_p = pg + 1 < d->npg ? d->pg[pg + 1].p : d->np, end_l = pg + 1 < d->npg ? d->pg[pg + 1].line : 0, yt = 0;
        for (; i < d->np && (i < end_p || (i == end_p && line < end_l)); i++, line = 0) {
            const struct wpara *p = d->p[i];
            if (!line) yt = p->y + d->pf[p->pf].before;
            int last = i == end_p ? end_l : p->nl, x0 = d->su.ml * MP;
            if (p->tb) {
                const struct wtable *t = wd_table(d, p->tb);
                for (int c = 0; t && c < p->col && c < t->ncol; c++) x0 += t->colw[c] * MP;
                x0 += 100 * MP;
                if (!line) wp_cells(P, l, i, d->su.mt);
            }
            for (; line < last; line++) {
                line_out(l, p, line, x0, (d->su.mt + yt) * MP);
                yt += p->ln[line].h;
            }
        }
    }
    j->pages = d->npg;
    int e = pw_end(P);
    for (int i = 0; i < WFA_N; i++) { free(ttf[i]); ttf[i] = 0; }
    return e;
}
/* the thin lines around the cells of the table row that begins at paragraph `para` */
void wp_cells(struct pdfw *pw, struct wlay *l, int para, int mt)
{
    struct wdoc *d = l->d;
    const struct wpara *p = d->p[para];
    const struct wtable *t = wd_table(d, p->tb);
    if (!t || p->col != 0 || (para > 0 && d->p[para - 1]->tb == p->tb && d->p[para - 1]->row == p->row)) return;
    int h = 0, w = 0, x = d->su.ml * MP, y = (mt + p->y) * MP;
    for (int i = para; i < d->np && d->p[i]->tb == p->tb && d->p[i]->row == p->row; i++) if (d->p[i]->num > h) h = d->p[i]->num;       /* (a row's height is kept in its cells) */
    h = p->h;
    for (int c = 0; c < t->ncol; c++) w += t->colw[c];
    pw_fill(pw, x, y, w * MP, 500, 0x404040);
    pw_fill(pw, x, y + h * MP, w * MP + 500, 500, 0x404040);
    for (int c = 0, cx = x; c <= t->ncol; c++) { pw_fill(pw, cx, y, 500, h * MP, 0x404040); if (c < t->ncol) cx += t->colw[c] * MP; }
}
static int pdf(struct wpdfjob *j)
{
    char t[260];
    int r;
    if (!(O = calloc(1, sizeof *O))) return -ENOMEM;
    if (snprintf(t, sizeof t, "%s.new", j->path) >= (int)sizeof t) { free(O); return -ENAMETOOLONG; }
    O->fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
    if (O->fd < 0) { r = O->fd; free(O); return r; }
    P = pw_new(out, 0, j->title);
    r = P ? make(j) : -ENOMEM;
    if (!r) r = flush();
    int c = sys_close(O->fd);
    if (!r && c < 0) r = c;
    if (!r) r = sys_rename(t, j->path);
    if (r < 0) sys_unlink(t);
    free(O);
    return r < 0 ? r : 0;
}
wpdf_fn office_wpdf_start(void);
wpdf_fn office_wpdf_start(void) { return pdf; }
