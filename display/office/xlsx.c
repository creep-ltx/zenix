/* SPDX-License-Identifier: GPL-2.0-only */
/* Excel's workbooks (zdoc.h), written from ECMA-376 (Office Open XML, transitional): the workbook's list of sheets and
 * names, the styles, the texts shared by all sheets, then each sheet as it streams by. */
#include "zdocint.h"

struct font { unsigned fg; u8 flags, big; };
struct fill { unsigned bg; };
struct shared { int r, c, n; u8 *code; };       /* a formula many cells share: its first cell's */
struct xs {
    struct filejob *j;
    struct book *b;
    struct zin z;
    struct xml x;
    struct zform f;
    /* the workbook: where its parts are */
    char base[80];                      /* "xl/" */
    struct { char *id, *to; u8 sheet; } *rel; int nrel;
    struct { char *id; int sh; } *tab; int ntab;        /* the file's sheets (sh -1: a chart's own) */
    int d1904, exact;                   /* exact: Sheet wrote it, numbers have 18 digits */
    char *defname; int defsheet;
    /* the styles */
    char sect;                          /* 'f' fonts, 'l' fills, 'b' borders, 'x' cellXfs, 'n' numFmts, 0 elsewhere */
    char side;
    struct { int id; char *code; } *fmt; int nfmt;
    struct font *font; int nfont;
    struct fill *fill; int nfill;
    struct dxf { unsigned fg, bg; u8 lose; } *dxf; int ndxf;    /* the looks of conditions */
    char *sqref, cfop[4]; int cfid;      /* the conditions being read: their cells; the operator, "" none kept */
    u8 *border; int nborder;
    struct xf { unsigned lose; u16 st; } *xf; int nxf;  /* the cells' looks: the book's number, what of it is left out */
    unsigned was;
    struct style st;
    unsigned theme[12]; int ntheme, in_scheme;
    char face[40]; int size;            /* the first font's */
    /* the shared texts */
    struct sb txt;                      /* all of them, NUL between */
    int *str; int nstr;
    int phon;                           /* inside <rPh>: not the text's */
    /* a sheet */
    int sh, r, c, st_n, colfar, rowdef;     /* rowdef: its rows' usual height, 1/1000 point */
    char type, ftype;                   /* the cell's t=, the formula's */
    int si, has_f, has_v;
    struct sb F, V;
    struct shared *sf; int nsf;
    struct { char id[40]; struct area at; } *anc; int nanc;     /* a drawing's charts */
    struct zchart zc;
    int group, lone, axid[2];           /* in a group of series (2: its first axis said); the series before the second one */
    int cd, ctx, lit, bare, serd, groups, chart_at, seen;   /* a chart being read: <chart>'s depth ... */
    struct sb R[3], tt;                 /* a series' references; the title */
    int fcol, fn, fkind, fboth, ftop;   /* a filter's column being read, its texts (in F) */
};
static struct xs *X;                    /* (one file at a time) */

#define is(a, b) ({ const char *a_ = (a); a_ && *a_ == *(b) && !strcmp(a_, b); })      /* (most differ in their first letter) */
static int ends(const char *s, const char *e) { int n = (int)strlen(s), k = (int)strlen(e); return n >= k && !strcmp(s + n - k, e); }
static void left(int l) { zd_left(X->j, l); }
static void none(struct xml *x, const char *el) { (void)x; (void)el; }
static int part(const char *name, void (*open)(struct xml *, const char *), void (*close)(struct xml *, const char *))
{
    X->x.open = open;
    X->x.close = close;
    X->x.strip = 1;
    return zi_xml(&X->z, name, &X->x);
}
/* a relation's target from the folder dir -> the member's name */
static void target(const char *dir, const char *to, char *o, int cap)
{
    if (*to == '/') { snprintf(o, (size_t)cap, "%s", to + 1); return; }
    int n = (int)strlen(dir);
    while (!strncmp(to, "../", 3)) { to += 3; if (n) for (n--; n && dir[n - 1] != '/'; n--) ; }
    snprintf(o, (size_t)cap, "%.*s%s", n, dir, to);
}

/* ================================================================ the workbook */
static void rel_open(struct xml *x, const char *el)
{
    if (!is(el, "Relationship")) return;
    const char *id = xa(x, "Id"), *to = xa(x, "Target"), *ty = xa(x, "Type");
    if (!id || !to || !ty) return;
    if (zd_grow(&X->rel, X->nrel, sizeof *X->rel)) { x->err = -ENOMEM; return; }
    X->rel[X->nrel].id = strdup(id);
    X->rel[X->nrel].to = strdup(to);
    X->rel[X->nrel].sheet = (u8)(ends(ty, "/worksheet") ? 1 : ends(ty, "/officeDocument") ? 2 : ends(ty, "/sharedStrings") ? 3 : ends(ty, "/styles") ? 4 : ends(ty, "/theme") ? 5 : ends(ty, "/drawing") ? 6 : ends(ty, "/chart") ? 7 : 0);
    if (ends(ty, "/externalLink")) left(L_FORMULA);
    if (!X->rel[X->nrel].id || !X->rel[X->nrel].to) x->err = -ENOMEM;
    X->nrel++;
}
static const char *rel_of(int kind) { for (int i = 0; i < X->nrel; i++) if (X->rel[i].sheet == kind) return X->rel[i].to; return 0; }
static void rels_free(void)
{
    for (int i = 0; i < X->nrel; i++) { free(X->rel[i].id); free(X->rel[i].to); }
    X->nrel = 0;
}
static void wb_open(struct xml *x, const char *el)
{
    if (is(el, "workbookPr")) X->d1904 = xa_on(x, "date1904", 0);
    else if (is(el, "sheet")) {
        const char *nm = xa(x, "name"), *id = xa(x, "id"), *st = xa(x, "state");
        int sheet = 0;
        for (int i = 0; id && i < X->nrel; i++) if (is(X->rel[i].id, id)) sheet = X->rel[i].sheet == 1;
        if (zd_grow(&X->tab, X->ntab, sizeof *X->tab)) { x->err = -ENOMEM; return; }
        X->tab[X->ntab].id = strdup(id ? id : "");
        X->tab[X->ntab].sh = -1;
        if (!sheet) left(L_CHART);      /* (a sheet that is one chart, a dialog) */
        else {
            int n = 0;
            for (int i = 0; i < X->ntab; i++) n += X->tab[i].sh >= 0;
            int r = n < FX_SHEETS ? zf_sheet(&X->f, n, nm ? nm : "") : -E2BIG;
            if (r) { x->err = r; return; }
            X->tab[X->ntab].sh = n;
            if (st && !is(st, "visible")) left(L_HIDDEN);
        }
        X->ntab++;
    } else if (is(el, "definedName")) {
        const char *nm = xa(x, "name");
        int s = xa_int(x, "localSheetId", -1);
        free(X->defname);
        X->defname = nm ? strdup(nm) : 0;
        X->defsheet = s >= 0 && s < X->ntab ? X->tab[s].sh : -1;
        sb_zero(&X->V);
        x->to = &X->V;
    } else if (is(el, "workbookProtection") && xa_on(x, "lockStructure", 0)) left(L_PROTECT);
    else if (is(el, "pivotCache")) left(L_PIVOT);
}
/* Excel's own names for what is printed: 'A sheet'!$A$1:$C$9, 'A sheet'!$1:$2; more of them after commas */
static void prints(struct xml *x, const char *s, int titles)
{
    struct pageset *p = X->defsheet >= 0 ? zd_page(X->j, X->defsheet) : 0;
    if (!p) { if (X->defsheet >= 0) x->err = -ENOMEM; return; }
    for (int had = 0; *s; had = 1) {
        const char *a = s;
        int q = 0, n, r[2] = { 0, 0 };
        for (; *s && (q || *s != ','); s++) { if (*s == '\'') q = !q; else if (*s == '!' && !q) a = s + 1; }
        n = (int)(s - a);
        if (*s) s++;
        if (titles) {
            const char *t = a;
            for (int i = 0; i < 2; i++) {
                if (*t == '$') t++;
                while (*t >= '0' && *t <= '9' && r[i] <= FX_ROWS) r[i] = r[i] * 10 + *t++ - '0';
                if (!i && *t == ':') t++;
            }
            if (t != a + n || r[0] < 1 || r[1] < r[0] || r[1] > FX_ROWS || p->h1 >= 0) left(L_PRINT);   /* (columns on every page) */
            else { p->h0 = r[0] - 1; p->h1 = r[1] - 1; }
        } else {
            struct area u;
            if (had || fx_parse_area(a, n, &u) != n || u.r1 < u.r0 || u.c1 < u.c0) left(L_PRINT);       /* (more than one) */
            else { p->r0 = u.r0; p->c0 = u.c0; p->r1 = u.r1; p->c1 = u.c1; }
        }
    }
}
static void wb_close(struct xml *x, const char *el)
{
    if (!is(el, "definedName")) return;
    x->to = 0;
    const char *n = X->defname;
    if (!n || !X->V.p) return;
    if (!strncmp(n, "_xlnm.", 6)) { if (!strncmp(n + 6, "Print_", 6)) prints(x, X->V.p, n[12] == 'T'); return; }
    if (zf_name(&X->f, n, X->V.p, X->defsheet)) x->err = -ENOMEM;
}
static void app_open(struct xml *x, const char *el) { x->to = is(el, "Application") ? &X->V : 0; }
static void app_close(struct xml *x, const char *el) { (void)el; x->to = 0; }

/* ================================================================ the styles */
static const unsigned pal[56] = {       /* the colours by number (18.8.27), from 8 */
    0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080,
    0xC0C0C0, 0x808080, 0x9999FF, 0x993366, 0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF, 0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF,
    0x800080, 0x800000, 0x008080, 0x0000FF, 0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99, 0x3366FF, 0x33CCCC,
    0x99CC00, 0xFFCC00, 0xFF9900, 0xFF6600, 0x666699, 0x969696, 0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333 };
