/* SPDX-License-Identifier: GPL-2.0-only */
/* Word's .docx for zenith-write (wfile.h, wfint.h; DESIGN D127, docs/d127-office.md 17.5, 18): Office Open XML read in
 * one pass a member (styles, numbering, the document, a header and a footer) and written. What the document model has no
 * place for is counted (WL_*) and said, never guessed at. */
#include "wfint.h"

/* ================================================================ read */
#define NSTY 200
#define NNUM 400
#define NREL 300
struct xstyle { char id[40], based[40], next[40]; struct rp r; struct pp p; short doc, num, lvl; u8 para, done; };
struct dx {
    struct wbuild *b;
    struct wdoc *d;
    int mode;                           /* M_* */
    struct sb text;                     /* a w:t's */
    /* styles */
    struct xstyle *st; int nst, cur;
    struct rp rdef; struct pp pdef;
    /* numbering: each abstract list's kinds by level, each list's abstract one */
    struct { int id; u8 fmt[4]; } *abs; int nabs, curabs, curlvl;
    struct { int id, abs; } *num; int nnum, curnum;
    /* relations: an id's file */
    struct { char id[20], target[100]; } *rel; int nrel;
    /* the paragraph and run being read */
    struct pp ppr; struct rp rpr;
    int pstyle, rstyle, numid, ilvl;
    int in_p, in_ppr, in_rpr, in_r, in_tabs;
    int page_next;                      /* the next paragraph begins a page */
    int field;                          /* inside a field's instruction */
    char instr[40];
    int deep_tbl, cells;                /* tables inside each other; the cell's paragraphs so far */
    u16 grid[64]; int ngrid, row, col;
    int pb_only;                        /* the paragraph is a page break and nothing else */
    int ex_w, ex_h, anchored;           /* a drawing's size (twips) */
    char hdr[20], ftr[20];              /* the section's default header and footer (ids) */
    char theme[2][32];                  /* the theme's fonts: for text, for headings */
    int theme_at;
    int hf, hfpart, hfpara;             /* reading one: 0 the header, 3 the footer; the part (0-2) text goes to */
    int sect_seen;
};
enum { M_RELS, M_STYLES, M_NUM, M_DOC, M_HF, M_THEME };
static int is(const char *a, const char *b) { return !strcmp(a, b); }
static int on(struct xml *x) { const char *v = xa(x, "val"); return !v || xa_yes(v, 1); }       /* <w:b/> and <w:b w:val="1"/> */
static int twips(const char *s, int none) { return s ? xa_num(s, none) : none; }

