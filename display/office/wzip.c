/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's part for other programs' documents (wfile.h, wfint.h): what docx.c and odt.c share, on zdoc.c's zip
 * and XML code; the part's entry. */
#include "wfint.h"
#include "zip.h"

static const char *const words[WL_N] = { "footnotes", "comments", "tracked changes (the text as it would be when accepted is kept)", "text boxes and drawings", "columns",
    "sections with another paper", "fields (their last text is kept)", "pictures beside text (put in the line)", "merged cells", "links' targets", "a table of contents' links",
    "tables inside tables", "pictures of other kinds", "the ends of very long paragraphs (cut in two)", "capitals made by a style", "cells' own borders and colours",
    "lists' own numbering styles", "more than a line in a header or footer", "tab stops of other kinds", "formulas and objects", "styles beyond the 64 a document has" };
void wb_left(struct wbuild *b, int what) { b->j->left |= 1u << what; }
void wf_words(struct wfilejob *j)
{
    int n = 0;
    j->words[0] = 0;
    for (int i = 0; i < WL_N; i++)
        if (j->left >> i & 1) {
            int k = snprintf(j->words + n, sizeof j->words - (size_t)n, "%s%s", n ? ", " : "", words[i]);
            if (k >= (int)sizeof j->words - n) { strcpy(j->words + sizeof j->words - 6, " ..."); break; }
            n += k;
        }
}
void rp_over(struct rp *to, const struct rp *f)
{
    if (f->mask & WM_FONT) memcpy(to->font, f->font, sizeof to->font);
    if (f->mask & WM_SIZE) to->c.size = f->c.size;
    if (f->mask & WM_COL) to->c.col = f->c.col;
    if (f->mask & WM_HI) to->c.hi = f->c.hi;
    static const u16 bm[6][2] = { { WM_BOLD, WC_BOLD }, { WM_ITALIC, WC_ITALIC }, { WM_UNDER, WC_UNDER }, { WM_STRIKE, WC_STRIKE }, { WM_SUPER, WC_SUPER }, { WM_SUB, WC_SUB } };
    for (int i = 0; i < 6; i++) if (f->mask & bm[i][0]) to->c.flags = (u8)((to->c.flags & ~bm[i][1]) | (f->c.flags & bm[i][1]));
    to->mask |= f->mask;
}
void pp_over(struct pp *to, const struct pp *f)
{
    unsigned m = f->mask;
    if (m & WF_ALIGN) to->f.align = f->f.align;
    if (m & WF_LIST) to->f.list = f->f.list;
    if (m & WF_LEVEL) to->f.level = f->f.level;
    if (m & WF_LEFT) to->f.left = f->f.left;
    if (m & WF_RIGHT) to->f.right = f->f.right;
    if (m & WF_FIRST) to->f.first = f->f.first;
    if (m & WF_BEFORE) to->f.before = f->f.before;
    if (m & WF_AFTER) to->f.after = f->f.after;
    if (m & WF_LINE) to->f.line = f->f.line;
    if (m & WF_TABS) { to->f.ntab = f->f.ntab; memcpy(to->f.tab, f->f.tab, sizeof to->f.tab); }
    if (m & WF_KEEP) to->f.flags = (u8)((to->f.flags & ~WP_KEEP) | (f->f.flags & WP_KEEP));
    if (m & WF_PAGE) to->f.flags = (u8)((to->f.flags & ~WP_PAGE) | (f->f.flags & WP_PAGE));
    to->mask |= m;
}
unsigned wb_colour(const char *s)
{
    unsigned v = 0;
    int n = 0;
    if (!s) return 0;
    if (*s == '#') s++;
    for (; n < 6; n++) {
        int c = s[n], d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (d < 0) return 0;
        v = v << 4 | (unsigned)d;
    }
    return s[6] ? 0 : 0x01000000u | v;
}
static void step(int pct) { (void)pct; }
int wb_open(struct wbuild *b, struct wfilejob *j)
{
    memset(b, 0, sizeof *b);
    b->j = j;
    b->fj.path = j->path;
    b->fj.step = j->step ? j->step : step;
    int r = zi_open(&b->z, &b->fj);
    if (r) { snprintf(j->why, sizeof j->why, "%s", b->fj.why); return r; }
    if (!(b->d = wd_new())) { zi_close(&b->z); snprintf(j->why, sizeof j->why, "not enough memory"); return -ENOMEM; }
    wd_clear(b->d);
    return 0;
}
void wb_close(struct wbuild *b, int keep)
{
    zi_close(&b->z);
    sb_free(&b->t);
    free(b->r);
    if (!keep) { wd_free(b->d); b->d = 0; }
    if (!b->j->why[0] && b->fj.why[0]) snprintf(b->j->why, sizeof b->j->why, "%s", b->fj.why);
}
int wb_cs(struct wbuild *b, const struct rp *r)
{
    struct wcs c = r->c;
    c.font = (u8)wd_font(b->d, r->font[0] ? r->font : "Go");
    c.flags &= (u8)~WC_OBJ;
    if (c.size < 2) c.size = 2;
    if (c.size > 800) c.size = 800;
    int k = wd_cs(b->d, &c);
    return k < 0 ? 0 : k;
}
void wb_text(struct wbuild *b, const char *s, int n, int cs)
{
    if (n <= 0) return;
    if (!b->nr || b->r[b->nr - 1].cs != cs) {
        if (b->nr >= b->cr) {
            int c = b->cr ? b->cr * 2 : 16;
            struct wrun *q = realloc(b->r, (unsigned)c * sizeof *q);
            if (!q) { b->t.err = 1; return; }
            b->r = q;
            b->cr = c;
        }
        if (b->t.n >= 65535) return;    /* (cut at the paragraph's end anyway) */
        b->r[b->nr].at = (u16)b->t.n;
        b->r[b->nr].cs = (u16)cs;
        b->nr++;
    }
    if (b->t.n > 4 * WD_PARA) return;   /* (what one paragraph is cut into: said) */
    sb_put(&b->t, s, n);
}
int wb_para(struct wbuild *b, int ps, const struct wpf *f)
{
    struct wdoc *d = b->d;
    int pf = wd_pf(d, f), at = 0, r = 0, first = 1;
    if (pf < 0 || b->t.err) { b->t.n = 0; b->nr = 0; return -ENOMEM; }
    if (ps < 0 || ps >= d->nst) ps = 0;
    do {
        int n = b->t.n - at;
        if (n > WD_PARA) {              /* a paragraph longer than one may be: cut at a space, said */
            n = WD_PARA;
            while (n > WD_PARA - 200 && b->t.p[at + n - 1] != ' ') n--;
            while (n > 0 && ((u8)b->t.p[at + n] & 0xC0) == 0x80) n--;
            wb_left(b, WL_LONG);
        }
        /* the runs of this part, from its beginning */
        int k0 = 0, k1;
        while (k0 + 1 < b->nr && b->r[k0 + 1].at <= at) k0++;
        for (k1 = k0; k1 + 1 < b->nr && b->r[k1 + 1].at < at + n; k1++) ;
        struct wrun one = { 0, d->st[ps].cs }, *rr = b->nr ? malloc((unsigned)(k1 - k0 + 1) * sizeof *rr) : &one;
        if (!rr) { r = -ENOMEM; break; }
        for (int i = k0; b->nr && i <= k1; i++) { rr[i - k0].at = (u16)(b->r[i].at > at ? b->r[i].at - at : 0); rr[i - k0].cs = b->r[i].cs; }
        struct wpf g = *f;
        if (!first) { g.flags &= (u8)~WP_PAGE; g.before = 0; }
        r = wd_append(d, b->t.p ? b->t.p + at : "", n, rr, b->nr ? k1 - k0 + 1 : 1, ps, first ? pf : wd_pf(d, &g), b->tb, b->row, b->col);
        if (b->nr) free(rr);
        at += n;
        first = 0;
    } while (!r && at < b->t.n);
    b->t.n = 0;
    b->nr = 0;
    return r;
}
struct take { u8 *p; unsigned n, cap; int err; };
static int take(void *ctx, const void *p, long n)
{
    struct take *t = ctx;
    if (t->n + (unsigned long)n > t->cap) { t->err = 1; return 0; }
    memcpy(t->p + t->n, p, (size_t)n);
    t->n += (unsigned)n;
    return 1;
}
u8 *wb_member(struct wbuild *b, const char *name, unsigned *len)
{
    int i = zi_find(&b->z, name);
    if (i < 0) return 0;
    const struct arcent *e = &b->z.m[i];
    if (e->size > (8u << 20) || !e->size) return 0;
    struct take t = { malloc(e->size), 0, (unsigned)e->size, 0 };
    struct arcsink s = { take, &t };
    if (!t.p) return 0;
    b->z.total += e->size;
    if (b->z.total > (256ul << 20) || zip_extract(&b->z.src, e, &s) != ARC_OK || t.err || t.n != e->size) { free(t.p); return 0; }
    *len = t.n;
    return t.p;
}
int wb_picture(struct wbuild *b, const char *member, int w, int h)
{
    unsigned n;
    int pw, ph;
    u8 *d = wb_member(b, member, &n);
    if (!d) { wb_left(b, WL_PICKIND); return -1; }
    if (!b->j->picsize || b->j->picsize(d, n, &pw, &ph)) { free(d); wb_left(b, WL_PICKIND); return -1; }
    if (w < 20 || h < 20) { w = pw * 15; h = ph * 15; }
    if (w > 31680) { h = (int)((long long)h * 31680 / w); w = 31680; }
    if (h > 60000) { w = (int)((long long)w * 60000 / h); h = 60000; }
    int k = wd_obj(b->d, 1, w, h < 20 ? 20 : h, d, n);
    free(d);
    if (k < 0) return -1;
    struct wcs c = { 0, WC_OBJ, 22, (unsigned)k, 0 };
    return wd_cs(b->d, &c);
}
int wb_style(struct wbuild *b, const char *name, int kind)
{
    struct wdoc *d = b->d;
    if (kind) for (int i = 0; i < d->nst; i++) if (d->st[i].kind == kind) return i;
    int k = wd_style(d, name);
    if (k >= 0) return k;
    if (d->nst >= WD_STYLES) { wb_left(b, WL_STYLES); return 0; }
    struct wstyle *s = &d->st[d->nst];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    for (char *q = s->name; *q; q++) if ((u8)*q < 0x20) *q = ' ';
    s->cs = d->st[0].cs;
    s->pf = d->st[0].pf;
    s->next = (u8)d->nst;
    return d->nst++;
}
void wb_hf_text(char *o, int cap, const char *s, int n)
{
    int k = (int)strlen(o);
    for (int i = 0; i < n && k < cap - 1; i++) if ((u8)s[i] >= 0x20) o[k++] = s[i];
    o[k] = 0;
}
const char *wf_face(const struct wdoc *d, int font) { return font < d->nfont && d->font[font][0] ? d->font[font] : "Go"; }
int wf_obj_kind(const struct wobj *o) { return o->len > 8 && o->data[0] == 0x89 && o->data[1] == 'P' ? 1 : o->len > 3 && o->data[0] == 0xFF && o->data[1] == 0xD8 ? 2 : 0; }
int wf_esc(struct zout *o, const char *t, int n)
{
    int a = 0;
    for (int i = 0; i < n; i++) {
        const char *e = t[i] == '&' ? "&amp;" : t[i] == '<' ? "&lt;" : t[i] == '>' ? "&gt;" : t[i] == '"' ? "&quot;" : 0;
        if (!e && (u8)t[i] >= 0x20) continue;
        zo_put(o, t + a, i - a);
        if (e) zo_s(o, e);
        a = i + 1;
    }
    zo_put(o, t + a, n - a);
    return 0;
}