static unsigned hex(const char *s)
{
    unsigned v = 0;
    for (; *s; s++) { int c = *s | 32; v = v << 4 | (unsigned)(c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= '0' && c <= '9' ? c - '0' : 0); }
    return v & 0xFFFFFF;
}
static unsigned colour(const struct xml *x)     /* -> 0x01RRGGBB, 0: the usual one */
{
    static const u8 order[12] = { 1, 0, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11 };       /* (the numbers swap dark and light) */
    const char *s = xa(x, "rgb");
    int t = xa_int(x, "theme", -1), i = xa_int(x, "indexed", -1);
    unsigned v;
    if (s) v = hex(s);
    else if (t >= 0 && t < 12 && order[t] < X->ntheme) v = X->theme[order[t]];
    else if (i >= 0 && i < 64) v = pal[i < 8 ? i : i - 8];
    else return 0;
    if ((s = xa(x, "tint"))) {          /* lighter or darker by a part */
        int m = strchr(s, 'E') || strchr(s, 'e') ? 0 : zd_milli(s, 0);
        unsigned o = 0;
        if (m > 1000) m = 1000;
        if (m < -1000) m = -1000;
        for (int k = 16; k >= 0; k -= 8) {
            int c = (int)(v >> k & 255);
            c = m < 0 ? c * (1000 + m) / 1000 : c + (255 - c) * m / 1000;
            o |= (unsigned)c << k;
        }
        v = o;
    }
    return 0x01000000u | v;
}
static const char *builtin(int id)      /* the formats that have a number only (18.8.30) */
{
    switch (id) {
    case 0: return "General"; case 1: return "0"; case 2: return "0.00"; case 3: return "#,##0"; case 4: return "#,##0.00";
    case 5: case 6: return "#,##0;[Red]-#,##0"; case 7: case 8: return "#,##0.00;[Red]-#,##0.00";
    case 9: return "0%"; case 10: return "0.00%"; case 11: return "0.00E+00"; case 12: return "# ?/?"; case 13: return "# ?\?/?\?";
    case 14: return "yyyy-mm-dd"; case 15: return "d-mmm-yy"; case 16: return "d-mmm"; case 17: return "mmm-yy"; case 18: return "h:mm AM/PM";
    case 19: return "h:mm:ss AM/PM"; case 20: return "hh:mm"; case 21: return "hh:mm:ss"; case 22: return "yyyy-mm-dd hh:mm";
    case 37: return "#,##0;-#,##0"; case 38: return "#,##0;[Red]-#,##0"; case 39: return "#,##0.00;-#,##0.00"; case 40: return "#,##0.00;[Red]-#,##0.00";
    case 41: case 42: return "#,##0"; case 43: case 44: return "#,##0.00"; case 45: return "mm:ss"; case 46: return "[h]:mm:ss"; case 47: return "mm:ss.0";
    case 48: return "##0.0E+0"; case 49: return "@";
    }
    return "General";
}
static void st_open(struct xml *x, const char *el)
{
    if (x->depth == 2) {
        X->sect = is(el, "fonts") ? 'f' : is(el, "fills") ? 'l' : is(el, "borders") ? 'b' : is(el, "cellXfs") ? 'x' : is(el, "numFmts") ? 'n' : is(el, "dxfs") ? 'd' : 0;
        if (is(el, "tableStyles") && xa_int(x, "count", 0)) left(L_TABLES);
        return;
    }
    const char *v = xa(x, "val");
    switch (X->sect) {
    case 'n':
        if (is(el, "numFmt")) {
            const char *c = xa(x, "formatCode");
            if (zd_grow(&X->fmt, X->nfmt, sizeof *X->fmt)) { x->err = -ENOMEM; return; }
            X->fmt[X->nfmt].id = xa_int(x, "numFmtId", 0);
            if (!(X->fmt[X->nfmt].code = strdup(c ? c : "General"))) x->err = -ENOMEM;
            X->nfmt++;
        }
        break;
    case 'f': {
        if (is(el, "font")) {
            if (zd_grow(&X->font, X->nfont, sizeof *X->font)) { x->err = -ENOMEM; return; }
            X->font[X->nfont++] = (struct font){ 0, 0, 0 };
            return;
        }
        struct font *f = X->nfont ? &X->font[X->nfont - 1] : 0;
        if (!f) return;
        if (is(el, "b")) { if (xa_on(x, "val", 1)) f->flags |= ST_BOLD; }
        else if (is(el, "i")) { if (xa_on(x, "val", 1)) f->flags |= ST_ITALIC; }
        else if (is(el, "u")) { if (!is(v, "none")) f->flags |= ST_UNDER; }
        else if (is(el, "strike") || is(el, "vertAlign")) { if (!v || (*v != '0' && *v != 'f' && !is(v, "baseline"))) f->big |= 2; }
        else if (is(el, "color")) { f->fg = colour(x); if (f->fg == 0x01000000) f->fg = 0; }
        else if (is(el, "sz") && v) { int s = zd_milli(v, 0); if (X->nfont == 1) X->size = s; else if (s != X->size) f->big |= 1; }
        else if (is(el, "name") && v) { if (X->nfont == 1) snprintf(X->face, sizeof X->face, "%s", v); else if (strncmp(v, X->face, sizeof X->face - 1)) f->big |= 1; }
        break;
    }
    case 'd': {
        if (is(el, "dxf")) {
            if (zd_grow(&X->dxf, X->ndxf, sizeof *X->dxf)) { x->err = -ENOMEM; return; }
            X->dxf[X->ndxf++] = (struct dxf){ 0, 0, 0 };
            X->side = 0;
            return;
        }
        struct dxf *d = X->ndxf ? &X->dxf[X->ndxf - 1] : 0;
        if (!d) return;
        if (is(el, "font") || is(el, "fill")) X->side = *el == 'f' && el[1] == 'o' ? 'f' : 'l';
        else if (is(el, "border") || is(el, "numFmt")) { X->side = 0; d->lose = 1; }
        else if (is(el, "color") && X->side == 'f') d->fg = colour(x);
        else if (is(el, "bgColor") && X->side == 'l') { unsigned c = colour(x); if (c) d->bg = c; }
        else if (is(el, "fgColor") && X->side == 'l' && !d->bg) d->bg = colour(x);
        else if (X->side == 'f' && (is(el, "b") || is(el, "i") || is(el, "u") || is(el, "strike")) && xa_on(x, "val", 1)) d->lose = 1;
        break;
    }
    case 'l':
        if (is(el, "fill")) {
            if (zd_grow(&X->fill, X->nfill, sizeof *X->fill)) { x->err = -ENOMEM; return; }
            X->fill[X->nfill++].bg = 0;
            X->side = 0;
        } else if (is(el, "patternFill")) { v = xa(x, "patternType"); X->side = !v || is(v, "none") ? 0 : is(v, "solid") ? 's' : 'p'; }
        else if (is(el, "gradientFill")) X->side = 'p';
        else if ((is(el, "fgColor") || is(el, "color")) && X->side && X->nfill) {
            struct fill *f = &X->fill[X->nfill - 1];
            unsigned c = colour(x);
            if (c) f->bg = c | (X->side == 'p' ? 0x02000000 : 0);
        }
        break;
    case 'b':
        if (is(el, "border")) {
            if (zd_grow(&X->border, X->nborder, sizeof *X->border)) { x->err = -ENOMEM; return; }
            X->border[X->nborder++] = 0;
        } else if (X->nborder) {
            u8 *f = &X->border[X->nborder - 1];
            v = xa(x, "style");
            int s = is(el, "left") || is(el, "start") ? ST_LINE_L : is(el, "right") || is(el, "end") ? ST_LINE_R : is(el, "top") ? ST_LINE_T : is(el, "bottom") ? ST_LINE_B : 0;
            if (v && !is(v, "none") && *v) { *f |= (u8)s; if (!s || (!is(v, "thin") && !is(v, "hair"))) *f |= 1; }
            else if (is(el, "color")) { unsigned c = colour(x); if (c && c != 0x01000000) *f |= 1; }
        }
        break;
    case 'x':
        if (is(el, "xf")) {
            int id = xa_int(x, "numFmtId", 0), fo = xa_int(x, "fontId", 0), fi = xa_int(x, "fillId", 0), bo = xa_int(x, "borderId", 0);
            const char *code = 0;
            X->was = X->j->left;        /* (what it loses is said when a cell has it) */
            X->j->left = 0;
            memset(&X->st, 0, sizeof X->st);
            for (int i = 0; i < X->nfmt; i++) if (X->fmt[i].id == id) code = X->fmt[i].code;
            X->st.fmt = (u16)zd_format(X->j, code ? code : builtin(id));
            if (fo >= 0 && fo < X->nfont) {
                X->st.flags = X->font[fo].flags;
                X->st.fg = X->font[fo].fg;
                if (X->font[fo].big & 1) left(L_FONT);
                if (X->font[fo].big & 2) left(L_STRIKE);
            }
            if (fi >= 0 && fi < X->nfill) { X->st.bg = X->fill[fi].bg & 0x01FFFFFF; if (X->fill[fi].bg >> 25) left(L_LINES); }
            if (bo >= 0 && bo < X->nborder) { X->st.flags |= X->border[bo] & 0xF0; if (X->border[bo] & 1) left(L_LINES); }
        } else if (is(el, "alignment")) {
            v = xa(x, "horizontal");
            if (v && !is(v, "general")) X->st.align = (u8)(is(v, "right") ? 3 : is(v, "center") || is(v, "centerContinuous") || is(v, "distributed") ? 2 : 1);
            if (xa_on(x, "wrapText", 0)) X->st.flags |= ST_WRAP;
            v = xa(x, "vertical");
            if (xa_int(x, "textRotation", 0) || xa_int(x, "indent", 0) || is(v, "top") || is(v, "center")) left(L_ALIGN);
        }
        break;
    }
}
static void st_close(struct xml *x, const char *el)
{
    if (X->sect != 'x' || !is(el, "xf")) return;
    int n = bk_mkstyle(X->b, &X->st);
    if (zd_grow(&X->xf, X->nxf, sizeof *X->xf)) { x->err = -ENOMEM; return; }
    X->xf[X->nxf].lose = X->j->left;
    X->xf[X->nxf++].st = (u16)(n < 0 ? 0 : n);
    X->j->left = X->was;
}
static void th_open(struct xml *x, const char *el)
{
    if (is(el, "clrScheme")) X->in_scheme = 1;
    else if (X->in_scheme && X->ntheme < 12 && (is(el, "srgbClr") || is(el, "sysClr"))) {
        const char *v = *el == 's' && el[1] == 'y' ? xa(x, "lastClr") : xa(x, "val");
        X->theme[X->ntheme++] = v ? hex(v) : 0;
    }
}
static void th_close(struct xml *x, const char *el) { (void)x; if (is(el, "clrScheme")) X->in_scheme = 0; }

/* ================================================================ texts */
static int unescape(char *s, int n)     /* _x000D_ is one character -> the length */
{
    int o = 0;
    for (int i = 0; i < n; ) {
        if (s[i] == '_' && i + 6 < n && s[i + 1] == 'x' && s[i + 6] == '_') {
            int k = 2;
            while (k < 6 && isalnum((u8)s[i + k]) && (s[i + k] | 32) <= 'f') k++;
            char h[5];
            memcpy(h, s + i + 2, 4);
            h[4] = 0;
            unsigned c = hex(h);
            if (k == 6 && c < 0x80) { if (c && c != '\r') s[o++] = (char)c; i += 7; continue; }
        }
        if (s[i] != '\r') s[o++] = s[i];
        i++;
    }
    return o;
}
static void ss_open(struct xml *x, const char *el)
{
    if (is(el, "si")) {
        if (zd_grow(&X->str, X->nstr, sizeof *X->str)) { x->err = -ENOMEM; return; }
        X->str[X->nstr++] = X->txt.n;
        X->phon = 0;
    } else if (is(el, "rPh")) X->phon = 1;
    else if (is(el, "rPr")) left(L_RICH);
    else if (is(el, "t") && X->nstr && !X->phon) x->to = &X->txt;
}
static void ss_close(struct xml *x, const char *el)
{
    if (is(el, "t")) x->to = 0;
    else if (is(el, "rPh")) X->phon = 0;
    else if (is(el, "si") && X->nstr) {
        int a = X->str[X->nstr - 1];
        if (X->txt.p) X->txt.n = a + unescape(X->txt.p + a, X->txt.n - a);
        sb_c(&X->txt, 0);
        if (X->txt.err) x->err = -ENOMEM;
    }
}

