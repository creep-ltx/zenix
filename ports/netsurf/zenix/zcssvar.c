/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's CSS custom properties (docs/d90-modern-web.md section 4): NetSurf 3.11's libcss knows no `--name`
 * properties and no var(), so a modern site's colours, sizes and spacing (nearly all of them written as var(--x))
 * were dropped. Zenix patch 0010 gives the CSS handler a hook (nscss_rewrite_hook, css.c, and the inline style
 * attributes, select.c); this file is it: a style sheet's whole text is rewritten before libcss reads it, every
 * var(--name[, fallback]) replaced by its value:
 *  - from the same rule's own `--name:` declaration (Tailwind's way: a rule sets --tw-x and uses it),
 *  - else from the page's root definitions (`:root`, `html`, `:host`, `*` or `body`, outside @media or in an @media
 *    that holds at the window's width, not dark-scheme or print; a later one wins), kept in one table for every
 *    sheet read after them,
 *  - else its fallback; else the declaration is left out (as a browser makes it "unset").
 * An approximation of the cascade (a variable set on .card for its children is taken only if nothing at the root
 * has the name): what sites use most. The table: at most ZCV_MAX names and ZCV_BYTES of text; when full it starts
 * again. The values are read back by getComputedStyle(el).getPropertyValue('--name') (zcssvar_get). */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "zweb.h"

#define ZCV_MAX 2048                    /* names in the root table */
#define ZCV_BYTES (192u << 10)          /* their names' and values' text at most */
#define ZCV_DEPTH 8                     /* var() inside a value inside a value ... */
#define ZCV_LOCAL 64                    /* a rule's own --names looked at */

extern char *(*nscss_rewrite_hook)(const char *data, size_t len, size_t *outlen);
int zcssvar_width = 800;                /* the window's width for @media (min-width/max-width), the front end's */

struct ent { char *name, *value; unsigned char kind; };    /* kind: ROOT, or (D111) set elsewhere with one value, or with
                                                            * several */
enum { ROOT, ONE, MANY };
static struct ent *tab;                 /* ZCV_MAX of them, open addressing by the name's hash (made at first use) */
static unsigned used;
static size_t bytes;

static uint32_t hash(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;                           /* (used masked, never shifted: Emu68's muls/lsr fault, patch 0007) */
}

static struct ent *find(const char *s, size_t n, bool make)
{
    if (!tab && (!make || !(tab = calloc(ZCV_MAX, sizeof *tab))))
        return 0;
    uint32_t i = hash(s, n) & (ZCV_MAX - 1);
    for (unsigned k = 0; k < ZCV_MAX; k++, i = (i + 1) & (ZCV_MAX - 1)) {
        if (!tab[i].name)
            return make ? &tab[i] : 0;
        if (strlen(tab[i].name) == n && !memcmp(tab[i].name, s, n))
            return &tab[i];
    }
    return 0;
}

static void clear(void)
{
    if (!tab)
        return;
    for (unsigned i = 0; i < ZCV_MAX; i++) {
        free(tab[i].name);
        free(tab[i].value);
        tab[i].name = tab[i].value = 0;
        tab[i].kind = ROOT;
    }
    used = 0;
    bytes = 0;
}

