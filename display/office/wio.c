/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's own files (wdoc.h; DESIGN D127, docs/d127-office.md 17.5, 17.7): FORM ZWRT in the office programs'
 * IFF container, plain text and Markdown. Everything read is untrusted: each number is checked against what it names. */
#include "wdoc.h"
#include "iff.h"

const char *wd_why = "";
int wd_cut;
#define ZWRT IFF_ID('Z', 'W', 'R', 'T')

/* ================================================================ written */
struct src {                            /* the paragraphs written: a document's, or a piece's */
    const struct wdoc *d;
    const struct wfrag *f;
    int n;
};
static void src_get(const struct src *s, int i, struct wfpara *o)
{
    if (s->f) { *o = s->f->p[i]; return; }
    const struct wpara *p = s->d->p[i];
    o->t = p->t; o->r = p->r; o->n = p->n; o->nr = p->nr; o->ps = p->ps; o->pf = p->pf; o->tb = p->tb; o->row = p->row; o->col = p->col;
}
static int pack(const struct src *s, int flags, struct wpos cur, int zoom, u8 **out)
{
    const struct wdoc *d = s->d;
    struct iffw w;
    struct wfpara fp;
    /* only the looks, formats and objects in use are written, numbered anew */
    u16 *cm = calloc((unsigned)d->ncs + 1, 2), *pm = calloc((unsigned)d->npf + 1, 2), *om = calloc((unsigned)d->nobj + 1, 2);
    int ncs = 0, npf = 0, nobj = 0;
    *out = 0;
    if (!cm || !pm || !om) { free(cm); free(pm); free(om); return -ENOMEM; }
#define USE_CS(c) do { if ((c) < d->ncs && !cm[c]) cm[c] = (u16)++ncs; } while (0)
#define USE_PF(c) do { if ((c) < d->npf && !pm[c]) pm[c] = (u16)++npf; } while (0)
    for (int i = 0; i < d->nst; i++) { USE_CS(d->st[i].cs); USE_PF(d->st[i].pf); }
    for (int i = 0; i < s->n; i++) {
        src_get(s, i, &fp);
        USE_PF(fp.pf);
        for (int k = 0; k < fp.nr; k++) USE_CS(fp.r[k].cs);
    }
    for (int i = 0; i < d->ncs; i++)
        if (cm[i] && (d->cs[i].flags & WC_OBJ) && d->cs[i].col >= 1 && d->cs[i].col <= (unsigned)d->nobj && !om[d->cs[i].col - 1]) om[d->cs[i].col - 1] = (u16)++nobj;
    iw_begin(&w, ZWRT);
    iw_chunk(&w, IFF_ID('H', 'E', 'A', 'D'));
    iw_16(&w, 1); iw_16(&w, (unsigned)flags); iw_32(&w, (unsigned)s->n);
    iw_put(&w, d->su.lang, 4);
    iw_chunk(&w, IFF_ID('P', 'A', 'G', 'E'));
    iw_32(&w, (unsigned)d->su.pw); iw_32(&w, (unsigned)d->su.ph); iw_32(&w, (unsigned)d->su.ml); iw_32(&w, (unsigned)d->su.mr);
    iw_32(&w, (unsigned)d->su.mt); iw_32(&w, (unsigned)d->su.mb); iw_32(&w, (unsigned)d->su.hd); iw_32(&w, (unsigned)d->su.fd);
    iw_8(&w, d->su.landscape); iw_8(&w, d->su.first);
    iw_chunk(&w, IFF_ID('F', 'O', 'N', 'T'));
    for (int i = 0; i < d->nfont; i++) { unsigned n = (unsigned)strlen(d->font[i]); iw_8(&w, n); iw_put(&w, d->font[i], n); }
    iw_chunk(&w, IFF_ID('C', 'S', 'T', 'Y'));
    for (int k = 1; k <= ncs; k++)
        for (int i = 0; i < d->ncs; i++) if (cm[i] == k) {
            const struct wcs *c = &d->cs[i];
            int ob = (c->flags & WC_OBJ) && c->col >= 1 && c->col <= (unsigned)d->nobj;
            iw_8(&w, c->font); iw_8(&w, (unsigned)(ob ? c->flags : c->flags & ~WC_OBJ)); iw_16(&w, c->size);
            iw_32(&w, ob ? om[c->col - 1] : c->flags & WC_OBJ ? 0 : c->col); iw_32(&w, c->hi);
            break;
        }
    iw_chunk(&w, IFF_ID('P', 'F', 'M', 'T'));
    for (int k = 1; k <= npf; k++)
        for (int i = 0; i < d->npf; i++) if (pm[i] == k) {
            const struct wpf *f = &d->pf[i];
            iw_8(&w, f->align); iw_8(&w, f->list); iw_8(&w, f->level); iw_8(&w, f->flags);
            iw_16(&w, (u16)f->left); iw_16(&w, (u16)f->right); iw_16(&w, (u16)f->first);
            iw_16(&w, f->before); iw_16(&w, f->after); iw_16(&w, f->line); iw_8(&w, f->ntab); iw_8(&w, 0);
            for (int j = 0; j < WD_TABS; j++) iw_16(&w, f->tab[j]);
            break;
        }
    iw_chunk(&w, IFF_ID('S', 'T', 'Y', 'L'));
    for (int i = 0; i < d->nst; i++) {
        unsigned n = (unsigned)strlen(d->st[i].name);
        iw_8(&w, n); iw_put(&w, d->st[i].name, n);
        iw_16(&w, (unsigned)(cm[d->st[i].cs] - 1)); iw_16(&w, (unsigned)(pm[d->st[i].pf] - 1)); iw_8(&w, d->st[i].next); iw_8(&w, d->st[i].kind);
    }
    iw_chunk(&w, IFF_ID('H', 'D', 'F', 'T'));
    for (int i = 0; i < 6; i++) { unsigned n = (unsigned)strlen(d->su.hf[i]); iw_16(&w, n); iw_put(&w, d->su.hf[i], n); }
    for (int k = 1; k <= nobj; k++)
        for (int i = 0; i < d->nobj; i++) if (om[i] == k) {
            iw_chunk(&w, IFF_ID('O', 'B', 'J', 'S'));
            iw_8(&w, d->obj[i].kind); iw_8(&w, 0); iw_16(&w, d->obj[i].w); iw_16(&w, d->obj[i].h); iw_32(&w, d->obj[i].len);
            iw_put(&w, d->obj[i].data, d->obj[i].len);
            break;
        }
    for (int i = 0; i < d->ntab; i++) {
        iw_chunk(&w, IFF_ID('T', 'A', 'B', 'L'));
        iw_16(&w, d->tab[i].id); iw_16(&w, d->tab[i].ncol);
        for (int j = 0; j < d->tab[i].ncol; j++) iw_16(&w, d->tab[i].colw[j]);
    }
    unsigned in = 0;
    for (int i = 0; i < s->n; i++) {
        src_get(s, i, &fp);
        if (!i || in > 60000) { iw_chunk(&w, IFF_ID('T', 'E', 'X', 'T')); in = 0; }
        iw_16(&w, fp.ps); iw_16(&w, (unsigned)(fp.pf < d->npf ? pm[fp.pf] - 1 : 0)); iw_16(&w, fp.tb); iw_8(&w, fp.row); iw_8(&w, fp.col);
        iw_16(&w, fp.n); iw_16(&w, fp.nr);
        for (int k = 0; k < fp.nr; k++) { iw_16(&w, fp.r[k].at); iw_16(&w, (unsigned)(fp.r[k].cs < d->ncs ? cm[fp.r[k].cs] - 1 : 0)); }
        iw_put(&w, fp.t, fp.n);
        in += 12u + fp.n + 4u * fp.nr;
    }
    iw_chunk(&w, IFF_ID('V', 'I', 'E', 'W'));
    iw_32(&w, (unsigned)cur.p); iw_32(&w, (unsigned)cur.o); iw_16(&w, (unsigned)zoom);
    free(cm); free(pm); free(om);
    int n = iw_end(&w);
    if (n < 0) return n;
    *out = w.p;
    return n;
}
int wd_pack(const struct wdoc *d, struct wpos cur, int zoom, u8 **out)
{
    struct src s = { d, 0, d->np };
    return pack(&s, 0, cur, zoom, out);
}
int wd_frag_pack(const struct wdoc *d, const struct wfrag *f, u8 **out)
{
    struct src s = { d, f, f->n };
    struct wpos z = { 0, 0 };
    return pack(&s, 1, z, 0, out);
}