/* ================================================================ a sheet */
static int place(const char *s, int *r, int *c)
{
    int x = 0, y = 0;                   /* (each cell has one: the short way) */
    if (!s) return 0;
    for (; *s >= 'A' && *s <= 'Z'; s++) if (x < FX_COLS) x = x * 26 + *s - 'A' + 1;
    for (; *s >= '0' && *s <= '9'; s++) if (y < FX_ROWS) y = y * 10 + *s - '0';
    if (*s || !x || !y || x > FX_COLS || y > FX_ROWS) return 0;
    *r = y - 1;
    *c = x - 1;
    return 1;
}
static void text_val(struct val *v, char *s, int n)
{
    if (n > FX_STR) { n = FX_STR; while (n && ((u8)s[n] & 0xC0) == 0x80) n--; left(L_LONG); }
    for (int i = 0; i < n; i++) if (!s[i]) s[i] = ' ';
    v_str(v, s, n);
}
static void cell(struct xml *x)         /* the cell that ended, into the book */
{
    struct val v;
    int len = 0, r = X->r, c = X->c, st = X->st_n;
    if (r < 0 || r >= FX_ROWS || c < 0 || c >= FX_COLS) { left(L_PLACE); return; }
    char *t = X->has_v && X->V.p ? X->V.p : (char *)"";
    int n = X->has_v ? X->V.n : 0;
    v_empty(&v);
    switch (X->type) {
    case 's': {
        int i = 0;
        for (int k = 0; k < n && t[k] >= '0' && t[k] <= '9' && i < 200000000; k++) i = i * 10 + t[k] - '0';
        if (n && i < X->nstr) { char *s = X->txt.p + X->str[i]; text_val(&v, s, (i + 1 < X->nstr ? X->str[i + 1] : X->txt.n) - X->str[i] - 1); }
        break;
    }
    case 't': if (X->has_v) text_val(&v, t, unescape(t, n)); break;
    case 'b': v_bool(&v, *t == '1' || (*t | 32) == 't'); break;
    case 'e':
        for (int e = 1; e < E_N; e++) if (!strcmp(fx_errname[e], t)) v_err(&v, e);
        if (v.t != VT_ERR) v_err(&v, E_VALUE);
        break;
    case 'd': if (n) { for (int k = 0; k < n; k++) if (t[k] == 'Z') n = k; nf_input(t, n, '.', &v); } break;
    default:
        if (n && !zd_num(t, n, !X->exact, &v)) text_val(&v, t, n);
        else if (n && X->d1904 && nf_isdate(X->b->fmt[X->b->style[st].fmt])) { struct dec d = dec_of(1462); dec_add(&v.d, &d); }
    }
    const u8 *code = 0;
    if (X->has_f) {
        code = X->f.code;
        if (X->ftype == 'a') ;          /* (one formula for an area: its values stay) */
        else if (X->F.n) {
            len = zf_compile(&X->f, X->F.p, X->sh);
            if (X->ftype == 's' && X->si >= 0 && X->si < 1000000) {     /* the first of many: kept for the others */
                while (X->nsf <= X->si) {
                    if (zd_grow(&X->sf, X->nsf, sizeof *X->sf)) { x->err = -ENOMEM; return; }
                    X->sf[X->nsf++] = (struct shared){ 0, 0, 0, 0 };
                }
                struct shared *s = &X->sf[X->si];
                free(s->code);
                s->code = len ? malloc((size_t)len) : 0;
                s->r = r;
                s->c = c;
                s->n = s->code ? len : 0;
                if (s->code) memcpy(s->code, code, (size_t)len);
            }
        } else if (X->ftype == 's' && X->si >= 0 && X->si < X->nsf && X->sf[X->si].n) {
            struct shared *s = &X->sf[X->si];
            memcpy(X->f.code, s->code, (size_t)s->n);
            len = s->n;
            fx_offset(X->f.code, len, r - s->r, c - s->c);
        }
        if (!len) { code = 0; X->j->nformula++; left(L_FORMULA); }
        else if (!X->has_v && X->type != 't') X->j->calc = 1;
    }
    if (v.t == VT_EMPTY && !code && !st) return;
    int e = bk_put(X->b, X->sh, r, c, &v, code, len, st);
    if (e == -ENOMEM) x->err = e;       /* (a cell given twice: the first one stays) */
}
static const struct { const char *n; char op[3]; } fops[6] = { { "equal", "=" }, { "notEqual", "<>" }, { "greaterThan", ">" }, { "greaterThanOrEqual", ">=" },
    { "lessThan", "<" }, { "lessThanOrEqual", "<=" } };
static void fl_text(const char *op, const char *v)
{
    sb_puts(&X->F, op);
    sb_puts(&X->F, v);
    sb_c(&X->F, 0);
    X->fn++;
}
static void fl_open(struct xml *x, const char *el)      /* inside <autoFilter> */
{
    const char *v = xa(x, "val");
    if (is(el, "filterColumn")) { X->fcol = xa_int(x, "colId", -1); X->fn = X->fkind = X->fboth = X->ftop = 0; sb_zero(&X->F); }
    else if (is(el, "filters")) { X->fkind = FK_LIST; if (xa_on(x, "blank", 0)) fl_text("", ""); }
    else if (is(el, "filter")) fl_text("", v ? v : "");
    else if (is(el, "dateGroupItem")) {
        char t[16];
        int m = xa_int(x, "month", 0), d = xa_int(x, "day", 0), n = snprintf(t, sizeof t, "\1%04d", xa_int(x, "year", 0) % 10000);
        if (m > 0 && m < 13) n += snprintf(t + n, sizeof t - (size_t)n, "-%02d", m);
        if (n > 5 && d > 0 && d < 32) snprintf(t + n, sizeof t - (size_t)n, "-%02d", d);
        if (xa(x, "hour")) left(L_FILTER);
        fl_text("", t);
    } else if (is(el, "customFilters")) { X->fkind = FK_COND; X->fboth = xa_on(x, "and", 0); }
    else if (is(el, "customFilter")) {
        int i = 0;
        const char *o = xa(x, "operator");
        while (o && i < 6 && !is(o, fops[i].n)) i++;
        if (i == 6) { left(L_FILTER); return; }         /* (LibreOffice's "**none**" for empty cells and for full ones) */
        fl_text(fops[i].op, !v || is(v, " ") ? "" : v);
    } else if (is(el, "top10")) {
        X->fkind = FK_TOP;
        X->fn = v ? zd_milli(v, 0) / 1000 : 0;
        X->ftop = (xa_on(x, "top", 1) ? 0 : FT_BOTTOM) | (xa_on(x, "percent", 0) ? FT_PERCENT : 0);
    } else if (is(el, "dynamicFilter") || is(el, "colorFilter") || is(el, "iconFilter")) left(L_FILTER);
}
static void sh_open(struct xml *x, const char *el)
{
    const char *v;
    if (X->fcol > -3) { fl_open(x, el); return; }
    if (is(el, "c")) {
        int r, c;
        X->c++;
        if ((v = xa(x, "r"))) { if (place(v, &r, &c)) { X->r = r; X->c = c; } else X->c = -1; }
        v = xa(x, "t");
        X->type = !v || is(v, "n") ? 'n' : is(v, "s") ? 's' : is(v, "b") ? 'b' : is(v, "e") ? 'e' : is(v, "d") ? 'd' : 't';
        int s = xa_int(x, "s", 0);
        X->st_n = 0;
        if (s >= 0 && s < X->nxf) { X->st_n = X->xf[s].st; X->j->left |= X->xf[s].lose; }
        X->has_f = X->has_v = 0;
        X->F.n = X->V.n = 0;
    } else if (is(el, "v")) { X->has_v = 1; sb_zero(&X->V); x->to = &X->V; }
    else if (is(el, "f")) {
        v = xa(x, "t");
        X->has_f = 1;
        X->ftype = !v || is(v, "normal") ? 'n' : is(v, "shared") ? 's' : 'a';
        X->si = xa_int(x, "si", -1);
        sb_zero(&X->F);
        x->to = &X->F;
    } else if (is(el, "t")) { if (!X->phon) { X->has_v = 1; x->to = &X->V; } }
    else if (is(el, "rPh")) X->phon = 1;
    else if (is(el, "rPr")) left(L_RICH);
    else if (is(el, "row")) {
        X->r = xa_int(x, "r", X->r + 2) - 1;
        x->in = x->depth;               /* (its cells: quick_cell) */
        X->c = -1;
        if (xa_on(x, "hidden", 0) && X->r >= 0 && X->r < FX_ROWS && bk_rawhide(X->b->sh[X->sh], X->r, X->r)) { x->err = -ENOMEM; return; }
        if (xa_on(x, "customHeight", 0) && X->r >= 0 && X->r < FX_ROWS && (v = xa(x, "ht"))) {       /* in whole lines of the sheet's usual height */
            int m = zd_milli(v, 0), d = X->rowdef > 5000 ? X->rowdef : 15000, n = m > 409000 ? RH_MAX : (m + d / 2) / d;
            if (bk_rawrowh(X->b->sh[X->sh], X->r, (n < 1 ? 1 : n > RH_MAX ? RH_MAX : n) | RH_HAND)) { x->err = -ENOMEM; return; }
        }
        int s = xa_on(x, "customFormat", 0) ? xa_int(x, "s", 0) : 0;
        if (s > 0 && s < X->nxf && zd_shown_look(X->b, X->xf[s].st)) left(L_AREAS);
    } else if (is(el, "sheetFormatPr")) {
        X->rowdef = (v = xa(x, "defaultRowHeight")) ? zd_milli(v, 0) : 0;
    } else if (is(el, "col")) {
        int a = xa_int(x, "min", 0), b = xa_int(x, "max", 0), s = xa_int(x, "style", 0);
        int gone = xa_on(x, "hidden", 0);
        if (s > 0 && s < X->nxf && zd_shown_look(X->b, X->xf[s].st)) left(L_AREAS);
        if (a < 1 || b < a || b > FX_COLS || (!(v = xa(x, "width")) && !gone)) return;
        if (b == FX_COLS && b - a > 200) { if (gone) left(L_HIDDEN); return; }  /* (all the rest: no column anybody uses) */
        int u = v ? zd_milli(v, 0) : 0;
        u = ((u < 0 ? 0 : u > 1000000 ? 1000000 : u) * 8 - 5714 + 500) / 1000;  /* (first: a damaged file's times 8 is past an int) */
        for (; a <= b; a++) if (bk_colw(X->b, X->sh, a - 1, (u < 4 ? gone ? 0 : 4 : u > 2000 ? 2000 : u) | (gone ? CW_HID : 0))) { x->err = -ENOMEM; return; }
        bk_forget(X->b);
    } else if (is(el, "pane")) {
        if ((v = xa(x, "state")) && !strncmp(v, "frozen", 6)) {
            struct sheet *h = X->b->sh[X->sh];
            const char *xs = xa(x, "xSplit"), *ys = xa(x, "ySplit");
            int c = xs ? zd_milli(xs, 0) / 1000 : 0, r = ys ? zd_milli(ys, 0) / 1000 : 0;
            if (r >= 0 && r <= 200) h->fr = h->top = r;
            if (c >= 0 && c <= 50) h->fc = h->left = c;
        }
    } else if (is(el, "selection")) {
        struct sheet *h = X->b->sh[X->sh];
        int r, c;
        if (place(xa(x, "activeCell"), &r, &c)) { h->cr = h->ar = r; h->cc = h->ac = c; }
    } else if (is(el, "mergeCell")) {
        struct area a;
        int e = -EINVAL;
        if ((v = xa(x, "ref")) && fx_parse_area(v, (int)strlen(v), &a) == (int)strlen(v)) {
            const int m[4] = { a.r0, a.c0, a.r1, a.c1 };
            e = bk_rawmerge(X->b->sh[X->sh], m);
        }
        if (e == -ENOMEM) x->err = e;
        else if (e) left(L_MERGE);
    }
    else if (is(el, "conditionalFormatting")) {
        free(X->sqref);
        X->sqref = (v = xa(x, "sqref")) ? strdup(v) : 0;
        X->cfop[0] = 0;
        if (!X->sqref) left(L_COND);
    } else if (is(el, "cfRule")) {
        static const char *const op[6][2] = { { "lessThan", "<" }, { "lessThanOrEqual", "<=" }, { "equal", "=" }, { "notEqual", "<>" }, { "greaterThanOrEqual", ">=" }, { "greaterThan", ">" } };
        const char *t = xa(x, "type");
        X->cfop[0] = 0;
        X->cfid = xa_int(x, "dxfId", -1);
        v = xa(x, "operator");
        sb_zero(&X->V);
        if (!t || !X->sqref || X->cfid < 0 || X->cfid >= X->ndxf || X->dxf[X->cfid].lose) left(L_COND);
        else if (is(t, "containsText") && (v = xa(x, "text")) && *v && !(v)[zd_span(v, "*?~\"", 0)]) {
            strcpy(X->cfop, "=*");
            sb_puts(&X->V, "\"");
            sb_puts(&X->V, v);
            sb_puts(&X->V, "*\"");
        } else {
            for (int i = 0; i < 6 && v && is(t, "cellIs"); i++) if (is(v, op[i][0])) strcpy(X->cfop, op[i][1]);
            if (!X->cfop[0]) left(L_COND);
        }
    } else if (is(el, "formula") && X->cfop[0] && X->cfop[1] != '*') { sb_zero(&X->V); x->to = &X->V; }
    else if (is(el, "dataValidation")) left(L_VALID);
    else if (is(el, "autoFilter")) {
        struct area a;
        X->fcol = -2;
        v = xa(x, "ref");
        if (!v || !fx_parse_area(v, (int)strlen(v), &a) || !zd_filter(X->j, X->sh, &a)) left(L_FILTER);
    }
    else if (is(el, "hyperlink")) left(L_LINK);
    else if (is(el, "sheetProtection")) left(L_PROTECT);
    else if (is(el, "tablePart")) left(L_TABLES);
    else if (is(el, "rowBreaks") || is(el, "colBreaks")) left(L_PRINT);
    else if (is(el, "pageSetUpPr") || is(el, "pageMargins") || is(el, "pageSetup")) {
        struct pageset *p = zd_page(X->j, X->sh);
        if (!p) { x->err = -ENOMEM; return; }
        if (el[4] == 'M') {             /* (inches; one for all four sides) */
            int m = (v = xa(x, "left")) ? zd_milli(v, 0) : 0;
            if (m > 0) p->mm = (u8)(m > 1968 ? PS_MMMAX : m < 197 ? PS_MMMIN : (m * 254 + 5000) / 10000);
        } else if (is(el, "pageSetUpPr")) p->flags |= xa_on(x, "fitToPage", 1) ? 0 : PS_FULL;
        else {
            int paper = xa_int(x, "paperSize", 9), pc = xa_int(x, "scale", 100);
            if ((v = xa(x, "orientation")) && is(v, "landscape")) p->flags |= PS_SIDE;
            if (paper == 1) p->flags |= PS_LETTER;
            if ((paper != 1 && paper != 9) || pc != 100) left(L_PRINT);
        }
    }
}
/* <c r="B7" s="3"><f>A1*2</f><v>12</v></c>, whole and written so: most of a file, read in one go. Anything else in it, or
 * its end in the next piece: 0, and it comes element by element as all the rest */