static char *dup(const char *s, size_t n)
{
    char *d = malloc(n + 1);
    if (d) {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}

static void trim(const char **s, size_t *n)
{
    while (*n && isspace((unsigned char)**s)) (*s)++, (*n)--;
    while (*n && isspace((unsigned char)(*s)[*n - 1])) (*n)--;
}
/* (D117) a rule's prelude without the comments before it: styled-components writes "}/ *!sc* /\n@media ...", and the
 * comment hid the at-rule (its rules were copied as they were, var() and all: a news site's main column, width
 * calc(100% - var(--x)) in an @media, was 0 pixels wide and its text one letter a line) */
static void trim_pre(const char **s, size_t *n)
{
    trim(s, n);
    while (*n >= 4 && (*s)[0] == '/' && (*s)[1] == '*') {
        size_t i = 2;
        while (i + 1 < *n && !((*s)[i] == '*' && (*s)[i + 1] == '/')) i++;
        if (i + 1 >= *n) break;
        *s += i + 2;
        *n -= i + 2;
        trim(s, n);
    }
}

/* a value without its "!important" */
static void unimportant(const char *v, size_t *n)
{
    size_t k = *n;
    while (k && isspace((unsigned char)v[k - 1])) k--;
    if (k >= 10 && !strncasecmp(v + k - 9, "important", 9)) {
        size_t j = k - 9;
        while (j && isspace((unsigned char)v[j - 1])) j--;
        if (j && v[j - 1] == '!') {
            j--;
            while (j && isspace((unsigned char)v[j - 1])) j--;
            *n = j;
        }
    }
}

static void put_kind(const char *name, size_t nn, const char *val, size_t vn, int kind);
static void put(const char *name, size_t nn, const char *val, size_t vn) { put_kind(name, nn, val, vn, ROOT); }

/* (D111) a --name set by a rule that is not the root's: kept when every such rule gives it the same value, and used
 * where neither the rule itself nor the root has the name (Tailwind's `[--ring:var(--color-ring)]` set on an element
 * and read by its `ring` class there); never replaces a root definition */
static void put_elsewhere(const char *name, size_t nn, const char *val, size_t vn)
{
    struct ent *e = find(name, nn, false);
    if (e && e->kind == ROOT)
        return;
    if (e && e->kind == ONE && strlen(e->value) == vn && !memcmp(e->value, val, vn))
        return;
    if (e) {
        e->kind = MANY;
        return;
    }
    put_kind(name, nn, val, vn, ONE);
}

static void put_kind(const char *name, size_t nn, const char *val, size_t vn, int kind)
{
    if (used >= ZCV_MAX * 3 / 4 || bytes + nn + vn > ZCV_BYTES)
        clear();                        /* (full: a new page's names start again) */
    struct ent *e = find(name, nn, true);
    if (!e)
        return;
    char *v = dup(val, vn);
    if (!v)
        return;
    if (!e->name) {
        if (!(e->name = dup(name, nn))) {
            free(v);
            return;
        }
        used++;
        bytes += nn;
    } else {
        bytes -= strlen(e->value);
        free(e->value);
    }
    e->value = v;
    e->kind = (unsigned char)kind;
    bytes += vn;
}

const char *zcssvar_get(const char *name)
{
    struct ent *e = find(name, strlen(name), false);
    return e && e->kind != MANY ? e->value : 0;
}

/* ---- reading CSS ---- */
/* the end of a comment, string or parenthesis starting at p (p itself when it is none of them) */
static const char *skip(const char *p, const char *e)
{
    if (*p == '\\')                     /* (D111) an escape: Tailwind's `.\[--a\:var\(--b\)\]` is a class name, its
                                         * parenthesis no group: taken for one, the rest of the sheet was one value */
        return p + 2 <= e ? p + 2 : e;
    if (p + 1 < e && p[0] == '/' && p[1] == '*') {
        const char *q = p + 2;
        while (q + 1 < e && !(q[0] == '*' && q[1] == '/')) q++;
        return q + 1 < e ? q + 2 : e;
    }
    if (*p == '"' || *p == '\'') {
        char c = *p;
        const char *q = p + 1;
        while (q < e && *q != c && *q != '\n') q += *q == '\\' && q + 1 < e ? 2 : 1;
        return q < e ? q + 1 : e;
    }
    if (*p == '(') {
        int d = 0;
        const char *q = p;
        while (q < e) {
            if (*q == '"' || *q == '\'' || *q == '\\' || (q[0] == '/' && q + 1 < e && q[1] == '*')) {
                q = skip(q, e);
                continue;
            }
            if (*q == '(') d++;
            else if (*q == ')' && --d == 0) return q + 1;
            q++;
        }
        return e;
    }
    return p;
}

/* the end of a block whose '{' is at p: past its '}' */
static const char *block_end(const char *p, const char *e)
{
    int d = 0;
    while (p < e) {
        const char *q = skip(p, e);
        if (q != p) { p = q; continue; }
        if (*p == '{') d++;
        else if (*p == '}' && --d == 0) return p + 1;
        p++;
    }
    return e;
}

/* the next '{', ';' or '}' at this level from p */
static const char *next_stop(const char *p, const char *e)
{
    while (p < e) {
        const char *q = skip(p, e);
        if (q != p) { p = q; continue; }
        if (*p == '{' || *p == ';' || *p == '}') return p;
        p++;
    }
    return e;
}

/* (D117) the classes of the page's <html> and <body> (html_zpeek_hook: read from the page's text as it arrives, before
 * its <head>'s style sheets are converted): a rule whose selector names only these classes (".site-BN",
 * "body.site-BN", "html.dark") sets the page's own variables, as a root rule does. A news site's theme colours were
 * set per body class for each of its 32 sister sites (--corp-color-400 by .site-BN, .site-GP...): seen as many values
 * and never used */
#define ZCV_ROOTCLS 512
static char rootcls[ZCV_ROOTCLS];       /* " a b c " */
static void class_attr(const char *t, const char *e)
{
    for (const char *p = t; p + 6 < e && *p != '>'; p++) {
        if (strncasecmp(p, "class", 5) || !(isspace((unsigned char)p[-1]))) continue;
        const char *q = p + 5;
        while (q < e && isspace((unsigned char)*q)) q++;
        if (q >= e || *q != '=') continue;
        q++;
        while (q < e && isspace((unsigned char)*q)) q++;
        char quote = q < e && (*q == '"' || *q == '\'') ? *q++ : 0;
        const char *v = q;
        while (q < e && (quote ? *q != quote : !isspace((unsigned char)*q) && *q != '>')) q++;
        size_t have = strlen(rootcls);
        for (const char *c = v; c < q; ) {
            while (c < q && isspace((unsigned char)*c)) c++;
            const char *ce = c;
            while (ce < q && !isspace((unsigned char)*ce)) ce++;
            if (ce > c && have + (size_t)(ce - c) + 2 < sizeof rootcls) {
                if (!have) rootcls[have++] = ' ';
                memcpy(rootcls + have, c, (size_t)(ce - c));
                have += (size_t)(ce - c);
                rootcls[have++] = ' ';
                rootcls[have] = 0;
            }
            c = ce;
        }
        return;
    }
}
static void peek(const char *d, size_t n)
{
    const char *e = d + n;
    for (const char *p = d; p + 5 < e; p++) {
        if (*p != '<') continue;
        bool html = !strncasecmp(p + 1, "html", 4) && (isspace((unsigned char)p[5]) || p[5] == '>');
        bool body = p + 6 < e && !strncasecmp(p + 1, "body", 4) && (isspace((unsigned char)p[5]) || p[5] == '>');
        if (html) rootcls[0] = 0;       /* (a new page) */
        if (html || body) class_attr(p + 5, e);
    }
}
static bool root_class(const char *c, size_t n)
{
    if (!rootcls[0] || !n || n > 64) return false;
    char k[68];
    k[0] = ' ';
    memcpy(k + 1, c, n);
    k[n + 1] = ' ';
    k[n + 2] = 0;
    return strstr(rootcls, k) != NULL;
}
/* a compound selector of html/body/:root and classes the root elements have, nothing else */
static bool root_compound(const char *a, size_t an)
{
    size_t i = 0;
    bool any = false;
    if (an >= 5 && !strncasecmp(a, ":root", 5)) i = 5;
    else if (an >= 4 && (!strncasecmp(a, "html", 4) || !strncasecmp(a, "body", 4))) i = 4;
    while (i < an) {
        if (a[i] != '.') return false;
        size_t j = ++i;
        while (j < an && (isalnum((unsigned char)a[j]) || a[j] == '-' || a[j] == '_')) j++;
        if (j == i || !root_class(a + i, j - i)) return false;
        any = true;
        i = j;
    }
    return any;
}
static bool rootish(const char *s, size_t n)
{
    while (n) {
        size_t k = 0;
        while (k < n && s[k] != ',') k++;
        const char *a = s;
        size_t an = k;
        trim(&a, &an);
        if ((an == 5 && !strncasecmp(a, ":root", 5)) || (an == 4 && !strncasecmp(a, "html", 4)) ||
            (an == 5 && !strncasecmp(a, ":host", 5)) || (an == 1 && *a == '*') || (an == 4 && !strncasecmp(a, "body", 4)) ||
            root_compound(a, an))       /* (D117) */
            return true;
        s += k < n ? k + 1 : k;
        n -= k < n ? k + 1 : k;
    }
    return false;
}

/* does "@media PRELUDE" hold at the window's width (screen, light scheme)? */
static bool media_ok(const char *s, size_t n)
{
    char b[256];
    if (n >= sizeof b) n = sizeof b - 1;
    for (size_t i = 0; i < n; i++) b[i] = (char)tolower((unsigned char)s[i]);
    b[n] = 0;
    if (strstr(b, "print") && !strstr(b, "screen")) return false;
    if (strstr(b, "prefers-color-scheme") && strstr(b, "dark")) return false;
    if (strstr(b, "prefers-reduced-motion")) return false;
    for (char *p = b; (p = strstr(p, "width")); p += 5) {
        bool min = p >= b + 4 && !strncmp(p - 4, "min-", 4), max = p >= b + 4 && !strncmp(p - 4, "max-", 4);
        char *q = p + 5;
        while (*q == ' ' || *q == ':') q++;
        double v = strtod(q, &q);
        if (!strncmp(q, "em", 2) || !strncmp(q, "rem", 3)) v *= 16;
        if (min && zcssvar_width < v) return false;
        if (max && zcssvar_width > v) return false;
    }
    return true;
}

struct local { const char *name, *value; size_t nn, vn; };

/* the declarations of a block [p, e): its --names into loc (and the root table when root) */
static int collect(const char *p, const char *e, int root, struct local *loc)
{
    int n = 0;
    while (p < e) {
        const char *s = next_stop(p, e);
        const char *d = p;
        size_t dn = (size_t)(s - p);
        if (s < e && *s == '{') {       /* (a nested rule, CSS nesting: skipped) */
            p = block_end(s, e);
            continue;
        }
        trim(&d, &dn);
        if (dn > 2 && d[0] == '-' && d[1] == '-') {
            const char *c = memchr(d, ':', dn);
            if (c) {
                const char *nm = d, *v = c + 1;
                size_t nn = (size_t)(c - d), vn = dn - nn - 1;
                trim(&nm, &nn);
                trim(&v, &vn);
                unimportant(v, &vn);
                if (root == 1) put(nm, nn, v, vn);
                else if (root == 2) put_elsewhere(nm, nn, v, vn);
                if (loc && n < ZCV_LOCAL) {
                    loc[n].name = nm; loc[n].nn = nn; loc[n].value = v; loc[n].vn = vn;
                    n++;
                }
            }
        }
        p = s < e ? s + 1 : e;
    }
    return n;
}

/* (D111) `@property --name { ... initial-value: V }`: V is the name's value where nothing sets it (Tailwind 4 gives
 * --tw-translate-y its 0 this way, used by every translate-x class); a root definition, read before or after, wins
 * (put replaces, and a name already set is kept here) */
static void initial(const char *nm, size_t nn, const char *p, const char *e)
{
    trim(&nm, &nn);
    if (nn < 3 || nm[0] != '-' || nm[1] != '-')
        return;
    char key[128];
    if (nn >= sizeof key)
        return;
    memcpy(key, nm, nn);
    key[nn] = 0;
    struct ent *x = find(nm, nn, false);
    if (x && x->kind == ROOT)
        return;
    while (p < e) {
        const char *s = next_stop(p, e), *d = p, *c;
        size_t dn = (size_t)(s - p);
        trim(&d, &dn);
        if (dn > 14 && !strncasecmp(d, "initial-value", 13) && (c = memchr(d, ':', dn))) {
            const char *v = c + 1;
            size_t vn = dn - (size_t)(v - d);
            trim(&v, &vn);
            put(nm, nn, v, vn);
            return;
        }
        p = s < e ? s + 1 : e;
    }
}

/* pass 1: the root definitions of every rule in [p, e) */
static void scan(const char *p, const char *e, bool ok, int depth)
{
    while (p < e && depth < 16) {
        const char *s = next_stop(p, e);
        if (s >= e) return;
        if (*s != '{') { p = s + 1; continue; }
        const char *pre = p, *be = block_end(s, e);
        size_t pn = (size_t)(s - p);
        trim_pre(&pre, &pn);
        if (pn && *pre == '@') {
            if (!strncasecmp(pre, "@media", 6))
                scan(s + 1, be - 1, ok && media_ok(pre + 6, pn - 6), depth + 1);
            else if (!strncasecmp(pre, "@property", 9))
                initial(pre + 9, pn - 9, s + 1, be - 1);
            else if (!strncasecmp(pre, "@supports", 9) || !strncasecmp(pre, "@layer", 6) ||
                     !strncasecmp(pre, "@container", 10) || !strncasecmp(pre, "@scope", 6))
                scan(s + 1, be - 1, ok, depth + 1);
        } else if (ok && rootish(pre, pn))
            collect(s + 1, be - 1, 1, 0);
        else if (pn && *pre != '@')
            collect(s + 1, be - 1, 2, 0);
        p = be;
    }
}

/* ---- writing ---- */
struct out { char *b; size_t n, cap; bool bad; };

static void emit(struct out *o, const char *s, size_t n)
{
    if (o->bad || !n) return;
    if (o->n + n + 1 > o->cap) {
        size_t c = o->cap ? o->cap : 4096;
        while (c < o->n + n + 1) c *= 2;
        char *b = realloc(o->b, c);
        if (!b) { o->bad = true; return; }
        o->b = b;
        o->cap = c;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}

static const char *lookup(const char *nm, size_t nn, struct local *loc, int nloc, size_t *vn)
{
    for (int i = nloc - 1; i >= 0; i--)
        if (loc[i].nn == nn && !memcmp(loc[i].name, nm, nn)) {
            *vn = loc[i].vn;
            return loc[i].value;
        }
    char key[128];
    if (nn >= sizeof key) return 0;
    memcpy(key, nm, nn);
    key[nn] = 0;
    const char *v = zcssvar_get(key);
    if (v) *vn = strlen(v);
    return v;
}

/* the value [v, v+n) with its var()s replaced into o; false when one has no value (the declaration is dropped) */
static bool subst(struct out *o, const char *v, size_t n, struct local *loc, int nloc, int depth)
{
    const char *e = v + n, *p = v;
    if (depth > ZCV_DEPTH) return false;
    while (p < e) {
        const char *q = p;
        while (q + 4 <= e && strncasecmp(q, "var(", 4)) {
            const char *r = (*q == '"' || *q == '\'') ? skip(q, e) : q + 1;
            q = r;
        }
        if (q + 4 > e) { emit(o, p, (size_t)(e - p)); break; }
        if (q > p && (isalnum((unsigned char)q[-1]) || q[-1] == '-' || q[-1] == '_')) {   /* (a name ending in var) */
            emit(o, p, (size_t)(q - p) + 4);
            p = q + 4;
            continue;
        }
        emit(o, p, (size_t)(q - p));
        const char *end = skip(q + 3, e);          /* past the ')' */
        const char *in = q + 4, *comma = 0;
        int d = 0;
        for (const char *r = in; r < end - 1; r++) {
            const char *t = skip(r, end - 1);
            if (t != r && *r != '(') { r = t - 1; continue; }
            if (*r == '(') d++;
            else if (*r == ')') d--;
            else if (*r == ',' && !d) { comma = r; break; }
        }
        const char *nm = in;
        size_t nn = (size_t)((comma ? comma : end - 1) - in);
        trim(&nm, &nn);
        size_t vn = 0;
        const char *val = nn > 2 ? lookup(nm, nn, loc, nloc, &vn) : 0;
        if (val && vn == 7 && !strncasecmp(val, "initial", 7))
            val = 0;                    /* (D116: a custom property set to initial is the guaranteed-invalid
                                         * value: var() takes its fallback. Tailwind 4's `* { --tw-leading:
                                         * initial }` made every text-body-small line-height normal) */
        if (val) {
            if (!subst(o, val, vn, loc, nloc, depth + 1)) return false;
        } else if (comma) {
            const char *f = comma + 1;
            size_t fn = (size_t)(end - 1 - f);
            trim(&f, &fn);
            if (!subst(o, f, fn, loc, nloc, depth + 1)) return false;
        } else
            return false;
        p = end;
    }
    return true;
}


/* ---- calc(), min(), max(), clamp() (libcss 0.9.2 has none of them): folded to one length when their terms have
 * one unit (calc(2 * 10px), calc(var(--a) + 4px)); mixed units (calc(100% - 40px)) stay and libcss drops them, but
 * min/max/clamp of mixed units take their first absolute length (min(100%, 600px) -> 600px), an approximation ---- */
struct qty { double v; char u[6]; };

static void sp(const char **p, const char *e) { while (*p < e && isspace((unsigned char)**p)) (*p)++; }
static bool ev_sum(const char **p, const char *e, struct qty *r, int depth);

static bool ev_func(const char **p, const char *e, const char *name, struct qty *r, int depth)
{
    struct qty a[8];
    int n = 0;
    (*p)++;                             /* '(' */
    for (;;) {
        if (n == 8 || !ev_sum(p, e, &a[n], depth + 1)) return false;
        n++;
        sp(p, e);
        if (*p < e && **p == ',') { (*p)++; continue; }
        if (*p < e && **p == ')') { (*p)++; break; }
        return false;
    }
    if (!strcmp(name, "calc")) {
        if (n != 1) return false;
        *r = a[0];
        return true;
    }
    bool same = true;
    for (int i = 1; i < n; i++) if (strcmp(a[i].u, a[0].u)) same = false;
    if (!same)                          /* (mixed units: left for libcss's calc, D100) */
        return false;
    *r = a[0];
    if (!strcmp(name, "min")) { for (int i = 1; i < n; i++) if (a[i].v < r->v) *r = a[i]; }
    else if (!strcmp(name, "max")) { for (int i = 1; i < n; i++) if (a[i].v > r->v) *r = a[i]; }
    else if (!strcmp(name, "clamp") && n == 3) { *r = a[1]; if (r->v < a[0].v) *r = a[0]; if (r->v > a[2].v) *r = a[2]; }
    else return false;
    return true;
}

static bool ev_atom(const char **p, const char *e, struct qty *r, int depth)
{
    sp(p, e);
    if (*p >= e || depth > 16) return false;
    if (**p == '(') {
        (*p)++;
        if (!ev_sum(p, e, r, depth + 1)) return false;
        sp(p, e);
        if (*p >= e || **p != ')') return false;
        (*p)++;
        return true;
    }
    if (isalpha((unsigned char)**p)) {
        char name[8];
        size_t k = 0;
        while (*p < e && isalpha((unsigned char)**p) && k < sizeof name - 1) name[k++] = (char)tolower((unsigned char)*(*p)++);
        name[k] = 0;
        if (*p >= e || **p != '(') return false;
        return ev_func(p, e, name, r, depth);
    }
    char *end;
    char num[40];
    size_t k = 0;
    while (*p + k < e && k < sizeof num - 1 && (isdigit((unsigned char)(*p)[k]) || (*p)[k] == '.' || (*p)[k] == '-' ||
           (*p)[k] == '+' || ((*p)[k] == 'e' && k && isdigit((unsigned char)(*p)[k - 1]) && *p + k + 1 < e &&
           (isdigit((unsigned char)(*p)[k + 1]) || (*p)[k + 1] == '-')))) {
        num[k] = (*p)[k];
        k++;
    }
    num[k] = 0;
    r->v = strtod(num, &end);
    if (end == num) return false;
    *p += end - num;
    k = 0;
    while (*p < e && (isalpha((unsigned char)**p) || **p == '%') && k < sizeof r->u - 1) r->u[k++] = (char)tolower((unsigned char)*(*p)++);
    r->u[k] = 0;
    return true;
}

static bool ev_prod(const char **p, const char *e, struct qty *r, int depth)
{
    if (!ev_atom(p, e, r, depth)) return false;
    for (;;) {
        sp(p, e);
        if (*p >= e || (**p != '*' && **p != '/')) return true;
        char op = *(*p)++;
        struct qty b;
        if (!ev_atom(p, e, &b, depth)) return false;
        if (op == '*') {
            if (*r->u && *b.u) return false;
            if (!*r->u) memcpy(r->u, b.u, sizeof r->u);
            r->v *= b.v;
        } else {
            if (*b.u || b.v == 0) return false;
            r->v /= b.v;
        }
    }
}

static bool ev_sum(const char **p, const char *e, struct qty *r, int depth)
{
    if (!ev_prod(p, e, r, depth)) return false;
    for (;;) {
        sp(p, e);
        if (*p >= e || (**p != '+' && **p != '-')) return true;
        char op = *(*p)++;
        struct qty b;
        if (!ev_prod(p, e, &b, depth)) return false;
        if (strcmp(r->u, b.u)) {
            if (b.v == 0 && !*b.u) b = (struct qty){ 0, "" };
            else if (r->v == 0 && !*r->u) memcpy(r->u, b.u, sizeof r->u);
            else return false;
        }
        r->v = op == '+' ? r->v + b.v : r->v - b.v;
    }
}

static bool is_fn(const char *s, const char *e, const char *name)
{
    size_t n = strlen(name);
    return s + n < e && !strncasecmp(s, name, n) && s[n] == '(';
}

/* the value [v, v + n) into o with its calc()/min()/max()/clamp() folded where they can be */
static void fold(struct out *o, const char *v, size_t n)
{
    const char *p = v, *e = v + n;
    while (p < e) {
        const char *q = p;
        while (q < e && !((q == v || !(isalnum((unsigned char)q[-1]) || q[-1] == '-')) &&
               (is_fn(q, e, "calc") || is_fn(q, e, "min") || is_fn(q, e, "max") || is_fn(q, e, "clamp")))) {
            const char *r = (*q == '"' || *q == '\'') ? skip(q, e) : q + 1;
            q = r;
        }
        emit(o, p, (size_t)(q - p));
        if (q >= e) break;
        const char *a = q, *end = skip(strchr(q, '('), e);
        struct qty r;
        if (ev_atom(&a, e, &r, 0) && a == end) {
            char b[48];             /* (written by hand: printf's %f follows the locale's decimal comma) */
            double a = r.v < 0 ? -r.v : r.v;
            if (a > 1e9) a = 1e9;
            unsigned long w = (unsigned long)a, f = (unsigned long)((a - (double)w) * 10000 + 0.5);
            if (f >= 10000) { w++; f -= 10000; }
            int k = snprintf(b, sizeof b, "%s%lu.%04lu", r.v < 0 && (w || f) ? "-" : "", w, f);
            while (k > 0 && b[k - 1] == '0') b[--k] = 0;
            if (k > 0 && b[k - 1] == '.') b[--k] = 0;
            emit(o, b, (size_t)k);
            emit(o, r.u, strlen(r.u));
        } else
            emit(o, q, (size_t)(end - q));
        p = end;
    }
}

static bool mentions_fn(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (s[i] != '(') continue;
        size_t j = i;
        while (j > 0 && isalpha((unsigned char)s[j - 1])) j--;
        size_t k = i - j;
        if ((k == 4 && !strncasecmp(s + j, "calc", 4)) || (k == 3 && (!strncasecmp(s + j, "min", 3) ||
            !strncasecmp(s + j, "max", 3))) || (k == 5 && !strncasecmp(s + j, "clamp", 5)))
            return true;
    }
    return false;
}

struct grid { bool grid, inline_, pseudo; char *cols; };

/* (D111) CSS's individual transform properties (Tailwind 4 writes `translate: var(--tw-translate-x) var(--tw-translate-y)`
 * for its translate classes: a skip link at translate-x -120 % sat over the header): libcss knows only `transform`,
 * so `translate: X [Y]`, `scale: X [Y]` and `rotate: A` are written as `transform: translate(X, Y)` and so on (none: left
 * out). An element with both a transform and one of these takes the later one, not both (rare). */
static int indiv(const char *n, size_t nn)
{
    return nn == 9 && !strncasecmp(n, "translate", 9) ? 1 : nn == 5 && !strncasecmp(n, "scale", 5) ? 2 :
           nn == 6 && !strncasecmp(n, "rotate", 6) ? 3 : 0;
}

static void individual(struct out *o, int ind, const char *v, const char *s, bool has,
                       struct local *loc, int nloc)
{
    struct out t = { 0, 0, 0, false };
    if (has ? !subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), false)) {
        free(t.b);
        return;
    }
    struct out f = { 0, 0, 0, false };
    if (t.b && mentions_fn(t.b, t.n))
        fold(&f, t.b, t.n);
    else
        emit(&f, t.b ? t.b : "", t.n);
    free(t.b);
    const char *a = f.b ? f.b : "";
    size_t an = f.n;
    unimportant(a, &an);
    trim(&a, &an);
    if (f.bad || !an || (an == 4 && !strncasecmp(a, "none", 4))) {
        free(f.b);
        return;
    }
    static const char *const fn[] = { 0, "transform:translate(", "transform:scale(", "transform:rotate(" };
    emit(o, fn[ind], strlen(fn[ind]));
    int depth = 0;
    bool sep = false;
    for (size_t i = 0; i < an; i++) {   /* (the values' spaces at the top level become commas) */
        char ch = a[i];
        if (ch == '(') depth++;
        else if (ch == ')') depth--;
        if (isspace((unsigned char)ch) && !depth) { sep = true; continue; }
        if (sep) { emit(o, ",", 1); sep = false; }
        emit(o, &ch, 1);
    }
    emit(o, ")", 1);
    free(f.b);
}

