/* SPDX-License-Identifier: GPL-2.0-only */
/* LibreOffice's .odt for zenith-write (wfile.h, wfint.h; DESIGN D127, docs/d127-office.md 17.5, 18): OpenDocument text
 * read (styles.xml, then content.xml) and written. Styles inherit by name; what the document model has no place for is
 * counted (WL_*) and said. */
#include "wfint.h"

/* ================================================================ read */
#define NSTY 600
#define NLS 60
struct ostyle { char name[48], parent[48], next[48], list[32]; struct rp r; struct pp p; short doc; u8 para, common, done, colw_set; int colw; };
struct ox {
    struct wbuild *b;
    struct wdoc *d;
    int content;                        /* reading content.xml (0: styles.xml) */
    struct ostyle *st; int nst, cst, cur;  /* (as many as the file has, NSTY at most: a letter has twenty) */
    struct { char name[32]; u8 kind[4]; } *ls; int nls, curls;
    struct { char name[32]; int w, h, m[4], hf[2], land, set; } pl[8]; int npl, curpl;
    char master_pl[32];
    struct { char name[32], family[32]; } face[40]; int nface;
    int drop, pl_hf;                    /* a field's shown text is passed over; a page layout's header (1) or footer (2) style */
    /* the text */
    int in_p, para_style, depth_list, skip_note;
    char list_style[4][32]; int list_new;
    int span[16], nspan;
    int hf, hfpart, in_hf;              /* a master page's header (0) or footer (3) */
    /* tables */
    int deep_tbl, row, col, cells, ncolw; u16 colw[64];
    /* a frame */
    int fw, fh, as_char, in_frame;
};
static int is(const char *a, const char *b) { return !strcmp(a, b); }
static int tw(const char *s, int none)  /* "2.5cm", "12pt", "1in", "10mm" -> twips */
{
    const char *e;
    if (!s) return none;
    int v = zd_milli(s, &e), neg = v < 0;
    long long a = neg ? -(long long)v : v;      /* to the nearest twip */
    long long t = !strncmp(e, "cm", 2) ? (a * 1440 + 1270) / 2540 : !strncmp(e, "mm", 2) ? (a * 1440 + 12700) / 25400 : !strncmp(e, "in", 2) ? (a * 1440 + 500) / 1000 :
                  !strncmp(e, "pt", 2) ? (a * 20 + 500) / 1000 : !strncmp(e, "pc", 2) ? (a * 240 + 500) / 1000 : !strncmp(e, "px", 2) ? (a * 15 + 500) / 1000 : -1;
    if (t < 0) return none;
    if (t > 100000) t = 100000;
    return neg ? -(int)t : (int)t;
}
static struct ostyle *style_by(struct ox *c, const char *n, int para)
{
    for (int i = c->nst - 1; n && i >= 0; i--) if (c->st[i].para == para && is(c->st[i].name, n)) return &c->st[i];
    return 0;
}
static void name_plain(char *o, int cap, const char *s)        /* "Heading_20_1" is "Heading 1" */
{
    int n = 0;
    for (; *s && n < cap - 1; s++) {
        if (s[0] == '_' && s[1] && s[2] && s[3] == '_') {
            int h = (s[1] <= '9' ? s[1] - '0' : (s[1] | 32) - 'a' + 10) << 4 | (s[2] <= '9' ? s[2] - '0' : (s[2] | 32) - 'a' + 10);
            if (h >= 0x20 && h < 0x7F) { o[n++] = (char)h; s += 3; continue; }
        }
        o[n++] = *s;
    }
    o[n] = 0;
}
static void resolve(struct ox *c, struct ostyle *s, int depth)
{
    if (s->done || depth > 12) return;
    s->done = 1;
    struct ostyle *b = s->parent[0] ? style_by(c, s->parent, s->para) : 0, *def = style_by(c, "", s->para);
    if (!b && def && def != s) b = def;
    struct rp r;
    struct pp p;
    memset(&r, 0, sizeof r);
    memset(&p, 0, sizeof p);
    if (b && b != s) {
        resolve(c, b, depth + 1);
        r = b->r; p = b->p;
        if (!s->list[0]) memcpy(s->list, b->list, sizeof s->list);
        if (s->doc < 0) s->doc = b->doc;
    }
    if (!s->para && !(b && b != s)) { r.mask = 0; }
    rp_over(&r, &s->r);
    pp_over(&p, &s->p);
    s->r = r;
    s->p = p;
}
static void props(struct ox *c, struct xml *x, const char *el, struct ostyle *s)
{
    const char *v;
    if (is(el, "paragraph-properties")) {
        struct pp *p = &s->p;
        if ((v = xa(x, "text-align")) != 0) { p->mask |= WF_ALIGN; p->f.align = (u8)(is(v, "center") ? WA_CENTRE : is(v, "end") || is(v, "right") ? WA_RIGHT : is(v, "justify") ? WA_BOTH : WA_LEFT); }
        if ((v = xa(x, "margin-left")) != 0) { int t = tw(v, 0); p->mask |= WF_LEFT; p->f.left = (short)(t < 0 ? 0 : t > 14400 ? 14400 : t); }
        if ((v = xa(x, "margin-right")) != 0) { int t = tw(v, 0); p->mask |= WF_RIGHT; p->f.right = (short)(t < 0 ? 0 : t > 14400 ? 14400 : t); }
        if ((v = xa(x, "text-indent")) != 0) { int t = tw(v, 0); p->mask |= WF_FIRST; p->f.first = (short)(t < -14400 ? -14400 : t > 14400 ? 14400 : t); }
        if ((v = xa(x, "margin-top")) != 0) { int t = tw(v, 0); p->mask |= WF_BEFORE; p->f.before = (u16)(t < 0 ? 0 : t > 7200 ? 7200 : t); }
        if ((v = xa(x, "margin-bottom")) != 0) { int t = tw(v, 0); p->mask |= WF_AFTER; p->f.after = (u16)(t < 0 ? 0 : t > 7200 ? 7200 : t); }
        if ((v = xa(x, "line-height")) != 0) { int pc = strchr(v, '%') ? xa_num(v, 100) : 100; p->mask |= WF_LINE; p->f.line = (u16)(pc < 50 ? 50 : pc > 400 ? 400 : pc); }
        if ((v = xa(x, "break-before")) != 0) { p->mask |= WF_PAGE; p->f.flags = (u8)(is(v, "page") ? p->f.flags | WP_PAGE : p->f.flags & ~WP_PAGE); }
        if ((v = xa(x, "keep-with-next")) != 0) { p->mask |= WF_KEEP; p->f.flags = (u8)(is(v, "always") ? p->f.flags | WP_KEEP : p->f.flags & ~WP_KEEP); }
    } else if (is(el, "tab-stops")) { s->p.mask |= WF_TABS; s->p.f.ntab = 0; }
    else if (is(el, "tab-stop")) {
        int t = tw(xa(x, "position"), -1);
        v = xa(x, "type");
        if (v && !is(v, "left") && c->content) wb_left(c->b, WL_TABS);
        if (t > 0 && t < 16384 && s->p.f.ntab < WD_TABS) { int i = s->p.f.ntab++; while (i > 0 && (s->p.f.tab[i - 1] & 0x3FFF) > t) { s->p.f.tab[i] = s->p.f.tab[i - 1]; i--; } s->p.f.tab[i] = (u16)t; }
    } else if (is(el, "text-properties")) {
        struct rp *r = &s->r;
        if ((v = xa(x, "font-size")) != 0 && !strchr(v, '%')) { int t = tw(v, 0) / 10; if (t >= 2 && t <= 800) { r->mask |= WM_SIZE; r->c.size = (u16)t; } }
        if ((v = xa(x, "font-weight")) != 0) { r->mask |= WM_BOLD; r->c.flags = (u8)(is(v, "bold") || xa_num(v, 0) >= 600 ? r->c.flags | WC_BOLD : r->c.flags & ~WC_BOLD); }
        if ((v = xa(x, "font-style")) != 0) { r->mask |= WM_ITALIC; r->c.flags = (u8)(is(v, "italic") || is(v, "oblique") ? r->c.flags | WC_ITALIC : r->c.flags & ~WC_ITALIC); }
        if ((v = xa(x, "text-underline-style")) != 0) { r->mask |= WM_UNDER; r->c.flags = (u8)(!is(v, "none") ? r->c.flags | WC_UNDER : r->c.flags & ~WC_UNDER); }
        if ((v = xa(x, "text-line-through-style")) != 0) { r->mask |= WM_STRIKE; r->c.flags = (u8)(!is(v, "none") ? r->c.flags | WC_STRIKE : r->c.flags & ~WC_STRIKE); }
        if ((v = xa(x, "color")) != 0) { r->mask |= WM_COL; r->c.col = wb_colour(v); if (r->c.col == 0x01000000u) r->c.col = 0; }
        if ((v = xa(x, "background-color")) != 0) { r->mask |= WM_HI; r->c.hi = is(v, "transparent") ? 0 : wb_colour(v); }
        if ((v = xa(x, "font-name")) != 0 && *v) {
            r->mask |= WM_FONT;
            snprintf(r->font, sizeof r->font, "%s", v);
            for (int i = 0; i < c->nface; i++) if (is(c->face[i].name, v)) strcpy(r->font, c->face[i].family);  /* (a face's name may be "Arial1": its family is the font) */
        }
        else if ((v = xa(x, "font-family")) != 0 && *v) {       /* (a font without a face of its own in the file) */
            while (*v == '\'' || *v == '"' || *v == ' ') v++;
            snprintf(r->font, sizeof r->font, "%s", v);
            char *q = r->font + strlen(r->font);
            while (q > r->font && (q[-1] == '\'' || q[-1] == '"' || q[-1] == ' ')) *--q = 0;
            if (r->font[0]) r->mask |= WM_FONT;
        }
        if ((v = xa(x, "text-position")) != 0) { r->mask |= WM_SUPER | WM_SUB; r->c.flags = (u8)((r->c.flags & ~(WC_SUPER | WC_SUB)) | (!strncmp(v, "super", 5) || (v[0] >= '1' && v[0] <= '9') ? WC_SUPER : !strncmp(v, "sub", 3) || v[0] == '-' ? WC_SUB : 0)); }
        if ((v = xa(x, "text-transform")) != 0 && !is(v, "none")) wb_left(c->b, WL_CAPS);
        if ((v = xa(x, "language")) != 0 && !c->content && !s->name[0] && s->para == 1) {     /* the default style's: the document's language */
            if (!strncmp(v, "sv", 2)) strcpy(c->d->su.lang, "sv"); else if (!strncmp(v, "en", 2)) strcpy(c->d->su.lang, "en");
        }
    } else if (is(el, "table-column-properties")) { s->colw = tw(xa(x, "column-width"), 1440); s->colw_set = 1; }
    else if (is(el, "table-cell-properties") && xa(x, "background-color")) wb_left(c->b, WL_BORDER);
}
static int list_kind(struct ox *c, int *level)
{
    int d = c->depth_list > 4 ? 4 : c->depth_list;
    *level = d - 1;
    for (int k = d - 1; k >= 0; k--) {
        if (!c->list_style[k][0]) continue;
        for (int i = 0; i < c->nls; i++) if (is(c->ls[i].name, c->list_style[k])) return c->ls[i].kind[d - 1] == 1 ? WL_BULLET : WL_NUMBER;
        break;
    }
    return WL_BULLET;
}
static int para_end(struct ox *c)
{
    struct ostyle *s = c->para_style >= 0 ? &c->st[c->para_style] : style_by(c, "Standard", 1);
    struct wpf f;
    memset(&f, 0, sizeof f);
    if (s) { resolve(c, s, 0); f = s->p.f; }
    if (!f.line) f.line = 100;
    if (c->depth_list > 0) {
        int lvl, k = list_kind(c, &lvl);
        f.list = (u8)k;
        f.level = (u8)lvl;
        if (!(s && (s->p.mask & WF_LEFT)) || 1) { f.left = 360; f.first = -360; }
    }
    if (c->deep_tbl) { f.flags &= (u8)~WP_PAGE; c->cells++; }
    return wb_para(c->b, s && s->doc >= 0 ? s->doc : 0, &f);
}
static int run_cs(struct ox *c)
{
    struct ostyle *s = c->para_style >= 0 ? &c->st[c->para_style] : style_by(c, "Standard", 1);
    struct rp r;
    memset(&r, 0, sizeof r);
    r.c.size = 24;
    strcpy(r.font, "Liberation Serif");
    if (s) { resolve(c, s, 0); rp_over(&r, &s->r); }
    for (int i = 0; i < c->nspan; i++) if (c->span[i] >= 0) { resolve(c, &c->st[c->span[i]], 0); rp_over(&r, &c->st[c->span[i]].r); }
    return wb_cs(c->b, &r);
}
static void put(struct ox *c, const char *s, int n)
{
    if (c->in_hf) { if (c->hfpart < 3) wb_hf_text(c->d->su.hf[c->hf + c->hfpart], (int)sizeof c->d->su.hf[0], s, n); return; }
    if (c->in_p && c->content) wb_text(c->b, s, n, run_cs(c));
}
/* the text between tags comes whole at the next tag: taken then */
static void flush(struct ox *c, struct xml *x)
{
    struct sb *t = x->to;
    if (t && t->n) { if (!c->drop) put(c, t->p, t->n); t->n = 0; }
}
static struct sb otext;
static void o_open(struct xml *x, const char *el)
{
    struct ox *c = x->u;
    struct wbuild *b = c->b;
    const char *v;
    flush(c, x);
    if (is(el, "font-face")) {
        const char *n = xa(x, "name"), *f = xa(x, "font-family");
        if (n && f && strlen(n) < 32 && c->nface < 40) {
            while (*f == '\'' || *f == '"' || *f == ' ') f++;
            strcpy(c->face[c->nface].name, n);
            snprintf(c->face[c->nface].family, 32, "%s", f);
            char *q = c->face[c->nface].family + strlen(c->face[c->nface].family);
            while (q > c->face[c->nface].family && (q[-1] == '\'' || q[-1] == '"' || q[-1] == ' ')) *--q = 0;
            if (q > c->face[c->nface].family) c->nface++;
        }
        return;
    }
    if (is(el, "header-style") || is(el, "footer-style")) { c->pl_hf = el[0] == 'h' ? 1 : 2; return; }
    if (is(el, "header-footer-properties") && c->curpl >= 0 && c->pl_hf) {
        int h = tw(xa(x, "min-height"), 0);     /* (LibreOffice's height of a header has its distance to the text in it) */
        c->pl[c->curpl].hf[c->pl_hf - 1] = h < 0 ? 0 : h > 7200 ? 7200 : h;
        return;
    }
    /* ---- styles (both files have some) ---- */
    if (is(el, "style") || is(el, "default-style")) {
        const char *fam = xa(x, "family"), *n = is(el, "style") ? xa(x, "name") : "";
        int para = fam && is(fam, "paragraph"), keep = fam && (para || is(fam, "text") || is(fam, "table-column"));
        c->cur = -1;
        if (!keep || !n || strlen(n) >= 48 || c->nst >= NSTY) return;
        if (c->nst >= c->cst) {
            int cap = c->cst ? c->cst * 2 : 32;
            struct ostyle *q = realloc(c->st, (unsigned)cap * sizeof *q);
            if (!q) { x->err = -ENOMEM; return; }
            c->st = q;
            c->cst = cap;
        }
        struct ostyle *s = &c->st[c->cur = c->nst++];
        memset(s, 0, sizeof *s);
        strcpy(s->name, n);
        s->para = (u8)(para ? 1 : is(fam, "text") ? 0 : 2);
        s->common = (u8)!c->content;
        s->doc = -1;
        if ((v = xa(x, "parent-style-name")) != 0) snprintf(s->parent, sizeof s->parent, "%s", v);
        if ((v = xa(x, "next-style-name")) != 0) snprintf(s->next, sizeof s->next, "%s", v);
        if ((v = xa(x, "list-style-name")) != 0) snprintf(s->list, sizeof s->list, "%s", v);
        if ((v = xa(x, "master-page-name")) != 0 && *v && c->content) { s->p.mask |= WF_PAGE; s->p.f.flags |= WP_PAGE; }
        if (para && s->common && n[0]) {
            char nm[48];
            const char *dn = xa(x, "display-name");
            name_plain(nm, sizeof nm, dn ? dn : n);
            int h = !strncmp(nm, "Heading ", 8) && !nm[9] ? nm[8] - '0' : 0;
            int kind = is(nm, "Standard") || is(nm, "Default Paragraph Style") || is(nm, "Text body") ? WSK_BODY : is(nm, "Title") ? WSK_TITLE : h >= 1 && h <= 3 ? WSK_H1 + h - 1 : is(nm, "List Paragraph") ? WSK_LIST : 0;
            if (is(nm, "Text body") && style_by(c, "Standard", 1)) kind = 0;
            nm[23] = 0;
            s->doc = (short)wb_style(b, kind == WSK_BODY ? "Body" : nm, kind);
        }
        return;
    }
    if (c->cur >= 0 && (is(el, "paragraph-properties") || is(el, "text-properties") || is(el, "tab-stops") || is(el, "tab-stop") || is(el, "table-column-properties") || is(el, "table-cell-properties"))) { props(c, x, el, &c->st[c->cur]); return; }
    if (is(el, "list-style")) { c->curls = -1; v = xa(x, "name"); if (v && strlen(v) < 32 && c->nls < NLS) { c->curls = c->nls++; strcpy(c->ls[c->curls].name, v); memset(c->ls[c->curls].kind, 1, 4); } return; }
    if (!strncmp(el, "list-level-style-", 17)) { int l = xa_int(x, "level", 1); if (c->curls >= 0 && l >= 1 && l <= 4) { c->ls[c->curls].kind[l - 1] = (u8)(is(el + 17, "bullet") ? 1 : 2); if (is(el + 17, "image")) wb_left(b, WL_NUMFMT); } return; }
    if (is(el, "page-layout")) { c->curpl = -1; v = xa(x, "name"); if (v && strlen(v) < 32 && c->npl < 8) { c->curpl = c->npl++; memset(&c->pl[c->curpl], 0, sizeof c->pl[0]); strcpy(c->pl[c->curpl].name, v); } return; }
    if (is(el, "page-layout-properties") && c->curpl >= 0 && !c->in_hf && !c->pl_hf) {
        static const char *const m[4] = { "margin-left", "margin-right", "margin-top", "margin-bottom" };
        int all = tw(xa(x, "margin"), -1);
        c->pl[c->curpl].w = tw(xa(x, "page-width"), 0); c->pl[c->curpl].h = tw(xa(x, "page-height"), 0);
        for (int i = 0; i < 4; i++) c->pl[c->curpl].m[i] = tw(xa_n(x, m[i], (int)strlen(m[i])), all < 0 ? 1134 : all);
        v = xa(x, "print-orientation");
        c->pl[c->curpl].land = v && is(v, "landscape");
        c->pl[c->curpl].set = 1;
        return;
    }
    if (is(el, "columns") && xa_int(x, "column-count", 1) > 1) { wb_left(b, WL_COLUMNS); return; }
    if (is(el, "master-page")) { v = xa(x, "page-layout-name"); if (v && !c->master_pl[0]) snprintf(c->master_pl, sizeof c->master_pl, "%s", v); else if (c->master_pl[0]) x->skip = x->depth; return; }   /* (the first master page is the document's) */
    if (!c->content && (is(el, "header") || is(el, "footer"))) { c->in_hf = 1; c->hf = el[0] == 'f' ? 3 : 0; c->hfpart = 0; c->in_p = 0; return; }
    if (is(el, "header-left") || is(el, "footer-left") || is(el, "header-first") || is(el, "footer-first")) { x->skip = x->depth; return; }
    /* ---- the text ---- */
    if (c->in_hf) {
        if (is(el, "p")) { if (c->in_p++) { if (c->d->su.hf[c->hf][0] || c->d->su.hf[c->hf + 1][0] || c->d->su.hf[c->hf + 2][0]) wb_left(b, WL_HFRICH); c->hfpart = 3; } x->to = &otext; otext.n = 0; }
        else if (is(el, "tab")) { if (c->hfpart < 3) c->hfpart++; }
        else if (is(el, "s")) put(c, " ", 1);
        else if (is(el, "page-number")) { put(c, "&P", 2); c->drop = 1; }
        else if (is(el, "page-count")) { put(c, "&N", 2); c->drop = 1; }
        else if (is(el, "date") || is(el, "time")) { put(c, "&D", 2); c->drop = 1; }
        else if (is(el, "frame") || is(el, "table")) { wb_left(b, WL_HFRICH); x->skip = x->depth; }
        return;
    }
    if (!c->content) return;
    if (is(el, "p") || is(el, "h")) {
        if (c->in_p) { wb_left(b, WL_SHAPE); x->skip = x->depth; return; }   /* (a paragraph inside one: a frame's text) */
        struct ostyle *s = style_by(c, xa(x, "style-name"), 1);
        c->in_p = 1;
        c->para_style = s ? (int)(s - c->st) : -1;
        c->nspan = 0;
        x->to = &otext;
        otext.n = 0;
    } else if (is(el, "span")) { struct ostyle *s = style_by(c, xa(x, "style-name"), 0); if (c->nspan < 16) c->span[c->nspan++] = s ? (int)(s - c->st) : -1; else x->skip = 0; }
    else if (is(el, "tab")) put(c, "\t", 1);
    else if (is(el, "line-break")) { char k = WD_BREAK; put(c, &k, 1); }
    else if (is(el, "s")) { int n = xa_int(x, "c", 1); for (int i = 0; i < n && i < 200; i++) put(c, " ", 1); }
    else if (is(el, "list")) {
        v = xa(x, "style-name");
        if (c->depth_list < 4) snprintf(c->list_style[c->depth_list], 32, "%s", v ? v : "");
        c->depth_list++;
    } else if (is(el, "frame")) { c->fw = tw(xa(x, "width"), 0); c->fh = tw(xa(x, "height"), 0); v = xa(x, "anchor-type"); c->as_char = v && is(v, "as-char"); c->in_frame++; }
    else if (is(el, "image")) {
        v = xa(x, "href");
        int cs = v && c->in_p ? wb_picture(b, v[0] == '.' && v[1] == '/' ? v + 2 : v, c->fw, c->fh) : -1;
        if (cs >= 0) { wb_text(b, "\xEF\xBF\xBC", 3, cs); if (!c->as_char) wb_left(b, WL_FLOAT); }
        else wb_left(b, WL_PICKIND);
        x->skip = x->depth;
    } else if (is(el, "text-box") || is(el, "custom-shape") || is(el, "line") || is(el, "rect") || is(el, "g") || is(el, "object")) { wb_left(b, is(el, "object") ? WL_MATH : WL_SHAPE); x->skip = x->depth; }
    else if (is(el, "note")) { wb_left(b, WL_FOOTNOTE); x->skip = x->depth; }
    else if (is(el, "annotation") || is(el, "annotation-end")) { wb_left(b, WL_COMMENT); x->skip = x->depth; }
    else if (is(el, "tracked-changes")) { wb_left(b, WL_CHANGES); x->skip = x->depth; }
    else if (is(el, "a")) wb_left(b, WL_LINK);
    else if (is(el, "table-of-content")) wb_left(b, WL_TOC);
    else if (is(el, "index-title-template") || is(el, "table-of-content-source")) x->skip = x->depth;
    else if (is(el, "page-number") || is(el, "page-count") || is(el, "date") || is(el, "time") || is(el, "author-name") || is(el, "title") || is(el, "file-name")) { if (c->in_p) wb_left(b, WL_FIELD); }
    else if (is(el, "section")) { }
    else if (is(el, "table")) {
        if (c->deep_tbl++) wb_left(b, WL_NEST);
        else { c->ncolw = 0; c->row = -1; b->tb = 0; }
    } else if (is(el, "table-column") && c->deep_tbl == 1) {
        struct ostyle *s = style_by(c, xa(x, "style-name"), 2);
        int n = xa_int(x, "number-columns-repeated", 1), w = s && s->colw_set ? s->colw : 0;
        for (int i = 0; i < n && c->ncolw < 63; i++) c->colw[c->ncolw++] = (u16)(w < 200 ? 0 : w > 20000 ? 20000 : w);
    } else if (is(el, "table-row") && c->deep_tbl == 1) {
        if (c->row < 0 && c->ncolw) {
            int unset = 0, used = 0, room = c->d->su.pw - c->d->su.ml - c->d->su.mr;
            for (int i = 0; i < c->ncolw; i++) { if (!c->colw[i]) unset++; else used += c->colw[i]; }
            for (int i = 0; i < c->ncolw; i++) if (!c->colw[i]) c->colw[i] = (u16)((room - used) / unset < 400 ? 400 : (room - used) / unset);
            int id = wd_table_new(c->d, c->ncolw, c->colw);
            b->tb = id > 0 ? id : 0;
        }
        if (c->row < 255) c->row++; else b->tb = 0;
        c->col = -1;
    } else if ((is(el, "table-cell") || is(el, "covered-table-cell")) && c->deep_tbl == 1) {
        c->col++;
        c->cells = 0;
        b->row = c->row;
        b->col = c->col < c->ncolw ? c->col : c->ncolw - 1;
        if (xa_int(x, "number-columns-spanned", 1) > 1 || xa_int(x, "number-rows-spanned", 1) > 1 || el[0] == 'c') wb_left(b, WL_MERGE);
    }
}
static void o_close(struct xml *x, const char *el)
{
    struct ox *c = x->u;
    flush(c, x);
    if (c->drop && (is(el, "page-number") || is(el, "page-count") || is(el, "date") || is(el, "time"))) { c->drop = 0; return; }
    if (is(el, "header-style") || is(el, "footer-style")) { c->pl_hf = 0; return; }
    if (is(el, "style") || is(el, "default-style")) { c->cur = -1; return; }
    if (is(el, "list-style")) { c->curls = -1; return; }
    if (is(el, "page-layout")) { c->curpl = -1; return; }
    if (c->in_hf) {
        if (is(el, "header") || is(el, "footer")) { c->in_hf = 0; c->in_p = 0; x->to = 0; }
        return;
    }
    if (!c->content) return;
    if (is(el, "p") || is(el, "h")) {
        if (!c->in_p) return;
        c->in_p = 0;
        x->to = 0;
        if (para_end(c)) x->err = -ENOMEM;
    } else if (is(el, "span")) { if (c->nspan > 0) c->nspan--; }
    else if (is(el, "list")) { if (c->depth_list > 0) c->depth_list--; }
    else if (is(el, "frame")) { if (c->in_frame > 0) c->in_frame--; }
    else if ((is(el, "table-cell") || is(el, "covered-table-cell")) && c->deep_tbl == 1) {
        if (!c->cells) { c->para_style = -1; if (para_end(c)) x->err = -ENOMEM; }
    } else if (is(el, "table-row") && c->deep_tbl == 1) {
        for (int k = c->col + 1; k < c->ncolw && c->b->tb; k++) { c->b->col = k; c->para_style = -1; if (para_end(c)) x->err = -ENOMEM; }
    } else if (is(el, "table")) { if (c->deep_tbl > 0 && !--c->deep_tbl) c->b->tb = 0; }
}
static void styles_done(struct ox *c)
{
    struct wdoc *d = c->d;
    for (int i = 0; i < c->nst; i++) {
        struct ostyle *s = &c->st[i];
        if (s->para != 1 || !s->common || s->doc < 0 || !s->name[0]) continue;
        resolve(c, s, 0);
        struct rp r;
        memset(&r, 0, sizeof r);
        r.c.size = 24;
        strcpy(r.font, "Liberation Serif");
        rp_over(&r, &s->r);
        struct wpf f = s->p.f;
        if (!f.line) f.line = 100;
        if (d->st[s->doc].kind == WSK_LIST) { f.list = WL_BULLET; f.left = 360; f.first = -360; }
        int pf = wd_pf(d, &f);
        d->st[s->doc].cs = (u16)wb_cs(c->b, &r);
        d->st[s->doc].pf = (u16)(pf < 0 ? 0 : pf);
    }
    for (int i = 0; i < c->nst; i++) {
        struct ostyle *s = &c->st[i], *n = s->next[0] ? style_by(c, s->next, 1) : 0;
        if (s->para == 1 && s->common && s->doc >= 0 && n && n->doc >= 0) d->st[s->doc].next = (u8)n->doc;
    }
    for (int i = 0; i < c->npl; i++)
        if (c->pl[i].set && (is(c->pl[i].name, c->master_pl) || (!c->master_pl[0] && !i)) && c->pl[i].w >= 1440 && c->pl[i].w <= 31680 && c->pl[i].h >= 1440 && c->pl[i].h <= 31680) {
            struct wsetup *s = &d->su;
            s->pw = c->pl[i].w; s->ph = c->pl[i].h; s->landscape = (u8)c->pl[i].land;
            s->ml = c->pl[i].m[0]; s->mr = c->pl[i].m[1]; s->mt = c->pl[i].m[2]; s->mb = c->pl[i].m[3];
            int *m[4] = { &s->ml, &s->mr, &s->mt, &s->mb };
            for (int k = 0; k < 4; k++) if (*m[k] < 0 || *m[k] > 14400) *m[k] = 1134;
            if (s->ml + s->mr > s->pw - 720) s->ml = s->mr = 720;
            if (s->mt + s->mb > s->ph - 720) s->mt = s->mb = 720;
            /* a header stands between the page's margin and the text: the text's margin is both */
            if (c->pl[i].hf[0]) { s->hd = s->mt; s->mt += c->pl[i].hf[0]; } else s->hd = (s->mt + 1) / 2;
            if (c->pl[i].hf[1]) { s->fd = s->mb; s->mb += c->pl[i].hf[1]; } else s->fd = (s->mb + 1) / 2;
        }
}
int odt_read(struct wbuild *b)
{
    static struct xml x;
    struct ox *c = calloc(1, sizeof *c);
    int r = -ENOMEM;
    if (!c) return r;
    c->b = b;
    c->d = b->d;
    c->ls = calloc(NLS, sizeof *c->ls);
    if (!c->ls) goto out;
    c->cur = c->curls = c->curpl = -1;
    memset(&x, 0, sizeof x);
    x.open = o_open;
    x.close = o_close;
    x.strip = 1;
    x.u = c;
    otext.n = 0;
    r = zi_xml(&b->z, "styles.xml", &x);
    if (r && r != -ENOENT) goto out;
    styles_done(c);
    c->content = 1;
    c->cur = c->curls = c->curpl = -1;
    c->in_hf = c->in_p = 0;
    c->para_style = -1;
    r = zi_xml(&b->z, "content.xml", &x);
    if (!r && otext.err) r = -ENOMEM;
out:
    sb_free(&otext);
    free(c->st); free(c->ls);
    free(c);
    return r;
}