FAST static int quick_cell(struct xml *x, const char *p, const char *e)
{
    const char *q = p + 3, *f = 0, *fe = 0, *v = 0, *ve = 0;
    int r = X->r, c = X->c + 1, s = 0, type = 'n';
    if (p[1] != 'c') return 0;
    while (q < e && *q != '>') {
        if (e - q < 5) return 0;
        if (*q == '/' && q[1] == '>') break;
        char a = *q;
        if (q[1] != '=' || q[2] != '"') return 0;
        q += 3;
        if (a == 'r') {
            int k = 0, n = 0;
            for (; q < e && *q >= 'A' && *q <= 'Z'; q++) if (k <= FX_COLS) k = (k << 4) + (k << 3) + (k << 1) + *q - 'A' + 1;
            for (; q < e && *q >= '0' && *q <= '9'; q++) if (n <= FX_ROWS) n = (n << 3) + (n << 1) + *q - '0';
            if (!k || !n || k > FX_COLS || n > FX_ROWS) return 0;
            c = k - 1;
            r = n - 1;
        } else if (a == 's') for (; q < e && *q >= '0' && *q <= '9'; q++) { if (s > 100000) return 0; s = s * 10 + *q - '0'; }
        else if (a == 't') { type = *q++; if (type != 's' && type != 'b' && type != 'n') return 0; }
        else return 0;
        if (q >= e || *q != '"') return 0;
        if (++q < e && *q == ' ') q++;
    }
    if (e - q < 2) return 0;
    if (*q == '/') q += 2;
    else {
        q++;
        if (e - q > 4 && q[0] == '<' && q[1] == 'f' && q[2] == '>') {
            for (f = q += 3; q < e && *q != '<' && *q != '&'; q++) ;
            if (e - q < 5 || gu32((const u8 *)q) != 0x3C2F663E) return 0;
            fe = q;
            q += 4;
        }
        if (e - q > 4 && q[0] == '<' && q[1] == 'v' && q[2] == '>') {
            for (v = q += 3; q < e && *q != '<' && *q != '&'; q++) ;
            if (e - q < 5 || gu32((const u8 *)q) != 0x3C2F763E) return 0;
            ve = q;
            q += 4;
        }
        if (e - q < 4 || gu32((const u8 *)q) != 0x3C2F633E) return 0;
        q += 4;
    }
    X->r = r;
    X->c = c;
    X->type = (char)type;
    X->st_n = 0;
    if (s < X->nxf) { X->st_n = X->xf[s].st; X->j->left |= X->xf[s].lose; }
    X->has_f = f != 0;
    X->has_v = v != 0;
    X->ftype = 'n';
    X->F.n = X->V.n = 0;
    if (f) sb_put(&X->F, f, (int)(fe - f));
    if (v) sb_put(&X->V, v, (int)(ve - v));
    if (X->F.err || X->V.err) x->err = -ENOMEM;
    else cell(x);
    return (int)(q - p);
}
static void sh_close(struct xml *x, const char *el)
{
    if (X->fcol > -3) {
        if (is(el, "autoFilter")) X->fcol = -3;
        else if (is(el, "filterColumn") && X->fkind && zd_fcol(X->b->sh[X->sh], X->fcol, X->fkind, X->fboth, X->ftop, X->fn, &X->F)) x->err = -ENOMEM;
        if (X->F.err) x->err = -ENOMEM;
        return;
    }
    if (is(el, "c")) cell(x);
    else if (is(el, "v") || is(el, "f") || is(el, "t")) x->to = 0;
    else if (is(el, "rPh")) X->phon = 0;
    else if (is(el, "formula")) x->to = 0;
    else if (is(el, "cfRule") && X->cfop[0]) {
        struct area a;
        const struct dxf *d = &X->dxf[X->cfid];
        for (const char *p = X->sqref; *p; ) {
            int n = zd_span(p, " ", 0);
            if (fx_parse_area(p, n, &a) == n && n) { a.sh = X->sh; int e = zd_rule(X->j, &a, X->cfop, X->V.p ? X->V.p : "", d->fg, d->bg); if (e) x->err = e; }
            p += n;
            while (*p == ' ') p++;
        }
        X->cfop[0] = 0;
    }
}