/* (D114) CSS's logical properties, as a left-to-right horizontal page has them: Tailwind 4 writes px-* and py-* as
 * padding-inline and padding-block, mx-auto as margin-inline (libcss knows none of them: a shop's banner lost its
 * 10 + 10 pixels of padding, every centred column its centring). `X-block: A [B]` becomes X-top: A; X-bottom: B (A when
 * one), -inline left and right, -block-start top, -block-end bottom, -inline-start left, -inline-end right; X is
 * padding, margin or inset (inset's sides: top, right, bottom, left themselves) */
static const struct { const char *n; const char *a, *b; } lg[] = {
    { "padding-block", "padding-top", "padding-bottom" }, { "padding-inline", "padding-left", "padding-right" },
    { "margin-block", "margin-top", "margin-bottom" }, { "margin-inline", "margin-left", "margin-right" },
    { "inset-block", "top", "bottom" }, { "inset-inline", "left", "right" },
    { "padding-block-start", "padding-top", 0 }, { "padding-block-end", "padding-bottom", 0 },
    { "padding-inline-start", "padding-left", 0 }, { "padding-inline-end", "padding-right", 0 },
    { "margin-block-start", "margin-top", 0 }, { "margin-block-end", "margin-bottom", 0 },
    { "margin-inline-start", "margin-left", 0 }, { "margin-inline-end", "margin-right", 0 },
    { "inset-block-start", "top", 0 }, { "inset-block-end", "bottom", 0 },
    { "inset-inline-start", "left", 0 }, { "inset-inline-end", "right", 0 },
};
static int logical(const char *n, size_t nn)
{
    if (nn < 11 || (tolower((unsigned char)n[0]) != 'p' && tolower((unsigned char)n[0]) != 'm' &&
                    tolower((unsigned char)n[0]) != 'i'))
        return -1;
    for (int i = 0; i < (int)(sizeof lg / sizeof lg[0]); i++)
        if (strlen(lg[i].n) == nn && !strncasecmp(n, lg[i].n, nn))
            return i;
    return -1;
}
static void logical_out(struct out *o, int k, const char *v, const char *s, bool has, struct local *loc, int nloc)
{
    struct out t = { 0, 0, 0, false };
    if (has ? !subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), false)) {
        free(t.b);
        return;
    }
    const char *a = t.b ? t.b : "";
    size_t an = t.n, bn;
    unimportant(a, &an);
    bool imp = an < t.n;
    trim(&a, &an);
    if (t.bad || !an) {
        free(t.b);
        return;
    }
    size_t i = 0;                       /* (the first value: up to a space at the top level) */
    for (int depth = 0; i < an; i++) {
        if (a[i] == '(') depth++;
        else if (a[i] == ')') depth--;
        else if (isspace((unsigned char)a[i]) && !depth) break;
    }
    const char *b = a + i;
    bn = an - i;
    trim(&b, &bn);
    if (!lg[k].b) bn = 0;
    for (int side = 0; side < (lg[k].b ? 2 : 1); side++) {
        const char *nm = side ? lg[k].b : lg[k].a, *val = side && bn ? b : a;
        size_t vn = side && bn ? bn : i;
        if (side) emit(o, ";", 1);
        emit(o, nm, strlen(nm));
        emit(o, ":", 1);
        if (mentions_fn(val, vn)) fold(o, val, vn); else emit(o, val, vn);
        if (imp) emit(o, " !important", 11);
    }
    free(t.b);
}