static struct xstyle *style_by(struct dx *c, const char *id)
{
    for (int i = 0; id && i < c->nst; i++) if (is(c->st[i].id, id)) return &c->st[i];
    return 0;
}
/* a run property element into r */
static void rprop(struct dx *c, struct xml *x, const char *el, struct rp *r)
{
    const char *v = xa(x, "val");
    if (is(el, "b")) { r->mask |= WM_BOLD; r->c.flags = (u8)(on(x) ? r->c.flags | WC_BOLD : r->c.flags & ~WC_BOLD); }
    else if (is(el, "i")) { r->mask |= WM_ITALIC; r->c.flags = (u8)(on(x) ? r->c.flags | WC_ITALIC : r->c.flags & ~WC_ITALIC); }
    else if (is(el, "strike") || is(el, "dstrike")) { r->mask |= WM_STRIKE; r->c.flags = (u8)(on(x) ? r->c.flags | WC_STRIKE : r->c.flags & ~WC_STRIKE); }
    else if (is(el, "u")) { r->mask |= WM_UNDER; r->c.flags = (u8)(v && !is(v, "none") ? r->c.flags | WC_UNDER : r->c.flags & ~WC_UNDER); }
    else if (is(el, "sz") && v) { int s = xa_num(v, 0); if (s >= 2 && s <= 800) { r->mask |= WM_SIZE; r->c.size = (u16)s; } }
    else if (is(el, "color") && v) { r->mask |= WM_COL; r->c.col = wb_colour(v); }
    else if (is(el, "rFonts")) {
        const char *f = xa(x, "ascii"), *th = xa(x, "asciiTheme");
        if (!f) f = xa(x, "hAnsi");
        if (!f && th) f = c->theme[!strncmp(th, "major", 5)];   /* (the theme's font: nearly every file of Word's names its fonts so) */
        if (f && *f) { r->mask |= WM_FONT; snprintf(r->font, sizeof r->font, "%s", f); }
    } else if (is(el, "lang") && v && c->mode == M_STYLES && c->cur == -2) {    /* the document's language: the spelling's */
        if (!strncmp(v, "sv", 2)) strcpy(c->d->su.lang, "sv"); else if (!strncmp(v, "en", 2)) strcpy(c->d->su.lang, "en");
    } else if (is(el, "highlight") && v) {
        static const struct { const char *n; unsigned c; } H[] = { { "yellow", 0xFFFF00 }, { "green", 0x00FF00 }, { "cyan", 0x00FFFF }, { "magenta", 0xFF00FF }, { "blue", 0x0000FF },
            { "red", 0xFF0000 }, { "darkBlue", 0x000080 }, { "darkCyan", 0x008080 }, { "darkGreen", 0x008000 }, { "darkMagenta", 0x800080 }, { "darkRed", 0x800000 }, { "darkYellow", 0x808000 },
            { "darkGray", 0x808080 }, { "lightGray", 0xC0C0C0 }, { "black", 0x000000 } };
        r->mask |= WM_HI;
        r->c.hi = 0;
        for (unsigned i = 0; i < sizeof H / sizeof *H; i++) if (is(v, H[i].n)) r->c.hi = 0x01000000u | H[i].c;
    } else if (is(el, "vertAlign") && v) {
        r->mask |= WM_SUPER | WM_SUB;
        r->c.flags = (u8)((r->c.flags & ~(WC_SUPER | WC_SUB)) | (is(v, "superscript") ? WC_SUPER : is(v, "subscript") ? WC_SUB : 0));
    } else if ((is(el, "caps") || is(el, "smallCaps")) && on(x)) wb_left(c->b, WL_CAPS);
    else if (is(el, "rStyle") && v && c->mode == M_DOC) { struct xstyle *s = style_by(c, v); c->rstyle = s ? (int)(s - c->st) : -1; }
}
/* a paragraph property element into p; numbering into *numid, *ilvl */
static void pprop(struct dx *c, struct xml *x, const char *el, struct pp *p, int *numid, int *ilvl)
{
    const char *v = xa(x, "val");
    if (is(el, "jc") && v) { p->mask |= WF_ALIGN; p->f.align = (u8)(is(v, "center") ? WA_CENTRE : is(v, "right") || is(v, "end") ? WA_RIGHT : is(v, "both") || is(v, "distribute") ? WA_BOTH : WA_LEFT); }
    else if (is(el, "ind")) {
        const char *l = xa(x, "left"), *r = xa(x, "right"), *f = xa(x, "firstLine"), *h = xa(x, "hanging");
        if (!l) l = xa(x, "start");
        if (!r) r = xa(x, "end");
        int lv = twips(l, 0), rv = twips(r, 0);
        if (l) { p->mask |= WF_LEFT; p->f.left = (short)(lv < 0 ? 0 : lv > 14400 ? 14400 : lv); }
        if (r) { p->mask |= WF_RIGHT; p->f.right = (short)(rv < 0 ? 0 : rv > 14400 ? 14400 : rv); }
        if (h || f) { int fv = h ? -twips(h, 0) : twips(f, 0); p->mask |= WF_FIRST; p->f.first = (short)(fv < -14400 ? -14400 : fv > 14400 ? 14400 : fv); }
    } else if (is(el, "spacing")) {
        const char *b = xa(x, "before"), *a = xa(x, "after"), *l = xa(x, "line"), *rule = xa(x, "lineRule");
        int bv = twips(b, 0), av = twips(a, 0), lv = twips(l, 0);
        if (b) { p->mask |= WF_BEFORE; p->f.before = (u16)(bv < 0 ? 0 : bv > 7200 ? 7200 : bv); }
        if (a) { p->mask |= WF_AFTER; p->f.after = (u16)(av < 0 ? 0 : av > 7200 ? 7200 : av); }
        if (l && (!rule || is(rule, "auto"))) { int pc = lv * 100 / 240; p->mask |= WF_LINE; p->f.line = (u16)(pc < 50 ? 50 : pc > 400 ? 400 : pc); }
        else if (l) { p->mask |= WF_LINE; p->f.line = 100; }     /* (an exact height: single lines) */
    } else if (is(el, "keepNext")) { p->mask |= WF_KEEP; p->f.flags = (u8)(on(x) ? p->f.flags | WP_KEEP : p->f.flags & ~WP_KEEP); }
    else if (is(el, "pageBreakBefore")) { p->mask |= WF_PAGE; p->f.flags = (u8)(on(x) ? p->f.flags | WP_PAGE : p->f.flags & ~WP_PAGE); }
    else if (is(el, "tabs")) { p->mask |= WF_TABS; p->f.ntab = 0; c->in_tabs = 1; }
    else if (is(el, "tab") && c->in_tabs) {
        const char *pos = xa(x, "pos");
        int t = twips(pos, -1);
        if (v && (is(v, "clear") || is(v, "bar"))) return;
        if (v && !is(v, "left") && !is(v, "start") && !is(v, "num") && c->mode == M_DOC) wb_left(c->b, WL_TABS);
        if (t > 0 && t < 16384 && p->f.ntab < WD_TABS) {
            int i = p->f.ntab++;
            while (i > 0 && (p->f.tab[i - 1] & 0x3FFF) > t) { p->f.tab[i] = p->f.tab[i - 1]; i--; }
            p->f.tab[i] = (u16)t;
        }
    } else if (is(el, "numId") && v) *numid = xa_num(v, 0);
    else if (is(el, "ilvl") && v) { int l = xa_num(v, 0); *ilvl = l < 0 ? 0 : l > 3 ? 3 : l; }
    else if (is(el, "pStyle") && v && c->mode == M_DOC) { struct xstyle *s = style_by(c, v); c->pstyle = s ? (int)(s - c->st) : -1; }
    else if (is(el, "sectPr") && c->mode == M_DOC && c->in_ppr) wb_left(c->b, WL_SECTION);
    else if (is(el, "cols") && xa_int(x, "num", 1) > 1) wb_left(c->b, WL_COLUMNS);
}
/* a list's kind: 0 none (numId 0 takes a style's list away) */
static int list_kind(struct dx *c, int numid, int lvl)
{
    if (numid <= 0) return 0;
    for (int i = 0; i < c->nnum; i++)
        if (c->num[i].id == numid)
            for (int k = 0; k < c->nabs; k++)
                if (c->abs[k].id == c->num[i].abs) { int f = c->abs[k].fmt[lvl & 3]; if (f == 3) wb_left(c->b, WL_NUMFMT); return !f ? 0 : f == 1 ? WL_BULLET : WL_NUMBER; }
    return WL_BULLET;
}
/* a style's looks with those of the styles it is based on, worked out once */
static void resolve(struct dx *c, int i, int depth)
{
    struct xstyle *s = &c->st[i];
    if (s->done || depth > 12) return;
    s->done = 1;
    struct xstyle *b = s->based[0] ? style_by(c, s->based) : 0;
    struct rp r = c->rdef;
    struct pp p = c->pdef;
    int num = 0, lvl = 0;
    if (b && b != s) { resolve(c, (int)(b - c->st), depth + 1); r = b->r; p = b->p; num = b->num; lvl = b->lvl; }
    if (!s->para) { memset(&r, 0, sizeof r); memset(&p, 0, sizeof p); if (b && b != s && !b->para) r = b->r; }     /* (a character style: only what it sets) */
    rp_over(&r, &s->r);
    pp_over(&p, &s->p);
    s->r = r;
    s->p = p;
    if (!s->num) { s->num = (short)num; if (!s->lvl) s->lvl = (short)lvl; }
}
static void list_into(struct dx *c, struct wpf *f, int numid, int ilvl, unsigned mask)
{
    int k = list_kind(c, numid, ilvl);
    f->list = (u8)k;
    f->level = (u8)(k ? ilvl : 0);
    if (!k) return;
    /* the file's own indent where it has one that hangs (ours adds a level's), else the usual */
    int l = (mask & WF_LEFT) ? f->left - ilvl * 360 : 0, h = (mask & WF_FIRST) ? f->first : 0;
    f->left = (short)(l >= 360 ? l : 360);
    f->first = (short)(h < 0 && -h <= f->left ? h : -360);
}
static void styles_done(struct dx *c)
{
    struct wdoc *d = c->d;
    for (int i = 0; i < c->nst; i++) resolve(c, i, 0);
    for (int i = 0; i < c->nst; i++) {
        struct xstyle *s = &c->st[i];
        if (!s->para || s->doc < 0) continue;
        struct wpf f = s->p.f;
        list_into(c, &f, s->num, s->lvl, s->p.mask);
        if (!f.line) f.line = 100;
        int cs = wb_cs(c->b, &s->r), pf = wd_pf(d, &f);
        d->st[s->doc].cs = (u16)cs;
        d->st[s->doc].pf = (u16)(pf < 0 ? 0 : pf);
    }
    for (int i = 0; i < c->nst; i++) {
        struct xstyle *s = &c->st[i], *n = s->next[0] ? style_by(c, s->next) : 0;
        if (s->para && s->doc >= 0) d->st[s->doc].next = (u8)(n && n->para && n->doc >= 0 ? n->doc : s->doc);
    }
}
static int para_end(struct dx *c)
{
    struct wbuild *b = c->b;
    struct xstyle *s = c->pstyle >= 0 ? &c->st[c->pstyle] : style_by(c, "Normal");
    struct pp p;
    memset(&p, 0, sizeof p);
    if (s && s->para) p = s->p; else p = c->pdef;
    pp_over(&p, &c->ppr);
    int numid = c->numid >= 0 ? c->numid : s && s->para ? s->num : 0, lvl = c->ilvl >= 0 ? c->ilvl : s && s->para ? s->lvl : 0;
    list_into(c, &p.f, numid, lvl, p.mask);
    if (!p.f.line) p.f.line = 100;
    if (c->page_next) { p.f.flags |= WP_PAGE; c->page_next = 0; }
    if (c->deep_tbl) { p.f.flags &= (u8)~WP_PAGE; c->cells++; }
    return wb_para(b, s && s->para && s->doc >= 0 ? s->doc : 0, &p.f);
}
static int run_cs(struct dx *c)
{
    struct xstyle *s = c->pstyle >= 0 ? &c->st[c->pstyle] : style_by(c, "Normal");
    struct rp r = s && s->para ? s->r : c->rdef;
    if (c->rstyle >= 0) rp_over(&r, &c->st[c->rstyle].r);
    rp_over(&r, &c->rpr);
    return wb_cs(c->b, &r);
}
static void put(struct dx *c, const char *s, int n)
{
    if (c->mode == M_HF) { if (c->hfpart < 3) wb_hf_text(c->d->su.hf[c->hf + c->hfpart], (int)sizeof c->d->su.hf[0], s, n); return; }
    if (c->in_p) { wb_text(c->b, s, n, run_cs(c)); c->pb_only = 0; }
}
static const char *rel_of(struct dx *c, const char *id)
{
    for (int i = 0; id && i < c->nrel; i++) if (is(c->rel[i].id, id)) return c->rel[i].target;
    return 0;
}
static void field_text(struct dx *c, const char *instr)
{
    while (*instr == ' ') instr++;
    const char *code = !strncmp(instr, "PAGE", 4) && (!instr[4] || instr[4] == ' ') ? "&P" : !strncmp(instr, "NUMPAGES", 8) ? "&N" : !strncmp(instr, "DATE", 4) || !strncmp(instr, "TIME", 4) ? "&D" : 0;
    if (c->mode == M_HF && code) { put(c, code, 2); c->field = 2; }     /* (its shown text is passed over) */
    else if (c->mode == M_DOC) wb_left(c->b, !strncmp(instr, "TOC", 3) ? WL_TOC : !strncmp(instr, "HYPERLINK", 9) ? WL_LINK : WL_FIELD);
}
static void d_open(struct xml *x, const char *el)
{
    struct dx *c = x->u;
    struct wbuild *b = c->b;
    if (c->mode == M_RELS) {
        const char *id = xa(x, "Id"), *t = xa(x, "Target");
        if (is(el, "Relationship") && id && t && c->nrel < NREL && strlen(id) < 20 && strlen(t) < 96) {
            strcpy(c->rel[c->nrel].id, id);
            snprintf(c->rel[c->nrel].target, sizeof c->rel[0].target, "%s%s", t[0] == '/' ? "" : "word/", t[0] == '/' ? t + 1 : t);
            c->nrel++;
        }
        return;
    }
    if (c->mode == M_THEME) {
        if (is(el, "minorFont")) c->theme_at = 1;
        else if (is(el, "majorFont")) c->theme_at = 2;
        else if (is(el, "latin") && c->theme_at) { const char *t = xa(x, "typeface"); if (t && *t && strlen(t) < 32) strcpy(c->theme[c->theme_at - 1], t); c->theme_at = 0; }
        return;
    }
    if (c->mode == M_NUM) {
        const char *v = xa(x, "val");
        if (is(el, "abstractNum") && c->nabs < NNUM) { c->curabs = c->nabs++; c->abs[c->curabs].id = xa_int(x, "abstractNumId", -1); memset(c->abs[c->curabs].fmt, 2, 4); c->curlvl = -1; }
        else if (is(el, "lvl")) c->curlvl = xa_int(x, "ilvl", -1);
        else if (is(el, "numFmt") && v && c->curabs >= 0 && c->curlvl >= 0 && c->curlvl < 4 && c->curnum < 0)
            c->abs[c->curabs].fmt[c->curlvl] = (u8)(is(v, "none") ? 0 : is(v, "bullet") ? 1 : is(v, "decimal") || is(v, "lowerLetter") ? 2 : 3);
        else if (is(el, "num") && c->nnum < NNUM) { c->curnum = c->nnum++; c->num[c->curnum].id = xa_int(x, "numId", -1); c->num[c->curnum].abs = -1; }
        else if (is(el, "abstractNumId") && v && c->curnum >= 0) c->num[c->curnum].abs = xa_num(v, -1);
        return;
    }
    if (c->mode == M_STYLES) {
        const char *v = xa(x, "val");
        struct xstyle *s = c->cur >= 0 ? &c->st[c->cur] : 0;
        if (is(el, "style")) {
            const char *ty = xa(x, "type"), *id = xa(x, "styleId");
            c->cur = -1;
            if (id && strlen(id) < 40 && c->nst < NSTY && ty && (is(ty, "paragraph") || is(ty, "character"))) {
                s = &c->st[c->cur = c->nst++];
                memset(s, 0, sizeof *s);
                strcpy(s->id, id);
                s->para = (u8)is(ty, "paragraph");
                s->doc = -1;
            }
        } else if (is(el, "rPrDefault") || is(el, "pPrDefault")) c->cur = -2;
        else if (s && is(el, "name") && v && s->para) {
            /* Word's own names: the styles this program has too */
            int h = !strncmp(v, "heading ", 8) || !strncmp(v, "Heading ", 8) ? v[8] - '0' : 0;
            int kind = is(v, "Normal") || is(v, "Standard") ? WSK_BODY : is(v, "Title") ? WSK_TITLE : h >= 1 && h <= 3 && !v[9] ? WSK_H1 + h - 1 : is(v, "List Paragraph") ? WSK_LIST : 0;
            char nm[24];
            snprintf(nm, sizeof nm, "%s", h ? "Heading 0" : v);
            if (h) nm[8] = (char)('0' + h);
            s->doc = (short)wb_style(b, nm, kind);
        } else if (s && is(el, "basedOn") && v) snprintf(s->based, sizeof s->based, "%s", v);
        else if (s && is(el, "next") && v) snprintf(s->next, sizeof s->next, "%s", v);
        else if (is(el, "pPr")) c->in_ppr = 1;
        else if (is(el, "rPr")) c->in_rpr = 1;
        else if (c->in_rpr) rprop(c, x, el, c->cur == -2 ? &c->rdef : s ? &s->r : &c->rpr);
        else if (c->in_ppr) { int n = -1, l = -1; pprop(c, x, el, c->cur == -2 ? &c->pdef : s ? &s->p : &c->ppr, &n, &l); if (s && n >= 0) s->num = (short)n; if (s && l >= 0) s->lvl = (short)l; }
        return;
    }
    /* the document, a header, a footer */
    if (c->in_rpr) { if (!c->in_ppr) rprop(c, x, el, &c->rpr); return; }      /* (a paragraph mark's own looks are not the text's) */
    if (c->in_ppr) {
        if (is(el, "rPr")) { c->in_rpr = 1; return; }
        pprop(c, x, el, &c->ppr, &c->numid, &c->ilvl);
        return;
    }
    if (is(el, "p")) {
        if (c->mode == M_HF) { if (c->hfpara++ && c->d->su.hf[c->hf][0] + c->d->su.hf[c->hf + 1][0] + c->d->su.hf[c->hf + 2][0]) wb_left(b, WL_HFRICH); c->hfpart = c->hfpara > 1 ? 3 : 0; }
        c->in_p = 1;
        c->pb_only = 0;
        memset(&c->ppr, 0, sizeof c->ppr);
        c->pstyle = -1; c->numid = c->ilvl = -1;
    } else if (is(el, "pPr")) c->in_ppr = 1;
    else if (is(el, "r")) { c->in_r = 1; memset(&c->rpr, 0, sizeof c->rpr); c->rstyle = -1; }
    else if (is(el, "rPr")) c->in_rpr = 1;
    else if (is(el, "t")) { if (c->field == 2) return; c->text.n = 0; x->to = &c->text; }
    else if (is(el, "instrText")) { c->text.n = 0; x->to = &c->text; }
    else if (is(el, "fldChar")) {
        const char *t = xa(x, "fldCharType");
        if (t && is(t, "begin")) { c->field = 1; c->instr[0] = 0; }
        else if (t && is(t, "separate")) { field_text(c, c->instr); if (c->field == 1) c->field = 0; }
        else if (t && is(t, "end")) { if (c->field == 1) field_text(c, c->instr); c->field = 0; }
    } else if (is(el, "fldSimple")) {
        const char *in = xa(x, "instr");
        if (in) field_text(c, in);
        if (c->field == 2) { c->field = 0; x->skip = x->depth; }
    } else if (is(el, "tab")) { if (c->mode == M_HF) { if (c->hfpart < 3) c->hfpart++; } else put(c, "\t", 1); }
    else if (is(el, "br") || is(el, "cr")) {
        const char *t = xa(x, "type");
        if (t && is(t, "page") && c->mode == M_DOC && !c->deep_tbl) {
            /* a page break inside a paragraph: the paragraph ends here and the next begins the page */
            if (b->t.n) { struct pp keep = c->ppr; int ps = c->pstyle, ni = c->numid, il = c->ilvl; if (para_end(c)) x->err = -ENOMEM; c->ppr = keep; c->pstyle = ps; c->numid = ni; c->ilvl = il; }
            if (!b->t.n) c->pb_only = 1;
            c->page_next = 1;
        } else if (c->mode == M_DOC) { char v = WD_BREAK; put(c, &v, 1); }
    } else if (is(el, "noBreakHyphen")) put(c, "-", 1);
    else if (is(el, "sym")) { const char *ch = xa(x, "char"); unsigned cp = 0; char u[4]; for (; ch && *ch; ch++) cp = cp << 4 | (unsigned)((*ch | 32) >= 'a' ? (*ch | 32) - 'a' + 10 : *ch - '0'); if (cp >= 0xF000) cp -= 0xF000; if (cp >= 0x20 && cp < 0xD800) put(c, u, wd_put8(u, cp)); }
    else if (is(el, "drawing")) { c->ex_w = c->ex_h = 0; c->anchored = 0; }
    else if (is(el, "anchor")) { c->anchored = 1; }
    else if (is(el, "extent")) { c->ex_w = xa_int(x, "cx", 0) / 635; c->ex_h = xa_int(x, "cy", 0) / 635; }
    else if (is(el, "blip") || is(el, "imagedata")) {
        const char *id = is(el, "blip") ? xa(x, "embed") : xa(x, "id"), *t = rel_of(c, id);
        if (c->mode == M_HF) { wb_left(b, WL_HFRICH); return; }
        int cs = t && c->in_p ? wb_picture(b, t, c->ex_w, c->ex_h) : -1;
        if (cs >= 0) { wb_text(b, "\xEF\xBF\xBC", 3, cs); if (c->anchored) wb_left(b, WL_FLOAT); }
        else if (t) wb_left(b, WL_PICKIND);
    } else if (is(el, "txbxContent") || is(el, "Fallback")) { if (is(el, "txbxContent")) wb_left(b, WL_SHAPE); x->skip = x->depth; }
    else if (is(el, "wsp") || is(el, "wgp") || is(el, "shape") || is(el, "group")) wb_left(b, WL_SHAPE);
    else if (is(el, "oMath") || is(el, "oMathPara") || is(el, "object")) { wb_left(b, WL_MATH); x->skip = x->depth; }
    else if (is(el, "del") || is(el, "moveFrom")) { wb_left(b, WL_CHANGES); x->skip = x->depth; }
    else if (is(el, "ins") || is(el, "moveTo")) wb_left(b, WL_CHANGES);
    else if (is(el, "footnoteReference") || is(el, "endnoteReference")) wb_left(b, WL_FOOTNOTE);
    else if (is(el, "commentReference")) wb_left(b, WL_COMMENT);
    else if (is(el, "hyperlink")) wb_left(b, WL_LINK);
    else if (is(el, "tbl") && c->mode == M_DOC) {
        if (c->deep_tbl++) wb_left(b, WL_NEST);
        else { c->ngrid = 0; c->row = -1; b->tb = 0; }
    } else if (is(el, "gridCol") && c->deep_tbl == 1) { int w = xa_int(x, "w", 1440); if (c->ngrid < 63) c->grid[c->ngrid++] = (u16)(w < 200 ? 200 : w > 20000 ? 20000 : w); }
    else if (is(el, "tr") && c->deep_tbl == 1) {
        if (c->row < 0 && c->ngrid) { int id = wd_table_new(c->d, c->ngrid, c->grid); b->tb = id > 0 ? id : 0; }
        if (c->row < 255) c->row++; else b->tb = 0;      /* (more rows than a table has: paragraphs) */
        c->col = -1;
    } else if (is(el, "tc") && c->deep_tbl == 1) { c->col++; c->cells = 0; b->row = c->row; b->col = c->col < c->ngrid ? c->col : c->ngrid - 1; if (c->col >= c->ngrid) wb_left(b, WL_MERGE); }
    else if ((is(el, "gridSpan") && xa_int(x, "val", 1) > 1) || is(el, "vMerge")) wb_left(b, WL_MERGE);
    else if (is(el, "tcBorders") || is(el, "shd")) { if (c->deep_tbl) wb_left(b, WL_BORDER); }
    else if (is(el, "sectPr")) c->sect_seen = 1;
    else if (is(el, "pgSz") && c->mode == M_DOC) {
        int w = xa_int(x, "w", 0), h = xa_int(x, "h", 0);
        const char *o = xa(x, "orient");
        if (w >= 1440 && w <= 31680 && h >= 1440 && h <= 31680) { c->d->su.pw = w; c->d->su.ph = h; c->d->su.landscape = (u8)(o && is(o, "landscape")); }
    } else if (is(el, "pgMar") && c->mode == M_DOC) {
        struct wsetup *s = &c->d->su;
        static const char *const n[6] = { "left", "right", "top", "bottom", "header", "footer" };
        int *v[6] = { &s->ml, &s->mr, &s->mt, &s->mb, &s->hd, &s->fd };
        for (int i = 0; i < 6; i++) { int t = xa_num(xa_n(x, n[i], (int)strlen(n[i])), -1); if (t < 0) t = -t; if (t >= 0 && t <= 14400 && xa_n(x, n[i], (int)strlen(n[i]))) *v[i] = t; }
    } else if (is(el, "cols") && xa_int(x, "num", 1) > 1) wb_left(b, WL_COLUMNS);
    else if (is(el, "headerReference") || is(el, "footerReference")) {
        const char *t = xa(x, "type"), *id = xa(x, "id");
        if (id && strlen(id) < 20 && (!t || is(t, "default"))) strcpy(el[0] == 'h' ? c->hdr : c->ftr, id);
    } else if (is(el, "titlePg") && on(x)) c->d->su.first = 0;
}
static void d_close(struct xml *x, const char *el)
{
    struct dx *c = x->u;
    if (c->mode == M_RELS || c->mode == M_THEME) return;
    if (c->mode == M_NUM) { if (is(el, "num")) c->curnum = -1; else if (is(el, "abstractNum")) c->curabs = -1; return; }
    if (is(el, "rPr")) { c->in_rpr = 0; return; }
    if (is(el, "pPr")) { c->in_ppr = 0; c->in_tabs = 0; return; }
    if (is(el, "tabs")) { c->in_tabs = 0; return; }
    if (c->mode == M_STYLES) { if (is(el, "style") || is(el, "docDefaults")) c->cur = -1; return; }
    if (is(el, "t")) {
        x->to = 0;
        if (c->field != 2) put(c, c->text.p ? c->text.p : "", c->text.n);
    } else if (is(el, "instrText")) { x->to = 0; if (c->text.p) snprintf(c->instr + strlen(c->instr), sizeof c->instr - strlen(c->instr), "%.*s", c->text.n, c->text.p); }
    else if (is(el, "p")) {
        c->in_p = 0;
        if (c->mode == M_DOC && c->pb_only && !c->b->t.n) c->pb_only = 0;       /* (only a page break: the next paragraph begins the page) */
        else if (c->mode == M_DOC && para_end(c)) x->err = -ENOMEM;
        if (c->mode == M_HF && c->ppr.f.align == WA_CENTRE && !c->d->su.hf[c->hf + 1][0] && c->hfpara == 1) {   /* a centred line is the middle part */
            strcpy(c->d->su.hf[c->hf + 1], c->d->su.hf[c->hf]); c->d->su.hf[c->hf][0] = 0;
        } else if (c->mode == M_HF && c->ppr.f.align == WA_RIGHT && !c->d->su.hf[c->hf + 2][0] && c->hfpara == 1) { strcpy(c->d->su.hf[c->hf + 2], c->d->su.hf[c->hf]); c->d->su.hf[c->hf][0] = 0; }
    } else if (is(el, "r")) c->in_r = 0;
    else if (is(el, "tc") && c->deep_tbl == 1) {
        if (!c->cells) { struct pp e; memset(&e, 0, sizeof e); c->ppr = e; c->pstyle = -1; c->numid = c->ilvl = -1; if (para_end(c)) x->err = -ENOMEM; }   /* (a cell has a paragraph) */
    } else if (is(el, "tr") && c->deep_tbl == 1) {
        /* a row's missing cells: empty ones, so every row has every column */
        for (int k = c->col + 1; k < c->ngrid && c->b->tb; k++) { c->b->col = k; c->pstyle = -1; c->numid = c->ilvl = -1; memset(&c->ppr, 0, sizeof c->ppr); if (para_end(c)) x->err = -ENOMEM; }
    } else if (is(el, "tbl") && c->mode == M_DOC) { if (!--c->deep_tbl) c->b->tb = 0; }
}
static int member(struct dx *c, struct xml *x, const char *name, int mode)
{
    c->mode = mode;
    c->in_p = c->in_ppr = c->in_rpr = c->in_r = c->in_tabs = c->field = 0;
    c->cur = c->curabs = c->curnum = -1;
    return zi_xml(&c->b->z, name, x);
}
int docx_read(struct wbuild *b)
{
    static struct xml x;
    struct dx *c = calloc(1, sizeof *c);
    int r = -ENOMEM;
    if (!c) return r;
    c->b = b;
    c->d = b->d;
    c->st = calloc(NSTY, sizeof *c->st);
    c->abs = calloc(NNUM, sizeof *c->abs);
    c->num = calloc(NNUM, sizeof *c->num);
    c->rel = calloc(NREL, sizeof *c->rel);
    if (!c->st || !c->abs || !c->num || !c->rel) goto out;
    memset(&x, 0, sizeof x);
    x.open = d_open;
    x.close = d_close;
    x.strip = 1;
    x.u = c;
    /* what a file leaves unsaid is Word's own: 10 points, single lines, no space between paragraphs */
    c->rdef.c.size = 20;
    strcpy(c->rdef.font, "Times New Roman");
    c->pdef.f.line = 100;
    r = member(c, &x, "word/_rels/document.xml.rels", M_RELS);
    if (r && r != -ENOENT) goto out;
    strcpy(c->theme[0], "Calibri");
    strcpy(c->theme[1], "Calibri Light");
    r = member(c, &x, "word/theme/theme1.xml", M_THEME);
    if (r && r != -ENOENT) goto out;
    r = member(c, &x, "word/numbering.xml", M_NUM);
    if (r && r != -ENOENT) goto out;
    r = member(c, &x, "word/styles.xml", M_STYLES);
    if (r && r != -ENOENT) goto out;
    styles_done(c);
    r = member(c, &x, "word/document.xml", M_DOC);
    if (r) goto out;
    if (b->t.n && para_end(c)) { r = -ENOMEM; goto out; }
    for (int k = 0; k < 2; k++) {
        const char *t = rel_of(c, k ? c->ftr : c->hdr);
        if (!t) continue;
        c->hf = k * 3; c->hfpart = 0; c->hfpara = 0;
        r = member(c, &x, t, M_HF);
        if (r && r != -ENOENT) goto out;
    }
    r = 0;
    if (c->d->su.ml + c->d->su.mr > c->d->su.pw - 720) c->d->su.ml = c->d->su.mr = 720;
    if (c->d->su.mt + c->d->su.mb > c->d->su.ph - 720) c->d->su.mt = c->d->su.mb = 720;
out:
    sb_free(&c->text);
    free(c->st); free(c->abs); free(c->num); free(c->rel);
    free(c);
    return r;
}