/* ================================================================ read */
static struct wdoc *fail(struct wdoc *d, const char *why) { wd_why = why; wd_free(d); return 0; }
static int padd(struct wdoc *d, struct wpara *p)
{
    if (d->np >= d->cap) {
        int c = d->cap * 2;
        struct wpara **q = realloc(d->p, (unsigned)c * sizeof *q);
        if (!q) return -ENOMEM;
        d->p = q;
        d->cap = c;
    }
    d->p[d->np++] = p;
    return 0;
}
/* a paragraph for a reader: text and runs as given, checked */
static struct wpara *para_make(struct wdoc *d, const u8 *t, int n, const struct wrun *r, int nr, int ps, int pf)
{
    struct wpara *p = calloc(1, sizeof *p);
    if (!p) return 0;
    p->t = malloc((unsigned)n + 8);
    p->r = malloc((unsigned)(nr > 0 ? nr : 1) * sizeof *p->r);
    if (!p->t || !p->r) { free(p->t); free(p->r); free(p); return 0; }
    p->cap = (u16)(n + 8);
    p->rcap = (u16)(nr > 0 ? nr : 1);
    for (int i = 0; i < n; i++) p->t[i] = (char)(t[i] < 0x20 && t[i] != '\t' && t[i] != WD_BREAK ? ' ' : t[i]);
    p->n = (u16)n;
    int k = 0;
    for (int i = 0; i < nr; i++) {
        int at = r[i].at, cs = r[i].cs < d->ncs ? r[i].cs : 0;
        if (!k) at = 0;
        if (k && (at <= p->r[k - 1].at || at >= n)) continue;
        if (k && p->r[k - 1].cs == cs) continue;
        p->r[k].at = (u16)at;
        p->r[k].cs = (u16)cs;
        k++;
    }
    if (!k) { p->r[0].at = 0; p->r[0].cs = d->st[ps < d->nst ? ps : 0].cs; k = 1; }
    p->nr = (u16)k;
    p->ps = (u16)(ps < d->nst ? ps : 0);
    p->pf = (u16)(pf < d->npf ? pf : 0);
    return p;
}
/* for the readers of other programs' files: the document emptied, paragraphs put at its end, the end made sure of */
void wd_clear(struct wdoc *d)
{
    for (int i = 0; i < d->np; i++) { free(d->p[i]->t); free(d->p[i]->r); free(d->p[i]->ln); free(d->p[i]); }
    d->np = 0;
}
int wd_append(struct wdoc *d, const char *t, int n, const struct wrun *r, int nr, int ps, int pf, int tb, int row, int col)
{
    struct wpara *p = para_make(d, (const u8 *)t, n > WD_PARA ? WD_PARA : n, r, nr, ps, pf);
    if (!p || padd(d, p)) { if (p) { free(p->t); free(p->r); free(p); } return -ENOMEM; }
    if (tb && wd_table(d, tb)) { p->tb = (u16)tb; p->row = (u8)row; p->col = (u8)col; }
    return 0;
}
int wd_done(struct wdoc *d)
{
    if (!d->np && wd_append(d, "", 0, 0, 0, 0, d->st[0].pf, 0, 0, 0)) return -ENOMEM;
    d->paged = 0;
    d->edits = d->saved = 0;
    return 0;
}
struct wdoc *wd_unpack(const u8 *b, unsigned n, struct wpos *cur, int *zoom)
{
    struct iffr r, c;
    struct wdoc *d = 0;
    unsigned id, want = 0;
    int nfont = 0, seen = 0;
    wd_cut = 0;
    if (cur) cur->p = cur->o = 0;
    if (zoom) *zoom = 0;
    if (ir_begin(&r, b, n, ZWRT)) { wd_why = "not a document of Write"; return 0; }
    if (!(d = wd_new())) { wd_why = "not enough memory"; return 0; }
    free(d->p[0]->t); free(d->p[0]->r); free(d->p[0]);
    d->np = 0;
    d->ncs = d->npf = 0;                /* (the file's tables stand for the new document's) */
    while ((id = ir_next(&r, &c)) != 0) {
        if (id == IFF_ID('H', 'E', 'A', 'D')) {
            unsigned v = ir_16(&c);
            ir_16(&c);
            want = ir_32(&c);
            const u8 *l = ir_get(&c, 4);
            if (v < 1 || c.err) return fail(d, "not a document of Write");
            if (l) { memcpy(d->su.lang, l, 3); d->su.lang[3] = 0; }
            seen |= 1;
        } else if (id == IFF_ID('P', 'A', 'G', 'E')) {
            int v[8];
            for (int i = 0; i < 8; i++) v[i] = (int)ir_32(&c);
            int land = (int)ir_8(&c), first = (int)ir_8(&c);
            if (!c.err && v[0] >= 1440 && v[0] <= 31680 && v[1] >= 1440 && v[1] <= 31680) {
                for (int i = 2; i < 8; i++) if (v[i] < 0 || v[i] > 14400) v[i] = 1417;
                if (v[2] + v[3] > v[0] - 720) v[2] = v[3] = 720;
                if (v[4] + v[5] > v[1] - 720) v[4] = v[5] = 720;
                d->su.pw = v[0]; d->su.ph = v[1]; d->su.ml = v[2]; d->su.mr = v[3]; d->su.mt = v[4]; d->su.mb = v[5]; d->su.hd = v[6]; d->su.fd = v[7];
                d->su.landscape = (u8)(land != 0); d->su.first = (u8)(first != 0);
            }
        } else if (id == IFF_ID('F', 'O', 'N', 'T')) {
            while (c.p < c.end && nfont < WD_FONTS) {
                unsigned k = ir_8(&c);
                const u8 *s = ir_get(&c, k);
                if (!s) break;
                snprintf(d->font[nfont], sizeof d->font[0], "%.*s", (int)(k > 31 ? 31 : k), (const char *)s);
                for (char *q = d->font[nfont]; *q; q++) if ((u8)*q < 0x20) *q = ' ';
                nfont++;
            }
            if (nfont) d->nfont = nfont;
        } else if (id == IFF_ID('C', 'S', 'T', 'Y')) {
            while (c.end - c.p >= 12 && d->ncs < 65000) {
                struct wcs s;
                s.font = (u8)ir_8(&c); s.flags = (u8)ir_8(&c); s.size = (u16)ir_16(&c); s.col = ir_32(&c); s.hi = ir_32(&c);
                if (s.size < 2) s.size = 2;
                if (s.size > 800) s.size = 800;
                if (d->ncs >= d->ccap) {
                    int cap = d->ccap ? d->ccap * 2 : 16;
                    struct wcs *q = realloc(d->cs, (unsigned)cap * sizeof *q);
                    if (!q) return fail(d, "not enough memory");
                    d->cs = q; d->ccap = cap;
                }
                d->cs[d->ncs++] = s;
            }
        } else if (id == IFF_ID('P', 'F', 'M', 'T')) {
            while (c.end - c.p >= 32 && d->npf < 65000) {
                struct wpf f;
                memset(&f, 0, sizeof f);
                f.align = (u8)(ir_8(&c) & 3); f.list = (u8)(ir_8(&c) % 3); f.level = (u8)(ir_8(&c) & 3); f.flags = (u8)(ir_8(&c) & 3);
                f.left = (short)ir_16(&c); f.right = (short)ir_16(&c); f.first = (short)ir_16(&c);
                f.before = (u16)ir_16(&c); f.after = (u16)ir_16(&c); f.line = (u16)ir_16(&c); f.ntab = (u8)ir_8(&c); ir_8(&c);
                for (int j = 0; j < WD_TABS; j++) f.tab[j] = (u16)ir_16(&c);
                if (f.ntab > WD_TABS) f.ntab = WD_TABS;
                for (int j = f.ntab; j < WD_TABS; j++) f.tab[j] = 0;
                if (f.left < 0 || f.left > 14400) f.left = 0;
                if (f.right < 0 || f.right > 14400) f.right = 0;
                if (f.first < -14400 || f.first > 14400) f.first = 0;
                if (f.before > 7200) f.before = 0;
                if (f.after > 7200) f.after = 0;
                if (f.line < 50 || f.line > 400) f.line = 100;
                if (d->npf >= d->pcap) {
                    int cap = d->pcap ? d->pcap * 2 : 16;
                    struct wpf *q = realloc(d->pf, (unsigned)cap * sizeof *q);
                    if (!q) return fail(d, "not enough memory");
                    d->pf = q; d->pcap = cap;
                }
                d->pf[d->npf++] = f;
            }
        } else if (id == IFF_ID('S', 'T', 'Y', 'L')) {
            int k = 0;
            while (c.p < c.end && k < WD_STYLES) {
                unsigned ln = ir_8(&c);
                const u8 *s = ir_get(&c, ln);
                struct wstyle *st = &d->st[k];
                if (!s) break;
                memset(st, 0, sizeof *st);
                snprintf(st->name, sizeof st->name, "%.*s", (int)(ln > 23 ? 23 : ln), (const char *)s);
                st->cs = (u16)ir_16(&c); st->pf = (u16)ir_16(&c); st->next = (u8)ir_8(&c); st->kind = (u8)ir_8(&c);
                if (c.err) break;
                k++;
            }
            if (k) d->nst = k;
            seen |= 2;
        } else if (id == IFF_ID('H', 'D', 'F', 'T')) {
            for (int i = 0; i < 6; i++) {
                unsigned ln = ir_16(&c);
                const u8 *s = ir_get(&c, ln);
                if (!s) break;
                snprintf(d->su.hf[i], sizeof d->su.hf[0], "%.*s", (int)(ln > 79 ? 79 : ln), (const char *)s);
                for (char *q = d->su.hf[i]; *q; q++) if ((u8)*q < 0x20) *q = ' ';
            }
        } else if (id == IFF_ID('O', 'B', 'J', 'S')) {
            unsigned kind = ir_8(&c);
            ir_8(&c);
            unsigned ow = ir_16(&c), oh = ir_16(&c), ln = ir_32(&c);
            const u8 *s = ir_get(&c, ln);
            if (!s || c.err) return fail(d, "the document is cut short");
            if (wd_obj(d, (int)kind, (int)ow, (int)oh, s, ln) < 0) return fail(d, "not enough memory");
        } else if (id == IFF_ID('T', 'A', 'B', 'L')) {
            unsigned tid = ir_16(&c), nc = ir_16(&c);
            u16 cw[64];
            if (nc < 1 || nc > 63 || (unsigned)(c.end - c.p) < nc * 2) continue;
            for (unsigned j = 0; j < nc; j++) { cw[j] = (u16)ir_16(&c); if (cw[j] < 200) cw[j] = 200; }
            int got = wd_table_new(d, (int)nc, cw);
            if (got < 0) return fail(d, "not enough memory");
            wd_table(d, got)->id = (u16)tid;
        } else if (id == IFF_ID('T', 'E', 'X', 'T')) {
            if (!d->ncs || !d->npf || !(seen & 2)) return fail(d, "the document's styles are missing");
            while (c.end - c.p >= 12) {
                unsigned ps = ir_16(&c), pf = ir_16(&c), tb = ir_16(&c), row = ir_8(&c), col = ir_8(&c), tn = ir_16(&c), nr = ir_16(&c);
                const u8 *rr = ir_get(&c, nr * 4), *t = ir_get(&c, tn);
                if (!rr || !t || c.err) return fail(d, "the document is cut short");
                struct wrun *ru = malloc((nr ? nr : 1) * sizeof *ru);
                if (!ru) return fail(d, "not enough memory");
                for (unsigned i = 0; i < nr; i++) { ru[i].at = (u16)(rr[4 * i] << 8 | rr[4 * i + 1]); ru[i].cs = (u16)(rr[4 * i + 2] << 8 | rr[4 * i + 3]); }
                if (tn > WD_PARA) { tn = WD_PARA; wd_cut++; }
                struct wpara *p = para_make(d, t, (int)tn, ru, (int)nr, (int)ps, (int)pf);
                free(ru);
                if (!p || padd(d, p)) { free(p ? p->t : 0); free(p ? p->r : 0); free(p); return fail(d, "not enough memory"); }
                p->tb = (u16)tb; p->row = (u8)row; p->col = (u8)col;
            }
        } else if (id == IFF_ID('V', 'I', 'E', 'W')) {
            unsigned a = ir_32(&c), o = ir_32(&c), z = ir_16(&c);
            if (!c.err) { if (cur) { cur->p = (int)(a & 0x7FFFFFFF); cur->o = (int)(o & 0xFFFF); } if (zoom) *zoom = (int)z; }
        }
    }
    (void)want;
    if (!(seen & 1) || !d->np) return fail(d, r.err ? "the document is cut short" : "the document has no text");
    /* what names something must name something that is there */
    for (int i = 0; i < d->ncs; i++) {
        struct wcs *s = &d->cs[i];
        if (s->font >= d->nfont) s->font = 0;
        if ((s->flags & WC_OBJ) && (s->col < 1 || s->col > (unsigned)d->nobj)) { s->flags &= (u8)~WC_OBJ; s->col = 0; }
    }
    for (int i = 0; i < d->nst; i++) {
        if (d->st[i].cs >= d->ncs) d->st[i].cs = 0;
        if (d->st[i].pf >= d->npf) d->st[i].pf = 0;
        if (d->st[i].next >= d->nst) d->st[i].next = 0;
        if (!d->st[i].name[0]) snprintf(d->st[i].name, sizeof d->st[i].name, "Style %d", i + 1);
    }
    for (int i = 0; i < d->np; i++) {
        struct wpara *p = d->p[i];
        if (p->tb && !wd_table(d, p->tb)) p->tb = 0;
        for (int k = 0; k < p->nr; k++) if (p->r[k].cs >= d->ncs) p->r[k].cs = 0;
        if (p->ps >= d->nst) p->ps = 0;
        if (p->pf >= d->npf) p->pf = 0;
    }
    if (cur) { if (cur->p >= d->np) cur->p = d->np - 1; if (cur->o > d->p[cur->p]->n) cur->o = d->p[cur->p]->n; }
    d->paged = 0;
    d->edits = d->saved = 0;
    return d;
}