/* one declaration block [p, e) written out with its values' var()s replaced (g: its grid, for write_rules) */
static void decls(struct out *o, const char *p, const char *e, struct grid *g)
{
    struct local loc[ZCV_LOCAL];
    int nloc = collect(p, e, false, loc);
    (void)g;
    while (p < e) {
        const char *s = next_stop(p, e);
        if (s < e && *s == '{') {       /* (a nested rule: copied as it is) */
            const char *be = block_end(s, e);
            emit(o, p, (size_t)(be - p));
            p = be;
            continue;
        }
        const char *c = memchr(p, ':', (size_t)(s - p));
        const char *v = c ? c + 1 : 0;
        bool has = false;
        for (const char *r = v; r && r + 4 <= s; r++)
            if (!strncasecmp(r, "var(", 4)) { has = true; break; }
        bool fn = v && mentions_fn(v, (size_t)(s - v));
        /* (D104: gradients are libcss's background-gradient now, drawn by redraw.c: not made one colour here) */
        const char *pn = p;
        size_t pnn = c ? (size_t)(c - p) : 0;
        trim(&pn, &pnn);
        int ind = indiv(pn, pnn);
        if (ind && v) {                 /* (D111) translate/scale/rotate: as a transform's function */
            individual(o, ind, v, s, has, loc, nloc);
            if (s < e) emit(o, s, 1);
            p = s < e ? s + 1 : e;
            continue;
        }
        int lk = v ? logical(pn, pnn) : -1;
        if (lk >= 0) {                  /* (D114) padding-inline and the like: as the physical sides */
            emit(o, p, (size_t)(pn - p)); /* (what came before the name: spaces) */
            logical_out(o, lk, v, s, has, loc, nloc);
            if (s < e) emit(o, s, 1);
            p = s < e ? s + 1 : e;
            continue;
        }
        if (has) {
            size_t mark = o->n;
            emit(o, p, (size_t)(v - p));
            struct out t = { 0, 0, 0, false };
            if (!subst(&t, v, (size_t)(s - v), loc, nloc, 0) || t.bad) {
                o->n = mark;            /* (no value: left out) */
                if (o->b) o->b[o->n] = 0;
            } else if (mentions_fn(t.b ? t.b : "", t.n))
                fold(o, t.b, t.n);
            else
                emit(o, t.b, t.n);
            free(t.b);
        } else if (fn) {
            emit(o, p, (size_t)(v - p));
            fold(o, v, (size_t)(s - v));
        } else
            emit(o, p, (size_t)(s - p));
        if (s < e) emit(o, s, 1);
        p = s < e ? s + 1 : e;
    }
}


