/* SPDX-License-Identifier: GPL-2.0-only */
/* LibreOffice's spreadsheets (zdoc.h), written from OpenDocument 1.3: styles.xml's named looks, then content.xml with
 * the looks of its own, the sheets and the names for cells, as they stream by. A formula that names a sheet or a name
 * that comes later waits for the end. */
#include "zdocint.h"

struct look { char *name; unsigned hash, lose; u16 st, width; char fam; };     /* a style of the file; lose: what it has that is left out (L_*) */
struct num { char *name, *code; int lose; };       /* lose: it is not all shown */
struct later { struct later *next; int sh, r, c, st; struct val v; char f[]; };
struct os {
    struct filejob *j;
    struct book *b;
    struct zin z;
    struct xml x;
    struct zform f;
    int exact;
    /* the styles */
    struct look *look; int nlook, used;     /* used: the last one found (the next cell has it often) */
    struct look cur;
    struct style st;
    char fsize[12], face[40];
    struct num *num; int nnum;
    struct sb code;                     /* the number style being read */
    char *numname, ntype;               /* 'n' number, 'p' percentage, 'c' currency, 'd' date, 't' time, 'x' text, 'b' yes or no */
    int over, nmap, lit, nlose;
    struct { char cond; char to[40]; } map[4];
    /* the sheets */
    int sh, r, c, rr, rowst, ncols;
    struct area cond;                   /* the cells of the conditions being read */
    struct { int n; u16 st; } *cs; int ncs;     /* the columns' own looks, for cells that name none */
    int *at; int nat;                   /* the row's filled columns */
    int cr, fst, npar, away, frame, arr, ferr;  /* away: the depth of a drawing or a note inside the cell */
    char type;
    int has_v;
    struct sb F, V, T, u;
    int text_out;                       /* a <number:text> or a currency's sign is read */
    struct later *first, **last;
    long puts;
    /* a filter being read: its conditions, each with the numbers of the <filter-or> it is in (0 none) */
    int fdb, nor, orn, nfc, fdeep;
    struct { int at, op, or, n, off, num; } fc[64];
    /* the drawings: a frame's place, the objects met; then one of them being read */
    struct obj { char *href; int sh, r, c, r1, c1, x, y, w, h; } *obj, fr;
    int nobj, onsheet;                  /* onsheet: it lies on the sheet, not in a cell */
    struct zchart zc;
    struct { char *name; u8 bits; } *cst; int ncst;     /* a chart's styles: 1 bars lie, 2 piled up, 4 numbers at the points, 8 no line, 16 parts of a hundred */
    int ctitle, plot;                   /* inside the title; the plot area has begun */
    struct sb cats, tt, ser[2];
    /* the settings */
    char item[40];
    int tab, vals[6];
};
static struct os *X;

#define is(a, b) ({ const char *a_ = (a); a_ && *a_ == *(b) && !strcmp(a_, b); })      /* (most differ in their first letter) */
#define el_is(name) (X->x.len == (int)sizeof(name) - 1 && !memcmp(el, name, sizeof(name) - 1))  /* (the prefixes are long and few) */
static void left(int l) { zd_left(X->j, l); }
static int part(const char *name, void (*open)(struct xml *, const char *), void (*close)(struct xml *, const char *))
{
    X->x.open = open;
    X->x.close = close;
    return zi_xml(&X->z, name, &X->x);
}
static unsigned hash(const char *s) { unsigned h = 5381; while (*s) h = h * 33 ^ (u8)*s++; return h; }
static const struct look *look_of(const char *name, char fam)
{
    if (!name) return 0;
    unsigned h = hash(name);
    for (int k = 0; k < X->nlook; k++) {        /* (from the last one used on: equal looks stand together) */
        int i = (X->used + k) % X->nlook;
        const struct look *l = &X->look[i];
        if (l->hash == h && l->fam == fam && !strcmp(l->name, name)) { X->used = i; return l; }
    }
    return 0;
}

/* ================================================================ the number formats */
static void lit(int c)                  /* a character shown as it is, into the code */
{
    struct sb *s = &X->code;
    int plain = c == ' ' || c == '-' || c == ':' || c == '/' || c == '.' || c == ',' || c == '(' || c == ')' || c == '+' || (c == '%' && X->ntype == 'p');
    if ((X->ntype == 'n' || X->ntype == 'c' || X->ntype == 'p') && (c == '.' || c == ',' || c == '/')) plain = 0;
    if (c == '"') return;
    if (plain == X->lit) { sb_c(s, '"'); X->lit = !plain; }
    sb_c(s, c);
}
static void unlit(void) { if (X->lit) sb_c(&X->code, '"'); X->lit = 0; }
static const struct num *num_of(const char *name)
{
    for (int i = X->nnum - 1; name && i >= 0; i--) if (!strcmp(X->num[i].name, name)) return &X->num[i];
    return 0;
}
static const struct { const char *n; char t; } nstyle[] = { { "number:number-style", 'n' }, { "number:percentage-style", 'p' }, { "number:currency-style", 'c' },
    { "number:date-style", 'd' }, { "number:time-style", 't' }, { "number:text-style", 'x' }, { "number:boolean-style", 'b' } };
static void times(int c, int n) { while (n-- > 0) sb_c(&X->code, c); }
static int number_open(struct xml *x, const char *el)
{
    struct sb *s = &X->code;
    if (!X->ntype) {
        for (int i = 0; i < 7; i++)
            if (is(el, nstyle[i].n)) {
                const char *n = xa(x, "style:name");
                X->ntype = nstyle[i].t;
                X->over = is(xa(x, "number:truncate-on-overflow"), "false");
                X->nmap = X->lit = X->nlose = 0;
                free(X->numname);
                X->numname = strdup(n ? n : "");
                sb_zero(s);
                return 1;
            }
        return 0;
    }
    if (el_is("number:text") || el_is("number:currency-symbol")) { sb_zero(&X->u); x->to = &X->u; return 1; }
    int lng = is(xa(x, "number:style"), "long");
    if (el_is("style:map")) {
        const char *c = xa(x, "style:condition"), *to = xa(x, "style:apply-style-name");
        if (X->nmap >= 4 || !c || !to) return 1;
        char k = is(c, "value()>=0") ? 'g' : is(c, "value()>0") ? '>' : is(c, "value()<0") ? '<' : is(c, "value()=0") ? '0' : '?';
        X->map[X->nmap].cond = k;
        snprintf(X->map[X->nmap++].to, sizeof X->map[0].to, "%s", to);
        return 1;
    }
    unlit();
    if (el_is("style:text-properties")) {
        static const struct { const char *c, *n; } cs[] = { { "#ff0000", "[Red]" }, { "#0000ff", "[Blue]" }, { "#00ff00", "[Green]" }, { "#008000", "[Green]" },
            { "#ffff00", "[Yellow]" }, { "#00ffff", "[Cyan]" }, { "#ff00ff", "[Magenta]" }, { "#000000", "[Black]" }, { "#ffffff", "[White]" } };
        const char *c = xa(x, "fo:color");
        for (int i = 0; c && i < 9; i++) if (is(c, cs[i].c)) { sb_puts(s, cs[i].n); c = 0; }
        if (c) X->nlose = 1;
    } else if (el_is("number:number") || el_is("number:scientific-number")) {
        int d = xa_int(x, "number:decimal-places", -1), md = xa_int(x, "number:min-decimal-places", d), mi = xa_int(x, "number:min-integer-digits", 1);
        int sci = el[7] == 's', ez = xa_int(x, "number:min-exponent-digits", 2);
        const char *f = xa(x, "number:display-factor");
        if (d > 15) d = 15;
        if (mi > 15) mi = 15;
        if (is(xa(x, "number:grouping"), "true")) { sb_puts(s, mi > 1 ? "#," : mi ? "#,##0" : "#,###"); if (mi > 1) times('0', mi < 3 ? 3 : mi); }
        else if (d < 0 && mi < 2 && !sci) { sb_puts(s, "General"); return 1; }
        else if (!mi) sb_c(s, '#');
        else times('0', mi);
        if (d > 0) { sb_c(s, '.'); for (int i = 0; i < d; i++) sb_c(s, i < md ? '0' : '#'); }
        for (int k = f ? zd_milli(f, 0) / 1000 : 1; k >= 1000; k /= 1000) sb_c(s, ',');
        if (sci) { sb_puts(s, "E+"); times('0', ez < 1 ? 1 : ez > 4 ? 4 : ez); }
    } else if (el_is("number:fraction")) { sb_puts(s, "General"); X->nlose = 1; }
    else if (el_is("number:text-content")) sb_c(s, '@');
    else if (el_is("number:boolean")) sb_puts(s, "General");
    else if (el_is("number:year")) sb_puts(s, lng ? "yyyy" : "yy");
    else if (el_is("number:month")) sb_puts(s, is(xa(x, "number:textual"), "true") ? lng ? "mmmm" : "mmm" : lng ? "mm" : "m");
    else if (el_is("number:day")) sb_puts(s, lng ? "dd" : "d");
    else if (el_is("number:day-of-week")) sb_puts(s, lng ? "dddd" : "ddd");
    else if (el_is("number:hours")) { sb_puts(s, X->over ? "[h]" : lng ? "hh" : "h"); X->over = 0; }
    else if (el_is("number:minutes")) sb_puts(s, lng ? "mm" : "m");
    else if (el_is("number:seconds")) { sb_puts(s, lng ? "ss" : "s"); if (xa_int(x, "number:decimal-places", 0)) X->nlose = 1; }
    else if (el_is("number:am-pm")) sb_puts(s, "AM/PM");
    else if (!el_is("number:fill-character")) X->nlose = 1;
    return 1;
}
static int number_close(struct xml *x, const char *el)
{
    if (!X->ntype) return 0;
    if (el_is("number:text") || el_is("number:currency-symbol")) {
        x->to = 0;
        for (int i = 0; i < X->u.n; i++) lit((u8)X->u.p[i]);
        return 1;
    }
    for (int i = 0; i < 7; i++)
        if (nstyle[i].t == X->ntype && is(el, nstyle[i].n)) {
            const char *p[4] = { 0, 0, 0, 0 }, *m;      /* over 0; under; 0; text */
            int n = X->nmap;
            unlit();
            sb_zero(&X->u);
            for (int k = 0; k < n; k++) {
                char c = X->map[k].cond;
                const struct num *of = num_of(X->map[k].to);
                m = of ? of->code : 0;
                if (of && of->lose) X->nlose = 1;
                if (!m || strchr(m, ';')) m = 0;
                int at = c == 'g' || c == '>' ? 0 : c == '<' ? 1 : c == '0' ? 2 : 3;
                if (at < 3 && m) p[at] = m;
                else X->nlose = 1;
            }
            m = X->code.p ? X->code.p : "";
            if (X->ntype == 'x' && n) p[3] = m;
            else if (n && !p[1] && p[0] && X->map[0].cond == 'g') p[1] = m;     /* the usual one: over and at 0, else this */
            else if (n && !p[0]) p[0] = m;
            else if (n && !p[2]) p[2] = m;
            int most = p[3] ? 4 : p[2] ? 3 : p[1] ? 2 : 1;
            if (!n || !p[0]) sb_puts(&X->u, m);
            else for (int k = 0; k < most; k++) { if (k) sb_c(&X->u, ';'); sb_puts(&X->u, p[k] ? p[k] : p[0]); }
            X->ntype = 0;
            if (zd_grow(&X->num, X->nnum, sizeof *X->num)) { x->err = -ENOMEM; return 1; }
            X->num[X->nnum].lose = X->nlose;
            X->num[X->nnum].name = X->numname;
            X->numname = 0;
            if (!(X->num[X->nnum].code = strdup(X->u.p ? X->u.p : ""))) x->err = -ENOMEM;
            X->nnum++;
            return 1;
        }
    return 1;
}