static int files(struct wfilejob *j)
{
    int r;
    j->left = 0;
    j->words[0] = j->why[0] = 0;
    if (!j->write) {
        static struct wbuild b;
        if ((r = wb_open(&b, j)) != 0) return r;
        int odt = zi_find(&b.z, "content.xml") >= 0, docx = zi_find(&b.z, "word/document.xml") >= 0;
        if (!odt && !docx) {
            int sheet = zi_find(&b.z, "xl/workbook.xml") >= 0, slides = zi_find(&b.z, "ppt/presentation.xml") >= 0;
            snprintf(j->why, sizeof j->why, sheet ? "a spreadsheet: Sheet opens it" : slides ? "a presentation: not read here" : "not a document of Word or LibreOffice");
            wb_close(&b, 0);
            return -EINVAL;
        }
        j->kind = odt ? WK_ODT : WK_DOCX;
        r = odt ? odt_read(&b) : docx_read(&b);
        if (!r && b.t.err) r = -ENOMEM;
        if (!r) r = wd_done(b.d);
        if (r && !j->why[0] && !b.fj.why[0]) snprintf(j->why, sizeof j->why, r == -ENOMEM ? "not enough memory for this document" : "damaged");
        wb_close(&b, !r);
        j->d = r ? 0 : b.d;
        wf_words(j);
        return r;
    }
    static struct zout o;
    static struct filejob fj;
    memset(&fj, 0, sizeof fj);
    fj.path = j->path;
    fj.step = j->step ? j->step : step;
    if ((r = zo_open(&o, &fj)) != 0) { snprintf(j->why, sizeof j->why, "%s", fj.why); return r; }
    r = j->kind == WK_ODT ? odt_write(j, &o) : docx_write(j, &o);
    if (r && !o.err) o.err = r;         /* (what stopped before the end must not take the document's place) */
    int c = zo_close(&o);
    if (!r) r = c;
    if (r && !j->why[0]) snprintf(j->why, sizeof j->why, "%s", fj.why[0] ? fj.why : r == -ENOMEM ? "not enough memory" : "not written");
    wf_words(j);
    return r;
}
wfile_fn office_wfiles_start(void);
wfile_fn office_wfiles_start(void) { return files; }