/* pass 2 (D111): every rule of [p, e) written out flat. libcss 0.9.2 reads a group inside a group as a top-level one
 * (patch 0033), so `@media A { @media B { r } }` lost A and `@layer x { @media A { @supports S { r } } }` lost A; and it
 * keeps no layers, so a rule in a layer beat an earlier rule outside one (CSS: rules outside any layer win, and the
 * layers rank in the order their names first appear). Here every style rule is written at the top level: inside
 * the media conditions around it, joined into one `@media A and B` (`@supports` as libcss reads it: applies unless it
 * says "not", then nothing; @container, @scope and @document apply), into the text of its layer; the sheet is then
 * @charset/@import/@namespace first, the layers in their order, the rules outside a layer last. @keyframes, @font-face,
 * @page and the other at-rules are written as they are (their declarations with var()s replaced). */
#define ZCV_LAYERS 16
#define ZCV_COND 512                    /* a joined media condition's text at most (longer: the rule is written without it) */
struct flat {
    struct out pre, top, lay[ZCV_LAYERS];
    const char *ln[ZCV_LAYERS];         /* the layers' names (pointers into the sheet), in their order */
    size_t lnn[ZCV_LAYERS];
    int nl;
};

static int layer_of(struct flat *f, const char *n, size_t nn)
{
    trim(&n, &nn);
    for (int i = 0; nn && i < f->nl; i++)
        if (f->lnn[i] == nn && !strncasecmp(f->ln[i], n, nn)) return i;
    if (f->nl == ZCV_LAYERS) return ZCV_LAYERS - 1;
    f->ln[f->nl] = n;                   /* (an anonymous layer: a name nothing matches) */
    f->lnn[f->nl] = nn;
    return f->nl++;
}