/* ================================================================ the looks */
static unsigned hex6(const char *s)     /* #rrggbb -> 0x01RRGGBB, else 0 */
{
    unsigned v = 0;
    if (!s || *s != '#' || strlen(s) != 7) return 0;
    for (s++; *s; s++) { int c = *s | 32; v = v << 4 | (unsigned)(c >= 'a' && c <= 'f' ? c - 'a' + 10 : c & 15); }
    return 0x01000000u | v;
}
static int inch(const char *s)          /* a length -> 1/1000 inch */
{
    const char *e;
    int m = zd_milli(s, &e);
    if (m > 2000000) m = 2000000;
    if (m < -2000000) m = -2000000;
    return !strncmp(e, "cm", 2) ? m * 50 / 127 : !strncmp(e, "mm", 2) ? m * 5 / 127 : !strncmp(e, "pt", 2) ? m / 72 : !strncmp(e, "in", 2) ? m : m / 96;
}
static void line(const char *v, int f)
{
    if (!v) return;
    if (is(v, "none") || !*v) { X->st.flags &= (u8)~f; return; }
    X->st.flags |= (u8)f;
    const char *e;
    if (!strstr(v, "solid") || inch(v) > 13 || (strstr(v, "#") && !strstr(v, "#000000"))) X->cur.lose |= 1u << L_LINES;        /* (over 0.9 pt) */
    zd_milli(v, &e);
}
static int style_open(struct xml *x, const char *el)
{
    const char *v;
    struct style *s = &X->st;
    if (el_is("style:style") || el_is("style:default-style")) {
        v = xa(x, "style:family");
        char fam = is(v, "table-cell") ? 'c' : is(v, "table-column") ? 'w' : is(v, "table-row") ? 'r' : is(v, "table") ? 't' : 0;
        const struct look *up = look_of(xa(x, "style:parent-style-name"), fam);
        free(X->cur.name);
        memset(&X->cur, 0, sizeof X->cur);
        memset(s, 0, sizeof *s);
        if (up) { X->cur = *up; if (fam == 'c') *s = X->b->style[up->st]; }
        X->cur.fam = fam;
        v = xa(x, "style:name");
        X->cur.name = strdup(el[6] == 'd' ? "" : v ? v : "");
        if (!X->cur.name) { x->err = -ENOMEM; return 1; }
        X->cur.hash = hash(X->cur.name);
        const struct num *f = num_of(xa(x, "style:data-style-name"));
        if (f) {                        /* (what it loses is said when a cell has it) */
            unsigned was = X->j->left;
            X->j->left = 0;
            s->fmt = (u16)zd_format(X->j, f->code);
            X->cur.lose = (X->cur.lose & ~(1u << L_FORMAT)) | X->j->left | (f->lose ? 1u << L_FORMAT : 0);
            X->j->left = was;
        }
        return 1;
    }
    if (!X->cur.fam) return 0;
    if (el_is("style:table-cell-properties")) {
        if ((v = xa(x, "fo:background-color"))) s->bg = hex6(v);
        if ((v = xa(x, "fo:border"))) line(v, 0xF0);
        line(xa(x, "fo:border-top"), ST_LINE_T);
        line(xa(x, "fo:border-bottom"), ST_LINE_B);
        line(xa(x, "fo:border-left"), ST_LINE_L);
        line(xa(x, "fo:border-right"), ST_LINE_R);
        if (xa(x, "style:diagonal-bl-tr") && !is(xa(x, "style:diagonal-bl-tr"), "none")) X->cur.lose |= 1u << L_LINES;
        if ((v = xa(x, "fo:wrap-option"))) s->flags = (u8)((s->flags & ~ST_WRAP) | (is(v, "wrap") ? ST_WRAP : 0));
        v = xa(x, "style:vertical-align");
        if (is(v, "top") || is(v, "middle") || xa_int(x, "style:rotation-angle", 0)) X->cur.lose |= 1u << L_ALIGN;
    } else if (el_is("style:text-properties")) {
        if ((v = xa(x, "fo:font-weight"))) s->flags = (u8)((s->flags & ~ST_BOLD) | (is(v, "bold") || (*v >= '6' && *v <= '9') ? ST_BOLD : 0));
        if ((v = xa(x, "fo:font-style"))) s->flags = (u8)((s->flags & ~ST_ITALIC) | (is(v, "normal") ? 0 : ST_ITALIC));
        if ((v = xa(x, "style:text-underline-style"))) s->flags = (u8)((s->flags & ~ST_UNDER) | (is(v, "none") ? 0 : ST_UNDER));
        if ((v = xa(x, "fo:color"))) { s->fg = hex6(v); if (s->fg == 0x01000000) s->fg = 0; }
        if ((v = xa(x, "style:text-line-through-style")) && !is(v, "none")) X->cur.lose |= 1u << L_STRIKE;
        const char *z = xa(x, "fo:font-size"), *f = xa(x, "style:font-name");
        if (!*X->cur.name || is(X->cur.name, "Default")) {      /* what the others are measured by */
            if (z) snprintf(X->fsize, sizeof X->fsize, "%s", z);
            if (f) snprintf(X->face, sizeof X->face, "%s", f);
        } else if ((z && !is(z, X->fsize[0] ? X->fsize : "10pt")) || (f && X->face[0] && strncmp(f, X->face, sizeof X->face - 1))) X->cur.lose |= 1u << L_FONT;
    } else if (el_is("style:paragraph-properties")) {
        if ((v = xa(x, "fo:text-align"))) s->align = (u8)(is(v, "end") || is(v, "right") ? 3 : is(v, "center") ? 2 : 1);
        if ((v = xa(x, "fo:margin-left")) && zd_milli(v, 0)) X->cur.lose |= 1u << L_ALIGN;
    } else if (el_is("style:table-column-properties")) { if ((v = xa(x, "style:column-width"))) X->cur.width = (u16)zd_width_u(inch(v)); }
    else if (el_is("style:table-row-properties")) {      /* (in whole lines of 13 points) */
        if ((v = xa(x, "style:use-optimal-row-height"))) X->cur.width = 0;
        if (is(v, "false") && (v = xa(x, "style:row-height"))) { int n = (inch(v) + 90) / 180; X->cur.width = (u16)(n < 1 ? 1 : n > RH_MAX ? RH_MAX : n); }
    }
    else if (el_is("style:table-properties")) { if (is(xa(x, "table:display"), "false")) X->cur.lose |= 1u << L_HIDDEN; }
    else if (el_is("style:map")) X->cur.lose |= 1u << L_COND;
    else return 0;
    return 1;
}
static int style_close(struct xml *x, const char *el)
{
    if (!el_is("style:style") && !el_is("style:default-style")) return 0;
    if (X->cur.fam && el[6] == 's') {
        int n = X->cur.fam == 'c' ? bk_mkstyle(X->b, &X->st) : 0;
        if (zd_grow(&X->look, X->nlook, sizeof *X->look)) { x->err = -ENOMEM; return 1; }
        X->cur.st = (u16)(n < 0 ? 0 : n);
        X->look[X->nlook++] = X->cur;
        X->cur.name = 0;
    }
    X->cur.fam = 0;
    return 1;
}
static void styles_open(struct xml *x, const char *el) { if (!number_open(x, el)) style_open(x, el); }
static void styles_close(struct xml *x, const char *el) { if (!number_close(x, el)) style_close(x, el); }

/* ================================================================ formulas: [.A1] is A1 */
static int of_text(const char *p, struct sb *o)         /* -> 0: not one for us */
{
    /* OpenFormula's own distributions count from the left, as Excel's newer ones do; Excel's old names are LEGACY. there */
    static const char *const left[][2] = { { "FDIST(", "F.DIST(" }, { "FINV(", "F.INV(" }, { "CHISQDIST(", "CHISQ.DIST(" }, { "CHISQINV(", "CHISQ.INV(" } };
    int in = 0;                         /* inside { }: ; between a row's values, | between the rows */
    int of = !strncmp(p, "of:", 3);
    sb_zero(o);
    if (of) p += 3;
    else if (!strncmp(p, "oooc:", 5)) p += 5;
    else if (!strncmp(p, "msoxl:", 6)) { sb_puts(o, p[6] == '=' ? p + 7 : p + 6); return !o->err; }
    if (*p == '=') p++;
    while (*p) {
        if (*p == '"') { const char *q = p++; while (*p && *p != '"') p++; p += *p == '"'; sb_put(o, q, (int)(p - q)); continue; }
        if (of && (*p == 'F' || *p == 'C') && (!o->n || !(isalnum((u8)o->p[o->n - 1]) || o->p[o->n - 1] == '.' || o->p[o->n - 1] == '_'))) {
            int i = 0, k = 0;
            while (i < 4 && strncmp(p, left[i][0], (size_t)(k = (int)strlen(left[i][0])))) i++;
            if (i < 4) { sb_puts(o, left[i][1]); p += k; continue; }
        }
        if (*p != '[') { if (*p == '!' || *p == '~') return 0; if (*p == '{') in = 1; if (*p == '}') in = 0; sb_c(o, in && *p == ';' ? ',' : in && *p == '|' ? ';' : *p); p++; continue; }
        int first = 1, at = 0, an = 0;
        for (p++; *p && *p != ']'; ) {  /* a corner: $'a sheet'.$B$7 */
            const char *q = p;
            if (*q == '$' && q[1] != '\'' && !strchr(q, '.')) return 0;
            if (*p == '$') p++;
            int s = o->n;
            if (*p == '\'') {
                const char *a = p;
                for (p++; *p && (*p != '\'' || p[1] == '\''); p++) if (*p == '\'') p++;
                if (*p) p++;
                if (*p != '.') return 0;        /* (another file's: 'file:///...'#) */
                sb_put(o, a, (int)(p - a));
                sb_c(o, '!');
            } else if (*p != '.') {
                const char *a = p;
                while (*p && *p != '.' && *p != ']' && *p != '#') p++;
                if (*p != '.') return 0;
                sb_c(o, '\'');
                sb_put(o, a, (int)(p - a));
                sb_puts(o, "'!");
            }
            if (*p != '.') return 0;
            p++;
            if (o->err) return 0;
            if (first) { at = s; an = o->n - s; }
            else {                      /* the area's other corner: the same sheet, not said again */
                if (o->n - s && (o->n - s != an || memcmp(o->p + s, o->p + at, (size_t)an))) return 0;
                o->n = s;
            }
            if (!strncmp(p, "#REF!", 5)) { if (!first) return 0; o->n = s; sb_puts(o, "#REF!"); p += 5; if (*p == ':') while (*p && *p != ']') p++; break; }
            while (*p == '$' || isalnum((u8)*p)) sb_c(o, *p++);
            if (*p == ':' && first) { sb_c(o, *p++); first = 0; }
            else if (*p != ']') return 0;
        }
        if (*p != ']') return 0;
        p++;
    }
    return !o->err;
}

/* $'a sheet'.$A$1:.$B$7 -> the area, of whatever sheet -> 1 */
static int addr(const char *v, struct area *a)
{
    sb_zero(&X->V);
    sb_puts(&X->V, "of:=[");
    sb_puts(&X->V, v);
    sb_c(&X->V, ']');
    return X->V.p && of_text(X->V.p, &X->u) && zf_compile(&X->f, X->u.p, 0) > 0 && (X->f.code[0] == OP_AREA || X->f.code[0] == OP_REF) && fx_area(X->f.code, 0, a);
}
static int length_of(const char *s) { return s ? inch(s) : -1; }  /* (-1: not said) */