/* ================================================================ written */
#define NS_W "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\""
#define NS_R "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
static void style_id(const struct wstyle *s, char *o)   /* a name without what an id may not have */
{
    int n = 0;
    if (s->kind == WSK_BODY) { strcpy(o, "Normal"); return; }
    if (s->kind == WSK_LIST) { strcpy(o, "ListParagraph"); return; }
    for (const char *p = s->name; *p && n < 30; p++) if ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z')) o[n++] = *p;
    if (!n) o[n++] = 'S';
    o[n] = 0;
}
static const char *style_name(const struct wstyle *s)
{
    static const char *const w[] = { 0, "Normal", "Title", "heading 1", "heading 2", "heading 3", "List Paragraph" };
    return s->kind >= WSK_BODY && s->kind <= WSK_LIST ? w[s->kind] : s->name;
}
/* a character style's looks as w:rPr's elements: all of them (base 0), or what differs from base */
static void rpr_out(struct zout *o, const struct wdoc *d, const struct wcs *c, const struct wcs *base)
{
    static const char *const hl[] = { "yellow", "green", "cyan", "magenta", "blue", "red" };
    static const unsigned hc[] = { 0xFFFF00, 0x00FF00, 0x00FFFF, 0xFF00FF, 0x0000FF, 0xFF0000 };
    if (!base || c->font != base->font) { const char *f = wf_face(d, c->font); zo_s(o, "<w:rFonts w:ascii=\""); wf_esc(o, f, (int)strlen(f)); zo_s(o, "\" w:hAnsi=\""); wf_esc(o, f, (int)strlen(f)); zo_s(o, "\" w:cs=\""); wf_esc(o, f, (int)strlen(f)); zo_s(o, "\"/>"); }
#define FLAG(bit, tag) if (!base || (c->flags & (bit)) != (base->flags & (bit))) zo_s(o, c->flags & (bit) ? "<w:" tag "/>" : "<w:" tag " w:val=\"0\"/>")
    if (!base ? c->flags & WC_BOLD : (c->flags ^ base->flags) & WC_BOLD) zo_s(o, c->flags & WC_BOLD ? "<w:b/><w:bCs/>" : "<w:b w:val=\"0\"/><w:bCs w:val=\"0\"/>");
    if (!base ? c->flags & WC_ITALIC : (c->flags ^ base->flags) & WC_ITALIC) zo_s(o, c->flags & WC_ITALIC ? "<w:i/><w:iCs/>" : "<w:i w:val=\"0\"/><w:iCs w:val=\"0\"/>");
    if (!base ? c->flags & WC_STRIKE : (c->flags ^ base->flags) & WC_STRIKE) zo_s(o, c->flags & WC_STRIKE ? "<w:strike/>" : "<w:strike w:val=\"0\"/>");
    if (!base ? c->col != 0 : c->col != base->col) { if (c->col) zo_f(o, "<w:color w:val=\"%06X\"/>", c->col & 0xFFFFFF); else zo_s(o, "<w:color w:val=\"auto\"/>"); }
    if (!base || c->size != base->size) zo_f(o, "<w:sz w:val=\"%d\"/><w:szCs w:val=\"%d\"/>", c->size, c->size);
    if (!base ? c->hi != 0 : c->hi != base->hi) {
        int best = 0;
        unsigned bd = ~0u;
        for (int i = 0; i < 6; i++) { int dr = (int)(hc[i] >> 16) - (int)(c->hi >> 16 & 255), dg = (int)(hc[i] >> 8 & 255) - (int)(c->hi >> 8 & 255), db = (int)(hc[i] & 255) - (int)(c->hi & 255); unsigned dd = (unsigned)(dr * dr + dg * dg + db * db); if (dd < bd) bd = dd, best = i; }
        zo_3(o, "<w:highlight w:val=\"", c->hi ? hl[best] : "none", "\"/>");
    }
    if (!base ? c->flags & WC_UNDER : (c->flags ^ base->flags) & WC_UNDER) zo_s(o, c->flags & WC_UNDER ? "<w:u w:val=\"single\"/>" : "<w:u w:val=\"none\"/>");
    if (!base ? c->flags & (WC_SUPER | WC_SUB) : (c->flags ^ base->flags) & (WC_SUPER | WC_SUB)) zo_3(o, "<w:vertAlign w:val=\"", c->flags & WC_SUPER ? "superscript" : c->flags & WC_SUB ? "subscript" : "baseline", "\"/>");
}
static void ppr_out(struct zout *o, const struct wpf *f, const struct wpf *base, int numid)
{
    static const char *const jc[] = { "left", "center", "right", "both" };
    if (!base ? f->flags & WP_KEEP : (f->flags ^ base->flags) & WP_KEEP) zo_s(o, f->flags & WP_KEEP ? "<w:keepNext/>" : "<w:keepNext w:val=\"0\"/>");
    if (f->flags & WP_PAGE) zo_s(o, "<w:pageBreakBefore/>");
    if (numid > 0) zo_f(o, "<w:numPr><w:ilvl w:val=\"%d\"/><w:numId w:val=\"%d\"/></w:numPr>", f->level, numid);
    else if (base && base->list && !f->list) zo_s(o, "<w:numPr><w:numId w:val=\"0\"/></w:numPr>");
    if (f->ntab && (!base || f->ntab != base->ntab || memcmp(f->tab, base->tab, sizeof f->tab))) {
        zo_s(o, "<w:tabs>");
        for (int i = 0; i < f->ntab; i++) zo_f(o, "<w:tab w:val=\"left\" w:pos=\"%d\"/>", f->tab[i] & 0x3FFF);
        zo_s(o, "</w:tabs>");
    }
    if (!base || f->before != base->before || f->after != base->after || f->line != base->line)
        zo_f(o, "<w:spacing w:before=\"%d\" w:after=\"%d\" w:line=\"%d\" w:lineRule=\"auto\"/>", f->before, f->after, f->line * 240 / 100);
    int left = f->left + (f->list ? f->level * 360 : 0);
    if (!base || f->left != base->left || f->right != base->right || f->first != base->first || f->list)
        zo_f(o, f->first < 0 ? "<w:ind w:left=\"%d\" w:right=\"%d\" w:hanging=\"%d\"/>" : "<w:ind w:left=\"%d\" w:right=\"%d\" w:firstLine=\"%d\"/>", left, f->right, f->first < 0 ? -f->first : f->first);
    if (!base || f->align != base->align) zo_3(o, "<w:jc w:val=\"", jc[f->align & 3], "\"/>");
}
static const char CT[] = XMLHEAD "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"jpeg\" ContentType=\"image/jpeg\"/>"
    "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
    "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
    "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
    "<Override PartName=\"/word/header1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml\"/>"
    "<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/></Types>";