/* ================================================================ charts */
static struct area AN;
static void dr_open(struct xml *x, const char *el)
{
    if (is(el, "from")) { X->ctx = 1; AN = (struct area){ 0, 0, 0, -1, -1 }; X->lit = 0; }
    else if (is(el, "to")) X->ctx = 2;
    else if (is(el, "ext") && X->ctx != 2 && xa(x, "cx")) {     /* (no other corner: a size in 1/914400 inch) */
        int w = xa_int(x, "cx", 0) / 609600, h = xa_int(x, "cy", 0) / 190500;
        if (AN.r1 < 0) { AN.r1 = AN.r0 + (h < 5 ? 5 : h) - 1; AN.c1 = AN.c0 + (w < 1 ? 1 : w) - 1; }
    } else if (X->ctx && (is(el, "col") || is(el, "row") || is(el, "colOff") || is(el, "rowOff"))) { sb_zero(&X->V); x->to = &X->V; }
    else if (is(el, "chart")) {
        const char *id = xa(x, "id");
        if (!id || X->nanc >= CH_SHEET || zd_grow(&X->anc, X->nanc, sizeof *X->anc)) return;
        snprintf(X->anc[X->nanc].id, sizeof X->anc->id, "%s", id);
        X->anc[X->nanc++].at = AN;
    } else if (is(el, "pic") || is(el, "sp") || is(el, "cxnSp")) left(L_PICTURE);
}
static void dr_close(struct xml *x, const char *el)
{
    if (is(el, "from") || is(el, "to")) X->ctx = 0;
    if (!x->to) return;
    int v = X->V.p ? xa_num(X->V.p, 0) : 0;
    x->to = 0;
    if (is(el, "col")) { if (X->ctx == 1) AN.c0 = v; else AN.c1 = v - 1; }
    else if (is(el, "row")) { if (X->ctx == 1) AN.r0 = v; else AN.r1 = v - 1; }
    else { int c = v > 300000, r = v > 90000; if (is(el, "rowOff")) { if (X->ctx == 1) AN.r0 += r; else AN.r1 += r; } else if (X->ctx == 1) AN.c0 += c; else AN.c1 += c; }      /* (past the cell's middle) */
}
static void ch_open(struct xml *x, const char *el)
{
    const char *v = xa(x, "val");
    int d = x->depth - X->cd;           /* 1 below <chart>, 2 below <plotArea> .. */
    if (is(el, "chart") && !X->cd) X->cd = x->depth;
    else if (!X->cd) return;
    else if (is(el, "title")) { if (d == 1) X->ctx = 4; else left(L_CHPART); }
    else if (X->ctx == 4 && is(el, "t")) x->to = &X->tt;
    else if (d == 2 && ends(el, "Chart")) {
        X->group = 1;
        if (X->groups++) {              /* a second one: the last series, a line with its own axis; else not ours */
            if (X->groups == 2 && is(el, "lineChart") && X->zc.nser) { X->zc.flags |= CF_AXIS2; X->lone = X->zc.nser; } else X->zc.bad = 1;
            return;
        }
        X->zc.kind = is(el, "barChart") ? CH_COLUMN : is(el, "lineChart") ? CH_LINE : is(el, "pieChart") ? CH_PIE : is(el, "scatterChart") ? CH_POINTS : 0;
        if (!X->zc.kind) X->zc.bad = 1;
    } else if (is(el, "axId") && X->group) {
        if (X->group == 1 && X->groups < 3) X->axid[X->groups - 1] = xa_int(x, "val", 0);
        X->group = 2;
    } else if (is(el, "barDir")) { if (is(v, "bar")) X->zc.kind = CH_BAR; }
    else if (is(el, "grouping")) {
        if (is(v, "stacked") && X->groups == 1 && (X->zc.kind == CH_COLUMN || X->zc.kind == CH_BAR)) X->zc.flags |= CF_STACK;
        else if (is(v, "percentStacked") || (is(v, "stacked") && X->groups < 2)) X->zc.bad = 1;    /* (one line alone: nothing to pile) */
    }
    else if (is(el, "legend") && d == 1) X->zc.flags |= CF_LEGEND;
    else if (is(el, "ser")) { for (int i = 0; i < 3; i++) X->R[i].n = 0; X->lit = X->bare = 0; X->serd = x->depth; X->ctx = 5; }
    else if (X->ctx >= 5 && (is(el, "tx") || is(el, "cat") || is(el, "val") || is(el, "xVal") || is(el, "yVal")) && X->ctx < 9) X->ctx = is(el, "tx") ? 6 : is(el, "cat") || is(el, "xVal") ? 7 : 8;
    else if (X->ctx == 5 && is(el, "ln") && x->depth - X->serd == 2) X->bare = 1;       /* (points: the line that joins them) */
    else if (X->ctx == 5 && is(el, "noFill") && X->bare && x->depth - X->serd == 3) X->bare = 2;
    else if (X->ctx == 7 && ends(el, "Lit") && X->zc.kind == CH_POINTS) X->zc.bad = 1;
    else if (X->ctx >= 6 && is(el, "f")) x->to = &X->R[X->ctx - 6];
    else if (X->ctx == 6 && is(el, "v") && !X->R[0].n) { X->lit = 1; x->to = &X->R[0]; }
    else if (X->ctx >= 5 && (is(el, "trendline") || is(el, "errBars"))) left(L_CHPART);
    else if ((is(el, "showVal") || is(el, "showPercent") || is(el, "showCatName")) && xa_on(x, "val", 1)) left(L_CHPART);
}
static void ch_close(struct xml *x, const char *el)
{
    if (is(el, "title")) { if (x->depth - X->cd == 1) X->ctx = 0; }
    else if (X->cd && x->depth - X->cd == 2 && ends(el, "Chart")) X->group = 0;
    else if (is(el, "t") || is(el, "f") || is(el, "v")) x->to = 0;
    else if (is(el, "p") && X->ctx == 4 && X->tt.n) sb_c(&X->tt, ' ');
    else if (X->ctx >= 6 && (is(el, "tx") || is(el, "cat") || is(el, "val") || is(el, "xVal") || is(el, "yVal"))) X->ctx = 5;
    else if (is(el, "ser") && X->ctx) {
        for (int i = 0; i < 3; i++) zc_part(&X->zc, i, X->R[i].n ? X->R[i].p : 0, !i && X->lit);
        if (X->zc.kind == CH_POINTS && X->bare < 2) left(L_CHPART);     /* (its points are joined there) */
        X->ctx = 0;
    }
}
static const char *rel_id(const char *id) { for (int i = 0; i < X->nrel; i++) if (is(X->rel[i].id, id)) return X->rel[i].to; return 0; }
/* a part's own relations, dir and name from p -> dir's length in *dir */
static int rels_of(const char *p, char *dir, int cap)
{
    char q[340];
    const char *s = strrchr(p, '/');
    snprintf(dir, (size_t)cap, "%.*s", s ? (int)(s - p) + 1 : 0, p);
    snprintf(q, sizeof q, "%s_rels/%s.rels", dir, s ? s + 1 : p);
    rels_free();
    int r = part(q, rel_open, none);
    X->j->why[0] = 0;
    return r;
}
static int charts(const char *sheet)    /* the charts of the sheet just read (the relations are this function's meanwhile) */
{
    void *keep = X->rel;
    int nkeep = X->nrel, r;
    char dir[300], p[300], dw[300];
    const char *w;
    X->rel = 0;
    X->nrel = X->nanc = X->ctx = 0;
    if ((r = rels_of(sheet, dir, sizeof dir))) goto out;
    if (!(w = rel_of(6))) goto out;
    target(dir, w, dw, sizeof dw);
    AN = (struct area){ 0, 0, 0, 14, 5 };
    if ((r = part(dw, dr_open, dr_close)) || !X->nanc) goto out;
    r = rels_of(dw, dir, sizeof dir);
    for (int i = 0; i < X->nanc && !r; i++) {
        if (!(w = rel_id(X->anc[i].id))) continue;
        target(dir, w, p, sizeof p);
        zc_begin(&X->zc, &X->f, X->sh);
        X->cd = X->ctx = X->groups = X->group = X->lone = X->axid[0] = X->axid[1] = 0;
        sb_zero(&X->tt);
        if ((r = part(p, ch_open, ch_close))) break;
        X->seen++;
        if (X->groups != 1 && (X->groups != 2 || X->zc.nser != X->lone + 1 || X->axid[0] == X->axid[1] || X->zc.kind == CH_BAR)) X->zc.bad = 1;
        while (X->tt.n && X->tt.p[X->tt.n - 1] == ' ') X->tt.p[--X->tt.n] = 0;
        r = zc_end(&X->zc, &X->anc[i].at, X->tt.p);
    }
out:
    rels_free();
    free(X->rel);
    X->rel = keep;
    X->nrel = nkeep;
    if (r == -ENOENT) { r = 0; X->j->why[0] = 0; }
    return r;
}

static int read_all(void)
{
    char dir[80] = "", p[300];
    const char *w;
    struct zin *z = &X->z;
    int r;
    /* where the workbook is, then its parts */
    if ((r = part("_rels/.rels", rel_open, none)) && r != -ENOENT) return r;
    w = rel_of(2);
    target("", w ? w : "xl/workbook.xml", p, sizeof p);
    rels_free();
    char *s = strrchr(p, '/');
    char wb[300];
    snprintf(wb, sizeof wb, "%s", p);
    if (s && s - p < 70) { memcpy(dir, p, (size_t)(s - p + 1)); dir[s - p + 1] = 0; }
    if (zi_find(z, wb) < 0) {
        if (zi_like(z, "EncryptedPackage")) snprintf(X->j->why, sizeof X->j->why, "locked with a password");
        else snprintf(X->j->why, sizeof X->j->why, "%s", zi_find(z, "mimetype") >= 0 ? "a document of another program" : "not an Excel document");
        return -EINVAL;
    }
    if (strstr(wb, ".bin")) { snprintf(X->j->why, sizeof X->j->why, "Excel's binary kind (.xlsb): not read here"); return -EINVAL; }
    snprintf(p, sizeof p, "%s_rels/%s.rels", dir, s ? wb + strlen(dir) : wb);
    if ((r = part(p, rel_open, none)) && r != -ENOENT) return r;
    sb_zero(&X->V);
    if (!part("docProps/app.xml", app_open, app_close)) X->exact = X->V.p && !strcmp(X->V.p, "Zenith Sheet");
    X->j->why[0] = 0;
    if (zi_like(z, "xl/vbaProject")) left(L_MACRO);
    if (zi_like(z, "xl/chartsheets/") || zi_like(z, "xl/charts/chartEx") || zi_like(z, "xl/ctrlProps")) left(L_CHART);
    if (zi_like(z, "xl/media/") || zi_like(z, "xl/diagrams/") || zi_like(z, "xl/embeddings/")) left(L_PICTURE);
    if (zi_like(z, "xl/comments") || zi_like(z, "xl/threadedComments/")) left(L_COMMENT);
    if (zi_like(z, "xl/pivotTables/")) left(L_PIVOT);
    if ((r = part(wb, wb_open, wb_close))) return r;
    if (!X->ntab) { snprintf(X->j->why, sizeof X->j->why, "damaged (no sheets in it)"); return -EINVAL; }
    if ((w = rel_of(5))) { target(dir, w, p, sizeof p); if ((r = part(p, th_open, th_close)) && r != -ENOENT) return r; }
    if ((w = rel_of(4))) { target(dir, w, p, sizeof p); if ((r = part(p, st_open, st_close)) && r != -ENOENT) return r; }
    if ((w = rel_of(3))) { target(dir, w, p, sizeof p); if ((r = part(p, ss_open, ss_close)) && r != -ENOENT) return r; }
    for (int i = 0; i < X->ntab; i++) {
        if (X->tab[i].sh < 0) continue;
        w = 0;
        for (int k = 0; k < X->nrel; k++) if (is(X->rel[k].id, X->tab[i].id)) w = X->rel[k].to;
        target(dir, w, p, sizeof p);
        X->sh = X->tab[i].sh;
        X->r = X->c = -1;
        X->phon = 0;
        X->fcol = -3;
        X->x.quick = quick_cell;
        for (int k = 0; k < X->nsf; k++) free(X->sf[k].code);
        X->nsf = 0;
        if ((r = part(p, sh_open, sh_close))) { if (r == -ENOENT) snprintf(X->j->why, sizeof X->j->why, "damaged (a sheet is missing)"); return r; }
        if (zi_like(z, "xl/drawings/") && (r = charts(p))) return r;
    }
    if (zi_like(z, "xl/charts/chart") > X->seen) left(L_CHART);         /* (some that no sheet showed) */
    return 0;
}
int xlsx_read(struct filejob *j)
{
    if (!(X = calloc(1, sizeof *X))) return -ENOMEM;
    X->j = j;
    X->b = j->b;
    int r = zf_init(&X->f, j);
    if (!r) r = zi_open(&X->z, j);
    if (!r) { r = read_all(); zi_close(&X->z); }
    rels_free();
    free(X->rel);
    for (int i = 0; i < X->ntab; i++) free(X->tab[i].id);
    free(X->tab);
    free(X->defname);
    for (int i = 0; i < X->nfmt; i++) free(X->fmt[i].code);
    free(X->fmt);
    free(X->font);
    free(X->dxf);
    free(X->sqref);
    free(X->fill);
    free(X->border);
    free(X->xf);
    free(X->str);
    for (int i = 0; i < X->nsf; i++) free(X->sf[i].code);
    free(X->sf);
    free(X->anc);
    for (int i = 0; i < 3; i++) sb_free(&X->R[i]);
    sb_free(&X->tt);
    sb_free(&X->txt);
    sb_free(&X->F);
    sb_free(&X->V);
    zf_free(&X->f);
    free(X);
    X = 0;
    return r;
}