/* ================================================================ the cells */
static int put(int sh, int r, int c, const struct val *v, const u8 *code, int len, int st)
{
    if (++X->puts > 3000000) return -ENOMEM;
    int e = bk_put(X->b, sh, r, c, v, code, len, st);
    return e == -ENOMEM ? e : 0;        /* (a cell given twice: the first stays) */
}
static int with_formula(int sh, int r, int c, const struct val *v, int st, const char *f, int last)
{
    int n = X->arr ? 0 : zf_compile(&X->f, f, sh);
    if (n) return put(sh, r, c, v, X->f.code, n, st);
    if (last || X->arr) {
        X->j->nformula++;
        left(L_FORMULA);
        return v->t != VT_EMPTY || st ? put(sh, r, c, v, 0, 0, st) : 0;
    }
    struct later *l = malloc(sizeof *l + strlen(f) + 1);
    if (!l) return -ENOMEM;
    if (val_dup(&l->v, v)) { free(l); return -ENOMEM; }
    l->next = 0;
    l->sh = sh;
    l->r = r;
    l->c = c;
    l->st = st;
    strcpy(l->f, f);
    *X->last = l;
    X->last = &l->next;
    return 0;
}
static void plain(struct sb *t)         /* white space as OpenDocument has it: runs are one space; \1 a space, \2 a tab, \3 a line's end, all meant */
{
    int o = 0, sp = 1;
    if (!t->p) return;
    for (int i = 0; i < t->n; i++) {
        int c = (u8)t->p[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { if (!sp) t->p[o++] = ' '; sp = 1; continue; }
        sp = c == 3;
        t->p[o++] = (char)(c == 1 ? ' ' : c == 2 ? '\t' : c == 3 ? '\n' : c);
    }
    t->n = o;
    t->p[o] = 0;
}
static int span(const char *s, struct val *v)   /* PT12H30M15.5S -> days */
{
    int neg = *s == '-', n, e;
    struct dec all = dec_of(0), d, day = dec_of(86400);
    if (neg) s++;
    if (*s != 'P') return 0;
    for (s++; *s; ) {
        if (*s == 'T') { s++; continue; }
        n = dec_parse(s, (int)strlen(s), '.', &d, &e);
        if (!n || e) return 0;
        s += n;
        struct dec k = dec_of(*s == 'D' ? 86400 : *s == 'H' ? 3600 : *s == 'M' ? 60 : 1);
        if (!*s) return 0;
        s++;
        dec_mul(&d, &k);
        dec_add(&all, &d);
    }
    dec_div(&all, &day);
    v->d = all;
    v->t = VT_NUM;
    v->neg = (u8)(neg && v->m);
    return 1;
}
static int date(const char *s, struct val *v)
{
    char t[40];
    const char *dot = strchr(s, '.');
    int n = dot ? (int)(dot - s) : (int)strlen(s), e;
    if (n && s[n - 1] == 'Z') n--;
    if (n > 39) return 0;
    memcpy(t, s, (size_t)n);
    t[n] = 0;
    if (nf_input(t, n, '.', v), v->t != VT_NUM) return 0;
    if (dot) {
        struct dec d, k = dec_of(86400);
        if (dec_parse(dot, (int)strlen(dot), '.', &d, &e) && !e) { dec_div(&d, &k); dec_add(&v->d, &d); v->t = VT_NUM; }
    }
    return 1;
}
static int of_column(int c) { int n = 0; for (int i = 0; i < X->ncs; i++) { n += X->cs[i].n; if (c < n) return X->cs[i].st; } return 0; }
static void cell(struct xml *x)
{
    struct val v;
    int st = X->fst, fmt = 0, e = 0;
    const char *s = X->has_v && X->V.p ? X->V.p : "";
    v_empty(&v);
    plain(&X->T);
    char *t = X->T.p ? X->T.p : (char *)"";
    switch (X->type) {
    case 'f': if (!zd_num(s, (int)strlen(s), !X->exact, &v)) v_empty(&v); break;
    case 'd': if (!date(s, &v)) { v_empty(&v); if (X->T.n) goto text; } else fmt = strchr(s, 'T') ? FMT_DATETIME : FMT_DATE; break;
    case 't': if (!span(s, &v)) v_empty(&v); else fmt = FMT_TIME; break;
    case 'b': v_bool(&v, *s == 't' || *s == '1'); break;
    case 'e':
        for (int i = 1; i < E_N; i++) if (!strcmp(fx_errname[i], t)) v_err(&v, i);
        if (v.t != VT_ERR) {            /* (in the words of somebody's own language) */
            v_err(&v, !strncmp(t, "#DIV", 4) ? E_DIV0 : !strncmp(t, "#N/", 3) ? E_NA : !strncmp(t, "Err:52", 6) ? E_CYCLE : !strncmp(t, "Err:503", 7) ? E_NUM : E_VALUE);
            if (X->F.n) X->j->calc = 1;
        }
        break;
    case 's':
        if (X->has_v) { t = X->V.p; X->T.n = X->V.n; }
        /* fallthrough */
    text: {
        int n = X->T.n;
        if (n > FX_STR) { n = FX_STR; while (n && ((u8)t[n] & 0xC0) == 0x80) n--; left(L_LONG); }
        if (n || X->F.n) v_str(&v, t, n);
    }
    }
    int full = v.t != VT_EMPTY || X->F.n, own = st >= 0;
    if (own || !full) { if (st < 0) st = 0; }
    else st = X->rowst > 0 ? X->rowst : of_column(X->c);
    if (fmt && full && !X->b->style[st].fmt) {  /* a date without a format of its own */
        struct style q = X->b->style[st];
        q.fmt = (u16)fmt;
        int k = bk_mkstyle(X->b, &q);
        if (k > 0) st = k;
    }
    int n = X->cr, look = zd_shown_look(X->b, st);
    if (X->c >= FX_COLS || X->r >= FX_ROWS) { if (full) left(L_PLACE); return; }
    if (n > FX_COLS - X->c) n = FX_COLS - X->c;
    if (!full && (!st || n > 64 || X->rr > 200)) { if (look && n) left(L_AREAS); X->c += n; return; }
    if (X->F.n && !X->has_v && X->type != 's' && X->type != 'e') X->j->calc = 1;
    for (; n > 0 && !e; n--, X->c++) {
        if (!own && !X->rowst && !fmt) st = of_column(X->c);
        if (X->F.n) {
            if (!of_text(X->F.p, &X->u)) { sb_zero(&X->u); sb_c(&X->u, '='); }       /* (no formula at all: it cannot be compiled) */
            e = with_formula(X->sh, X->r, X->c, &v, st, X->u.p ? X->u.p : "=", 0);
        } else e = put(X->sh, X->r, X->c, &v, 0, 0, st);
        if (!e && X->rr > 1 && !(e = zd_grow(&X->at, X->nat, sizeof *X->at))) X->at[X->nat++] = X->c;
    }
    if (e) x->err = e;
}
static void row_end(struct xml *x)      /* a row that stands for many */
{
    int e = 0, n = X->rr;
    if (n > FX_ROWS - X->r) n = FX_ROWS - X->r;
    for (int i = 1; i < n && X->nat && !e; i++)
        for (int k = 0; k < X->nat && !e; k++) {
            const struct cell *q = bk_cell(X->b, X->sh, X->r, X->at[k]);
            if (q) e = put(X->sh, X->r + i, X->at[k], &q->v, q->f ? q->f->code : 0, q->f ? q->f->len : 0, q->style);
        }
    X->r = X->rr > FX_ROWS - X->r ? FX_ROWS : X->r + X->rr;
    if (e) x->err = e;
}
static int rep_(int n) { return n < 1 ? 1 : n > FX_ROWS ? FX_ROWS : n; }
#define rep(x, a) rep_(xa_int(x, a, 1))
static void frame(struct xml *x)
{
    const char *e = xa(x, "table:end-cell-address");
    struct area a;
    X->frame = 0;
    X->fr = (struct obj){ 0, X->sh, X->r, X->c, -1, -1, length_of(xa(x, "svg:x")), length_of(xa(x, "svg:y")), length_of(xa(x, "svg:width")), length_of(xa(x, "svg:height")) };
    if (X->onsheet) X->fr.r = -1;
    else if (e && addr(e, &a)) {        /* (its sheet's name may come later: the same one) */
        X->fr.r1 = a.r0;
        X->fr.c1 = a.c0;
        if (length_of(xa(x, "table:end-x")) < 100) X->fr.c1--;
        if (length_of(xa(x, "table:end-y")) < 40) X->fr.r1--;
    }
}
static void object(struct xml *x)
{
    const char *h = xa(x, "xlink:href");
    X->frame = 1;
    if (h && *h == '.' && h[1] == '/') h += 2;
    if (!h || X->sh < 0 || X->nobj >= 1000 || zd_grow(&X->obj, X->nobj, sizeof *X->obj) || !(X->fr.href = strdup(h))) { left(L_CHART); return; }
    X->obj[X->nobj++] = X->fr;
}
static void ct_open(struct xml *x, const char *el)
{
    const char *v;
    if (X->sh < 0 && (number_open(x, el) || style_open(x, el))) return;
    if (X->away) {
        if (el_is("draw:frame")) frame(x);
        else if (el_is("draw:object")) object(x);
        else if (el_is("draw:image") && !X->frame) left(L_PICTURE);
        return;
    }
    if (el_is("table:table-cell") || el_is("table:covered-table-cell")) {
        const struct look *l = look_of(xa(x, "table:style-name"), 'c');
        X->fst = l ? l->st : -1;
        if (l) X->j->left |= l->lose;
        X->cr = rep(x, "table:number-columns-repeated");
        X->has_v = X->npar = 0;
        X->F.n = X->V.n = X->T.n = 0;
        X->arr = xa_int(x, "table:number-matrix-columns-spanned", 0) || xa_int(x, "table:number-matrix-rows-spanned", 0);
        if ((v = xa(x, "table:formula"))) sb_puts(&X->F, v);
        const char *t = xa(x, "office:value-type"), *w = 0;
        if (!t) t = xa(x, "calcext:value-type");
        X->type = !t ? 0 : is(t, "float") || is(t, "currency") ? 'f' : is(t, "percentage") ? 'f' : is(t, "date") ? 'd' : is(t, "time") ? 't' : is(t, "boolean") ? 'b' : 's';
        if (is(xa(x, "calcext:value-type"), "error")) X->type = 'e';
        w = X->type == 'f' ? xa(x, "office:value") : X->type == 'd' ? xa(x, "office:date-value") : X->type == 't' ? xa(x, "office:time-value") :
            X->type == 'b' ? xa(x, "office:boolean-value") : X->type == 's' ? xa(x, "office:string-value") : 0;
        if (w) { X->has_v = 1; sb_puts(&X->V, w); }
        int cs = xa_int(x, "table:number-columns-spanned", 1), rs = xa_int(x, "table:number-rows-spanned", 1);
        if ((cs > 1 || rs > 1) && X->tab && X->sh >= 0) {
            const int m[4] = { X->r, X->c, rs > FX_ROWS ? FX_ROWS : X->r + rs - 1, cs > FX_COLS ? FX_COLS : X->c + cs - 1 };
            int e = X->rr > 1 || X->cr > 1 ? -EINVAL : bk_rawmerge(X->b->sh[X->sh], m);
            if (e == -ENOMEM) { x->err = e; return; }
            if (e) left(L_MERGE);
        }
        if (xa(x, "table:content-validation-name")) left(L_VALID);
    } else if (el_is("text:p")) { if (X->npar++) sb_c(&X->T, 3); x->to = &X->T; }
    else if (el_is("text:s")) { for (int n = xa_int(x, "text:c", 1); n > 0 && X->T.n < 2 * FX_STR; n--) sb_c(&X->T, 1); }
    else if (el_is("text:tab")) sb_c(&X->T, 2);
    else if (el_is("text:line-break")) sb_c(&X->T, 3);
    else if (el_is("text:span")) { if (xa(x, "text:style-name")) left(L_RICH); }
    else if (el_is("text:a")) left(L_LINK);
    else if (el_is("table:table-row")) {
        const struct look *l = look_of(xa(x, "table:style-name"), 'r');
        if (l) X->j->left |= l->lose;
        int high = l ? l->width : 0;
        l = look_of(xa(x, "table:default-cell-style-name"), 'c');
        X->rowst = l ? l->st : 0;
        X->rr = rep(x, "table:number-rows-repeated");
        for (int i = 0; high && X->tab && X->rr < 5000 && i < X->rr && X->r + i < FX_ROWS; i++)         /* (more: the empty rest) */
            if (bk_rawrowh(X->b->sh[X->sh], X->r + i, high | RH_HAND)) { x->err = -ENOMEM; return; }
        X->c = X->nat = 0;
        if ((v = xa(x, "table:visibility")) && !is(v, "visible") && X->tab && X->r < FX_ROWS && bk_rawhide(X->b->sh[X->sh], X->r, X->rr > FX_ROWS - X->r ? FX_ROWS - 1 : X->r + X->rr - 1))
            x->err = -ENOMEM;
    } else if (el_is("table:table-column")) {
        if (!X->tab) return;            /* (outside every sheet) */
        const struct look *l = look_of(xa(x, "table:style-name"), 'w');
        int n = rep(x, "table:number-columns-repeated");
        int w = l && l->width != BK_COLW ? l->width : 0, gone = (v = xa(x, "table:visibility")) && !is(v, "visible");
        if ((w || gone) && (n <= 200 || X->ncols + n < FX_COLS - 2000))
            for (int i = 0; i < n && X->ncols + i < FX_COLS; i++) if (bk_colw(X->b, X->sh, X->ncols + i, w | (gone ? CW_HID : 0))) { x->err = -ENOMEM; return; }
        bk_forget(X->b);
        l = look_of(xa(x, "table:default-cell-style-name"), 'c');
        if (zd_grow(&X->cs, X->ncs, sizeof *X->cs)) { x->err = -ENOMEM; return; }
        X->cs[X->ncs].n = n;
        X->cs[X->ncs++].st = l ? l->st : 0;
        if (l && zd_shown_look(X->b, l->st)) left(L_AREAS);
        X->ncols += n;
        if (X->ncols > FX_COLS) X->ncols = FX_COLS;
        if (gone && n > 200 && X->ncols >= FX_COLS - 2000) left(L_HIDDEN);
    } else if (el_is("table:table")) {
        const struct look *l = look_of(xa(x, "table:style-name"), 't');
        if (l) X->j->left |= l->lose;
        v = xa(x, "table:name");
        if (X->sh + 1 >= FX_SHEETS) { x->err = -E2BIG; return; }
        int e = zf_sheet(&X->f, ++X->sh, v ? v : "");
        if (e) { x->err = e; return; }
        X->tab = 1;
        X->r = X->ncols = X->ncs = 0;
        if (is(xa(x, "table:protected"), "true")) left(L_PROTECT);
        if ((v = xa(x, "table:print-ranges"))) {
            struct area a;
            struct pageset *p = zd_page(X->j, X->sh);
            if (!p) { x->err = -ENOMEM; return; }
            if (addr(v, &a) && a.sh == X->sh) { p->r0 = a.r0; p->c0 = a.c0; p->r1 = a.r1; p->c1 = a.c1; }
            else left(L_PRINT);         /* (more than one, too) */
        }
    } else if (el_is("table:table-header-rows") && X->tab) {
        struct pageset *p = zd_page(X->j, X->sh);
        if (!p) { x->err = -ENOMEM; return; }
        if (p->h1 < 0) p->h0 = X->r;
        else left(L_PRINT);
    } else if (el_is("table:named-range") || el_is("table:named-expression")) {
        const char *n = xa(x, "table:name");
        v = el[12] == 'r' ? xa(x, "table:cell-range-address") : xa(x, "table:expression");
        if (!n || !v) return;
        sb_zero(&X->V);
        if (el[12] == 'r') { sb_puts(&X->V, "of:=["); sb_puts(&X->V, v); sb_c(&X->V, ']'); } else sb_puts(&X->V, v);
        if (X->V.p && of_text(X->V.p, &X->u) && zf_name(&X->f, n, X->u.p, X->tab ? X->sh : -1)) x->err = -ENOMEM;
    } else if (el_is("office:annotation")) { left(L_COMMENT); X->away = x->depth; }
    else if (el_is("table:shapes") || !strncmp(el, "draw:", 5)) {
        X->away = x->depth;
        X->frame = 0;
        X->onsheet = el_is("table:shapes");
        if (el_is("draw:frame")) frame(x);
        else if (!X->onsheet) left(L_PICTURE);
    } else if (el_is("table:tracked-changes")) x->skip = x->depth;
    else if (el_is("table:content-validation")) left(L_VALID);
    else if (el_is("calcext:conditional-format")) {
        X->cond.sh = -1;
        if (!(v = xa(x, "calcext:target-range-address")) || !X->tab || !addr(v, &X->cond) || X->cond.sh != X->sh) { X->cond.sh = -1; left(L_COND); }
    } else if (el_is("calcext:color-scale") || el_is("calcext:data-bar") || el_is("calcext:icon-set") || el_is("calcext:date-is")) left(L_COND);
    else if (el_is("calcext:condition") && X->cond.sh >= 0) {
        const char *c = xa(x, "calcext:value");
        const char *nm = xa(x, "calcext:apply-style-name");
        const struct look *l = look_of(nm, 'c');
        char u[200];
        int m = 0;
        for (const char *p = nm; !l && p && *p && m < (int)sizeof u - 5; p++) {        /* (the name as shown: _5f_ stands for _ in the style's own) */
            if (isalnum((u8)*p) || (u8)*p >= 0x80 || *p == '-' || *p == '.') u[m++] = *p;
            else m += snprintf(u + m, 5, "_%02x_", (u8)*p);
        }
        u[m] = 0;
        if (!l && m) l = look_of(u, 'c');
        char op[4] = "", t[CR_TEXT + 20];
        if (!c || !l || strlen(c) >= sizeof t - 4) { left(L_COND); return; }
        const struct style *s = &X->b->style[l->st];
        if (!strncmp(c, "contains-text(\"", 15) && c[strlen(c) - 1] == ')' && !(c + 15)[zd_span(c + 15, "*?~", 0)]) {
            strcpy(op, "=*");
            snprintf(t, sizeof t, "%s", c + 14);
            strcpy(t + strlen(t) - 2, "*\"");
        } else {
            int n = c[0] == '!' && c[1] == '=' ? 2 : zd_span(c, "<>=", 1);
            if (n < 1 || n > 2) { left(L_COND); return; }
            strcpy(op, *c == '!' ? "<>" : n == 2 ? c[0] == '<' ? c[1] == '>' ? "<>" : "<=" : ">=" : *c == '<' ? "<" : *c == '>' ? ">" : "=");
            snprintf(t, sizeof t, "%s", c + n);
        }
        int e = zd_rule(X->j, &X->cond, op, t, s->fg, s->bg);
        if (e) x->err = e;
    }
    else if (el_is("table:data-pilot-table")) left(L_PIVOT);
    else if (el_is("table:database-range")) {
        X->fdb = -1;
        X->nfc = X->orn = X->nor = 0;
        sb_zero(&X->F);
        if (!is(xa(x, "table:display-filter-buttons"), "true") || !(v = xa(x, "table:target-range-address"))) return;
        struct area a;
        if (addr(v, &a) && zd_filter(X->j, a.sh, &a)) X->fdb = a.sh;
        else left(L_FILTER);
    } else if (X->fdb >= 0 && el_is("table:filter-or")) X->orn = ++X->nor;
    else if (X->fdb >= 0 && el_is("table:filter-condition")) {
        static const char *const ops[] = { "=", "!=", ">", ">=", "<", "<=", "match", "!match", "empty", "!empty", "begins-with", "does-not-begin-with", "ends-with",
            "does-not-end-with", "contains", "does-not-contain",            "top values", "bottom values", "top percent", "bottom percent" };
        const char *o = xa(x, "table:operator");
        int i = 0;
        while (i < 20 && !is(o, ops[i])) i++;
        if (i == 20 || X->nfc == 64) { left(L_FILTER); X->nfc = 64; return; }
        v = xa(x, "table:value");
        X->fc[X->nfc].at = xa_int(x, "table:field-number", -1);
        X->fc[X->nfc].op = i;
        X->fc[X->nfc].or = X->orn;
        X->fc[X->nfc].num = is(xa(x, "table:data-type"), "number");
        X->fc[X->nfc].n = 1;
        X->fc[X->nfc++].off = X->F.n;
        X->fdeep = 0;
        sb_puts(&X->F, v ? v : "");
        sb_c(&X->F, 0);
    } else if (X->fdb >= 0 && el_is("table:filter-set-item") && X->nfc && X->nfc < 64) {     /* (the list: the first one is said before it too) */
        v = xa(x, "table:value");
        if (!X->fdeep++) { X->F.n = X->fc[X->nfc - 1].off; X->fc[X->nfc - 1].n = 0; }
        X->fc[X->nfc - 1].n++;
        sb_puts(&X->F, v ? v : "");
        sb_c(&X->F, 0);
    }
}
/* the conditions read, as ours: a list of values, one or two conditions on a column; what is none of them is left out */
static int filter_end(void)
{
    static const char *const pre[] = { "=", "<>", ">", ">=", "<", "<=", "=", "<>", "=", "<>", "=", "<>", "=*", "<>*", "=*", "<>*" };
    struct sheet *h = X->b->sh[X->fdb];
    struct sb t = { 0, 0, 0, 0 };
    int e = 0;
    for (int i = 0; i < X->nfc && !e; i++) {
        int at = X->fc[i].at, n = 0, eq = 1, or = X->fc[i].or, apart = 0, k = X->fc[i].op, tx = 0;
        if (at < 0) continue;
        for (int q = 0; q < X->nfc; q++) {
            if (X->fc[q].at != at) { apart |= or && X->fc[q].or == or; continue; }
            if (X->fc[q].or != or) apart = 1;
            n++;
            tx += X->fc[q].n;
            eq &= X->fc[q].op == 0 && !X->fc[q].num;
        }
        sb_zero(&t);
        if (apart) left(L_FILTER);
        else if (n == 1 && k > 15) e = zd_fcol(h, at, FK_TOP, 0, (k & 1 ? FT_BOTTOM : 0) | (k > 17 ? FT_PERCENT : 0), xa_num(X->F.p + X->fc[i].off, 0), &t);
        else {
            int list = eq && (n == 1 || or) && (n > 2 || tx > 1 || n == 1);
            for (int q = i; q < X->nfc; q++) {
                if (X->fc[q].at != at) continue;
                const char *s = X->F.p + X->fc[q].off;
                if (list) { for (int m = X->fc[q].n; m > 0; m--, s += strlen(s) + 1) { sb_puts(&t, s); sb_c(&t, 0); } continue; }
                int o = X->fc[q].op, blank = o == 8 || o == 9;
                if (o > 15) { n = 9; break; }
                sb_puts(&t, pre[o]);
                if (!blank) sb_puts(&t, s);
                if (!blank && ((o >= 10 && o < 12) || o >= 14)) sb_c(&t, '*');
                sb_c(&t, 0);
            }
            if (!list && n > 2) left(L_FILTER);
            else if (!t.err) e = zd_fcol(h, at, list ? FK_LIST : FK_COND, !or, 0, list ? tx : n, &t);
        }
        if (t.err) e = -ENOMEM;
        for (int q = i; q < X->nfc; q++) if (X->fc[q].at == at) X->fc[q].at = -1;
    }
    sb_free(&t);
    return e;
}
static void ct_close(struct xml *x, const char *el)
{
    if (X->sh < 0 && (number_close(x, el) || style_close(x, el))) return;
    if (X->away) { if (x->depth == X->away) X->away = 0; return; }
    if (el_is("table:table-cell") || el_is("table:covered-table-cell")) { if (X->sh >= 0 && X->tab) cell(x); }
    else if (el_is("table:table-row")) { if (X->tab) row_end(x); }
    else if (el_is("text:p")) x->to = 0;
    else if (el_is("table:filter-or")) X->orn = 0;
    else if (el_is("table:database-range")) { if (X->fdb >= 0 && X->F.p && filter_end()) x->err = -ENOMEM; X->fdb = -1; }
    else if (el_is("table:table-header-rows") && X->tab) {
        struct pageset *p = X->b->sh[X->sh]->pr;
        if (p && p->h1 < 0 && X->r > p->h0 && X->r <= FX_ROWS) p->h1 = X->r - 1;
    } else if (el_is("table:table")) X->tab = 0;
}
/* ================================================================ charts: documents inside the document */
static void och_open(struct xml *x, const char *el)
{
    const char *v;
    if (el_is("style:style")) {
        if (!(v = xa(x, "style:name")) || zd_grow(&X->cst, X->ncst, sizeof *X->cst) || !(X->cst[X->ncst].name = strdup(v))) return;
        X->cst[X->ncst++].bits = 0;
    } else if (el_is("style:chart-properties") && X->ncst) {
        u8 *b = &X->cst[X->ncst - 1].bits;
        if (is(xa(x, "chart:vertical"), "true")) *b |= 1;
        if (is(xa(x, "chart:stacked"), "true")) *b |= 2;
        if (is(xa(x, "chart:percentage"), "true")) *b |= 16;
        if ((v = xa(x, "chart:data-label-number")) && !is(v, "none")) *b |= 4;
    } else if (el_is("chart:chart")) {
        v = xa(x, "chart:class");
        X->zc.kind = is(v, "chart:bar") ? CH_COLUMN : is(v, "chart:line") ? CH_LINE : is(v, "chart:circle") ? CH_PIE : is(v, "chart:scatter") ? CH_POINTS : 0;
    } else if (el_is("chart:title")) { if (X->plot) left(L_CHPART); else X->ctitle = x->depth; }
    else if (X->ctitle && el_is("text:p")) x->to = &X->tt;
    else if (el_is("chart:legend")) X->zc.flags |= CF_LEGEND;
    else if (el_is("chart:plot-area") || el_is("chart:series")) {
        int s = el_is("chart:series");
        const char *n = xa(x, "chart:style-name");
        u8 b = 0;
        for (int i = 0; n && i < X->ncst; i++) if (!strcmp(X->cst[i].name, n)) b = X->cst[i].bits;
        if (b & 2 && !s && X->zc.kind == CH_COLUMN) X->zc.flags |= CF_STACK;
        else if (b & 2 && !(X->zc.flags & CF_STACK)) X->zc.bad = 1;
        if (b & 16) X->zc.bad = 1;
        if (b & 4) left(L_CHPART);
        if (!s) { X->plot = 1; if (b & 1 && X->zc.kind == CH_COLUMN) X->zc.kind = CH_BAR; return; }
        v = xa(x, "chart:class");
        if (X->zc.flags & CF_AXIS2) X->zc.bad = 1;      /* (only the last one has it) */
        const char *ay = xa(x, "chart:attached-axis");
        if (is(ay, "secondary-y") && X->zc.nser && (X->zc.kind == CH_COLUMN || X->zc.kind == CH_LINE) && is(v ? v : "chart:line", "chart:line")) X->zc.flags |= CF_AXIS2;
        else if (is(ay, "secondary-y")) X->zc.bad = 1;
        else if (v && !is(v, X->zc.kind == CH_LINE ? "chart:line" : X->zc.kind == CH_PIE ? "chart:circle" : X->zc.kind == CH_POINTS ? "chart:scatter" : "chart:bar")) X->zc.bad = 1;
        if (X->zc.kind == CH_POINTS && !(b & 8)) left(L_CHPART);        /* (its points are joined there) */
        for (int k = 0; k < 2; k++) {   /* (kept: what is in a series may say its x) */
            sb_zero(&X->ser[k]);
            if ((v = k ? xa(x, "chart:values-cell-range-address") : xa(x, "chart:label-cell-address"))) sb_puts(&X->ser[k], v);
        }
    } else if (el_is("style:graphic-properties") && X->ncst) { if (is(xa(x, "draw:stroke"), "none")) X->cst[X->ncst - 1].bits |= 8; }
    else if ((X->zc.kind == CH_POINTS ? el_is("chart:domain") : el_is("chart:categories")) && (v = xa(x, "table:cell-range-address"))) { X->cats.n = 0; sb_puts(&X->cats, v); }
    else if (el_is("chart:domain") || el_is("chart:regression-curve") || el_is("chart:error-indicator")) { if (!el_is("chart:domain")) left(L_CHPART); else if (X->zc.kind != CH_POINTS) X->zc.bad = 1; }
    else if (el_is("table:table")) x->skip = x->depth;  /* (its copy of the cells) */
}
static void och_close(struct xml *x, const char *el)
{
    if (el_is("text:p")) x->to = 0;
    else if (el_is("chart:series")) {   /* (points: a series without an x has the one before's) */
        const struct sb *w[3] = { &X->ser[0], &X->cats, &X->ser[1] };
        for (int k = 0; k < 3; k++) {
            sb_zero(&X->V);
            if (w[k]->n) { sb_puts(&X->V, "of:=["); sb_puts(&X->V, w[k]->p); sb_c(&X->V, ']'); }
            zc_part(&X->zc, k, w[k]->n ? of_text(X->V.p ? X->V.p : "", &X->u) ? X->u.p : "?" : 0, 0);
        }
    } else if (el_is("chart:title")) { if (x->depth == X->ctitle) X->ctitle = 0; }
}
/* the place of a frame said in inches, by the columns' widths and rows of 0.178 inch */
static void on_cells(const struct obj *q, struct area *a)
{
    const struct sheet *h = X->b->sh[q->sh];
    int c = 0, r = 0, x = q->x, y = q->y;
    a->sh = q->sh;
    if (q->r >= 0) { c = q->c; r = q->r; x = q->x > 0 ? q->x : 0; y = q->y > 0 ? q->y : 0; }
    for (int k = 0; k < 2; k++) {
        for (; c < FX_COLS - 1; c++) {
            int w = bk_chid(h, c) ? 0 : zd_u_width(bk_width(h, c));
            if (x < w / 2) break;
            x -= w;
        }
        for (; r < FX_ROWS - 1 && y >= 89; r++) if (!bk_ishid(h, r)) y -= 178;
        if (!k) { a->c0 = c; a->r0 = r; x += q->w > 0 ? q->w : 5000; y += q->h > 0 ? q->h : 2700; }
        else { a->c1 = c > a->c0 ? c - 1 : c; a->r1 = r > a->r0 ? r - 1 : r; }
    }
    if (q->r1 >= a->r0 && q->c1 >= a->c0) { a->r1 = q->r1; a->c1 = q->c1; }
}
static int objects(void)
{
    int r = 0;
    for (int i = 0; i < X->nobj && !r; i++) {
        const struct obj *q = &X->obj[i];
        char p[300];
        struct area a;
        snprintf(p, sizeof p, "%s/content.xml", q->href);
        zc_begin(&X->zc, &X->f, q->sh);
        X->ncst = X->ctitle = X->plot = 0;
        sb_zero(&X->tt);
        sb_zero(&X->cats);
        r = part(p, och_open, och_close);
        for (int k = 0; k < X->ncst; k++) free(X->cst[k].name);
        X->ncst = 0;
        if (r == -ENOENT) { left(L_CHART); X->j->why[0] = 0; r = 0; continue; }
        if (r) break;
        on_cells(q, &a);
        r = zc_end(&X->zc, &a, X->tt.p);
    }
    return r;
}
static void mt_open(struct xml *x, const char *el) { x->to = el_is("meta:generator") ? &X->V : 0; }
static void mt_close(struct xml *x, const char *el) { (void)el; x->to = 0; }

/* the panes that stay, the cursor (settings.xml, LibreOffice's own part of it) */
static void se_open(struct xml *x, const char *el)
{
    static const char *const names[6] = { "HorizontalSplitMode", "VerticalSplitMode", "HorizontalSplitPosition", "VerticalSplitPosition", "CursorPositionX", "CursorPositionY" };
    const char *n = xa(x, "config:name");
    if (el_is("config:config-item-map-named")) X->tab = is(n, "Tables");
    else if (el_is("config:config-item-map-entry") && X->tab) {
        X->sh = -1;
        memset(X->vals, 0, sizeof X->vals);
        for (int i = 0; n && i < X->b->nsh; i++) {
            const char *f = i < X->f.nfull && X->f.full[i] ? X->f.full[i] : X->b->sh[i]->name;
            if (!strcmp(f, n)) X->sh = i;
        }
    } else if (el_is("config:config-item") && X->tab && X->sh >= 0) {
        X->ncs = -1;
        for (int i = 0; i < 6; i++) if (is(n, names[i])) X->ncs = i;
        if (X->ncs >= 0) { sb_zero(&X->V); x->to = &X->V; }
    }
}
static void se_close(struct xml *x, const char *el)
{
    if (el_is("config:config-item") && x->to) { x->to = 0; if (X->V.p) X->vals[X->ncs] = zd_milli(X->V.p, 0) / 1000; }
    else if (el_is("config:config-item-map-entry") && X->tab && X->sh >= 0) {
        struct sheet *h = X->b->sh[X->sh];
        const int *v = X->vals;
        if (v[0] == 2 && v[2] > 0 && v[2] <= 50) h->fc = h->left = v[2];
        if (v[1] == 2 && v[3] > 0 && v[3] <= 200) h->fr = h->top = v[3];
        if (v[4] >= 0 && v[4] < FX_COLS && v[5] >= 0 && v[5] < FX_ROWS) { h->cc = h->ac = v[4]; h->cr = h->ar = v[5]; }
        X->sh = -1;
    } else if (el_is("config:config-item-map-named")) X->tab = 0;
}
int ods_read(struct filejob *j)
{
    if (!(X = calloc(1, sizeof *X))) return -ENOMEM;
    X->j = j;
    X->b = j->b;
    X->sh = X->fdb = -1;
    X->last = &X->first;
    int r = zf_init(&X->f, j);
    if (!r) r = zi_open(&X->z, j);
    if (!r) {
        sb_zero(&X->V);
        if (!part("meta.xml", mt_open, mt_close)) X->exact = X->V.p && !strncmp(X->V.p, "Zenith Sheet", 12);
        j->why[0] = 0;
        if ((r = part("styles.xml", styles_open, styles_close)) == -ENOENT) r = 0;
        if (!r) r = part("content.xml", ct_open, ct_close);
        if (r == -ENOENT) snprintf(j->why, sizeof j->why, "not an OpenDocument sheet");
        if (!r && X->sh < 0) { r = -EINVAL; snprintf(j->why, sizeof j->why, "not a spreadsheet (no sheets in it)"); }
        struct later *l = X->first;
        X->arr = 0;
        for (; l && !r; l = l->next) r = with_formula(l->sh, l->r, l->c, &l->v, l->st, l->f, 1);
        if (!r) r = objects();
        if (!r) {
            X->sh = -1;
            X->tab = 0;
            part("settings.xml", se_open, se_close);
            j->why[0] = 0;
            if (zi_like(&X->z, "Basic/") > 2) left(L_MACRO);
        }
        zi_close(&X->z);
    }
    while (X->first) { struct later *l = X->first; X->first = l->next; val_free(&l->v); free(l); }
    for (int i = 0; i < X->nlook; i++) free(X->look[i].name);
    for (int i = 0; i < X->nnum; i++) { free(X->num[i].name); free(X->num[i].code); }
    free(X->look);
    free(X->num);
    free(X->cur.name);
    free(X->numname);
    free(X->cs);
    free(X->at);
    for (int i = 0; i < X->nobj; i++) free(X->obj[i].href);
    free(X->obj);
    free(X->cst);
    sb_free(&X->cats);
    sb_free(&X->ser[0]);
    sb_free(&X->ser[1]);
    sb_free(&X->tt);
    sb_free(&X->code);
    sb_free(&X->F);
    sb_free(&X->V);
    sb_free(&X->T);
    sb_free(&X->u);
    zf_free(&X->f);
    free(X);
    X = 0;
    return r;
}

/* ================================================================ writing: a format code as a number style */
static const char *skip(const char *s, const char *e)   /* past "text", \x, _x, *x, [..] -> its end, 0: none here */
{
    if (*s == '"') { for (s++; s < e && *s != '"'; s++) ; return s < e ? s + 1 : e; }
    if (*s == '\\' || *s == '_' || *s == '*') return s + 1 < e ? s + 2 : e;
    if (*s == '[') { while (s < e && *s != ']') s++; return s < e ? s + 1 : e; }
    return 0;
}
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static void lits(struct zout *o, struct sb *l)
{
    if (!l->n) return;
    zo_s(o, "<number:text>");
    zo_esc(o, l->p, l->n, 0);
    zo_s(o, "</number:text>");
    l->n = 0;
}
static void section(struct zout *o, const char *s, const char *e, const char *name, const char *maps, int hidden)
{
    static const char *const kind[5] = { "number", "percentage", "date", "time", "text" };
    char t[260];
    int n = (int)(e - s) < 259 ? (int)(e - s) : 259, k = 0, dn = 0, dz = 0, iz = 0, dot = 0, group = 0, th = 0, sci = 0, ez = 0, any = 0, gen = 0, hours = 0, over = 0;
    struct sb l = { 0, 0, 0, 0 };
    memcpy(t, s, (size_t)n);
    t[n] = 0;
    int isd = nf_isdate(t);
    for (const char *p = s; p < e; ) {  /* what is in it */
        const char *q = skip(p, e);
        if (q) { if (*p == '[' && low(p[1]) == 'h' && p[2] == ']') over = 1; p = q; continue; }
        int c = low((u8)*p);
        if (c == 'g' && !isd) { gen = 1; p += 7; if (p > e) p = e; continue; }
        if (c == '%') k = 1;
        else if (c == '@') k = 4;
        else if (c == 'y' || c == 'd') k = 2;
        else if (c == '0' || c == '#' || c == '?') {
            any = 1;
            if (sci) ez++;
            else if (dot) { dn++; if (c != '#') dz = dn; }
            else { if (c == '0') iz++; if (th) { group = 1; th = 0; } }
        } else if (c == '.') dot = 1;
        else if (c == ',' && any) th++;
        else if (c == 'e' && any && p + 1 < e && (p[1] == '+' || p[1] == '-')) { sci = 1; p++; }
        p++;
    }
    if (isd && k != 2) { k = 3; for (const char *p = s; p < e; p++) if (low(*p) == 'm' && !strchr(t, 'h') && !strchr(t, 's') && !strchr(t, 'H') && !strchr(t, 'S')) k = 2; }
    zo_f(o, "<number:%s-style style:name=\"%s\"%s%s%s>", kind[k], name, hidden ? " style:volatile=\"true\"" : "", over ? " number:truncate-on-overflow=\"false\"" : "",
         k == 2 ? " number:automatic-order=\"false\"" : "");
    if (n > 2 && t[0] == '[') {
        static const struct { const char *n, *c; } cs[] = { { "red]", "ff0000" }, { "blue]", "0000ff" }, { "green]", "008000" }, { "black]", "000000" },
            { "white]", "ffffff" }, { "yellow]", "ffff00" }, { "cyan]", "00ffff" }, { "magenta]", "ff00ff" } };
        for (int i = 0; i < 8; i++) {
            int m = 0;
            while (cs[i].n[m] && low(t[1 + m]) == cs[i].n[m]) m++;
            if (!cs[i].n[m]) zo_f(o, "<style:text-properties fo:color=\"#%s\"/>", cs[i].c);
        }
    }
    int done = 0;
    for (const char *p = s; p < e; ) {
        const char *q = skip(p, e);
        if (q) {
            if (*p == '"') sb_put(&l, p + 1, (int)(q - p) - 1 - (q[-1] == '"' && q - p > 1));
            else if (*p == '\\' && q - p > 1) sb_c(&l, p[1]);
            else if (*p == '_') sb_c(&l, ' ');
            else if (*p == '[' && p[1] == '$') for (const char *u = p + 2; u < q && *u != '-' && *u != ']'; u++) sb_c(&l, *u);
            else if (*p == '[' && isd && low(p[1]) == 'h') { lits(o, &l); zo_s(o, "<number:hours/>"); hours = 1; }
            p = q;
            continue;
        }
        int c = low((u8)*p), m = 1;
        if (isd) {
            while (p + m < e && low((u8)p[m]) == c) m++;
            const char *lng = m > 1 ? " number:style=\"long\"" : "", *el = 0;
            const char *u = p + m;
            while (u < e && *u == ':') u++;
            switch (c) {
            case 'y': el = "year"; lng = m > 2 ? " number:style=\"long\"" : ""; break;
            case 'd': el = m > 2 ? "day-of-week" : "day"; if (m == 3) lng = ""; break;
            case 'h': el = "hours"; hours = 1; break;
            case 's': el = "seconds"; hours = 0; break;
            case 'm':
                if (m < 3 && (hours || (u > p + m && low((u8)*u) == 's'))) { el = "minutes"; hours = 0; }
                else { el = m > 2 ? "month number:textual=\"true\"" : "month"; if (m == 3) lng = ""; }
                break;
            case 'a': if (p + 4 < e && p[2] == '/') { el = "am-pm"; lng = ""; m = 5; } else if (p + 2 < e && p[1] == '/') { el = "am-pm"; lng = ""; m = 3; } break;
            }
            if (el) { lits(o, &l); zo_f(o, "<number:%s%s/>", el, lng); }
            else sb_put(&l, p, m);
            p += m;
            continue;
        }
        if (c == 'g' && gen) { lits(o, &l); zo_s(o, "<number:number number:min-integer-digits=\"1\"/>"); p += 7; if (p > e) p = e; continue; }
        if (c == '@') { lits(o, &l); zo_s(o, "<number:text-content/>"); p++; continue; }
        if (c == '0' || c == '#' || c == '?' || (c == '.' && any)) {
            if (!done++) {
                lits(o, &l);
                zo_f(o, "<number:%s number:decimal-places=\"%d\" number:min-decimal-places=\"%d\" number:min-integer-digits=\"%d\"%s", sci ? "scientific-number" : "number",
                     dn, dz, iz, group ? " number:grouping=\"true\"" : "");
                if (sci) zo_f(o, " number:min-exponent-digits=\"%d\"", ez ? ez : 1);
                else if (th && th < 3) zo_f(o, " number:display-factor=\"%s\"", th == 1 ? "1000" : "1000000");
                zo_s(o, "/>");
            }
            p++;
            continue;
        }
        if (done && (c == ',' || (c == 'e' && sci))) { p += c == 'e' ? 2 : 1; continue; }
        sb_c(&l, *p++);
    }
    lits(o, &l);
    sb_free(&l);
    if (maps) zo_s(o, maps);
    zo_f(o, "</number:%s-style>", kind[k]);
}
static void format_out(struct zout *o, int id, const char *code)
{
    const char *sec[4], *end[4], *p = code, *all = code + strlen(code), *q;
    char nm[24], maps[400] = "";
    static const char *const cond[4][3] = { { "" }, { "&gt;=0" }, { "&gt;0", "&lt;0" }, { "&gt;0", "&lt;0", "=0" } };
    int ns = 0, k = 0;
    while (ns < 4) {
        sec[ns] = p;
        while (*p && *p != ';') p = (q = skip(p, all)) ? q : p + 1;
        end[ns++] = p;
        if (!*p) break;
        p++;
    }
    if (ns == 4 && *p) zd_left(o->j, L_FORMAT);
    for (int i = 0; i < ns - 1; i++) {
        snprintf(nm, sizeof nm, "N%dP%d", id, i);
        section(o, sec[i], end[i], nm, 0, 1);
        k += snprintf(maps + k, sizeof maps - (size_t)k, "<style:map style:condition=\"value()%s\" style:apply-style-name=\"%s\"/>", cond[ns - 1][i], nm);
    }
    snprintf(nm, sizeof nm, "N%d", id);
    section(o, sec[ns - 1], end[ns - 1], nm, maps, 0);
}

/* ================================================================ writing: the document */
#define ONS " xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""
static const char NSS[] = ONS " xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\""
    " xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\""
    " xmlns:number=\"urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0\" xmlns:of=\"urn:oasis:names:tc:opendocument:xmlns:of:1.2\""
    " xmlns:calcext=\"urn:org:documentfoundation:names:experimental:calc:xmlns:calcext:1.0\" office:version=\"1.3\">";
static void looks_out(struct zout *o, const struct book *b)
{
    for (int i = 1; i < b->nfmt; i++) format_out(o, i, b->fmt[i]);
    for (int s = 0, a = 0; s < b->nsh; s++) {   /* the widths, each once */
        const struct sheet *h = b->sh[s];
        if (!a++) zo_f(o, "<style:style style:name=\"co%d\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"%d.%03din\"/></style:style>",
                       BK_COLW, zd_u_width(BK_COLW) / 1000, zd_u_width(BK_COLW) % 1000);
        for (int c = 0; c < h->ncolw; c++) {
            int w = bk_width(h, c), had = w == BK_COLW;
            for (int t = 0; t <= s && !had; t++) for (int d = 0; d < (t < s ? b->sh[t]->ncolw : c) && !had; d++) had = bk_width(b->sh[t], d) == w;
            if (!had) zo_f(o, "<style:style style:name=\"co%d\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"%d.%03din\"/></style:style>",
                           w, zd_u_width(w) / 1000, zd_u_width(w) % 1000);
        }
    }
    unsigned high = 0;                  /* the heights set by hand, each once */
    for (int s = 0; s < b->nsh; s++) for (int r = 0; r < b->sh[s]->nrowh; r++) high |= 1u << bk_hand(b->sh[s], r);
    for (int n = 1; n <= RH_MAX; n++)
        if (high >> n & 1) zo_f(o, "<style:style style:name=\"ro%d\" style:family=\"table-row\"><style:table-row-properties style:row-height=\"%dpt\" style:use-optimal-row-height=\"false\"/></style:style>", n, n * 13);
    for (int i = 1; i < b->nstyle; i++) {
        static const struct { const char *n; u8 f; } side[4] = { { "left", ST_LINE_L }, { "right", ST_LINE_R }, { "top", ST_LINE_T }, { "bottom", ST_LINE_B } };
        const struct style *s = &b->style[i];
        zo_f(o, "<style:style style:name=\"ce%d\" style:family=\"table-cell\" style:parent-style-name=\"Default\"", i);
        if (s->fmt) zo_f(o, " style:data-style-name=\"N%d\"", s->fmt);
        zo_s(o, ">");
        if (s->bg || s->flags & (0xF0 | ST_WRAP) || s->align) {
            zo_f(o, "<style:table-cell-properties%s", s->align ? " style:text-align-source=\"fix\" style:repeat-content=\"false\"" : "");
            if (s->flags & ST_WRAP) zo_s(o, " fo:wrap-option=\"wrap\"");
            if (s->bg) zo_f(o, " fo:background-color=\"#%06x\"", s->bg & 0xFFFFFF);
            for (int k = 0; k < 4; k++) if (s->flags & side[k].f) zo_f(o, " fo:border-%s=\"0.75pt solid #000000\"", side[k].n);
            zo_s(o, "/>");
        }
        if (s->align) zo_f(o, "<style:paragraph-properties fo:text-align=\"%s\"/>", s->align == 1 ? "start" : s->align == 2 ? "center" : "end");
        if (s->flags & 7 || s->fg) {
            zo_s(o, "<style:text-properties");
            if (s->fg) zo_f(o, " fo:color=\"#%06x\"", s->fg & 0xFFFFFF);
            if (s->flags & ST_BOLD) zo_s(o, " fo:font-weight=\"bold\"");
            if (s->flags & ST_ITALIC) zo_s(o, " fo:font-style=\"italic\"");
            if (s->flags & ST_UNDER) zo_s(o, " style:text-underline-style=\"solid\" style:text-underline-width=\"auto\" style:text-underline-color=\"font-color\"");
            zo_s(o, "/>");
        }
        zo_s(o, "</style:style>");
    }
}
static void par_out(struct zout *o, const char *s, int n)       /* a text as paragraphs, its spaces kept */
{
    int sp = 1, a = 0, i;
    zo_s(o, "<text:p>");
    for (i = 0; i < n; i++) {
        int c = (u8)s[i];
        if (c > ' ' || (c == ' ' && !sp)) { sp = c == ' '; continue; }
        zo_esc(o, s + a, i - a, 0);
        a = i + 1;
        if (c == ' ') zo_s(o, "<text:s/>");
        else if (c == '\t') zo_s(o, "<text:tab/>");
        else if (c == '\n') zo_s(o, "</text:p><text:p>");
        sp = c != '\t';
    }
    zo_esc(o, s + a, n - a, 0);
    zo_s(o, "</text:p>");
}
/* a number as a date or a time when that says all of it -> 1 */
static int when(const struct cell *k, char *t, int cap, int *time)
{
    struct dec d = k->v.d, back;
    struct val v;
    int day, sec, y, m, dd;
    if (k->v.neg) return 0;
    dec_round(&d, 0, 3);
    if (!dec_toint(&d, &day) || day > 2958465) return 0;
    back = k->v.d;
    dec_sub(&back, &d);
    d = dec_of(86400);
    dec_mul(&back, &d);
    dec_round(&back, 0, 0);
    if (!dec_toint(&back, &sec) || sec >= 86400) return 0;
    *time = !day;
    if (!day) snprintf(t, (size_t)cap, "PT%02dH%02dM%02dS", sec / 3600, sec / 60 % 60, sec % 60);
    else {
        if (day < 61) return 0;         /* (before March 1900 the two calendars differ) */
        dt_date(day, &y, &m, &dd);
        int n = snprintf(t, (size_t)cap, "%04d-%02d-%02d", y, m, dd);
        if (sec) snprintf(t + n, (size_t)(cap - n), "T%02d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
    }
    if (!(day ? date(t, &v) : span(t, &v))) return 0;
    return !dec_cmp(&v.d, &k->v.d);
}
static void cell_out(struct zout *o, struct book *b, const struct cell *k, struct sb *f, char *t, const int *m)        /* m: it is one of several, its first */
{
    zo_s(o, "<table:table-cell");
    if (m) zo_f(o, " table:number-columns-spanned=\"%d\" table:number-rows-spanned=\"%d\"", m[3] - m[1] + 1, m[2] - m[0] + 1);
    if (k->style) zo_d(o, " table:style-name=\"ce", k->style, "\"");
    if (k->f) {
        if (fx_text(b, k->f->code, k->f->len, t, 2 * BK_EDITMAX) > 0) {
            zf_out(t, f, 1);
            if (f->err) { o->err = f->err; return; }
            zo_s(o, " table:formula=\"of:=");
            zo_esc(o, f->p, f->n, 0);
            zo_s(o, "\"");
        } else zd_left(o->j, L_FORMULA);
    }
    int time = 0;
    char d[48];
    struct dec q = k->v.d;
    switch (k->v.t) {
    case VT_EMPTY: zo_s(o, "/>"); return;
    case VT_NUM:
        if (nf_isdate(b->fmt[b->style[k->style].fmt]) && when(k, d, sizeof d, &time)) zo_f(o, " office:value-type=\"%s\" office:%s-value=\"%s\">", time ? "time" : "date", time ? "time" : "date", d);
        else { dec_text(&q, 18, '.', d); zo_3(o, " office:value-type=\"float\" office:value=\"", d, "\">"); }
        break;
    case VT_BOOL: zo_f(o, " office:value-type=\"boolean\" office:boolean-value=\"%s\">", k->v.i ? "true" : "false"); break;
    case VT_ERR:
        zo_f(o, " office:value-type=\"string\" office:string-value=\"\" calcext:value-type=\"error\"><text:p>%s</text:p></table:table-cell>", fx_errname[k->v.i]);
        return;
    default: zo_s(o, " office:value-type=\"string\">");
    }
    if (k->v.t == VT_STR) par_out(o, k->v.s, k->v.len);
    else { int n = bk_shown(b, k, t, BK_EDITMAX, 0); par_out(o, t, n); }
    zo_s(o, "</table:table-cell>");
}
/* ---- charts: a frame on the sheet, the chart a document of its own ("Object 1/content.xml") ---- */
static int width_at(const struct sheet *h, int c) { return bk_chid(h, c) ? 0 : zd_u_width(bk_width(h, c)); }
static void frames_out(struct zout *o, const struct sheet *h, int *n)
{
    int any = 0;
    for (int i = 0; i < h->nch; i++) {
        struct area a;
        int x = 0, w = 0, y, z;
        if (!h->ch[i] || !ch_place(h->ch[i], &a)) continue;
        for (int c = 0; c < a.c0; c++) x += width_at(h, c);
        for (int c = a.c0; c <= a.c1; c++) w += width_at(h, c);
        y = (a.r0 - bk_nhid(h, 0, a.r0 - 1)) * 178;
        z = (a.r1 - a.r0 + 1 - bk_nhid(h, a.r0, a.r1)) * 178;
        if (!any++) zo_s(o, "<table:shapes>");
        zo_f(o, "<draw:frame draw:z-index=\"%d\" svg:x=\"%d.%03din\" svg:y=\"%d.%03din\" svg:width=\"%d.%03din\" svg:height=\"%d.%03din\">", i, x / 1000, x % 1000, y / 1000, y % 1000,
             w / 1000, w % 1000, z / 1000, z % 1000);
        zo_f(o, "<draw:object xlink:href=\"./Object %d\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\"/></draw:frame>", ++*n);
    }
    if (any) zo_s(o, "</table:shapes>");
}
static void chart_out(struct zout *o, const struct book *b, int sh, const struct chart *c, int n)
{
    static const char *const cls[] = { "", "bar", "bar", "line", "circle", "scatter" };
    char t[40];
    const u8 *k[3];
    int pie = c->kind == CH_PIE, xy = c->kind == CH_POINTS, look, w = 0;
    struct area a;
    ch_place(c, &a);
    for (int i = a.c0; i <= a.c1; i++) w += width_at(b->sh[sh], i);
    ch_ser(c, 0, k);
    look = pie ? zc_points(b, sh, k[2]) : c->nser;
    snprintf(t, sizeof t, "Object %d/content.xml", n);
    zo_begin(o, t, 0);
    zo_s(o, XMLHEAD "<office:document-content xmlns:chart=\"urn:oasis:names:tc:opendocument:xmlns:chart:1.0\" xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\""
         " xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\"");
    zo_s(o, NSS);
    zo_f(o, "<office:automatic-styles><style:style style:name=\"p\" style:family=\"chart\"><style:chart-properties chart:vertical=\"%s\" chart:symbol-type=\"automatic\""
            " chart:include-hidden-cells=\"false\" chart:auto-position=\"true\" chart:auto-size=\"true\"%s/></style:style>", c->kind == CH_BAR ? "true" : "false", ch_stacks(c) ? " chart:stacked=\"true\"" : "");
    zo_f(o, "<style:style style:name=\"x\" style:family=\"chart\"><style:chart-properties chart:display-label=\"true\" chart:axis-label-position=\"outside-start\" chart:reverse-direction=\"%s\"/></style:style>",
         c->kind == CH_BAR ? "true" : "false");
    zo_f(o, "<style:style style:name=\"y\" style:family=\"chart\"><style:chart-properties chart:display-label=\"true\"%s%s/></style:style>", c->kind == CH_BAR ? " chart:axis-position=\"end\"" : "", ch_stacks(c) ? " chart:overlap=\"100\"" : "");
    if (ch_second(c)) zo_s(o, "<style:style style:name=\"y2\" style:family=\"chart\"><style:chart-properties chart:display-label=\"true\" chart:axis-position=\"end\"/></style:style>");
    for (int i = 0; i < look; i++) {
        zo_f(o, "<style:style style:name=\"s%d\" style:family=\"chart\"><style:chart-properties chart:symbol-type=\"automatic\"/>", i);
        zo_f(o, "<style:graphic-properties draw:stroke=\"%s\" svg:stroke-width=\"0.028in\" svg:stroke-color=\"#%06x\" draw:fill=\"solid\" draw:fill-color=\"#%06x\"/></style:style>",
             c->kind == CH_LINE || (ch_second(c) && i == c->nser - 1) ? "solid" : "none", ch_hue[i & 7], ch_hue[i & 7]);
    }
    zo_s(o, "<style:style style:name=\"w\" style:family=\"chart\"><style:graphic-properties draw:stroke=\"none\" draw:fill=\"none\"/></style:style>"
         "<style:style style:name=\"g\" style:family=\"chart\"><style:graphic-properties svg:stroke-color=\"#c0c4cc\"/></style:style>");
    zo_f(o, "</office:automatic-styles><office:body><office:chart><chart:chart svg:width=\"%d.%03din\" svg:height=\"%d.%03din\" chart:class=\"chart:%s\">", w / 1000, w % 1000,
         (a.r1 - a.r0 + 1) * 178 / 1000, (a.r1 - a.r0 + 1) * 178 % 1000, cls[c->kind & 7]);
    if (c->tlen) { zo_s(o, "<chart:title><text:p>"); zo_esc(o, ch_title(c), c->tlen, 0); zo_s(o, "</text:p></chart:title>"); }
    if (c->flags & CF_LEGEND) zo_f(o, "<chart:legend chart:style-name=\"w\" chart:legend-position=\"%s\"/>", pie ? "end" : "bottom");
    zo_s(o, "<chart:plot-area chart:style-name=\"p\"><chart:axis chart:dimension=\"x\" chart:name=\"primary-x\" chart:style-name=\"x\">");
    if (k[1][0] != OP_MISS && !xy) { zo_s(o, "<chart:categories table:cell-range-address=\""); zc_out(o, b, sh, k[1], 1); zo_s(o, "\"/>"); }
    if (xy) zo_s(o, "<chart:grid chart:style-name=\"g\" chart:class=\"major\"/>");
    zo_s(o, "</chart:axis><chart:axis chart:dimension=\"y\" chart:name=\"primary-y\" chart:style-name=\"y\"><chart:grid chart:style-name=\"g\" chart:class=\"major\"/></chart:axis>");
    if (ch_second(c)) zo_s(o, "<chart:axis chart:dimension=\"y\" chart:name=\"secondary-y\" chart:style-name=\"y2\"/>");
    for (int i = 0; i < c->nser; i++) {
        int own = ch_second(c) && i == c->nser - 1;
        ch_ser(c, i, k);
        if (k[0][0] == OP_STR) zd_left(o->j, L_CHPART);         /* (a name that is no cell's) */
        zo_f(o, "<chart:series chart:style-name=\"s%d\" chart:class=\"chart:%s\"%s chart:values-cell-range-address=\"", pie ? 0 : i, cls[own ? CH_LINE : c->kind & 7],
             own ? " chart:attached-axis=\"secondary-y\"" : "");
        zc_out(o, b, sh, k[2], 1);
        if (k[0][0] == OP_REF || k[0][0] == OP_AREA) { zo_s(o, "\" chart:label-cell-address=\""); zc_out(o, b, sh, k[0], 1); }
        zo_s(o, "\">");
        if (xy && k[1][0] != OP_MISS) { zo_s(o, "<chart:domain table:cell-range-address=\""); zc_out(o, b, sh, k[1], 1); zo_s(o, "\"/>"); }
        for (int q = 0; pie && q < look; q++) zo_f(o, "<chart:data-point chart:style-name=\"s%d\"/>", q);
        zo_s(o, "</chart:series>");
    }
    zo_s(o, "<chart:wall chart:style-name=\"w\"/></chart:plot-area></chart:chart></office:chart></office:body></office:document-content>");
    zo_end(o);
}
static const char *seen_as(const struct sheet *h, int r)        /* a row's visibility */
{
    return !bk_ishid(h, r) ? "" : bk_filtered(h, r) ? " table:visibility=\"filter\"" : " table:visibility=\"collapse\"";
}
static void row_out(struct zout *o, const struct sheet *h, int r)       /* a row's tag, open */
{
    int n = bk_hand(h, r);
    zo_s(o, "<table:table-row");
    if (n) zo_d(o, " table:style-name=\"ro", n, "\"");
    zo_s(o, seen_as(h, r));
}
static void gap_out(struct zout *o, const struct sheet *h, int r, int to)       /* empty rows, as many alike at a time as there are */
{
    int end = zd_rows_end(h);
    while (r < to) {
        const char *v = seen_as(h, r);
        int e = r + 1;
        while (e < to && e < end && !strcmp(seen_as(h, e), v) && bk_hand(h, e) == bk_hand(h, r)) e++;
        if (r >= end) e = to;
        row_out(o, h, r);
        zo_f(o, " table:number-rows-repeated=\"%d\"><table:table-cell/></table:table-row>", e - r);
        r = e;
    }
}
/* the empty rows from *at up to `to`; the rows that begin every page lie in an element of their own */
static void rows_to(struct zout *o, const struct sheet *h, int *at, int to)
{
    for (int k = 0; h->pr && h->pr->h1 >= 0 && k < 2; k++) {
        int e = k ? h->pr->h1 + 1 : h->pr->h0;
        if (e < *at || e > to || (!k && e == to)) continue;
        gap_out(o, h, *at, e);
        *at = e;
        zo_s(o, k ? "</table:table-header-rows>" : "<table:table-header-rows>");
    }
    gap_out(o, h, *at, to);
    *at = to;
}
static void place_out(struct zout *o, const struct sheet *h, int r, int c, int abs)       /* 'A sheet'.B7, $'A sheet'.$B$7 */
{
    char u[16];
    fx_colname(c, u);
    zo_s(o, abs ? "$'" : "'");
    for (const char *p = h->name; *p; p++) { if (*p == '\'') zo_s(o, "'"); zo_esc(o, p, 1, 0); }
    zo_f(o, abs ? "'.$%s$%d" : "'.%s%d", u, r + 1);
}
static void names_out(struct zout *o, const struct book *b)
{
    if (b->nnm) zo_s(o, "<table:named-expressions>");
    for (int i = 0; i < b->nnm; i++) {
        const struct area *a = &b->nm[i].a;
        zo_s(o, "<table:named-range table:name=\"");
        zo_esc(o, b->nm[i].s, (int)strlen(b->nm[i].s), 0);
        zo_s(o, "\" table:base-cell-address=\"");
        place_out(o, b->sh[a->sh], a->r0, a->c0, 1);
        zo_s(o, "\" table:cell-range-address=\"");
        place_out(o, b->sh[a->sh], a->r0, a->c0, 1);
        if (a->r0 != a->r1 || a->c0 != a->c1) { zo_s(o, ":"); place_out(o, b->sh[a->sh], a->r1, a->c1, 1); }
        zo_s(o, "\"/>");
    }
    if (b->nnm) zo_s(o, "</table:named-expressions>");
}
static void rules_out(struct zout *o, const struct book *b, int sh)
{
    const struct sheet *h = b->sh[sh];
    if (!h->rules) return;
    zo_s(o, "<calcext:conditional-formats>");
    for (int i = 0; i < h->rules->n; i++) {
        const struct crule *k = &h->rules->v[i];
        if (k->q.wild && !zd_part(k)) { zd_left(o->j, L_COND); continue; }
        zo_s(o, "<calcext:conditional-format calcext:target-range-address=\"");
        place_out(o, h, k->a.r0, k->a.c0, 0);
        zo_s(o, ":");
        place_out(o, h, k->a.r1, k->a.c1, 0);
        zo_f(o, "\"><calcext:condition calcext:apply-style-name=\"cond%d-%d\" calcext:value=\"", sh, i);
        zo_rule(o, k, 1);
        zo_s(o, "\" calcext:base-cell-address=\"");
        place_out(o, h, k->a.r0, k->a.c0, 0);
        zo_s(o, "\"/></calcext:conditional-format>");
    }
    zo_s(o, "</calcext:conditional-formats>");
}
/* the empty cells of a row from column c up to `to`: alike ones together */
static void cells_none(struct zout *o, const struct sheet *h, int r, int c, int to)
{
    while (c < to) {
        int u = bk_under(h, r, c), e = c + 1;
        while (e < to && (!h->nmg || bk_under(h, r, e) == u)) e++;
        zo_s(o, u ? "<table:covered-table-cell" : "<table:table-cell");
        if (e - c > 1) zo_d(o, " table:number-columns-repeated=\"", e - c, "\"");
        zo_s(o, "/>");
        c = e;
    }
}
static int sheet_out(struct zout *o, struct book *b, int sh, struct sb *f, char *t, int *obj)
{
    const struct sheet *h = b->sh[sh];
    const struct cell *k;
    struct walk w;
    int r, c, at = 0, ones = 0, under = 0;
    if (wk_open(&w, b, sh)) return -ENOMEM;
    zo_s(o, "<table:table table:name=\"");
    zo_esc(o, h->name, (int)strlen(h->name), 0);
    if (h->pr && h->pr->r1 >= 0) {
        zo_s(o, "\" table:print-ranges=\"");
        place_out(o, h, h->pr->r0, h->pr->c0, 0);
        zo_s(o, ":");
        place_out(o, h, h->pr->r1, h->pr->c1, 0);
    }
    if (h->pr && (h->pr->mm != PS_MM || h->pr->flags)) zd_left(o->j, L_PRINT);
    zo_s(o, "\">");
    frames_out(o, h, obj);
    int n = w.cols > h->ncolw ? w.cols : h->ncolw ? h->ncolw : 1;
    for (c = 0; c < n; ) {
        int u = bk_width(h, c), gone = bk_chid(h, c), e = c + 1;
        while (e < n && bk_width(h, e) == u && bk_chid(h, e) == gone) e++;
        zo_f(o, "<table:table-column table:style-name=\"co%d\"%s table:number-columns-repeated=\"%d\"/>", u, gone ? " table:visibility=\"collapse\"" : "", e - c);
        c = e;
    }
    while ((r = wk_row(&w)) >= 0 && !o->err) {
        rows_to(o, h, &at, r);
        if (h->pr && h->pr->h1 >= 0 && h->pr->h0 == r) zo_s(o, "<table:table-header-rows>");
        at = r + 1;
        row_out(o, h, r);
        zo_s(o, ">");
        for (int e = 0; (k = wk_cell(&w, &c)); e = c + 1) {
            cells_none(o, h, r, e, c);
            const int *m = h->nmg ? bk_merged(h, r, c) : 0;
            if (m && (m[0] != r || m[1] != c)) {        /* (what lies under it is written as Office files have it) */
                if (k->style && !k->f && k->v.t == VT_EMPTY) zo_d(o, "<table:covered-table-cell table:style-name=\"ce", k->style, "\"/>");
                else { under = 1; cells_none(o, h, r, c, c + 1); }
                continue;
            }
            ones += m != 0;
            cell_out(o, b, k, f, t, m);
        }
        zo_s(o, "</table:table-row>");
    }
    if (ones < h->nmg || under) zd_left(o->j, L_MERGE);
    r = zd_rows_end(h) > at ? zd_rows_end(h) : at ? at : 1;
    rows_to(o, h, &at, h->pr && h->pr->h1 >= r ? h->pr->h1 + 1 : r);
    rules_out(o, b, sh);
    zo_s(o, "</table:table>");
    wk_close(&w);
    return 0;
}
/* the filters: a list of values as LibreOffice writes one (its first value, then all of them), OR for two conditions */
static void filters_out(struct zout *o, const struct book *b)
{
    int any = 0;
    char t[600], u[16], w[16];
    for (int i = 0; i < b->nsh; i++) {
        const struct filter *f = b->sh[i]->flt;
        if (!f) continue;
        if (!any++) zo_s(o, "<table:database-ranges>");
        fx_refname(f->r0, f->c0, u);
        fx_refname(f->r1, f->c1, w);
        zo_f(o, "<table:database-range table:name=\"__Anonymous_Sheet_DB__%d\" table:target-range-address=\"", i);
        for (int k = 0; k < 2; k++) {
            zo_s(o, k ? ":'" : "'");
            for (const char *p = b->sh[i]->name; *p; p++) { if (*p == '\'') zo_s(o, "'"); zo_esc(o, p, 1, 0); }
            zo_3(o, "'.", k ? w : u, "");
        }
        zo_s(o, "\" table:display-filter-buttons=\"true\">");
        int n = 0;
        for (const struct fcol *c = f->col; c; c = c->next) n++;
        if (n) zo_s(o, n > 1 ? "<table:filter><table:filter-and>" : "<table:filter>");
        for (const struct fcol *c = f->col; c; c = c->next) {
            const char *p = c->t;
            int or = c->kind == FK_COND && !c->both && c->n > 1, both = c->kind == FK_COND && c->both && c->n > 1 && n == 1;
            if (or) zo_s(o, "<table:filter-or>");
            if (both) zo_s(o, "<table:filter-and>");
            for (int k = 0; k < (c->kind == FK_COND ? c->n : 1); k++, p += strlen(p) + 1) {
                static const char *const top[4] = { "top values", "bottom values", "top percent", "bottom percent" };
                zo_f(o, "<table:filter-condition table:field-number=\"%d\"", c->col - f->c0);
                if (c->kind == FK_TOP) { zo_f(o, " table:value=\"%d\" table:operator=\"%s\"/>", c->n, top[c->top & 3]); break; }
                if (c->kind == FK_LIST) {
                    zo_s(o, " table:value=\"");
                    if (c->n) zo_esc(o, p + (*p == 1), (int)strlen(p + (*p == 1)), 0);
                    zo_s(o, "\" table:operator=\"=\">");
                    for (int q = 0; q < c->n; q++, p += strlen(p) + 1) { zo_s(o, "<table:filter-set-item table:value=\""); zo_esc(o, p + (*p == 1), (int)strlen(p + (*p == 1)), 0); zo_s(o, "\"/>"); }
                    zo_s(o, "</table:filter-condition>");
                    break;
                }
                struct crit q;
                int op = zd_crit(p, t, sizeof t), at = 0, end = (int)strlen(t), wild = 0;
                fx_crit(p, (int)strlen(p), '.', &q);
                const char *w1 = op == OP_EQ ? "=" : op == OP_NE ? "!=" : op == OP_GT ? "&gt;" : op == OP_GE ? "&gt;=" : op == OP_LT ? "&lt;" : "&lt;=";
                if (!end && (op == OP_EQ || op == OP_NE)) w1 = op == OP_EQ ? "empty" : "!empty";
                else if (op == OP_EQ || op == OP_NE) {  /* *text* is `contains`, text* `begins`, *text `ends` */
                    int a = *t == '*', z = end > a && t[end - 1] == '*';
                    for (int m = a; m < end - z; m++) wild |= t[m] == '*' || t[m] == '?' || t[m] == '~';
                    if (wild) { zd_left(o->j, L_FILTER); w1 = op == OP_EQ ? "match" : "!match"; }
                    else if (a || z) { at = a; end -= z; w1 = op == OP_EQ ? a && z ? "contains" : a ? "ends-with" : "begins-with" : a && z ? "does-not-contain" : a ? "does-not-end-with" : "does-not-begin-with"; }
                }
                zo_s(o, " table:value=\"");
                zo_esc(o, t + at, end - at, 0);
                zo_f(o, "\" table:operator=\"%s\"%s/>", w1, q.v.t == VT_NUM ? " table:data-type=\"number\"" : "");
            }
            if (or) zo_s(o, "</table:filter-or>");
            if (both) zo_s(o, "</table:filter-and>");
        }
        if (n) zo_s(o, n > 1 ? "</table:filter-and></table:filter>" : "</table:filter>");
        zo_s(o, "</table:database-range>");
    }
    if (any) zo_s(o, "</table:database-ranges>");
}
static void item(struct zout *o, const char *n, const char *ty, int v) { zo_f(o, "<config:config-item config:name=\"%s\" config:type=\"%s\">%d</config:config-item>", n, ty, v); }
int ods_write(struct filejob *j)
{
    static const char kind[] = "application/vnd.oasis.opendocument.spreadsheet";
    struct book *b = j->b;
    struct zout *o = calloc(1, sizeof *o);
    char *t = malloc(2 * BK_EDITMAX);
    struct sb f = { 0, 0, 0, 0 };
    int e = -ENOMEM;
    if (!o || !t || (e = zo_open(o, j))) { free(o); free(t); return e; }
    zo_begin(o, "mimetype", 1);
    zo_s(o, kind);
    zo_end(o);
    zo_begin(o, "META-INF/manifest.xml", 0);
    zo_f(o, XMLHEAD "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" manifest:version=\"1.3\">");
    zo_f(o, "<manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.3\" manifest:media-type=\"%s\"/>", kind);
    static const char *const parts[] = { "content.xml", "styles.xml", "meta.xml", "settings.xml" };
    for (int i = 0; i < 4; i++) zo_f(o, "<manifest:file-entry manifest:full-path=\"%s\" manifest:media-type=\"text/xml\"/>", parts[i]);
    int obj = 0;
    for (int s = 0; s < b->nsh; s++)
        for (int i = 0; i < b->sh[s]->nch; i++) {
            if (!b->sh[s]->ch[i]) continue;
            obj++;
            zo_f(o, "<manifest:file-entry manifest:full-path=\"Object %d/\" manifest:version=\"1.3\" manifest:media-type=\"application/vnd.oasis.opendocument.chart\"/>", obj);
            zo_f(o, "<manifest:file-entry manifest:full-path=\"Object %d/content.xml\" manifest:media-type=\"text/xml\"/>", obj);
        }
    zo_s(o, "</manifest:manifest>");
    zo_end(o);
    zo_begin(o, "meta.xml", 0);
    zo_s(o, XMLHEAD "<office:document-meta" ONS " xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\" office:version=\"1.3\"><office:meta>"
         "<meta:generator>Zenith Sheet</meta:generator></office:meta></office:document-meta>");
    zo_end(o);
    zo_begin(o, "styles.xml", 0);
    zo_s(o, XMLHEAD "<office:document-styles");
    zo_s(o, NSS);
    zo_s(o, "<office:styles><style:default-style style:family=\"table-cell\"><style:text-properties fo:font-size=\"10pt\"/></style:default-style>"
         "<style:style style:name=\"Default\" style:family=\"table-cell\"/>");
    for (int s = 0; s < b->nsh; s++)    /* (the looks of conditions are the document's, by name) */
        for (int i = 0; b->sh[s]->rules && i < b->sh[s]->rules->n; i++) {
            const struct crule *k = &b->sh[s]->rules->v[i];
            zo_f(o, "<style:style style:name=\"cond%d-%d\" style:family=\"table-cell\" style:parent-style-name=\"Default\">", s, i);
            if (k->bg) zo_f(o, "<style:table-cell-properties fo:background-color=\"#%06x\"/>", k->bg & 0xFFFFFF);
            if (k->fg) zo_f(o, "<style:text-properties fo:color=\"#%06x\"/>", k->fg & 0xFFFFFF);
            zo_s(o, "</style:style>");
        }
    zo_s(o, "</office:styles></office:document-styles>");
    zo_end(o);
    zo_begin(o, "settings.xml", 0);
    zo_s(o, XMLHEAD "<office:document-settings" ONS " xmlns:config=\"urn:oasis:names:tc:opendocument:xmlns:config:1.0\" xmlns:ooo=\"http://openoffice.org/2004/office\""
         " office:version=\"1.3\"><office:settings><config:config-item-set config:name=\"ooo:view-settings\"><config:config-item-map-indexed config:name=\"Views\">"
         "<config:config-item-map-entry><config:config-item-map-named config:name=\"Tables\">");
    for (int i = 0; i < b->nsh; i++) {
        const struct sheet *h = b->sh[i];
        zo_s(o, "<config:config-item-map-entry config:name=\"");
        zo_esc(o, h->name, (int)strlen(h->name), 0);
        zo_s(o, "\">");
        item(o, "CursorPositionX", "int", h->cc);
        item(o, "CursorPositionY", "int", h->cr);
        item(o, "HorizontalSplitMode", "short", h->fc ? 2 : 0);
        item(o, "VerticalSplitMode", "short", h->fr ? 2 : 0);
        item(o, "HorizontalSplitPosition", "int", h->fc);
        item(o, "VerticalSplitPosition", "int", h->fr);
        item(o, "ActiveSplitRange", "short", h->fc && h->fr ? 3 : h->fc ? 3 : 2);
        item(o, "PositionLeft", "int", 0);
        item(o, "PositionRight", "int", h->left > h->fc ? h->left : h->fc);
        item(o, "PositionTop", "int", 0);
        item(o, "PositionBottom", "int", h->top > h->fr ? h->top : h->fr);
        zo_s(o, "</config:config-item-map-entry>");
    }
    zo_s(o, "</config:config-item-map-named></config:config-item-map-entry></config:config-item-map-indexed></config:config-item-set></office:settings></office:document-settings>");
    zo_end(o);
    zo_begin(o, "content.xml", 0);
    zo_s(o, XMLHEAD "<office:document-content xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" xmlns:xlink=\"http://www.w3.org/1999/xlink\""
         " xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\"");
    zo_s(o, NSS);
    zo_s(o, "<office:automatic-styles>");
    obj = 0;
    looks_out(o, b);
    zo_s(o, "</office:automatic-styles><office:body><office:spreadsheet>"
        /* (else "a"="A" is false there, and * in COUNTIF a regular expression's) */
        "<table:calculation-settings table:case-sensitive=\"false\" table:automatic-find-labels=\"false\" table:use-regular-expressions=\"false\" table:use-wildcards=\"true\"/>");
    for (int i = 0; i < b->nsh && !o->err; i++) {
        if (j->step) j->step(i * 100 / b->nsh);
        if ((e = sheet_out(o, b, i, &f, t, &obj)) && !o->err) o->err = e;
    }
    names_out(o, b);
    filters_out(o, b);
    zo_s(o, "</office:spreadsheet></office:body></office:document-content>");
    zo_end(o);
    obj = 0;
    for (int s = 0; s < b->nsh; s++) for (int i = 0; i < b->sh[s]->nch; i++) if (b->sh[s]->ch[i]) chart_out(o, b, s, b->sh[s]->ch[i], ++obj);
    e = zo_close(o);
    sb_free(&f);
    free(o);
    free(t);
    return e;
}