static const char RELS[] = XMLHEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" "
    "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>";
#define RT "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
/* a header's or footer's three parts: text, a tab to the middle, a tab to the right edge; the codes as fields */
static void hf_out(struct zout *o, const struct wdoc *d, int k)
{
    int colw = d->su.pw - d->su.ml - d->su.mr;
    zo_3(o, XMLHEAD "<w:", k ? "ftr" : "hdr", " " NS_W " " NS_R ">");
    zo_f(o, "<w:p><w:pPr><w:tabs><w:tab w:val=\"center\" w:pos=\"%d\"/><w:tab w:val=\"right\" w:pos=\"%d\"/></w:tabs></w:pPr>", colw / 2, colw);
    for (int i = 0; i < 3; i++) {
        const char *s = d->su.hf[k * 3 + i];
        if (i && (s[0] || (i == 1 && d->su.hf[k * 3 + 2][0]))) zo_s(o, "<w:r><w:tab/></w:r>");
        while (*s) {
            const char *e = s;
            while (*e && !(e[0] == '&' && (e[1] == 'P' || e[1] == 'N' || e[1] == 'D'))) e++;
            if (e > s) { zo_s(o, "<w:r><w:t xml:space=\"preserve\">"); wf_esc(o, s, (int)(e - s)); zo_s(o, "</w:t></w:r>"); }
            if (*e) { zo_3(o, "<w:fldSimple w:instr=\" ", e[1] == 'P' ? "PAGE" : e[1] == 'N' ? "NUMPAGES" : "DATE \\@ &quot;yyyy-MM-dd&quot;", " \"><w:r><w:t>1</w:t></w:r></w:fldSimple>"); e += 2; }
            s = e;
        }
    }
    zo_3(o, "</w:p></w:", k ? "ftr" : "hdr", ">");
}
int docx_write(struct wfilejob *j, struct zout *o)
{
    const struct wdoc *d = j->d;
    char id[40];
    int lists = 0, hdr = d->su.hf[0][0] || d->su.hf[1][0] || d->su.hf[2][0], ftr = d->su.hf[3][0] || d->su.hf[4][0] || d->su.hf[5][0], nlist = 0, pics = 0;
    /* numbered lists: each begins its own numbers, so each is a list of its own in the file (bullets are all one) */
    for (int i = 0; i < d->np; i++) {
        const struct wpf *f = &d->pf[d->p[i]->pf];
        if (f->list) lists = 1;
        if (f->list == WL_NUMBER && d->p[i]->num == 1 && f->level == 0) nlist++;
    }
    for (int i = 0; i < d->nst; i++) if (d->pf[d->st[i].pf].list) lists = 1;
    zo_begin(o, "[Content_Types].xml", 0); zo_s(o, CT); zo_end(o);
    zo_begin(o, "_rels/.rels", 0); zo_s(o, RELS); zo_end(o);
    /* ---- styles ---- */
    zo_begin(o, "word/styles.xml", 0);
    zo_s(o, XMLHEAD "<w:styles " NS_W "><w:docDefaults><w:rPrDefault><w:rPr>");
    rpr_out(o, d, &d->cs[d->st[0].cs], 0);
    zo_3(o, "<w:lang w:val=\"", !strcmp(d->su.lang, "sv") ? "sv-SE" : "en-US", "\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr>");
    ppr_out(o, &d->pf[d->st[0].pf], 0, 0);
    zo_s(o, "</w:pPr></w:pPrDefault></w:docDefaults>");
    for (int i = 0; i < d->nst; i++) {
        const struct wstyle *s = &d->st[i];
        const char *nm = style_name(s);
        style_id(s, id);
        zo_3(o, "<w:style w:type=\"paragraph\"", i ? "" : " w:default=\"1\"", " w:styleId=\"");
        zo_s(o, id); zo_s(o, "\"><w:name w:val=\""); wf_esc(o, nm, (int)strlen(nm)); zo_s(o, "\"/>");
        if (i) zo_s(o, "<w:basedOn w:val=\"Normal\"/>");
        style_id(&d->st[s->next < d->nst ? s->next : i], id);
        zo_3(o, "<w:next w:val=\"", id, "\"/><w:qFormat/><w:pPr>");
        ppr_out(o, &d->pf[s->pf], i ? &d->pf[d->st[0].pf] : 0, d->pf[s->pf].list == WL_BULLET ? 1 : d->pf[s->pf].list == WL_NUMBER ? 2 : 0);
        if (s->kind >= WSK_H1 && s->kind <= WSK_H3) zo_d(o, "<w:outlineLvl w:val=\"", s->kind - WSK_H1, "\"/>");
        zo_s(o, "</w:pPr><w:rPr>");
        rpr_out(o, d, &d->cs[s->cs], i ? &d->cs[d->st[0].cs] : 0);
        zo_s(o, "</w:rPr></w:style>");
    }
    zo_s(o, "</w:styles>");
    zo_end(o);
    /* ---- lists ---- */
    zo_begin(o, "word/numbering.xml", 0);
    zo_s(o, XMLHEAD "<w:numbering " NS_W ">");
    for (int a = 0; a < 2 && lists; a++) {
        zo_d(o, "<w:abstractNum w:abstractNumId=\"", a, "\"><w:multiLevelType w:val=\"hybridMultilevel\"/>");
        for (int l = 0; l < 4; l++) {
            zo_d(o, "<w:lvl w:ilvl=\"", l, "\"><w:start w:val=\"1\"/>");
            if (!a) zo_3(o, "<w:numFmt w:val=\"bullet\"/><w:lvlText w:val=\"", l ? "\xE2\x80\x93" : "\xE2\x80\xA2", "\"/>");
            else { zo_3(o, "<w:numFmt w:val=\"", l == 1 ? "lowerLetter" : "decimal", "\"/>"); zo_d(o, "<w:lvlText w:val=\"%", l + 1, ".\"/>"); }
            zo_f(o, "<w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%d\" w:hanging=\"360\"/></w:pPr></w:lvl>", 360 * (l + 1));
        }
        zo_s(o, "</w:abstractNum>");
    }
    for (int n = 1; lists && n <= nlist + 2; n++) {
        zo_f(o, "<w:num w:numId=\"%d\"><w:abstractNumId w:val=\"%d\"/>", n, n == 1 ? 0 : 1);
        if (n > 2) zo_s(o, "<w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"1\"/></w:lvlOverride>");
        zo_s(o, "</w:num>");
    }
    zo_s(o, "</w:numbering>");
    zo_end(o);
    /* ---- the text ---- */
    zo_begin(o, "word/document.xml", 0);
    zo_s(o, XMLHEAD "<w:document " NS_W " " NS_R " xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
            "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><w:body>");
    int numid = 2, in_tbl = 0, in_row = -1, in_col = -1;
    for (int i = 0; i < d->np; i++) {
        const struct wpara *p = d->p[i];
        const struct wstyle *s = &d->st[p->ps];
        const struct wpf *f = &d->pf[p->pf];
        const struct wtable *t = p->tb ? wd_table((struct wdoc *)d, p->tb) : 0;
        if (j->step && !(i & 255)) j->step(i * 100 / d->np);
        /* a table's paragraphs: rows and cells open and close as their numbers change */
        if (in_tbl && (!t || p->tb != in_tbl || p->row != in_row || p->col != in_col)) {
            zo_s(o, "</w:tc>");
            if (!t || p->tb != in_tbl || p->row != in_row) zo_s(o, "</w:tr>");
            if (!t || p->tb != in_tbl) { zo_s(o, "</w:tbl>"); in_tbl = 0; }
        }
        if (t) {
            if (!in_tbl) {
                zo_s(o, "<w:tbl><w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/><w:tblBorders>");
                for (int k = 0; k < 6; k++) zo_3(o, "<w:", ((const char *const[]){ "top", "left", "bottom", "right", "insideH", "insideV" })[k], " w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>");
                zo_s(o, "</w:tblBorders></w:tblPr><w:tblGrid>");
                for (int k = 0; k < t->ncol; k++) zo_d(o, "<w:gridCol w:w=\"", t->colw[k], "\"/>");
                zo_s(o, "</w:tblGrid>");
                in_row = -1;
            }
            if (!in_tbl || p->row != in_row) { zo_s(o, "<w:tr>"); in_col = -1; }
            if (!in_tbl || p->row != in_row || p->col != in_col) zo_d(o, "<w:tc><w:tcPr><w:tcW w:w=\"", t->colw[p->col < t->ncol ? p->col : 0], "\" w:type=\"dxa\"/></w:tcPr>");
            in_tbl = p->tb; in_row = p->row; in_col = p->col;
        }
        style_id(s, id);
        zo_3(o, "<w:p><w:pPr><w:pStyle w:val=\"", id, "\"/>");
        if (f->list == WL_NUMBER && f->level == 0 && p->num == 1) numid++;
        ppr_out(o, f, &d->pf[s->pf], f->list == WL_BULLET ? 1 : f->list == WL_NUMBER ? (numid < 3 ? 3 : numid) : 0);
        zo_s(o, "</w:pPr>");
        for (int r = 0; r < p->nr; r++) {
            const struct wcs *c = &d->cs[p->r[r].cs];
            int at = p->r[r].at, e = r + 1 < p->nr ? p->r[r + 1].at : p->n;
            if (c->flags & WC_OBJ) {
                const struct wobj *ob = c->col >= 1 && c->col <= (unsigned)d->nobj ? &d->obj[c->col - 1] : 0;
                if (!ob || !wf_obj_kind(ob)) { j->left |= 1u << WL_PICKIND; continue; }
                pics++;
                zo_f(o, "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%d\" cy=\"%d\"/><wp:docPr id=\"%d\" name=\"Picture %d\"/>", ob->w * 635, ob->h * 635, pics, pics);
                zo_f(o, "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic><pic:nvPicPr><pic:cNvPr id=\"%d\" name=\"Picture %d\"/><pic:cNvPicPr/></pic:nvPicPr>", pics, pics);
                zo_f(o, "<pic:blipFill><a:blip r:embed=\"rIdP%u\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>", c->col);
                zo_f(o, "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%d\" cy=\"%d\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>", ob->w * 635, ob->h * 635);
                continue;
            }
            zo_s(o, "<w:r><w:rPr>");
            rpr_out(o, d, c, &d->cs[s->cs]);
            zo_s(o, "</w:rPr>");
            while (at < e) {
                int k = at;
                while (k < e && p->t[k] != '\t' && (u8)p->t[k] != WD_BREAK) k++;
                if (k > at) { zo_s(o, "<w:t xml:space=\"preserve\">"); wf_esc(o, p->t + at, k - at); zo_s(o, "</w:t>"); }
                if (k < e) zo_s(o, p->t[k] == '\t' ? "<w:tab/>" : "<w:br/>");
                at = k + (k < e);
            }
            zo_s(o, "</w:r>");
        }
        zo_s(o, "</w:p>");
    }
    if (in_tbl) zo_s(o, "</w:tc></w:tr></w:tbl><w:p/>");
    zo_s(o, "<w:sectPr>");
    if (hdr) zo_s(o, "<w:headerReference w:type=\"default\" r:id=\"rIdH\"/>");
    if (ftr) zo_s(o, "<w:footerReference w:type=\"default\" r:id=\"rIdF\"/>");
    zo_f(o, "<w:pgSz w:w=\"%d\" w:h=\"%d\"%s/>", d->su.pw, d->su.ph, d->su.landscape ? " w:orient=\"landscape\"" : "");
    zo_f(o, "<w:pgMar w:top=\"%d\" w:right=\"%d\" w:bottom=\"%d\" w:left=\"%d\" w:header=\"%d\" w:footer=\"%d\" w:gutter=\"0\"/>", d->su.mt, d->su.mr, d->su.mb, d->su.ml, d->su.hd, d->su.fd);
    if (!d->su.first) zo_s(o, "<w:titlePg/>");
    zo_s(o, "</w:sectPr></w:body></w:document>");
    zo_end(o);
    /* ---- what the text names ---- */
    zo_begin(o, "word/_rels/document.xml.rels", 0);
    zo_s(o, XMLHEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rIdS\" Type=\"" RT "styles\" Target=\"styles.xml\"/>"
            "<Relationship Id=\"rIdN\" Type=\"" RT "numbering\" Target=\"numbering.xml\"/>");
    if (hdr) zo_s(o, "<Relationship Id=\"rIdH\" Type=\"" RT "header\" Target=\"header1.xml\"/>");
    if (ftr) zo_s(o, "<Relationship Id=\"rIdF\" Type=\"" RT "footer\" Target=\"footer1.xml\"/>");
    for (int i = 0; i < d->nobj; i++) if (wf_obj_kind(&d->obj[i])) zo_f(o, "<Relationship Id=\"rIdP%d\" Type=\"" RT "image\" Target=\"media/image%d.%s\"/>", i + 1, i + 1, wf_obj_kind(&d->obj[i]) == 1 ? "png" : "jpeg");
    zo_s(o, "</Relationships>");
    zo_end(o);
    if (hdr) { zo_begin(o, "word/header1.xml", 0); hf_out(o, d, 0); zo_end(o); }
    if (ftr) { zo_begin(o, "word/footer1.xml", 0); hf_out(o, d, 1); zo_end(o); }
    for (int i = 0; i < d->nobj; i++) {
        char n[40];
        int k = wf_obj_kind(&d->obj[i]);
        if (!k) continue;
        snprintf(n, sizeof n, "word/media/image%d.%s", i + 1, k == 1 ? "png" : "jpeg");
        zo_begin(o, n, 1);
        zo_put(o, (const char *)d->obj[i].data, (int)d->obj[i].len);
        zo_end(o);
    }
    return o->err;
}