/* ================================================================ written */
static void len(struct zout *o, const char *attr, int twips)
{
    int a = twips < 0 ? -twips : twips;
    zo_f(o, " %s=\"%s%d.%02dpt\"", attr, twips < 0 ? "-" : "", a / 20, a % 20 * 5);     /* (a twip is 0.05 point: exact) */
}
static void sname(struct zout *o, const struct wstyle *s)       /* a style's name as a file's: no spaces */
{
    static const char *const w[] = { 0, "Standard", "Title", "Heading_20_1", "Heading_20_2", "Heading_20_3", "List_20_Paragraph" };
    if (s->kind >= WSK_BODY && s->kind <= WSK_LIST) { zo_s(o, w[s->kind]); return; }
    for (const char *p = s->name; *p; p++) {
        if ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z')) zo_put(o, p, 1);
        else zo_f(o, "_%02x_", (u8)*p);
    }
}
static void tprops(struct zout *o, const struct wdoc *d, const struct wcs *c)
{
    const char *f = wf_face(d, c->font);
    zo_s(o, "<style:text-properties style:font-name=\""); wf_esc(o, f, (int)strlen(f));
    zo_f(o, "\" fo:font-size=\"%d%spt\" style:font-size-asian=\"%d%spt\" style:font-size-complex=\"%d%spt\"", c->size / 2, c->size & 1 ? ".5" : "", c->size / 2, c->size & 1 ? ".5" : "", c->size / 2, c->size & 1 ? ".5" : "");
    zo_3(o, " fo:font-weight=\"", c->flags & WC_BOLD ? "bold" : "normal", "\""); zo_3(o, " style:font-weight-asian=\"", c->flags & WC_BOLD ? "bold" : "normal", "\"");
    zo_3(o, " fo:font-style=\"", c->flags & WC_ITALIC ? "italic" : "normal", "\"");
    zo_3(o, " style:text-underline-style=\"", c->flags & WC_UNDER ? "solid" : "none", "\"");
    if (c->flags & WC_UNDER) zo_s(o, " style:text-underline-width=\"auto\" style:text-underline-color=\"font-color\"");
    zo_3(o, " style:text-line-through-style=\"", c->flags & WC_STRIKE ? "solid" : "none", "\"");
    if (c->col) zo_f(o, " fo:color=\"#%06x\"", c->col & 0xFFFFFF); else zo_s(o, " style:use-window-font-color=\"true\"");
    if (c->hi) zo_f(o, " fo:background-color=\"#%06x\"", c->hi & 0xFFFFFF); else zo_s(o, " fo:background-color=\"transparent\"");
    zo_3(o, " style:text-position=\"", c->flags & WC_SUPER ? "super 58%" : c->flags & WC_SUB ? "sub 58%" : "0% 100%", "\"/>");
}
static void pprops(struct zout *o, const struct wpf *f)
{
    static const char *const al[] = { "start", "center", "end", "justify" };
    zo_3(o, "<style:paragraph-properties fo:text-align=\"", al[f->align & 3], "\"");
    if (!f->list) { len(o, "fo:margin-left", f->left); len(o, "fo:text-indent", f->first); }   /* (a list's indents are its list style's) */
    len(o, "fo:margin-right", f->right);
    len(o, "fo:margin-top", f->before); len(o, "fo:margin-bottom", f->after);
    zo_f(o, " fo:line-height=\"%d%%\" fo:break-before=\"%s\" fo:keep-with-next=\"%s\"", f->line, f->flags & WP_PAGE ? "page" : "auto", f->flags & WP_KEEP ? "always" : "auto");
    if (!f->ntab) { zo_s(o, "/>"); return; }
    zo_s(o, "><style:tab-stops>");
    for (int i = 0; i < f->ntab; i++) { zo_s(o, "<style:tab-stop"); len(o, "style:position", (f->tab[i] & 0x3FFF) - (f->list ? 0 : f->left)); zo_s(o, "/>"); }
    zo_s(o, "</style:tab-stops></style:paragraph-properties>");
}
#define ONS "xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" " \
    "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" " \
    "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" " \
    "xmlns:xlink=\"http://www.w3.org/1999/xlink\" xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" office:version=\"1.3\""