int wd_frag_unpack(struct wdoc *d, const u8 *b, unsigned n, struct wfrag *f)
{
    struct wdoc *s = wd_unpack(b, n, 0, 0);
    f->n = 0;
    f->p = 0;
    if (!s) return -EINVAL;
    int r = -ENOMEM;
    u16 *cm = calloc((unsigned)s->ncs + 1, 2), *pm = calloc((unsigned)s->npf + 1, 2), *om = calloc((unsigned)s->nobj + 1, 2);
    if (!cm || !pm || !om || !(f->p = calloc((unsigned)s->np, sizeof *f->p))) goto out;
    for (int i = 0; i < s->np; i++) {
        const struct wpara *p = s->p[i];
        struct wfpara *q = &f->p[i];
        q->t = malloc((unsigned)p->n + 1);
        q->r = malloc((unsigned)p->nr * sizeof *q->r);
        f->n = i + 1;
        if (!q->t || !q->r) goto out;
        memcpy(q->t, p->t, p->n);
        q->n = p->n; q->nr = p->nr; q->row = p->row; q->col = p->col;
        q->tb = 0;                      /* (a table's cells from elsewhere: paragraphs) */
        for (int k = 0; k < p->nr; k++) {
            int c = p->r[k].cs;
            if (!cm[c]) {
                struct wcs x = s->cs[c];
                if (x.flags & WC_OBJ) {
                    int oi = (int)x.col - 1;
                    if (!om[oi]) { int got = wd_obj(d, s->obj[oi].kind, s->obj[oi].w, s->obj[oi].h, s->obj[oi].data, s->obj[oi].len); if (got < 0) goto out; om[oi] = (u16)got; }
                    x.col = om[oi];
                    x.font = 0;
                } else x.font = (u8)wd_font(d, s->font[x.font]);
                int got = wd_cs(d, &x);
                if (got < 0) goto out;
                cm[c] = (u16)(got + 1);
            }
            q->r[k].at = p->r[k].at;
            q->r[k].cs = (u16)(cm[c] - 1);
        }
        if (!pm[p->pf]) { int got = wd_pf(d, &s->pf[p->pf]); if (got < 0) goto out; pm[p->pf] = (u16)(got + 1); }
        q->pf = (u16)(pm[p->pf] - 1);
        int st = wd_style(d, s->st[p->ps].name);
        q->ps = (u16)(st < 0 ? 0 : st);
    }
    r = 0;
out:
    free(cm); free(pm); free(om);
    wd_free(s);
    if (r) wd_frag_free(f);
    return r;
}

