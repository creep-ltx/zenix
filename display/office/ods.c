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
    struct { int n; u16 st; } *cs; int ncs;     /* the columns' own looks, for cells that name none */
    int *at; int nat;                   /* the row's filled columns */
    int cr, fst, npar, away, frame, arr, ferr;  /* away: the depth of a drawing or a note inside the cell */
    char type;
    int has_v;
    struct sb F, V, T, u;
    int text_out;                       /* a <number:text> or a currency's sign is read */
    struct later *first, **last;
    long puts;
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
        if (is(xa(x, "fo:wrap-option"), "wrap")) X->cur.lose |= 1u << L_WRAP;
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
    else if (el_is("style:table-row-properties")) { if (is(xa(x, "style:use-optimal-row-height"), "false")) X->cur.lose |= 1u << L_HEIGHT; }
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
    sb_zero(o);
    if (!strncmp(p, "of:", 3)) p += 3;
    else if (!strncmp(p, "oooc:", 5)) p += 5;
    else if (!strncmp(p, "msoxl:", 6)) { sb_puts(o, p[6] == '=' ? p + 7 : p + 6); return !o->err; }
    if (*p == '=') p++;
    while (*p) {
        if (*p == '"') { const char *q = p++; while (*p && *p != '"') p++; p += *p == '"'; sb_put(o, q, (int)(p - q)); continue; }
        if (*p != '[') { if (*p == '!' || *p == '~' || *p == '{') return 0; sb_c(o, *p++); continue; }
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
static void ct_open(struct xml *x, const char *el)
{
    const char *v;
    if (X->sh < 0 && (number_open(x, el) || style_open(x, el))) return;
    if (X->away) {
        if (el_is("draw:object")) { X->frame = 1; left(L_CHART); }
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
        if (xa_int(x, "table:number-columns-spanned", 1) > 1 || xa_int(x, "table:number-rows-spanned", 1) > 1) left(L_MERGE);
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
        l = look_of(xa(x, "table:default-cell-style-name"), 'c');
        X->rowst = l ? l->st : 0;
        X->rr = rep(x, "table:number-rows-repeated");
        X->c = X->nat = 0;
        if ((v = xa(x, "table:visibility")) && !is(v, "visible")) left(is(v, "filter") ? L_FILTER : L_HIDDEN);
    } else if (el_is("table:table-column")) {
        if (!X->tab) return;            /* (outside every sheet) */
        const struct look *l = look_of(xa(x, "table:style-name"), 'w');
        int n = rep(x, "table:number-columns-repeated");
        if (l && l->width && l->width != BK_COLW && (n <= 200 || X->ncols + n < FX_COLS - 2000))
            for (int i = 0; i < n && X->ncols + i < FX_COLS; i++) if (bk_colw(X->b, X->sh, X->ncols + i, l->width)) { x->err = -ENOMEM; return; }
        bk_forget(X->b);
        l = look_of(xa(x, "table:default-cell-style-name"), 'c');
        if (zd_grow(&X->cs, X->ncs, sizeof *X->cs)) { x->err = -ENOMEM; return; }
        X->cs[X->ncs].n = n;
        X->cs[X->ncs++].st = l ? l->st : 0;
        if (l && zd_shown_look(X->b, l->st)) left(L_AREAS);
        X->ncols += n;
        if (X->ncols > FX_COLS) X->ncols = FX_COLS;
        if ((v = xa(x, "table:visibility")) && !is(v, "visible")) left(L_HIDDEN);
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
        if (xa(x, "table:print-ranges")) left(L_PRINT);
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
        if (el_is("draw:object")) { X->frame = 1; left(L_CHART); }
        else if (!el_is("table:shapes") && !el_is("draw:frame")) left(L_PICTURE);
    } else if (el_is("table:tracked-changes")) x->skip = x->depth;
    else if (el_is("table:content-validation")) left(L_VALID);
    else if (el_is("calcext:conditional-format")) left(L_COND);
    else if (el_is("table:data-pilot-table")) left(L_PIVOT);
    else if (el_is("table:database-range")) { if (is(xa(x, "table:display-filter-buttons"), "true")) left(L_FILTER); }
}
static void ct_close(struct xml *x, const char *el)
{
    if (X->sh < 0 && (number_close(x, el) || style_close(x, el))) return;
    if (X->away) { if (x->depth == X->away) X->away = 0; return; }
    if (el_is("table:table-cell") || el_is("table:covered-table-cell")) { if (X->sh >= 0 && X->tab) cell(x); }
    else if (el_is("table:table-row")) { if (X->tab) row_end(x); }
    else if (el_is("text:p")) x->to = 0;
    else if (el_is("table:table")) X->tab = 0;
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
    X->sh = -1;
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
            int w = h->colw[c], had = !w || w == BK_COLW;
            for (int t = 0; t <= s && !had; t++) for (int d = 0; d < (t < s ? b->sh[t]->ncolw : c) && !had; d++) had = b->sh[t]->colw[d] == w;
            if (!had) zo_f(o, "<style:style style:name=\"co%d\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"%d.%03din\"/></style:style>",
                           w, zd_u_width(w) / 1000, zd_u_width(w) % 1000);
        }
    }
    for (int i = 1; i < b->nstyle; i++) {
        static const struct { const char *n; u8 f; } side[4] = { { "left", ST_LINE_L }, { "right", ST_LINE_R }, { "top", ST_LINE_T }, { "bottom", ST_LINE_B } };
        const struct style *s = &b->style[i];
        zo_f(o, "<style:style style:name=\"ce%d\" style:family=\"table-cell\" style:parent-style-name=\"Default\"", i);
        if (s->fmt) zo_f(o, " style:data-style-name=\"N%d\"", s->fmt);
        zo_s(o, ">");
        if (s->bg || s->flags & 0xF0 || s->align) {
            zo_f(o, "<style:table-cell-properties%s", s->align ? " style:text-align-source=\"fix\" style:repeat-content=\"false\"" : "");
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
static void cell_out(struct zout *o, struct book *b, const struct cell *k, struct sb *f, char *t)
{
    zo_s(o, "<table:table-cell");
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
static int sheet_out(struct zout *o, struct book *b, int sh, struct sb *f, char *t)
{
    const struct sheet *h = b->sh[sh];
    const struct cell *k;
    struct walk w;
    int r, c, at = 0;
    if (wk_open(&w, b, sh)) return -ENOMEM;
    zo_s(o, "<table:table table:name=\"");
    zo_esc(o, h->name, (int)strlen(h->name), 0);
    zo_s(o, "\">");
    int n = w.cols > h->ncolw ? w.cols : h->ncolw ? h->ncolw : 1;
    for (c = 0; c < n; ) {
        int u = c < h->ncolw && h->colw[c] ? h->colw[c] : BK_COLW, e = c + 1;
        while (e < n && (e < h->ncolw && h->colw[e] ? h->colw[e] : BK_COLW) == u) e++;
        zo_f(o, "<table:table-column table:style-name=\"co%d\" table:number-columns-repeated=\"%d\"/>", u, e - c);
        c = e;
    }
    while ((r = wk_row(&w)) >= 0 && !o->err) {
        if (r > at) zo_f(o, "<table:table-row table:number-rows-repeated=\"%d\"><table:table-cell/></table:table-row>", r - at);
        at = r + 1;
        zo_s(o, "<table:table-row>");
        for (int e = 0; (k = wk_cell(&w, &c)); e = c + 1) {
            if (c - e == 1) zo_s(o, "<table:table-cell/>");
            else if (c > e) zo_d(o, "<table:table-cell table:number-columns-repeated=\"", c - e, "\"/>");
            cell_out(o, b, k, f, t);
        }
        zo_s(o, "</table:table-row>");
    }
    if (!at) zo_s(o, "<table:table-row><table:table-cell/></table:table-row>");
    zo_s(o, "</table:table>");
    wk_close(&w);
    return 0;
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
         "<style:style style:name=\"Default\" style:family=\"table-cell\"/></office:styles></office:document-styles>");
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
    zo_s(o, XMLHEAD "<office:document-content");
    zo_s(o, NSS);
    zo_s(o, "<office:automatic-styles>");
    looks_out(o, b);
    zo_s(o, "</office:automatic-styles><office:body><office:spreadsheet>");
    for (int i = 0; i < b->nsh && !o->err; i++) {
        if (j->step) j->step(i * 100 / b->nsh);
        if ((e = sheet_out(o, b, i, &f, t)) && !o->err) o->err = e;
    }
    zo_s(o, "</office:spreadsheet></office:body></office:document-content>");
    zo_end(o);
    e = zo_close(o);
    sb_free(&f);
    free(o);
    free(t);
    return e;
}