/* one part of a media query list: its type (screen, print, all or none) and its conditions */
static void mq_part(const char *s, size_t n, const char **t, size_t *tn, const char **c, size_t *cn)
{
    trim(&s, &n);
    if (n > 5 && !strncasecmp(s, "only ", 5)) { s += 5; n -= 5; trim(&s, &n); }
    *t = s; *tn = 0;
    if (n && isalpha((unsigned char)*s)) {
        size_t k = 0;
        while (k < n && (isalpha((unsigned char)s[k]) || s[k] == '-')) k++;
        *tn = k;
        s += k; n -= k;
        trim(&s, &n);
        if (n > 4 && !strncasecmp(s, "and ", 4)) { s += 4; n -= 4; trim(&s, &n); }
    }
    *c = s; *cn = n;
}

/* the media condition A joined with B into o (both lists: every part of A with every part of B); false when no part
 * can hold (print inside screen) */
static bool mq_join(char *o, const char *a, size_t an, const char *b, size_t bn)
{
    size_t on = 0;
    o[0] = 0;
    trim(&b, &bn);
    if (!an) { if (bn >= ZCV_COND) return false; memcpy(o, b, bn); o[bn] = 0; return true; }
    for (const char *pa = a, *ea = a + an; pa < ea; ) {
        const char *qa = pa; int d = 0;
        while (qa < ea && (d || *qa != ',')) { if (*qa == '(') d++; else if (*qa == ')') d--; qa++; }
        for (const char *pb = b, *eb = b + bn; pb < eb; ) {
            const char *qb = pb; int d2 = 0;
            while (qb < eb && (d2 || *qb != ',')) { if (*qb == '(') d2++; else if (*qb == ')') d2--; qb++; }
            const char *ta, *ca, *tb, *cb;
            size_t tan, can, tbn, cbn;
            mq_part(pa, (size_t)(qa - pa), &ta, &tan, &ca, &can);
            mq_part(pb, (size_t)(qb - pb), &tb, &tbn, &cb, &cbn);
            char part[ZCV_COND];
            int k;
            bool nota = tan == 3 && !strncasecmp(ta, "not", 3), notb = tbn == 3 && !strncasecmp(tb, "not", 3);
            if (nota || notb) {             /* ("not all and (x)": joined whole, `not` stays first: an approximation
                                             * where both say not) */
                const char *x = nota ? pa : pb, *y = nota ? pb : pa;
                size_t xn = (size_t)((nota ? qa : qb) - x), yn = (size_t)((nota ? qb : qa) - y);
                trim(&x, &xn); trim(&y, &yn);
                const char *yt, *yc; size_t ytn, ycn;
                mq_part(y, yn, &yt, &ytn, &yc, &ycn);
                k = snprintf(part, sizeof part, "%.*s%s%.*s", (int)xn, x, ycn ? " and " : "", (int)ycn, yc);
            } else {
                bool alla = !tan || (tan == 3 && !strncasecmp(ta, "all", 3)), allb = !tbn || (tbn == 3 && !strncasecmp(tb, "all", 3));
                if (!alla && !allb && (tan != tbn || strncasecmp(ta, tb, tan))) { pb = qb < eb ? qb + 1 : eb; continue; }
                const char *t = alla ? tb : ta;
                size_t tn = alla ? tbn : tan;
                if (tn == 3 && !strncasecmp(t, "all", 3)) tn = 0;
                k = snprintf(part, sizeof part, "%.*s%s%.*s%s%.*s", (int)tn, t, tn && (can || cbn) ? " and " : "",
                             (int)can, ca, can && cbn ? " and " : "", (int)cbn, cb);
            }
            if (k <= 0 || (size_t)k >= sizeof part || on + (size_t)k + 2 >= ZCV_COND) return on > 0;
            if (on) { o[on++] = ','; }
            memcpy(o + on, part, (size_t)k);
            on += (size_t)k;
            o[on] = 0;
            pb = qb < eb ? qb + 1 : eb;
        }
        pa = qa < ea ? qa + 1 : ea;
    }
    return on > 0;
}