/* ================================================================ writing */
#define NS "xmlns=\"http://schemas.openxmlformats.org/"
#define NR "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
#define CT "application/vnd.openxmlformats-officedocument.spreadsheetml."
#define RT "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
struct look { u16 font, fill; };        /* a style's numbers in the file */
static void colour_out(struct zout *o, const char *el, unsigned c) { zo_f(o, "<%s rgb=\"FF%06X\"/>", el, c & 0xFFFFFF); }
static void dxfs_out(struct zout *o, const struct book *b)      /* a look for each condition, in the sheets' order */
{
    int n = 0;
    for (int s = 0; s < b->nsh; s++) if (b->sh[s]->rules) n += b->sh[s]->rules->n;
    if (!n) return;
    zo_f(o, "<dxfs count=\"%d\">", n);
    for (int s = 0; s < b->nsh; s++)
        for (int i = 0; b->sh[s]->rules && i < b->sh[s]->rules->n; i++) {
            const struct crule *k = &b->sh[s]->rules->v[i];
            zo_s(o, "<dxf>");
            if (k->fg) { zo_s(o, "<font>"); colour_out(o, "color", k->fg); zo_s(o, "</font>"); }
            if (k->bg) { zo_s(o, "<fill><patternFill>"); colour_out(o, "bgColor", k->bg); zo_s(o, "</patternFill></fill>"); }
            zo_s(o, "</dxf>");
        }
    zo_s(o, "</dxfs>");
}
static int styles_out(struct zout *o, const struct book *b)
{
    static const u8 num[FMT_N] = { 0, 1, 2, 3, 4, 9, 10, 11, 164, 165, 166, 49 };
    struct look *l = calloc((size_t)b->nstyle + 1, sizeof *l);
    int nf = 0, nb = 2;
    if (!l) return -ENOMEM;
    for (int i = 0; i < b->nstyle; i++) {       /* equal fonts and grounds once: Excel takes 1024 fonts */
        const struct style *s = &b->style[i], *p;
        int k;
        for (k = 0; k < i; k++) { p = &b->style[k]; if ((p->flags & 7) == (s->flags & 7) && p->fg == s->fg) break; }
        l[i].font = k < i ? l[k].font : (u16)nf++;
        for (k = 0; k < i; k++) if (b->style[k].bg == s->bg) break;
        l[i].fill = !s->bg ? 0 : k < i ? l[k].fill : (u16)nb++;
    }
    zo_begin(o, "xl/styles.xml", 0);
    zo_s(o, XMLHEAD "<styleSheet " NS "spreadsheetml/2006/main\">");
    zo_f(o, "<numFmts count=\"%d\">", 3 + b->nfmt - FMT_N);
    for (int i = FMT_DATE; i < b->nfmt; i++) {
        if (i == FMT_TEXT) continue;
        zo_f(o, "<numFmt numFmtId=\"%d\" formatCode=\"", 164 + i - FMT_DATE);
        zo_esc(o, b->fmt[i], (int)strlen(b->fmt[i]), 0);
        zo_s(o, "\"/>");
    }
    zo_f(o, "</numFmts><fonts count=\"%d\">", nf);
    for (int i = 0, k = 0; i < b->nstyle; i++) {
        const struct style *s = &b->style[i];
        if (l[i].font != k) continue;
        k++;
        zo_f(o, "<font>%s%s%s<sz val=\"10\"/>", s->flags & ST_BOLD ? "<b/>" : "", s->flags & ST_ITALIC ? "<i/>" : "", s->flags & ST_UNDER ? "<u/>" : "");
        if (s->fg) colour_out(o, "color", s->fg);
        zo_s(o, "<name val=\"Arial\"/><family val=\"2\"/></font>");
    }
    zo_f(o, "</fonts><fills count=\"%d\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>", nb);
    for (int i = 0, k = 2; i < b->nstyle; i++) {
        if (l[i].fill != k) continue;
        k++;
        zo_s(o, "<fill><patternFill patternType=\"solid\">");
        colour_out(o, "fgColor", b->style[i].bg);
        zo_s(o, "<bgColor indexed=\"64\"/></patternFill></fill>");
    }
    zo_s(o, "</fills><borders count=\"16\">");
    for (int i = 0; i < 16; i++) {
        static const struct { const char *n; u8 f; } side[4] = { { "left", ST_LINE_L }, { "right", ST_LINE_R }, { "top", ST_LINE_T }, { "bottom", ST_LINE_B } };
        zo_s(o, "<border>");
        for (int k = 0; k < 4; k++) {
            if (i << 4 & side[k].f) zo_f(o, "<%s style=\"thin\"><color auto=\"1\"/></%s>", side[k].n, side[k].n);
            else zo_f(o, "<%s/>", side[k].n);
        }
        zo_s(o, "<diagonal/></border>");
    }
    zo_f(o, "</borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs><cellXfs count=\"%d\">", b->nstyle);
    for (int i = 0; i < b->nstyle; i++) {
        static const char *const al[4] = { "", "left", "center", "right" };
        const struct style *s = &b->style[i];
        int f = s->fmt < FMT_N ? num[s->fmt] : 164 + s->fmt - FMT_DATE;
        zo_f(o, "<xf numFmtId=\"%d\" fontId=\"%d\" fillId=\"%d\" borderId=\"%d\" xfId=\"0\"%s%s%s%s", f, l[i].font, l[i].fill, s->flags >> 4,
             f ? " applyNumberFormat=\"1\"" : "", l[i].font ? " applyFont=\"1\"" : "", s->bg ? " applyFill=\"1\"" : "", s->flags >> 4 ? " applyBorder=\"1\"" : "");
        if (s->align || s->flags & ST_WRAP) {
            zo_s(o, " applyAlignment=\"1\"><alignment");
            if (s->align) zo_3(o, " horizontal=\"", al[s->align & 3], "\"");
            zo_s(o, s->flags & ST_WRAP ? " wrapText=\"1\"/></xf>" : "/></xf>");
        }
        else zo_s(o, "/>");
    }
    zo_s(o, "</cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>");
    dxfs_out(o, b);
    zo_s(o, "</styleSheet>");
    zo_end(o);
    free(l);
    return 0;
}
static void row_out(struct zout *o, const struct sheet *h, int r, const char *end)
{
    int n = bk_hand(h, r);
    zo_d(o, "<row r=\"", r + 1, bk_ishid(h, r) ? "\" hidden=\"1\"" : "\"");
    if (n) zo_d(o, " ht=\"", n * 13, "\" customHeight=\"1\"");
    zo_s(o, end);
}
static void rows_out(struct zout *o, const struct sheet *h, int from, int to)   /* the empty rows from up to `to` that are hidden or have a height of their own */
{
    for (int r = from; r < to; r++) if (bk_ishid(h, r) || bk_hand(h, r)) row_out(o, h, r, "/>");
}
static void rules_out(struct zout *o, const struct book *b, int sh)
{
    static const char *const op[6] = { "equal", "notEqual", "lessThan", "greaterThan", "lessThanOrEqual", "greaterThanOrEqual" };
    const struct crules *u = b->sh[sh]->rules;
    int id = 0;
    for (int i = 0; i < sh; i++) if (b->sh[i]->rules) id += b->sh[i]->rules->n;
    for (int i = 0; u && i < u->n; i++, id++) {
        const struct crule *k = &u->v[i];
        const char *p = zd_part(k);
        char v[16], w[16];
        if (k->q.wild && !p) { zd_left(o->j, L_COND); continue; }
        fx_refname(k->a.r0, k->a.c0, v);
        fx_refname(k->a.r1, k->a.c1, w);
        zo_f(o, "<conditionalFormatting sqref=\"%s:%s\"><cfRule type=\"%s\" dxfId=\"%d\" priority=\"%d\" operator=\"%s\"", v, w, p ? "containsText" : "cellIs", id, i + 1, p ? "containsText" : op[k->q.op - OP_EQ]);
        if (p) { zo_s(o, " text=\""); zo_esc(o, p, (int)strlen(p), 1); zo_s(o, "\"><formula>NOT(ISERROR(SEARCH("); }
        else zo_s(o, "><formula>");
        zo_rule(o, k, 0);
        if (p) zo_f(o, ",%s)))", v);
        zo_s(o, "</formula></cfRule></conditionalFormatting>");
    }
}
static void filter_out(struct zout *o, const struct filter *f)
{
    char t[600], u[16], w[16];
    fx_refname(f->r0, f->c0, u);
    fx_refname(f->r1, f->c1, w);
    zo_f(o, "<autoFilter ref=\"%s:%s\"%s", u, w, f->col ? ">" : "/>");
    if (!f->col) return;
    for (int c = f->c0; c <= f->c1; c++) {      /* (in the columns' order) */
        const struct fcol *k = fl_col(f, c);
        const char *p = k ? k->t : 0;
        if (!k) continue;
        zo_d(o, "<filterColumn colId=\"", c - f->c0, "\">");
        if (k->kind == FK_TOP) zo_f(o, "<top10%s%s val=\"%d\"/>", k->top & FT_BOTTOM ? " top=\"0\"" : "", k->top & FT_PERCENT ? " percent=\"1\"" : "", k->n);
        else if (k->kind == FK_LIST) {
            int blank = 0;
            for (int i = 0; i < k->n; i++, p += strlen(p) + 1) blank |= !*p;
            zo_s(o, blank ? "<filters blank=\"1\">" : "<filters>");
            p = k->t;
            for (int days = 0; days < 2; days++, p = k->t)
                for (int i = 0; i < k->n; i++, p += strlen(p) + 1) {
                    if (!*p || (*p == 1) != days) continue;
                    if (!days) { zo_s(o, "<filter val=\""); zo_esc(o, p, (int)strlen(p), 1); zo_s(o, "\"/>"); continue; }
                    int l = (int)strlen(p);
                    zo_d(o, "<dateGroupItem year=\"", xa_num(p + 1, 0), "\"");
                    if (l > 6) zo_d(o, " month=\"", xa_num(p + 6, 0), "\"");
                    if (l > 9) zo_d(o, " day=\"", xa_num(p + 9, 0), "\"");
                    zo_f(o, " dateTimeGrouping=\"%s\"/>", l > 9 ? "day" : l > 6 ? "month" : "year");
                }
            zo_s(o, "</filters>");
        } else {
            zo_s(o, k->both && k->n > 1 ? "<customFilters and=\"1\">" : "<customFilters>");
            for (int i = 0; i < k->n; i++, p += strlen(p) + 1) {
                int op = zd_crit(p, t, sizeof t), q = op == OP_EQ ? 0 : op == OP_NE ? 1 : op == OP_GT ? 2 : op == OP_GE ? 3 : op == OP_LT ? 4 : 5;
                zo_f(o, "<customFilter operator=\"%s\" val=\"", fops[q].n);
                zo_esc(o, *t || q != 1 ? t : " ", *t || q != 1 ? (int)strlen(t) : 1, 1);
                zo_s(o, "\"/>");
            }
            zo_s(o, "</customFilters>");
        }
        zo_s(o, "</filterColumn>");
    }
    zo_s(o, "</autoFilter>");
}
static int ncharts(const struct sheet *h) { int n = 0; for (int i = 0; i < h->nch; i++) n += h->ch[i] != 0; return n; }
#define DR "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
static void ser_out(struct zout *o, const struct book *b, int sh, const struct chart *c, int i, int kind)
{
    int xy = kind == CH_POINTS;
    static const char *const ww[3] = { "tx", "cat", "val" }, *const wxy[3] = { "tx", "xVal", "yVal" };
    const char *const *w = xy ? wxy : ww;
    const u8 *t[3];
    ch_ser(c, i, t);
    zo_d(o, "<c:ser><c:idx val=\"", i, "\"/>");
    zo_d(o, "<c:order val=\"", i, "\"/>");
    for (int k = 0; k < 3; k++) {
        const char *num = k == 2 || (k && xy) ? "num" : "str";
        if (k == 1) {               /* (the looks stand between the name and the labels; without them nothing is seen: there is no theme) */
            unsigned col = ch_hue[i & 7];
            if (kind == CH_LINE || xy) {
                static const char *const sym[] = { "square", "diamond", "triangle", "circle", "x" };
                if (xy) zo_s(o, "<c:spPr><a:ln w=\"25400\"><a:noFill/></a:ln></c:spPr>");
                else zo_f(o, "<c:spPr><a:ln w=\"25400\"><a:solidFill><a:srgbClr val=\"%06X\"/></a:solidFill></a:ln></c:spPr>", col);
                zo_f(o, "<c:marker><c:symbol val=\"%s\"/><c:size val=\"6\"/><c:spPr><a:solidFill><a:srgbClr val=\"%06X\"/></a:solidFill></c:spPr></c:marker>", sym[i % 5], col);
            } else if (kind != CH_PIE) zo_f(o, "<c:spPr><a:solidFill><a:srgbClr val=\"%06X\"/></a:solidFill></c:spPr><c:invertIfNegative val=\"0\"/>", col);
            else for (int q = 0, n = zc_points(b, sh, t[2]); q < n; q++)
                zo_f(o, "<c:dPt><c:idx val=\"%d\"/><c:bubble3D val=\"0\"/><c:spPr><a:solidFill><a:srgbClr val=\"%06X\"/></a:solidFill></c:spPr></c:dPt>", q, ch_hue[q & 7]);
        }
        if (t[k][0] == OP_MISS) continue;
        if (t[k][0] == OP_STR) { zo_s(o, "<c:tx><c:v>"); zo_esc(o, (const char *)t[k] + 2, t[k][1], 0); zo_s(o, "</c:v></c:tx>"); continue; }
        zo_f(o, "<c:%s><c:%sRef><c:f>", w[k], num);
        zc_out(o, b, sh, t[k], 0);
        zo_f(o, "</c:f></c:%sRef></c:%s>", num, w[k]);
    }
    zo_s(o, kind == CH_LINE || xy ? "<c:smooth val=\"0\"/></c:ser>" : "</c:ser>");
}
static void chart_out(struct zout *o, const struct book *b, int sh, const struct chart *c)
{
    int xy = c->kind == CH_POINTS, two = ch_second(c), nb = c->nser - two;
    static const char *const el[] = { "", "bar", "bar", "line", "pie", "scatter" };
    zo_f(o, XMLHEAD "<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" " DR);
    zo_s(o, NR "><c:roundedCorners val=\"0\"/><c:chart>");
    if (c->tlen) {
        zo_s(o, "<c:title><c:tx><c:rich><a:bodyPr/><a:p><a:r><a:t>");
        zo_esc(o, ch_title(c), c->tlen, 0);
        zo_s(o, "</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title>");
    }
    zo_f(o, "<c:autoTitleDeleted val=\"%d\"/><c:plotArea><c:layout/><c:%sChart>", !c->tlen, el[c->kind & 7]);
    if (c->kind < CH_LINE) zo_f(o, "<c:barDir val=\"%s\"/><c:grouping val=\"%s\"/>", c->kind == CH_BAR ? "bar" : "col", ch_stacks(c) ? "stacked" : "clustered");
    else if (c->kind == CH_LINE) zo_s(o, "<c:grouping val=\"standard\"/>");
    else if (xy) zo_s(o, "<c:scatterStyle val=\"lineMarker\"/>");
    zo_d(o, "<c:varyColors val=\"", c->kind == CH_PIE, "\"/>");
    for (int i = 0; i < nb; i++) ser_out(o, b, sh, c, i, c->kind);
    if (c->kind < CH_LINE) zo_s(o, ch_stacks(c) ? "<c:gapWidth val=\"33\"/><c:overlap val=\"100\"/>" : "<c:gapWidth val=\"33\"/>");
    if (c->kind == CH_LINE) zo_s(o, "<c:marker val=\"1\"/>");
    if (c->kind == CH_PIE) zo_s(o, "<c:firstSliceAng val=\"0\"/></c:pieChart>");
    else {
        int lie = c->kind == CH_BAR;    /* (bars: the first one on top, the numbers below) */
        zo_f(o, "<c:axId val=\"1\"/><c:axId val=\"2\"/></c:%sChart>", el[c->kind]);
        if (two) {
            zo_s(o, "<c:lineChart><c:grouping val=\"standard\"/><c:varyColors val=\"0\"/>");
            ser_out(o, b, sh, c, nb, CH_LINE);
            zo_s(o, "<c:marker val=\"1\"/><c:axId val=\"3\"/><c:axId val=\"4\"/></c:lineChart>");
        }
        if (xy) zo_s(o, "<c:valAx><c:axId val=\"1\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"b\"/><c:majorGridlines/><c:tickLblPos val=\"low\"/><c:crossAx val=\"2\"/></c:valAx>");
        else {
        zo_f(o, "<c:catAx><c:axId val=\"1\"/><c:scaling><c:orientation val=\"%s\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"%s\"/>", lie ? "maxMin" : "minMax", lie ? "l" : "b");
        zo_s(o, "<c:tickLblPos val=\"low\"/><c:crossAx val=\"2\"/></c:catAx>");
        }
        zo_f(o, "<c:valAx><c:axId val=\"2\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"%s\"/><c:majorGridlines/>", lie ? "b" : "l");
        zo_f(o, "<c:crossAx val=\"1\"/>%s</c:valAx>", lie ? "<c:crosses val=\"max\"/>" : "");
        if (two) {
            zo_s(o, "<c:catAx><c:axId val=\"3\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"1\"/><c:axPos val=\"b\"/><c:crossAx val=\"4\"/></c:catAx>");
            zo_s(o, "<c:valAx><c:axId val=\"4\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"r\"/><c:crossAx val=\"3\"/><c:crosses val=\"max\"/></c:valAx>");
        }
    }
    zo_s(o, "</c:plotArea>");
    if (c->flags & CF_LEGEND) zo_s(o, "<c:legend><c:legendPos val=\"b\"/><c:overlay val=\"0\"/></c:legend>");
    zo_s(o, "<c:plotVisOnly val=\"1\"/><c:dispBlanksAs val=\"gap\"/></c:chart></c:chartSpace>");
}
/* a sheet's charts: its relation to a drawing, the drawing, each chart; n counts them through the file */
static void charts_out(struct zout *o, const struct book *b, int sh, int *n)
{
    const struct sheet *h = b->sh[sh];
    char t[60];
    int first = *n, k = 0;
    if (!ncharts(h)) return;
    snprintf(t, sizeof t, "xl/worksheets/_rels/sheet%d.xml.rels", sh + 1);
    zo_begin(o, t, 0);
    zo_f(o, XMLHEAD "<Relationships " NS "package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" RT "drawing\" Target=\"../drawings/drawing%d.xml\"/></Relationships>", sh + 1);
    zo_end(o);
    snprintf(t, sizeof t, "xl/drawings/drawing%d.xml", sh + 1);
    zo_begin(o, t, 0);
    zo_s(o, XMLHEAD "<xdr:wsDr xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" " DR NR ">");
    for (int i = 0; i < h->nch; i++) {
        struct area a;
        if (!h->ch[i] || !ch_place(h->ch[i], &a)) continue;
        k++;
        zo_f(o, "<xdr:twoCellAnchor><xdr:from><xdr:col>%d</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>%d</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:from>", a.c0, a.r0);
        zo_f(o, "<xdr:to><xdr:col>%d</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>%d</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:to>", a.c1 + 1, a.r1 + 1);
        zo_f(o, "<xdr:graphicFrame macro=\"\"><xdr:nvGraphicFramePr><xdr:cNvPr id=\"%d\" name=\"Chart %d\"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr>", k + 1, k);
        zo_s(o, "<xdr:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/></xdr:xfrm><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\">");
        zo_f(o, "<c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" r:id=\"rId%d\"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:twoCellAnchor>", k);
    }
    zo_s(o, "</xdr:wsDr>");
    zo_end(o);
    snprintf(t, sizeof t, "xl/drawings/_rels/drawing%d.xml.rels", sh + 1);
    zo_begin(o, t, 0);
    zo_s(o, XMLHEAD "<Relationships " NS "package/2006/relationships\">");
    for (int i = 1; i <= k; i++) zo_f(o, "<Relationship Id=\"rId%d\" Type=\"" RT "chart\" Target=\"../charts/chart%d.xml\"/>", i, first + i);
    zo_s(o, "</Relationships>");
    zo_end(o);
    for (int i = 0; i < h->nch; i++) {
        if (!h->ch[i]) continue;
        snprintf(t, sizeof t, "xl/charts/chart%d.xml", ++*n);
        zo_begin(o, t, 0);
        chart_out(o, b, sh, h->ch[i]);
        zo_end(o);
    }
}
static int sheet_out(struct zout *o, struct book *b, int sh, struct sb *f, char *t)
{
    const struct sheet *h = b->sh[sh];
    struct walk w;
    char nm[16];
    int r, c, at = 0;
    if (wk_open(&w, b, sh)) return -ENOMEM;
    snprintf(nm, sizeof nm, "%d", sh + 1);
    snprintf(t, 60, "xl/worksheets/sheet%d.xml", sh + 1);
    zo_begin(o, t, 0);
    zo_f(o, XMLHEAD "<worksheet " NS "spreadsheetml/2006/main\" " NR ">%s<sheetViews><sheetView %sworkbookViewId=\"0\">",
         !h->pr ? "" : h->pr->flags & PS_FULL ? "<sheetPr><pageSetUpPr fitToPage=\"0\"/></sheetPr>" : "<sheetPr><pageSetUpPr fitToPage=\"1\"/></sheetPr>", sh ? "" : "tabSelected=\"1\" ");
    const char *pane = "";
    if (h->fr || h->fc) {
        fx_refname(h->top > h->fr ? h->top : h->fr, h->left > h->fc ? h->left : h->fc, nm);
        zo_s(o, "<pane ");
        if (h->fc) zo_f(o, "xSplit=\"%d\" ", h->fc);
        if (h->fr) zo_f(o, "ySplit=\"%d\" ", h->fr);
        pane = h->fr && h->fc ? "bottomRight" : h->fr ? "bottomLeft" : "topRight";
        zo_f(o, "topLeftCell=\"%s\" activePane=\"%s\" state=\"frozen\"/>", nm, pane);
    }
    fx_refname(h->cr, h->cc, nm);
    zo_f(o, "<selection %s%s%sactiveCell=\"%s\" sqref=\"%s\"/>", *pane ? "pane=\"" : "", pane, *pane ? "\" " : "", nm, nm);
    zo_s(o, "</sheetView></sheetViews><sheetFormatPr defaultColWidth=\"11.71\" defaultRowHeight=\"13\"/>");
    int any = 0;
    for (c = 0; c < h->ncolw; c++)
        if (h->colw[c]) {
            int m = bk_width(h, c) * 125 + 714;
            if (!any++) zo_s(o, "<cols>");
            zo_f(o, "<col min=\"%d\" max=\"%d\" width=\"%d.%03d\" customWidth=\"1\"%s/>", c + 1, c + 1, m / 1000, m % 1000, bk_chid(h, c) ? " hidden=\"1\"" : "");
        }
    zo_s(o, any ? "</cols><sheetData>" : "<sheetData>");
    int rend = zd_rows_end(h);
    while ((r = wk_row(&w)) >= 0 && !o->err) {
        const struct cell *k;
        if (at < rend) rows_out(o, h, at, r < rend ? r : rend);
        at = r + 1;
        row_out(o, h, r, ">");
        while ((k = wk_cell(&w, &c))) {
            fx_refname(r, c, nm);
            zo_3(o, "<c r=\"", nm, "\"");
            if (k->style) zo_d(o, " s=\"", k->style, "\"");
            int ty = k->v.t;
            zo_s(o, ty == VT_BOOL ? " t=\"b\"" : ty == VT_ERR ? " t=\"e\"" : ty == VT_STR ? k->f ? " t=\"str\"" : " t=\"inlineStr\"" : "");
            if (ty == VT_EMPTY && !k->f) { zo_s(o, "/>"); continue; }
            zo_s(o, ">");
            if (k->f) {
                if (fx_text(b, k->f->code, k->f->len, t, 2 * BK_EDITMAX) > 0) {
                    zf_out(t, f, 0);
                    if (f->err) { o->err = f->err; break; }
                    zo_s(o, "<f>");
                    zo_esc(o, f->p, f->n, 0);
                    zo_s(o, "</f>");
                } else zd_left(o->j, L_FORMULA);
            }
            switch (ty) {
            case VT_NUM: {
                char d[48];
                struct dec q = k->v.d;
                dec_text(&q, 18, '.', d);
                zo_3(o, "<v>", d, "</v>");
                break;
            }
            case VT_BOOL: zo_f(o, "<v>%d</v>", k->v.i); break;
            case VT_ERR: zo_f(o, "<v>%s</v>", fx_errname[k->v.i >= E_CYCLE ? E_NUM : k->v.i]); break;
            case VT_STR:
                zo_s(o, k->f ? "<v>" : "<is><t xml:space=\"preserve\">");
                zo_esc(o, k->v.s, k->v.len, 1);
                zo_s(o, k->f ? "</v>" : "</t></is>");
            }
            zo_s(o, "</c>");
        }
        zo_s(o, "</row>");
    }
    rows_out(o, h, at, rend);
    zo_s(o, "</sheetData>");
    if (h->flt) filter_out(o, h->flt);
    if (h->nmg) zo_d(o, "<mergeCells count=\"", h->nmg, "\">");
    for (int i = 0; i < h->nmg; i++) {
        char v[16], w[16];
        fx_refname(h->mg[i][0], h->mg[i][1], v);
        fx_refname(h->mg[i][2], h->mg[i][3], w);
        zo_f(o, "<mergeCell ref=\"%s:%s\"/>", v, w);
    }
    if (h->nmg) zo_s(o, "</mergeCells>");
    rules_out(o, b, sh);
    if (h->pr) {
        int m = h->pr->mm * 100000 / 254;       /* 1/10000 inch */
        char u[12];
        snprintf(u, sizeof u, "%d.%04d", m / 10000, m % 10000);
        if (m < 10000) u[0] = '0';
        zo_f(o, "<pageMargins left=\"%s\" right=\"%s\" top=\"%s\" bottom=\"%s\" header=\"0.1\" footer=\"0.1\"/>", u, u, u, u);
        zo_f(o, "<pageSetup paperSize=\"%d\"%s orientation=\"%s\"/>", h->pr->flags & PS_LETTER ? 1 : 9, h->pr->flags & PS_FULL ? "" : " fitToHeight=\"0\"",
             h->pr->flags & PS_SIDE ? "landscape" : "portrait");
    }
    if (ncharts(h)) zo_s(o, "<drawing r:id=\"rId1\"/>");
    zo_s(o, "</worksheet>");
    zo_end(o);
    wk_close(&w);
    return 0;
}
int xlsx_write(struct filejob *j)
{
    struct book *b = j->b;
    struct zout *o = calloc(1, sizeof *o);
    char *t = malloc(2 * BK_EDITMAX);
    struct sb f = { 0, 0, 0, 0 };
    int e = -ENOMEM;
    if (!o || !t || (e = zo_open(o, j))) { free(o); free(t); return e; }
    zo_begin(o, "[Content_Types].xml", 0);
    zo_s(o, XMLHEAD "<Types " NS "package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
         "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"" CT "sheet.main+xml\"/>"
         "<Override PartName=\"/xl/styles.xml\" ContentType=\"" CT "styles+xml\"/>"
         "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>");
    for (int i = 1; i <= b->nsh; i++) zo_f(o, "<Override PartName=\"/xl/worksheets/sheet%d.xml\" ContentType=\"" CT "worksheet+xml\"/>", i);
    for (int i = 1, n = 0; i <= b->nsh; i++) {
        int k = ncharts(b->sh[i - 1]);
        if (k) zo_f(o, "<Override PartName=\"/xl/drawings/drawing%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.drawing+xml\"/>", i);
        while (k-- > 0) zo_f(o, "<Override PartName=\"/xl/charts/chart%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.drawingml.chart+xml\"/>", ++n);
    }
    zo_s(o, "</Types>");
    zo_end(o);
    zo_begin(o, "_rels/.rels", 0);
    zo_s(o, XMLHEAD "<Relationships " NS "package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" RT "officeDocument\" Target=\"xl/workbook.xml\"/>"
         "<Relationship Id=\"rId2\" Type=\"" RT "extended-properties\" Target=\"docProps/app.xml\"/></Relationships>");
    zo_end(o);
    zo_begin(o, "docProps/app.xml", 0);
    zo_s(o, XMLHEAD "<Properties " NS "officeDocument/2006/extended-properties\"><Application>Zenith Sheet</Application></Properties>");
    zo_end(o);
    zo_begin(o, "xl/workbook.xml", 0);
    zo_s(o, XMLHEAD "<workbook " NS "spreadsheetml/2006/main\" " NR "><bookViews><workbookView/></bookViews><sheets>");
    for (int i = 0; i < b->nsh; i++) {
        zo_s(o, "<sheet name=\"");
        zo_esc(o, b->sh[i]->name, (int)strlen(b->sh[i]->name), 0);
        zo_f(o, "\" sheetId=\"%d\" r:id=\"rId%d\"/>", i + 1, i + 1);
    }
    zo_s(o, "</sheets>");
    if (b->nnm) zo_s(o, "<definedNames>");
    for (int i = 0, any = b->nnm > 0; i <= b->nsh; i++) {        /* (Excel's own names: each filter, what is printed) */
        const struct filter *q = i < b->nsh ? b->sh[i]->flt : 0;
        char u[16], v[16];
        if (i == b->nsh) {
            for (int k = 0; k < b->nnm; k++) {
                const struct area *a = &b->nm[k].a;
                zo_s(o, "<definedName name=\"");
                zo_esc(o, b->nm[k].s, (int)strlen(b->nm[k].s), 0);
                zo_s(o, "\">'");
                for (const char *p = b->sh[a->sh]->name; *p; p++) { if (*p == '\'') zo_s(o, "'"); zo_esc(o, p, 1, 0); }
                fx_colname(a->c0, u);
                fx_colname(a->c1, v);
                zo_f(o, "'!$%s$%d", u, a->r0 + 1);
                if (a->r0 != a->r1 || a->c0 != a->c1) zo_f(o, ":$%s$%d", v, a->r1 + 1);
                zo_s(o, "</definedName>");
            }
            if (any) zo_s(o, "</definedNames>");
            break;
        }
        const struct pageset *g = b->sh[i]->pr;
        for (int k = 0; k < 3; k++) {
            static const char *const nm[3] = { "_FilterDatabase", "Print_Area", "Print_Titles" };
            if (k == 0 ? !q : !g || (k == 1 ? g->r1 : g->h1) < 0) continue;
            if (!any++) zo_s(o, "<definedNames>");
            zo_f(o, "<definedName name=\"_xlnm.%s\" localSheetId=\"%d\"%s>'", nm[k], i, k ? "" : " hidden=\"1\"");
            for (const char *p = b->sh[i]->name; *p; p++) { if (*p == '\'') zo_s(o, "'"); zo_esc(o, p, 1, 0); }
            if (k == 2) { zo_f(o, "'!$%d:$%d</definedName>", g->h0 + 1, g->h1 + 1); continue; }
            fx_colname(k ? g->c0 : q->c0, u);
            fx_colname(k ? g->c1 : q->c1, v);
            zo_f(o, "'!$%s$%d:$%s$%d</definedName>", u, (k ? g->r0 : q->r0) + 1, v, (k ? g->r1 : q->r1) + 1);
        }
    }
    zo_s(o, "<calcPr fullCalcOnLoad=\"1\"/></workbook>");
    zo_end(o);
    zo_begin(o, "xl/_rels/workbook.xml.rels", 0);
    zo_s(o, XMLHEAD "<Relationships " NS "package/2006/relationships\">");
    for (int i = 1; i <= b->nsh; i++) zo_f(o, "<Relationship Id=\"rId%d\" Type=\"" RT "worksheet\" Target=\"worksheets/sheet%d.xml\"/>", i, i);
    zo_f(o, "<Relationship Id=\"rId%d\" Type=\"" RT "styles\" Target=\"styles.xml\"/></Relationships>", b->nsh + 1);
    zo_end(o);
    if ((e = styles_out(o, b)) && !o->err) o->err = e;
    for (int i = 0, n = 0; i < b->nsh && !o->err; i++) {
        if (j->step) j->step(i * 100 / b->nsh);
        if ((e = sheet_out(o, b, i, &f, t)) && !o->err) o->err = e;
        charts_out(o, b, i, &n);
    }
    e = zo_close(o);
    sb_free(&f);
    free(o);
    free(t);
    return e;
}