static void fonts_out(struct zout *o, const struct wdoc *d)
{
    zo_s(o, "<office:font-face-decls>");
    for (int i = 0; i < d->nfont; i++) {
        const char *f = wf_face(d, i);
        zo_s(o, "<style:font-face style:name=\""); wf_esc(o, f, (int)strlen(f)); zo_s(o, "\" svg:font-family=\"&apos;"); wf_esc(o, f, (int)strlen(f)); zo_s(o, "&apos;\"/>");
    }
    zo_s(o, "</office:font-face-decls>");
}
static void hf_out(struct zout *o, const struct wdoc *d, int k)
{
    zo_3(o, "<style:", k ? "footer" : "header", "><text:p text:style-name=\"HeaderFooter\">");
    for (int i = 0; i < 3; i++) {
        const char *s = d->su.hf[k * 3 + i];
        if (i && (s[0] || (i == 1 && d->su.hf[k * 3 + 2][0]))) zo_s(o, "<text:tab/>");
        while (*s) {
            const char *e = s;
            while (*e && !(e[0] == '&' && (e[1] == 'P' || e[1] == 'N' || e[1] == 'D'))) e++;
            wf_esc(o, s, (int)(e - s));
            if (*e) { zo_s(o, e[1] == 'P' ? "<text:page-number text:select-page=\"current\">1</text:page-number>" : e[1] == 'N' ? "<text:page-count>1</text:page-count>" : "<text:date/>"); e += 2; }
            s = e;
        }
    }
    zo_3(o, "</text:p></style:", k ? "footer" : "header", ">");
}
int odt_write(struct wfilejob *j, struct zout *o)
{
    const struct wdoc *d = j->d;
    int hdr = d->su.hf[0][0] || d->su.hf[1][0] || d->su.hf[2][0], ftr = d->su.hf[3][0] || d->su.hf[4][0] || d->su.hf[5][0];
    int colw = d->su.pw - d->su.ml - d->su.mr;
    zo_begin(o, "mimetype", 1); zo_s(o, "application/vnd.oasis.opendocument.text"); zo_end(o);
    zo_begin(o, "META-INF/manifest.xml", 0);
    zo_s(o, XMLHEAD "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" manifest:version=\"1.3\">"
            "<manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.3\" manifest:media-type=\"application/vnd.oasis.opendocument.text\"/>"
            "<manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/><manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/>");
    for (int i = 0; i < d->nobj; i++) if (wf_obj_kind(&d->obj[i])) zo_f(o, "<manifest:file-entry manifest:full-path=\"Pictures/%d.%s\" manifest:media-type=\"image/%s\"/>", i + 1, wf_obj_kind(&d->obj[i]) == 1 ? "png" : "jpg", wf_obj_kind(&d->obj[i]) == 1 ? "png" : "jpeg");
    zo_s(o, "</manifest:manifest>");
    zo_end(o);
    /* ---- the named styles, the paper, header and footer ---- */
    zo_begin(o, "styles.xml", 0);
    zo_s(o, XMLHEAD "<office:document-styles " ONS ">");
    fonts_out(o, d);
    zo_s(o, "<office:styles><style:default-style style:family=\"paragraph\">");
    pprops(o, &d->pf[d->st[0].pf]);
    zo_s(o, "<style:text-properties fo:language=\""); zo_s(o, !strcmp(d->su.lang, "sv") ? "sv\" fo:country=\"SE\"/>" : "en\" fo:country=\"US\"/>");
    zo_s(o, "</style:default-style>");
    for (int i = 0; i < d->nst; i++) {
        const struct wstyle *s = &d->st[i];
        zo_s(o, "<style:style style:name=\""); sname(o, s); zo_s(o, "\" style:display-name=\""); wf_esc(o, s->kind == WSK_BODY ? "Standard" : s->name, (int)strlen(s->kind == WSK_BODY ? "Standard" : s->name));
        zo_s(o, "\" style:family=\"paragraph\"");
        if (i) zo_s(o, " style:parent-style-name=\"Standard\"");
        zo_s(o, " style:next-style-name=\""); sname(o, &d->st[s->next < d->nst ? s->next : i]); zo_s(o, "\"");
        if (s->kind >= WSK_H1 && s->kind <= WSK_H3) zo_d(o, " style:default-outline-level=\"", s->kind - WSK_H1 + 1, "\"");
        zo_s(o, ">");
        pprops(o, &d->pf[s->pf]);
        tprops(o, d, &d->cs[s->cs]);
        zo_s(o, "</style:style>");
    }
    zo_s(o, "<style:style style:name=\"HeaderFooter\" style:family=\"paragraph\" style:parent-style-name=\"Standard\"><style:paragraph-properties><style:tab-stops><style:tab-stop style:type=\"center\"");
    len(o, "style:position", colw / 2); zo_s(o, "/><style:tab-stop style:type=\"right\""); len(o, "style:position", colw);
    zo_s(o, "/></style:tab-stops></style:paragraph-properties></style:style>");
    for (int k = 0; k < 2; k++) {
        zo_3(o, "<text:list-style style:name=\"", k ? "LN" : "LB", "\">");
        for (int l = 1; l <= 4; l++) {
            if (!k) zo_f(o, "<text:list-level-style-bullet text:level=\"%d\" text:bullet-char=\"%s\">", l, l == 1 ? "\xE2\x80\xA2" : "\xE2\x80\x93");
            else zo_f(o, "<text:list-level-style-number text:level=\"%d\" style:num-suffix=\".\" style:num-format=\"%s\">", l, l == 2 ? "a" : "1");
            zo_s(o, "<style:list-level-properties text:list-level-position-and-space-mode=\"label-alignment\"><style:list-level-label-alignment text:label-followed-by=\"listtab\"");
            len(o, "text:list-tab-stop-position", 360 * l); len(o, "fo:text-indent", -360); len(o, "fo:margin-left", 360 * l);
            zo_3(o, "/></style:list-level-properties></text:list-level-style-", k ? "number" : "bullet", ">");
        }
        zo_s(o, "</text:list-style>");
    }
    zo_s(o, "</office:styles><office:automatic-styles><style:page-layout style:name=\"pm1\"><style:page-layout-properties");
    len(o, "fo:page-width", d->su.pw); len(o, "fo:page-height", d->su.ph);
    zo_3(o, " style:print-orientation=\"", d->su.landscape ? "landscape" : "portrait", "\"");
    len(o, "fo:margin-left", d->su.ml); len(o, "fo:margin-right", d->su.mr);
    /* a header stands in the top margin: the page's own margin is its distance, the rest the header's room */
    len(o, "fo:margin-top", hdr ? d->su.hd : d->su.mt); len(o, "fo:margin-bottom", ftr ? d->su.fd : d->su.mb);
    zo_s(o, "/>");
    if (hdr) { zo_s(o, "<style:header-style><style:header-footer-properties"); len(o, "fo:min-height", d->su.mt - d->su.hd > 0 ? d->su.mt - d->su.hd : 0); zo_s(o, " fo:margin-bottom=\"0in\"/></style:header-style>"); }
    if (ftr) { zo_s(o, "<style:footer-style><style:header-footer-properties"); len(o, "fo:min-height", d->su.mb - d->su.fd > 0 ? d->su.mb - d->su.fd : 0); zo_s(o, " fo:margin-top=\"0in\"/></style:footer-style>"); }
    zo_s(o, "</style:page-layout></office:automatic-styles><office:master-styles><style:master-page style:name=\"Standard\" style:page-layout-name=\"pm1\">");
    if (hdr) hf_out(o, d, 0);
    if (ftr) hf_out(o, d, 1);
    zo_s(o, "</style:master-page></office:master-styles></office:document-styles>");
    zo_end(o);
    /* ---- the text ---- */
    zo_begin(o, "content.xml", 0);
    zo_s(o, XMLHEAD "<office:document-content " ONS ">");
    fonts_out(o, d);
    zo_s(o, "<office:automatic-styles>");
    /* a paragraph's own format as a style P<format>_<style>, a run's looks as T<looks>: each written once */
    u8 *seen_c = calloc((unsigned)d->ncs + 1, 1);
    unsigned *seen_p = calloc((unsigned)d->np + 1, sizeof *seen_p);
    int nseen = 0;
    if (!seen_c || !seen_p) { free(seen_c); free(seen_p); return -ENOMEM; }
    for (int i = 0; i < d->np; i++) {
        const struct wpara *p = d->p[i];
        unsigned key = (unsigned)p->pf << 8 | p->ps;
        int k = 0;
        while (k < nseen && seen_p[k] != key) k++;
        if (k == nseen) {
            seen_p[nseen++] = key;
            zo_f(o, "<style:style style:name=\"P%d_%d\" style:family=\"paragraph\" style:parent-style-name=\"", p->pf, p->ps);
            sname(o, &d->st[p->ps]);
            zo_s(o, "\">");
            pprops(o, &d->pf[p->pf]);
            zo_s(o, "</style:style>");
        }
        for (int r = 0; r < p->nr; r++) {
            int cs = p->r[r].cs;
            if (seen_c[cs] || (d->cs[cs].flags & WC_OBJ)) continue;
            seen_c[cs] = 1;
            zo_d(o, "<style:style style:name=\"T", cs, "\" style:family=\"text\">");
            tprops(o, d, &d->cs[cs]);
            zo_s(o, "</style:style>");
        }
    }
    free(seen_c); free(seen_p);
    for (int i = 0; i < d->ntab; i++) {
        int w = 0;
        for (int k = 0; k < d->tab[i].ncol; k++) w += d->tab[i].colw[k];
        zo_d(o, "<style:style style:name=\"Tb", d->tab[i].id, "\" style:family=\"table\"><style:table-properties"); len(o, "style:width", w); zo_s(o, " table:align=\"left\"/></style:style>");
        for (int k = 0; k < d->tab[i].ncol; k++) { zo_f(o, "<style:style style:name=\"Tb%d.%d\" style:family=\"table-column\"><style:table-column-properties", d->tab[i].id, k); len(o, "style:column-width", d->tab[i].colw[k]); zo_s(o, "/></style:style>"); }
    }
    zo_s(o, "<style:style style:name=\"Cell\" style:family=\"table-cell\"><style:table-cell-properties fo:padding=\"0.0694in\" fo:border=\"0.5pt solid #000000\"/></style:style>"
            "<style:style style:name=\"Pic\" style:family=\"graphic\"><style:graphic-properties style:vertical-pos=\"top\" style:vertical-rel=\"baseline\"/></style:style>"
            "</office:automatic-styles><office:body><office:text>");
    int depth = 0, kind = 0, in_tbl = 0, in_row = -1, in_col = -1;
    for (int i = 0; i < d->np; i++) {
        const struct wpara *p = d->p[i];
        const struct wpf *f = &d->pf[p->pf];
        const struct wtable *t = p->tb ? wd_table((struct wdoc *)d, p->tb) : 0;
        int want = f->list && !t ? f->level + 1 : 0;
        if (j->step && !(i & 255)) j->step(i * 100 / d->np);
        if (depth && (!want || f->list != kind || (f->list == WL_NUMBER && f->level == 0 && p->num == 1))) { while (depth) { zo_s(o, "</text:list-item></text:list>"); depth--; } }
        if (in_tbl && (!t || p->tb != in_tbl || p->row != in_row || p->col != in_col)) {
            zo_s(o, "</table:table-cell>");
            if (!t || p->tb != in_tbl || p->row != in_row) zo_s(o, "</table:table-row>");
            if (!t || p->tb != in_tbl) { zo_s(o, "</table:table>"); in_tbl = 0; }
        }
        if (t) {
            if (!in_tbl) {
                zo_f(o, "<table:table table:name=\"Table%d\" table:style-name=\"Tb%d\">", t->id, t->id);
                for (int k = 0; k < t->ncol; k++) zo_f(o, "<table:table-column table:style-name=\"Tb%d.%d\"/>", t->id, k);
                in_row = -1;
            }
            if (!in_tbl || p->row != in_row) { zo_s(o, "<table:table-row>"); in_col = -1; }
            if (!in_tbl || p->row != in_row || p->col != in_col) zo_s(o, "<table:table-cell table:style-name=\"Cell\" office:value-type=\"string\">");
            in_tbl = p->tb; in_row = p->row; in_col = p->col;
        }
        if (want) {
            while (depth > want) { zo_s(o, "</text:list-item></text:list>"); depth--; }
            if (depth == want) zo_s(o, "</text:list-item><text:list-item>");
            while (depth < want) { if (!depth) zo_3(o, "<text:list text:style-name=\"", f->list == WL_BULLET ? "LB" : "LN", "\"><text:list-item>"); else zo_s(o, "<text:list><text:list-item>"); depth++; }
            kind = f->list;
        }
        int head = d->st[p->ps].kind >= WSK_H1 && d->st[p->ps].kind <= WSK_H3 ? d->st[p->ps].kind - WSK_H1 + 1 : 0;
        if (head) zo_f(o, "<text:h text:style-name=\"P%d_%d\" text:outline-level=\"%d\">", p->pf, p->ps, head);
        else zo_f(o, "<text:p text:style-name=\"P%d_%d\">", p->pf, p->ps);
        for (int r = 0; r < p->nr; r++) {
            const struct wcs *c = &d->cs[p->r[r].cs];
            int at = p->r[r].at, e = r + 1 < p->nr ? p->r[r + 1].at : p->n;
            if (c->flags & WC_OBJ) {
                const struct wobj *ob = c->col >= 1 && c->col <= (unsigned)d->nobj ? &d->obj[c->col - 1] : 0;
                if (!ob || !wf_obj_kind(ob)) { j->left |= 1u << WL_PICKIND; continue; }
                zo_f(o, "<draw:frame draw:style-name=\"Pic\" draw:name=\"Picture%d\" text:anchor-type=\"as-char\" draw:z-index=\"0\"", i);
                len(o, "svg:width", ob->w); len(o, "svg:height", ob->h);
                zo_f(o, "><draw:image xlink:href=\"Pictures/%u.%s\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\"/></draw:frame>", c->col, wf_obj_kind(ob) == 1 ? "png" : "jpg");
                continue;
            }
            zo_d(o, "<text:span text:style-name=\"T", p->r[r].cs, "\">");
            while (at < e) {
                int k = at;
                while (k < e && p->t[k] != '\t' && (u8)p->t[k] != WD_BREAK && !(p->t[k] == ' ' && (k == 0 || p->t[k - 1] == ' ' || k + 1 == p->n))) k++;
                wf_esc(o, p->t + at, k - at);
                if (k < e) {
                    if (p->t[k] == ' ') { int n = 1; while (k + n < e && p->t[k + n] == ' ') n++; zo_d(o, "<text:s text:c=\"", n, "\"/>"); k += n - 1; }
                    else zo_s(o, p->t[k] == '\t' ? "<text:tab/>" : "<text:line-break/>");
                }
                at = k + (k < e);
            }
            zo_s(o, "</text:span>");
        }
        zo_s(o, head ? "</text:h>" : "</text:p>");
    }
    while (depth) { zo_s(o, "</text:list-item></text:list>"); depth--; }
    if (in_tbl) zo_s(o, "</table:table-cell></table:table-row></table:table>");
    zo_s(o, "</office:text></office:body></office:document-content>");
    zo_end(o);
    for (int i = 0; i < d->nobj; i++) {
        char n[40];
        int k = wf_obj_kind(&d->obj[i]);
        if (!k) continue;
        snprintf(n, sizeof n, "Pictures/%d.%s", i + 1, k == 1 ? "png" : "jpg");
        zo_begin(o, n, 1);
        zo_put(o, (const char *)d->obj[i].data, (int)d->obj[i].len);
        zo_end(o);
    }
    return o->err;
}