static bool at(const char *pre, size_t pn, const char *w)
{
    size_t n = strlen(w);
    return pn >= n && !strncasecmp(pre, w, n) && (pn == n || (!isalnum((unsigned char)pre[n]) && pre[n] != '-'));
}

static void write_rules(struct flat *f, const char *p, const char *e, int depth, const char *cond, int layer)
{
    struct out *o = layer >= 0 ? &f->lay[layer] : &f->top;
    while (p < e) {
        const char *s = next_stop(p, e);
        const char *pre = p;
        size_t pn = (size_t)((s < e ? s : e) - p);
        trim_pre(&pre, &pn);
        if (s >= e || *s != '{') {      /* a statement: @import, @charset, @layer a, b; or stray text */
            if (pn && *pre == '@') {
                if (at(pre, pn, "@layer")) {
                    for (const char *q = pre + 6, *qe = pre + pn; q < qe; ) {
                        const char *c = memchr(q, ',', (size_t)(qe - q));
                        if (!c) c = qe;
                        layer_of(f, q, (size_t)(c - q));
                        q = c + 1;
                    }
                } else if (at(pre, pn, "@import") || at(pre, pn, "@charset") || at(pre, pn, "@namespace")) {
                    emit(&f->pre, pre, pn);
                    emit(&f->pre, ";\n", 2);
                } else
                    emit(o, p, (size_t)((s < e ? s + 1 : e) - p));
            }
            p = s < e ? s + 1 : e;
            continue;
        }
        const char *be = block_end(s, e);
        bool deep = depth < 16;
        if (pn && *pre == '@' && at(pre, pn, "@media") && deep) {
            char c2[ZCV_COND];
            if (mq_join(c2, cond, strlen(cond), pre + 6, pn - 6))
                write_rules(f, s + 1, be - 1, depth + 1, c2, layer);
        } else if (pn && *pre == '@' && at(pre, pn, "@supports") && deep) {
            bool no = false;            /* (patch 0033's rule: an @supports that says "not" applies nowhere) */
            for (size_t i = 0; i + 3 <= pn; i++)
                if (!strncasecmp(pre + i, "not", 3) && (!i || !isalnum((unsigned char)pre[i - 1])) &&
                    (i + 3 == pn || !isalnum((unsigned char)pre[i + 3]))) no = true;
            if (!no)
                write_rules(f, s + 1, be - 1, depth + 1, cond, layer);
        } else if (pn && *pre == '@' && at(pre, pn, "@layer") && deep) {
            write_rules(f, s + 1, be - 1, depth + 1, cond, layer_of(f, pre + 6, pn - 6));
        } else if (pn && *pre == '@' && (at(pre, pn, "@container") || at(pre, pn, "@scope") ||
                   at(pre, pn, "@document")) && deep) {
            write_rules(f, s + 1, be - 1, depth + 1, cond, layer);
        } else if (pn && *pre == '@') { /* @keyframes, @font-face, @page, @property...: as they are */
            emit(o, pre, pn);
            emit(o, "{", 1);
            if ((at(pre, pn, "@keyframes") || at(pre, pn, "@-webkit-keyframes")) && deep) {
                struct flat k = { .nl = 0 };    /* (its frames: rules, written plain into one text) */
                write_rules(&k, s + 1, be - 1, depth + 1, "", -1);
                emit(o, k.top.b, k.top.n);
                o->bad |= k.top.bad;
                free(k.top.b); free(k.pre.b);
            } else
                decls(o, s + 1, be - 1, 0);
            emit(o, "}", 1);
        } else {                        /* a style rule */
            if (*cond) {
                emit(o, "@media ", 7);
                emit(o, cond, strlen(cond));
                emit(o, "{", 1);
            }
            emit(o, pre, pn);
            emit(o, "{", 1);
            decls(o, s + 1, be - 1, 0);
            emit(o, "}", 1);
            if (*cond) emit(o, "}", 1);
            emit(o, "\n", 1);
        }
        p = be;
    }
}