/* ================================================================ plain text and Markdown */
struct tb { char *p; unsigned n, cap; int err; };
static void tb_put(struct tb *b, const char *t, unsigned n)
{
    if (b->n + n + 1 > b->cap) {
        unsigned c = (b->n + n) * 2 + 256;
        char *q = realloc(b->p, c);
        if (!q) { b->err = 1; return; }
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, t, n);
    b->n += n;
}
static void tb_s(struct tb *b, const char *t) { tb_put(b, t, (unsigned)strlen(t)); }
/* a paragraph from Markdown's marks: **bold**, *italic*, `mono`; the marks taken out */
static struct wpara *md_para(struct wdoc *d, const char *t, int n, int ps, int pf)
{
    char *o = malloc((unsigned)n + 1);
    struct wrun *r = malloc(((unsigned)n + 1) * sizeof *r);
    struct wpara *p = 0;
    if (o && r) {
        int m = 0, nr = 0, bold = 0, it = 0, mono = 0, mf = wd_font(d, "Go Mono");
        struct wcs base = d->cs[d->st[ps].cs];
        for (int i = 0; i <= n; i++) {
            int mark = 0;
            if (i < n && t[i] == '\\' && i + 1 < n) { i++; }
            else if (i < n && t[i] == '`') { mono ^= 1; mark = 1; }
            else if (i < n && !mono && t[i] == '*' && i + 1 < n && t[i + 1] == '*') { bold ^= 1; i++; mark = 1; }
            else if (i < n && !mono && (t[i] == '*' || (t[i] == '_' && (i == 0 || t[i - 1] == ' ' || i + 1 == n || t[i + 1] == ' ' || it)))) { it ^= 1; mark = 1; }
            if (mark || i == n) continue;
            struct wcs c = base;
            if (bold) c.flags |= WC_BOLD;
            if (it) c.flags |= WC_ITALIC;
            if (mono) c.font = (u8)mf;
            int cs = wd_cs(d, &c);
            if (cs < 0) cs = 0;
            if (!nr || r[nr - 1].cs != cs) { r[nr].at = (u16)m; r[nr].cs = (u16)cs; nr++; }
            o[m++] = t[i];
        }
        p = para_make(d, (const u8 *)o, m, r, nr, ps, pf);
    }
    free(o); free(r);
    return p;
}
static int flush_join(struct wdoc *d, struct tb *j, int ps, int pf)
{
    if (!j->n) return 0;
    struct wpara *q = md_para(d, j->p, (int)(j->n > WD_PARA ? WD_PARA : j->n), ps, pf);
    if (j->n > WD_PARA) wd_cut++;
    j->n = 0;
    return !q || padd(d, q) ? -ENOMEM : 0;
}
struct wdoc *wd_from_text(const char *t, unsigned n, int markdown)
{
    struct wdoc *d = wd_new();
    wd_cut = 0;
    if (!d) { wd_why = "not enough memory"; return 0; }
    free(d->p[0]->t); free(d->p[0]->r); free(d->p[0]);
    d->np = 0;
    if (n >= 3 && (u8)t[0] == 0xEF && (u8)t[1] == 0xBB && (u8)t[2] == 0xBF) { t += 3; n -= 3; }
    unsigned k = 0;
    struct tb join = { 0, 0, 0, 0 };
    int jps = 0, jpf = 0, code = 0;
#define FLUSH() do { if (flush_join(d, &join, jps, jpf)) { free(join.p); return fail(d, "not enough memory"); } } while (0)
    for (unsigned i = 0; i <= n; i++) {
        if (i < n && t[i] != '\n') continue;
        unsigned len = i - k;
        const char *s = t + k;
        k = i + 1;
        if (i == n && !len && d->np) break;     /* (the file's last newline ends its last line) */
        if (len && s[len - 1] == '\r') len--;
        if (!markdown) {
            for (unsigned a = 0; a < len || a == 0; a += WD_PARA) {    /* (a line longer than a paragraph may be: cut, counted) */
                unsigned m = len - a > WD_PARA ? WD_PARA : len - a;
                while (m == WD_PARA && m > WD_PARA - 4 && ((u8)s[a + m] & 0xC0) == 0x80) m--;
                struct wrun r = { 0, d->st[0].cs };
                struct wpara *q = para_make(d, (const u8 *)s + a, (int)m, &r, 1, 0, d->st[0].pf);
                if (!q || padd(d, q)) return fail(d, "not enough memory");
                if (a) wd_cut++;
                if (m < WD_PARA) break;
                a -= WD_PARA - m;
            }
            continue;
        }
        if (len >= 3 && !memcmp(s, "```", 3)) { FLUSH(); code ^= 1; continue; }
        if (code) {
            struct wcs c = d->cs[d->st[0].cs];
            c.font = (u8)wd_font(d, "Go Mono");
            int cs = wd_cs(d, &c);
            struct wrun r = { 0, (u16)(cs < 0 ? 0 : cs) };
            struct wpara *q = para_make(d, (const u8 *)s, (int)(len > WD_PARA ? WD_PARA : len), &r, 1, 0, d->st[0].pf);
            if (!q || padd(d, q)) return fail(d, "not enough memory");
            continue;
        }
        unsigned a = 0;
        while (a < len && s[a] == ' ') a++;
        if (a == len) { FLUSH(); continue; }
        int h = 0;
        while (a + (unsigned)h < len && s[a + h] == '#') h++;
        if (h >= 1 && h <= 6 && a + (unsigned)h < len && s[a + h] == ' ') {
            FLUSH();
            int ps = h > 3 ? 4 : h + 1; /* (# is Heading 1; the document's Title is not Markdown's) */
            a += (unsigned)h + 1;
            while (len > a && (s[len - 1] == '#' || s[len - 1] == ' ')) len--;
            struct wpara *q = md_para(d, s + a, (int)(len - a), ps, d->st[ps].pf);
            if (!q || padd(d, q)) return fail(d, "not enough memory");
            continue;
        }
        int num = 0;
        unsigned b = a;
        while (b < len && s[b] >= '0' && s[b] <= '9') b++;
        if (b > a && b + 1 < len && (s[b] == '.' || s[b] == ')') && s[b + 1] == ' ') num = 1;
        if (num || (a + 1 < len && (s[a] == '-' || s[a] == '*' || s[a] == '+') && s[a + 1] == ' ')) {
            FLUSH();
            struct wpf f = d->pf[d->st[5].pf];
            f.list = (u8)(num ? WL_NUMBER : WL_BULLET);
            f.level = (u8)(a >= 4 ? 2 : a >= 2 ? 1 : 0);
            int pf = wd_pf(d, &f);
            a = num ? b + 2 : a + 2;
            struct wpara *q = md_para(d, s + a, (int)(len - a), 5, pf < 0 ? 0 : pf);
            if (!q || padd(d, q)) return fail(d, "not enough memory");
            continue;
        }
        /* a paragraph's next line: joined with a space; two spaces at a line's end are a break */
        if (join.n) { char c = (char)(join.n >= 2 && join.p[join.n - 1] == ' ' && join.p[join.n - 2] == ' ' ? WD_BREAK : ' '); while (join.n && join.p[join.n - 1] == ' ') join.n--; tb_put(&join, &c, 1); }
        else { jps = 0; jpf = d->st[0].pf; }
        tb_put(&join, s + a, len - a);
        if (join.err) { free(join.p); return fail(d, "not enough memory"); }
    }
    FLUSH();
    free(join.p);
    if (!d->np) {
        struct wrun r = { 0, d->st[0].cs };
        struct wpara *q = para_make(d, (const u8 *)"", 0, &r, 1, 0, d->st[0].pf);
        if (!q || padd(d, q)) return fail(d, "not enough memory");
    }
    d->edits = d->saved = 0;
    return d;
}
char *wd_to_text(const struct wdoc *d, int markdown, int *len)
{
    struct tb b = { 0, 0, 0, 0 };
    int num[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < d->np; i++) {
        const struct wpara *p = d->p[i];
        const struct wpf *f = &d->pf[p->pf];
        int kind = d->st[p->ps].kind, plain = !markdown;
        if (markdown) {
            if (i) { const struct wpf *g = &d->pf[d->p[i - 1]->pf]; tb_s(&b, f->list && g->list && !(f->list != g->list && !f->level) ? "" : "\n"); }
            if (kind >= WSK_TITLE && kind <= WSK_H3) { tb_put(&b, "####", kind == WSK_TITLE ? 1u : (unsigned)(kind - WSK_H1 + 1)); tb_s(&b, " "); plain = 2; }
            if (f->list) { tb_put(&b, "      ", f->level * 2u); if (f->list == WL_NUMBER) { char t[12]; snprintf(t, sizeof t, "%d. ", ++num[f->level & 3]); tb_s(&b, t); } else tb_s(&b, "- "); }
        }
        if (f->list != WL_NUMBER) for (int j = f->list ? f->level + 1 : 0; j < 4; j++) num[j] = 0;
        else for (int j = f->level + 1; j < 4; j++) num[j] = 0;
        int bold = 0, it = 0, mono = 0, k;
        for (int r = 0; r < p->nr; r++) {
            const struct wcs *c = &d->cs[p->r[r].cs];
            int e = r + 1 < p->nr ? p->r[r + 1].at : p->n, nb = !plain && (c->flags & WC_BOLD), ni = plain != 1 && (c->flags & WC_ITALIC) && markdown;
            int nm = markdown && !(c->flags & WC_OBJ) && c->font < d->nfont && (strstr(d->font[c->font], "Mono") || strstr(d->font[c->font], "Courier"));
            if (c->flags & WC_OBJ) continue;
            /* marks close inside out and open again: bold, italic, mono */
            if (mono && !nm) { tb_s(&b, "`"); mono = 0; }
            if (it && !ni) { tb_s(&b, "*"); it = 0; }
            if (bold && !nb) { tb_s(&b, "**"); bold = 0; }
            if (!bold && nb) { tb_s(&b, "**"); bold = 1; }
            if (!it && ni) { tb_s(&b, "*"); it = 1; }
            if (!mono && nm) { tb_s(&b, "`"); mono = 1; }
            for (int o = p->r[r].at; o < e; o += k) {
                unsigned cp = wd_utf8(p->t + o, e - o, &k);
                if (cp == WD_BREAK) tb_s(&b, markdown ? "  \n" : "\n");
                else if (cp == WD_OBJ) ;
                else {
                    if (markdown && !mono && (cp == '*' || cp == '`' || cp == '\\' || (cp == '#' && o == 0))) tb_s(&b, "\\");
                    tb_put(&b, p->t + o, (unsigned)k);
                }
            }
        }
        if (mono) tb_s(&b, "`");
        if (it) tb_s(&b, "*");
        if (bold) tb_s(&b, "**");
        tb_s(&b, "\n");
    }
    if (b.err || !b.p) { free(b.p); return 0; }
    b.p[b.n] = 0;
    *len = (int)b.n;
    return b.p;
}
