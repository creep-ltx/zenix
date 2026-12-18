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

struct ent { char *name, *value; };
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

static void put(const char *name, size_t nn, const char *val, size_t vn)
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
    bytes += vn;
}

const char *zcssvar_get(const char *name)
{
    struct ent *e = find(name, strlen(name), false);
    return e ? e->value : 0;
}

/* ---- reading CSS ---- */
/* the end of a comment, string or parenthesis starting at p (p itself when it is none of them) */
static const char *skip(const char *p, const char *e)
{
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
            if (*q == '"' || *q == '\'' || (q[0] == '/' && q + 1 < e && q[1] == '*')) {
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

static bool rootish(const char *s, size_t n)
{
    while (n) {
        size_t k = 0;
        while (k < n && s[k] != ',') k++;
        const char *a = s;
        size_t an = k;
        trim(&a, &an);
        if ((an == 5 && !strncasecmp(a, ":root", 5)) || (an == 4 && !strncasecmp(a, "html", 4)) ||
            (an == 5 && !strncasecmp(a, ":host", 5)) || (an == 1 && *a == '*') || (an == 4 && !strncasecmp(a, "body", 4)))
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
static int collect(const char *p, const char *e, bool root, struct local *loc)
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
                if (root) put(nm, nn, v, vn);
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

/* pass 1: the root definitions of every rule in [p, e) */
static void scan(const char *p, const char *e, bool ok, int depth)
{
    while (p < e && depth < 16) {
        const char *s = next_stop(p, e);
        if (s >= e) return;
        if (*s != '{') { p = s + 1; continue; }
        const char *pre = p, *be = block_end(s, e);
        size_t pn = (size_t)(s - p);
        trim(&pre, &pn);
        if (pn && *pre == '@') {
            if (!strncasecmp(pre, "@media", 6))
                scan(s + 1, be - 1, ok && media_ok(pre + 6, pn - 6), depth + 1);
            else if (!strncasecmp(pre, "@supports", 9) || !strncasecmp(pre, "@layer", 6) ||
                     !strncasecmp(pre, "@container", 10) || !strncasecmp(pre, "@scope", 6))
                scan(s + 1, be - 1, ok, depth + 1);
        } else if (ok && rootish(pre, pn))
            collect(s + 1, be - 1, true, 0);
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

static bool absunit(const char *u) { return !strcmp(u, "px") || !strcmp(u, "em") || !strcmp(u, "rem") || !strcmp(u, "pt"); }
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
    if (!same) {                        /* (mixed units: the first absolute length) */
        int k = !strcmp(name, "clamp") && n == 3 && absunit(a[1].u) ? 1 : -1;
        for (int i = 0; k < 0 && i < n; i++) if (absunit(a[i].u)) k = i;
        if (k < 0) return false;
        *r = a[k];
        return true;
    }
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

/* ---- D98: calc() with mixed units (calc(100% - 40px)) kept to the layout (Zenix patch 0022): libcss 0.9.2 has no
 * calc() and dropped the whole declaration. The property gets a stand-in in pixels (the expression with 800-pixel
 * percentages and 16-pixel ems) whose fraction is 7/1024, and the expression goes into the rule's `content` string
 * ("zc w=...|h=..."; content is drawn only for ::before/::after); layout_internal.h's layout_find_dimensions sees
 * the 7/1024 and asks layout_flex.c's evaluator for the real value at the containing block's width. ---- */
static const struct { const char *prop; const char *key; } zc_props[] = {
    { "width", "w" }, { "height", "h" }, { "min-width", "nw" }, { "max-width", "xw" }, { "min-height", "nh" },
    { "max-height", "xh" }, { "margin-top", "mt" }, { "margin-right", "mr" }, { "margin-bottom", "mb" },
    { "margin-left", "ml" }, { "padding-top", "pt" }, { "padding-right", "pr" }, { "padding-bottom", "pb" },
    { "padding-left", "pl" }, { "flex-basis", "fb" }, { "left", "l" }, { "right", "r" }, { "top", "t" },
    { "bottom", "b" },
};
static const char *zc_key(const char *pn, size_t pnn)
{
    for (unsigned i = 0; i < sizeof zc_props / sizeof zc_props[0]; i++)
        if (strlen(zc_props[i].prop) == pnn && !strncasecmp(pn, zc_props[i].prop, pnn)) return zc_props[i].key;
    return 0;
}
/* the units in a value: more than one kind (px with % or em ...) inside a function: a mixed expression */
static bool zc_mixed(const char *a, size_t n)
{
    char seen[8][5];
    int k = 0, depth = 0;
    for (size_t i = 0; i < n; i++) {
        if (a[i] == '(') depth++;
        else if (a[i] == ')') depth--;
        if (!depth || !(isdigit((unsigned char)a[i]) || a[i] == '.')) continue;
        size_t j = i;
        while (j < n && (isdigit((unsigned char)a[j]) || a[j] == '.')) j++;
        char u[5];
        size_t m = 0;
        while (j < n && m < 4 && (isalpha((unsigned char)a[j]) || a[j] == '%')) u[m++] = (char)tolower((unsigned char)a[j++]);
        u[m] = 0;
        i = j - 1;
        if (!m || !strcmp(u, "e")) continue;
        bool have = false;
        for (int t = 0; t < k; t++) if (!strcmp(seen[t], u)) have = true;
        if (!have && k < 8) memcpy(seen[k++], u, 5);
    }
    return k > 1;
}
/* the stand-in: each length in pixels as on an 800 x 600 page with 16-pixel text, folded; false: none */
static bool zc_guess(const char *a, size_t n, double *px)
{
    struct out t = { 0, 0, 0, false };
    for (size_t i = 0; i < n; ) {
        if ((isdigit((unsigned char)a[i]) || a[i] == '.') && (i == 0 || !isalpha((unsigned char)a[i - 1]))) {
            size_t j = i;
            double v = 0, f = 0.1;
            while (j < n && isdigit((unsigned char)a[j])) v = v * 10 + (a[j++] - '0');
            if (j < n && a[j] == '.') for (j++; j < n && isdigit((unsigned char)a[j]); f /= 10) v += (a[j++] - '0') * f;
            char u[5];
            size_t m = 0;
            while (j < n && m < 4 && (isalpha((unsigned char)a[j]) || a[j] == '%')) u[m++] = (char)tolower((unsigned char)a[j++]);
            u[m] = 0;
            double k = !m ? 0 : !strcmp(u, "%") || !strcmp(u, "vw") || !strcmp(u, "vmax") ? 8 :
                       !strcmp(u, "vh") || !strcmp(u, "vmin") ? 6 : !strcmp(u, "em") || !strcmp(u, "rem") ? 16 :
                       !strcmp(u, "pt") ? 4.0 / 3 : !strcmp(u, "ch") ? 8 : 1;
            char b[40];
            /* (whole numbers: fold's strtod reads "1.5" by the locale's decimal sign on the PC; unitless factors
             * as written, in hundredths only when below 100) */
            unsigned long w = (unsigned long)(v * (m ? k : 1) + 0.5);
            int bl = m || v >= 100 || v == (double)(unsigned long)v ? snprintf(b, sizeof b, "%lu%s", w, m ? "px" : "")
                     : snprintf(b, sizeof b, "%lu/100", (unsigned long)(v * 100 + 0.5));
            emit(&t, b, (size_t)bl);
            i = j;
        } else {
            emit(&t, a + i, 1);
            i++;
        }
    }
    struct out f = { 0, 0, 0, false };
    if (t.b) fold(&f, t.b, t.n);
    bool ok = false;
    if (f.b && f.n > 2 && !strcmp(f.b + f.n - 2, "px")) {
        const char *q = f.b;
        bool neg = *q == '-';
        double v = 0, d = 0.1;
        if (neg) q++;
        while (isdigit((unsigned char)*q)) v = v * 10 + (*q++ - '0');
        if (*q == '.') for (q++; isdigit((unsigned char)*q); d /= 10) v += (*q++ - '0') * d;
        if (!strcmp(q, "px")) { *px = neg ? -v : v; ok = true; }
    }
    free(t.b);
    free(f.b);
    return ok;
}
/* the declaration written with its stand-in and the expression added to the rule's carrier; false: not one */
static bool calc_decl(struct out *o, struct out *zc, const char *pn, size_t pnn, const char *a, size_t an)
{
    const char *key = zc_key(pn, pnn);
    double g;
    if (!key || !mentions_fn(a, an) || !zc_mixed(a, an) || !zc_guess(a, an, &g)) return false;
    long w = (long)(g < 0 ? g - 0.5 : g + 0.5);
    char b[48];
    int k = snprintf(b, sizeof b, "%ld.0068359375px", w);   /* (w + 7/1024: the mark) */
    if (w < 0) k = snprintf(b, sizeof b, "-%ld.9931640625px", -w - 1);
    emit(o, pn, pnn);
    emit(o, ":", 1);
    emit(o, b, (size_t)k);
    emit(zc, zc->n ? "|" : "zc ", zc->n ? 1 : 3);
    emit(zc, key, strlen(key));
    emit(zc, "=", 1);
    for (size_t i = 0; i < an; i++)
        if (a[i] != '"' && a[i] != '\\' && a[i] != '\n') emit(zc, a + i, 1);
    return true;
}

/* ---- D98: CSS grid's declarations carried to the layout (Zenix patch 0021, layout_flex.c's layout_grid): libcss
 * 0.9.2 has no grid properties, so a grid container is written as a flex box and its grid declarations as names of
 * counter-reset (the container's) and counter-increment (an item's), which NetSurf does not draw ---- */
static void carry(struct out *q, const char *key, const char *v, size_t n)
{
    if (q->n) emit(q, " ", 1);
    emit(q, key, strlen(key));
    emit(q, "\\:", 2);
    for (size_t i = 0; i < n; i++) {    /* (one identifier: every other character escaped) */
        char ch = v[i];
        if (isspace((unsigned char)ch)) ch = ' ';
        if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_' && (unsigned char)ch < 0x80)
            emit(q, "\\", 1);
        emit(q, &ch, 1);
        while (ch == ' ' && i + 1 < n && isspace((unsigned char)v[i + 1])) i++;
    }
    emit(q, " 0", 2);
}

/* align-items/-self and justify-content values libcss 0.9.2 knows (start -> flex-start ...) */
static const char *flexword(const char *a, size_t an, bool content)
{
    if ((an == 5 && !strncasecmp(a, "start", 5)) || (an == 10 && !strncasecmp(a, "self-start", 10)) ||
        (an == 4 && !strncasecmp(a, "left", 4))) return "flex-start";
    if ((an == 3 && !strncasecmp(a, "end", 3)) || (an == 8 && !strncasecmp(a, "self-end", 8)) ||
        (an == 5 && !strncasecmp(a, "right", 5))) return "flex-end";
    if (an == 6 && !strncasecmp(a, "normal", 6)) return content ? "flex-start" : "stretch";
    return 0;
}

/* one declaration: true when it was a grid one (written here, or carried) */
static bool grid_decl(struct out *o, struct out *cr, struct out *ci, const char *pn, size_t pnn, const char *v,
                      size_t vn, bool has, struct local *loc, int nloc)
{
    static const struct { const char *name; const char *key; char to; } map[] = {
        { "grid-template-columns", "zgc", 'r' }, { "grid-template-rows", "zgr", 'r' },
        { "grid-template-areas", "zga", 'r' }, { "grid-auto-rows", "zgar", 'r' },
        { "grid-auto-columns", "zgac", 'r' }, { "grid-auto-flow", "zgf", 'r' }, { "row-gap", "zrg", 'r' },
        { "grid-row-gap", "zrg", 'r' }, { "justify-items", "zji", 'r' }, { "grid-column", "zic", 'i' },
        { "grid-row", "zir", 'i' }, { "grid-area", "zia", 'i' }, { "justify-self", "zjs", 'i' },
        { "grid-column-start", "zic", 'i' }, { "grid-row-start", "zir", 'i' },
        { "grid-column-end", "zic/", 'i' }, { "grid-row-end", "zir/", 'i' },
    };
    int which = -1;
    bool disp = pnn == 7 && !strncasecmp(pn, "display", 7);
    bool gap = (pnn == 3 && !strncasecmp(pn, "gap", 3)) || (pnn == 8 && !strncasecmp(pn, "grid-gap", 8));
    bool pitems = pnn == 11 && !strncasecmp(pn, "place-items", 11);
    bool pself = pnn == 10 && !strncasecmp(pn, "place-self", 10);
    bool aword = (pnn == 11 && !strncasecmp(pn, "align-items", 11)) || (pnn == 10 && !strncasecmp(pn, "align-self", 10)) ||
                 (pnn == 15 && !strncasecmp(pn, "justify-content", 15)) || (pnn == 13 && !strncasecmp(pn, "align-content", 13));
    bool gtpl = pnn == 13 && !strncasecmp(pn, "grid-template", 13);
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (strlen(map[i].name) == pnn && !strncasecmp(pn, map[i].name, pnn)) which = (int)i;
    if (which < 0 && !disp && !gap && !pitems && !pself && !aword && !gtpl)
        return false;
    struct out t = { 0, 0, 0, false };
    if (!(has ? subst(&t, v, vn, loc, nloc, 0) : (emit(&t, v, vn), true)) || t.bad || !t.b) {
        free(t.b);
        return which >= 0;              /* (a grid property without a value: left out) */
    }
    const char *a = t.b;
    size_t an = t.n;
    trim(&a, &an);
    unimportant(a, &an);
    bool done = true;
    if (disp) {
        if ((an == 4 && !strncasecmp(a, "grid", 4)) || (an == 11 && !strncasecmp(a, "inline-grid", 11))) {
            emit(o, an == 11 ? "display:inline-flex" : "display:flex", an == 11 ? 19 : 12);
            carry(cr, "zg", "1", 1);
        } else
            done = false;
    } else if (gap) {
        /* gap: ROW [COLUMN] -> column-gap (libcss knows it; the flex layout takes it for both axes) and the row gap */
        size_t k = 0;
        while (k < an && !isspace((unsigned char)a[k])) k++;
        const char *b = a + k;
        size_t bn = an - k;
        trim(&b, &bn);
        emit(o, "column-gap:", 11);
        if (bn) emit(o, b, bn); else emit(o, a, k);
        if (bn && (bn != k || strncmp(a, b, k)))   /* (a row gap of its own only: a rule with gap alone must not
                                                     * replace another rule's grid names) */
            carry(cr, "zrg", a, k);
    } else if (pitems || pself) {
        /* place-items / place-self: ALIGN [JUSTIFY] */
        size_t k = 0;
        while (k < an && !isspace((unsigned char)a[k])) k++;
        const char *b = a + k, *fw = flexword(a, k, false);
        size_t bn = an - k;
        trim(&b, &bn);
        emit(o, pitems ? "align-items:" : "align-self:", pitems ? 12 : 11);
        if (fw) emit(o, fw, strlen(fw)); else emit(o, a, k);
        carry(pitems ? cr : ci, pitems ? "zji" : "zjs", bn ? b : a, bn ? bn : k);
    } else if (aword) {
        const char *fw = flexword(a, an, pnn == 15 || pnn == 13);
        if (fw) {
            emit(o, pn, pnn);
            emit(o, ":", 1);
            emit(o, fw, strlen(fw));
        } else
            done = false;
    } else if (gtpl) {
        /* grid-template: ROWS / COLUMNS (without areas) */
        const char *sl = memchr(a, '/', an);
        if (sl && !memchr(a, '"', an)) {
            size_t rn = (size_t)(sl - a), cn = an - rn - 1;
            const char *cc = sl + 1;
            trim(&cc, &cn);
            const char *rr = a;
            trim(&rr, &rn);
            carry(cr, "zgr", rr, rn);
            carry(cr, "zgc", cc, cn);
        } else if (memchr(a, '"', an))
            carry(cr, "zga", a, an);
    } else {
        const char *key = map[which].key;
        struct out *q = map[which].to == 'r' ? cr : ci;
        if (key[3] == '/') {            /* (grid-*-end: "auto / END") */
            char k3[4] = { key[0], key[1], key[2], 0 };
            struct out w = { 0, 0, 0, false };
            emit(&w, "auto / ", 7);
            emit(&w, a, an);
            if (w.b) carry(q, k3, w.b, w.n);
            free(w.b);
        } else
            carry(q, key, a, an);
    }
    free(t.b);
    return done;
}


/* ---- D94: a gradient (libcss 0.9.2 has none: the whole background declaration was dropped, so a dark banner's
 * white text stood on white) as one colour, the mean of its stops' (transparent ones left out) ---- */
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static bool gradient_mean(const char *a, size_t n, unsigned *rgb)
{
    const char *e = a + n, *g = 0;
    for (const char *q = a; q + 9 <= e; q++)
        if (!strncasecmp(q, "gradient(", 9)) { g = q + 9; break; }
    if (!g) return false;
    unsigned sum[3] = { 0, 0, 0 }, k = 0;
    for (const char *q = g; q < e; q++) {
        unsigned c[3];
        double al = 1;
        if (*q == '#') {
            int d[8], m = 0;
            while (m < 8 && q + 1 + m < e && hexv(q[1 + m]) >= 0) { d[m] = hexv(q[1 + m]); m++; }
            if (m == 3 || m == 4) { for (int i = 0; i < 3; i++) c[i] = (unsigned)(d[i] * 17); if (m == 4) al = d[3] / 15.0; }
            else if (m == 6 || m == 8) { for (int i = 0; i < 3; i++) c[i] = (unsigned)(d[2 * i] * 16 + d[2 * i + 1]); if (m == 8) al = (d[6] * 16 + d[7]) / 255.0; }
            else continue;
            q += m;
        } else if ((q + 4 <= e && !strncasecmp(q, "rgb(", 4)) || (q + 5 <= e && !strncasecmp(q, "rgba(", 5))) {
            const char *r = memchr(q, '(', (size_t)(e - q)) + 1;
            double v[4] = { 0, 0, 0, 1 };
            int m = 0;
            while (m < 4 && r < e && *r != ')') {
                double x = 0, f = 0;            /* (by hand: strtod follows the locale, a decimal comma on the PC) */
                const char *st = r;
                while (r < e && *r >= '0' && *r <= '9') x = x * 10 + (*r++ - '0');
                if (r < e && *r == '.') for (r++, f = 0.1; r < e && *r >= '0' && *r <= '9'; f /= 10) x += (*r++ - '0') * f;
                if (r == st) { r++; continue; }
                if (r < e && *r == '%') { x = m < 3 ? x * 2.55 : x / 100; r++; }
                v[m++] = x;
            }
            if (m < 3) continue;
            for (int i = 0; i < 3; i++) c[i] = v[i] < 0 ? 0 : v[i] > 255 ? 255 : (unsigned)(v[i] + 0.5);
            al = v[3];
            q = r;
        } else if (q + 5 <= e && !strncasecmp(q, "white", 5)) { c[0] = c[1] = c[2] = 255; q += 4; }
        else if (q + 5 <= e && !strncasecmp(q, "black", 5)) { c[0] = c[1] = c[2] = 0; q += 4; }
        else continue;
        if (al < 0.5) continue;
        for (int i = 0; i < 3; i++) sum[i] += c[i];
        k++;
    }
    if (!k) return false;
    *rgb = (sum[0] / k) << 16 | (sum[1] / k) << 8 | sum[2] / k;
    return true;
}

/* one declaration block [p, e) written out with its values' var()s replaced (g: its grid, for write_rules) */
static void decls(struct out *o, const char *p, const char *e, struct grid *g)
{
    struct local loc[ZCV_LOCAL];
    int nloc = collect(p, e, false, loc);
    struct out cr = { 0, 0, 0, false }, ci = { 0, 0, 0, false };   /* (D98: the grid's carriers) */
    struct out zc = { 0, 0, 0, false };                             /* (D98: mixed calc()s) */
    bool own_content = false;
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
        const char *pn = p;
        size_t pnn = c ? (size_t)(c - p) : 0;
        trim(&pn, &pnn);
        if (c && grid_decl(o, &cr, &ci, pn, pnn, v, (size_t)(s - v), has, loc, nloc)) {
            if (s < e) emit(o, s, 1);
            p = s < e ? s + 1 : e;
            continue;
        }
        if (c && ((pnn == 10 && !strncasecmp(pn, "background", 10)) || (pnn == 16 && !strncasecmp(pn, "background-image", 16)))) {
            unsigned rgb;
            struct out t = { 0, 0, 0, false };
            if ((has ? subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), true)) && !t.bad && t.b &&
                gradient_mean(t.b, t.n, &rgb)) {
                char b[40];
                int k = snprintf(b, sizeof b, "background-color:#%06x", rgb & 0xFFFFFFu);
                emit(o, b, (size_t)k);
                free(t.b);
                if (s < e) emit(o, s, 1);
                p = s < e ? s + 1 : e;
                continue;
            }
            free(t.b);
        }
        if (c && pnn == 7 && !strncasecmp(pn, "content", 7))
            own_content = true;
        if (c && pnn >= 13 && !strncasecmp(pn, "border", 6) && !strncasecmp(pn + pnn - 6, "radius", 6)) {
            /* (D98, patch 0023) border-radius and its corners: the first radius into the rule's carrier, "br=" */
            struct out t = { 0, 0, 0, false };
            if ((has ? subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), true)) && !t.bad && t.b) {
                const char *a = t.b;
                size_t an = t.n, k = 0;
                trim(&a, &an);
                unimportant(a, &an);
                int d = 0;
                while (k < an && (d || (!isspace((unsigned char)a[k]) && a[k] != '/'))) {
                    if (a[k] == '(') d++; else if (a[k] == ')') d--;
                    k++;
                }
                bool have = false;
                for (size_t i = 0; zc.b && i + 3 <= zc.n; i++)
                    if (!memcmp(zc.b + i, "br=", 3) && (i == 3 || zc.b[i - 1] == '|')) have = true;
                if (k && !have && (k > 1 || a[0] != '0')) {
                    emit(&zc, zc.n ? "|" : "zc ", zc.n ? 1 : 3);
                    emit(&zc, "br=", 3);
                    for (size_t i = 0; i < k; i++)
                        if (a[i] != '"' && a[i] != '\\') emit(&zc, a + i, 1);
                }
            }
            free(t.b);
            if (s < e) emit(o, s, 1);
            p = s < e ? s + 1 : e;
            continue;
        }
        if (c && (fn || has) && ((pnn == 6 && !strncasecmp(pn, "margin", 6)) || (pnn == 7 && !strncasecmp(pn, "padding", 7)))) {
            /* (a margin/padding shorthand with a mixed calc(): its four sides, each one a declaration of its own) */
            struct out t = { 0, 0, 0, false };
            bool done = false;
            if ((has ? subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), true)) && !t.bad && t.b &&
                zc_mixed(t.b, t.n)) {
                const char *a = t.b, *part[4];
                size_t an = t.n, pl[4];
                int np = 0;
                trim(&a, &an);
                unimportant(a, &an);
                for (size_t i = 0; i < an && np < 4; ) {
                    while (i < an && isspace((unsigned char)a[i])) i++;
                    if (i >= an) break;
                    size_t j = i;
                    int d = 0;
                    while (j < an && (d || !isspace((unsigned char)a[j]))) { if (a[j] == '(') d++; else if (a[j] == ')') d--; j++; }
                    part[np] = a + i; pl[np++] = j - i;
                    i = j;
                }
                if (np >= 1) {
                    static const int pick[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
                    static const char *side[4] = { "-top", "-right", "-bottom", "-left" };
                    for (int k = 0; k < 4; k++) {
                        char nm[16];
                        int nl = snprintf(nm, sizeof nm, "%.*s%s", (int)pnn, pn, side[k]);
                        const char *pv = part[pick[np - 1][k]];
                        size_t pvn = pl[pick[np - 1][k]];
                        if (k) emit(o, ";", 1);
                        if (!(mentions_fn(pv, pvn) && calc_decl(o, &zc, nm, (size_t)nl, pv, pvn))) {
                            emit(o, nm, (size_t)nl);
                            emit(o, ":", 1);
                            if (mentions_fn(pv, pvn)) fold(o, pv, pvn); else emit(o, pv, pvn);
                        }
                    }
                    done = true;
                }
            }
            free(t.b);
            if (done) {
                if (s < e) emit(o, s, 1);
                p = s < e ? s + 1 : e;
                continue;
            }
        }
        if (c && (fn || has) && zc_key(pn, pnn)) {
            struct out t = { 0, 0, 0, false };
            bool done = false;
            if ((has ? subst(&t, v, (size_t)(s - v), loc, nloc, 0) : (emit(&t, v, (size_t)(s - v)), true)) && !t.bad && t.b) {
                const char *a = t.b;
                size_t an = t.n;
                trim(&a, &an);
                unimportant(a, &an);
                done = calc_decl(o, &zc, pn, pnn, a, an);
            }
            free(t.b);
            if (done) {
                if (s < e) emit(o, s, 1);
                p = s < e ? s + 1 : e;
                continue;
            }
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
    if (cr.b && !cr.bad) {               /* (D98) the container's grid, as counter-reset names (layout_flex.c reads them) */
        emit(o, ";counter-reset:", 15);
        emit(o, cr.b, cr.n);
    }
    if (ci.b && !ci.bad) {               /* an item's place, as counter-increment names */
        emit(o, ";counter-increment:", 19);
        emit(o, ci.b, ci.n);
    }
    if (zc.b && !zc.bad && !own_content && !(g && g->pseudo)) {
        emit(o, ";content:\"", 10);
        emit(o, zc.b, zc.n);
        emit(o, "\"", 1);
    }
    free(zc.b);
    free(cr.b);
    free(ci.b);
}


/* pass 2: every rule of [p, e) written out */
static void write_rules(struct out *o, const char *p, const char *e, int depth)
{
    while (p < e) {
        const char *s = next_stop(p, e);
        if (s >= e || *s != '{') {
            emit(o, p, (size_t)((s < e ? s + 1 : e) - p));
            p = s < e ? s + 1 : e;
            continue;
        }
        const char *be = block_end(s, e), *pre = p;
        size_t pn = (size_t)(s - p);
        trim(&pre, &pn);
        emit(o, p, (size_t)(s + 1 - p));
        bool group = pn && *pre == '@' && (!strncasecmp(pre, "@media", 6) || !strncasecmp(pre, "@supports", 9) ||
                     !strncasecmp(pre, "@layer", 6) || !strncasecmp(pre, "@container", 10) ||
                     !strncasecmp(pre, "@scope", 6) || !strncasecmp(pre, "@keyframes", 10) ||
                     !strncasecmp(pre, "@-webkit-keyframes", 18) || !strncasecmp(pre, "@document", 9));
        struct grid g = { false, false, false, 0 };
        for (size_t i = 0; i + 1 < pn; i++)     /* (::before, :after...: their content is drawn) */
            if (pre[i] == ':' && (!strncasecmp(pre + i + 1, "before", 6) || !strncasecmp(pre + i + 1, "after", 5) ||
                                  pre[i + 1] == ':'))
                g.pseudo = true;
        if (group && depth < 16)
            write_rules(o, s + 1, be - 1, depth + 1);
        else
            decls(o, s + 1, be - 1, pn && *pre == '@' ? 0 : &g);
        if (be > s + 1 && be[-1] == '}') emit(o, "}", 1);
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

/* the hook: NULL when nothing is to change (no var() and no --name), else the new text (malloc) */
static char *rewrite(const char *data, size_t len, size_t *outlen)
{
    if (!data || !len) return 0;
    scan(data, data + len, true, 0);
    if (!mentions_var(data, len) && !mentions_fn(data, len) && !mentions_gap(data, len) && !strstr_n(data, len, "grid") &&
        !strstr_n(data, len, "gradient(") && !strstr_n(data, len, "place-") && !strstr_n(data, len, "justify-self") &&
        !strstr_n(data, len, "radius"))
        return 0;
    struct out o = { 0, 0, 0, false };
    write_rules(&o, data, data + len, 0);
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
        !strstr_n(data, len, "gradient(") && !strstr_n(data, len, "grid") && !strstr_n(data, len, "place-") &&
        !strstr_n(data, len, "justify-self") && !strstr_n(data, len, "radius"))) return 0;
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

void layout_zcalc_init(void);           /* (D98: layout_flex.c's evaluator of mixed calc()s, patch 0022) */
void zcssvar_init(void)
{
    layout_zcalc_init();
    nscss_rewrite_hook = rewrite;
    nscss_rewrite_inline_hook = rewrite_inline;
}