static bool strstr_n(const char *s, size_t n, const char *w)
{
    size_t k = strlen(w);
    for (size_t i = 0; i + k <= n; i++)
        if (!strncasecmp(s + i, w, k)) return true;
    return false;
}

static bool mentions_gap(const char *s, size_t n)
{
    for (size_t i = 0; i + 4 <= n; i++)
        if (s[i] == 'g' && !strncmp(s + i, "gap", 3) && (!i || s[i - 1] != '-' || (i >= 5 && !strncmp(s + i - 5, "grid-", 5))))
            return true;
    return false;
}

static bool mentions_var(const char *s, size_t n)
{
    for (size_t i = 0; i + 4 <= n; i++)
        if ((s[i] == 'v' || s[i] == 'V') && !strncasecmp(s + i, "var(", 4)) return true;
    return false;
}

/* a group inside a group (`@media` within `@media`): its outer condition has to be joined in (write_rules) */
static bool nested_group(const char *s, size_t n)
{
    int d = 0, in = 0;                  /* brace depth, and the depth of the first @media/@container open */
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\') { i++; continue; }
        if (s[i] == '{') d++;
        else if (s[i] == '}') { if (d-- == in) in = 0; }
        else if (s[i] == '@' && (n - i > 6 && (!strncasecmp(s + i, "@media", 6) || !strncasecmp(s + i, "@container", 10)))) {
            if (in) return true;
            in = d + 1;
        }
    }
    return false;
}

/* a declaration of translate, scale or rotate (the name after a '{', ';' or the start, before a ':') */
static bool mentions_indiv(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (s[i] != ':' ) continue;
        size_t j = i;
        while (j > 0 && isspace((unsigned char)s[j - 1])) j--;
        size_t k = j;
        while (k > 0 && isalpha((unsigned char)s[k - 1])) k--;
        while (k > 0 && (isalpha((unsigned char)s[k - 1]) || s[k - 1] == '-')) k--;   /* (D114: logical names) */
        if (!indiv(s + k, j - k) && logical(s + k, j - k) < 0) continue;
        while (k > 0 && isspace((unsigned char)s[k - 1])) k--;
        if (!k || s[k - 1] == '{' || s[k - 1] == ';') return true;
    }
    return false;
}

/* the hook: NULL when nothing is to change (no var() and no --name), else the new text (malloc) */
static char *rewrite(const char *data, size_t len, size_t *outlen)
{
    if (!data || !len) return 0;
    scan(data, data + len, true, 0);
    if (!mentions_var(data, len) && !mentions_fn(data, len) && !mentions_gap(data, len) &&
        !strstr_n(data, len, "gradient(") && !mentions_indiv(data, len) && !strstr_n(data, len, "@layer") &&
        !strstr_n(data, len, "@supports") && !nested_group(data, len))
        return 0;
    struct flat f;
    memset(&f, 0, sizeof f);
    write_rules(&f, data, data + len, 0, "", -1);
    struct out o = f.pre;               /* (the sheet: @import and the like, the layers in order, then the rest) */
    for (int i = 0; i < f.nl; i++) {
        emit(&o, f.lay[i].b, f.lay[i].n);
        o.bad |= f.lay[i].bad;
        free(f.lay[i].b);
    }
    emit(&o, f.top.b, f.top.n);
    o.bad |= f.top.bad;
    free(f.top.b);
    if (o.bad) {
        free(o.b);
        return 0;
    }
    *outlen = o.n;
    return o.b;
}

/* an inline style="..." (declarations only) */
static char *rewrite_inline(const char *data, size_t len, size_t *outlen)
{
    if (!data || !len || (!mentions_var(data, len) && !mentions_fn(data, len) && !mentions_gap(data, len) &&
        !strstr_n(data, len, "gradient(") && !mentions_indiv(data, len))) return 0;
    struct out o = { 0, 0, 0, false };
    decls(&o, data, data + len, 0);
    if (o.bad) {
        free(o.b);
        return 0;
    }
    *outlen = o.n;
    return o.b;
}

extern char *(*nscss_rewrite_inline_hook)(const char *data, size_t len, size_t *outlen);

extern void (*html_zpeek_hook)(const char *data, size_t len);
void zcssvar_init(void)
{
    html_zpeek_hook = peek;
    nscss_rewrite_hook = rewrite;
    nscss_rewrite_inline_hook = rewrite_inline;
}
