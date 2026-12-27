/* SPDX-License-Identifier: GPL-2.0-only */
/* What the readers and writers of other programs' documents share (zdocint.h), and the part's entry. The zip file is
 * read by Ahiru's reader (zenith-archive's too) a piece at a time, its XML taken apart as it is unpacked: a document
 * is never in memory twice. */
#include "zdocint.h"
#include "../ztools/zdefl.h"
#include "zip.h"
#include <stdarg.h>

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int isl(int c) { c = low(c); return c >= 'a' && c <= 'z'; }
static int isd(int c) { return c >= '0' && c <= '9'; }
static int same(const char *a, const char *b, int n)    /* n bytes, without case */
{
    for (int i = 0; i < n; i++) if (low((u8)a[i]) != low((u8)b[i]) || !a[i]) return 0;
    return 1;
}
static int samez(const char *a, const char *b) { int n = (int)strlen(b); return (int)strlen(a) == n && same(a, b, n); }

/* ================================================================ texts and tables that grow */
static int room(struct sb *s, int n)
{
    if (s->err) return 0;
    if (s->cap - s->n <= n) {
        int c = s->n + n + (s->cap >> 1) + 64;
        char *p = n < SB_MAX && c < SB_MAX ? realloc(s->p, (size_t)c) : 0;
        if (!p) { s->err = -ENOMEM; return 0; }
        s->p = p;
        s->cap = c;
    }
    return 1;
}
void sb_put(struct sb *s, const char *t, int n)
{
    if (!room(s, n)) return;
    memcpy(s->p + s->n, t, (size_t)n);
    s->n += n;
    s->p[s->n] = 0;
}
void sb_puts(struct sb *s, const char *t) { sb_put(s, t, (int)strlen(t)); }
void sb_c(struct sb *s, int c) { char t = (char)c; sb_put(s, &t, 1); }
void sb_zero(struct sb *s) { s->n = 0; sb_put(s, "", 0); }
void sb_free(struct sb *s) { free(s->p); memset(s, 0, sizeof *s); }
int zd_grow(void *pp, int n, int sz)
{
    void **p = pp;
    if (n && (n < 8 || (n & (n - 1)))) return 0;        /* (room for 8, then twice as many) */
    if (n > 4000000) return -ENOMEM;
    void *q = realloc(*p, (size_t)(n ? 2 * n : 8) * (size_t)sz);
    if (!q) return -ENOMEM;
    *p = q;
    return 0;
}

/* ================================================================ what is left out */
static const char *const words[L_N] = { "charts of other kinds", "pictures", "comments", "some merged cells", "colours by conditions",
    "lists and rules for what is typed", "some filters' conditions", "pivot tables", "links", "lines broken within cells", "fonts and text sizes",
    "row heights", "hidden sheets (all are shown)", "macros", "protection", "looks of parts of a text", "some number formats", "kinds of lines and grounds",
    "formulas Sheet cannot compute (their values kept)", "names for cells (formulas name the cells)", "looks of whole rows and columns",
    "placing in the cell's height, indents, turned text", "page setup", "struck-out, raised and lowered text", "the ends of very long texts",
    "cells outside a sheet", "some sheets' names (changed)", "tables' own looks", "charts' axis titles and other details" };
void zd_left(struct filejob *j, int l) { j->left |= 1u << l; }
struct pageset *zd_page(struct filejob *j, int sh)
{
    static const struct pageset usual = { 0, 0, -1, -1, 0, -1, PS_MM, 0 };
    struct sheet *h = j->b->sh[sh];
    if (!h->pr && (h->pr = malloc(sizeof usual))) *h->pr = usual;
    return h->pr;
}
int zd_rows_end(const struct sheet *h)
{
    int n = h->nrowh;
    while (n > h->nhid && !bk_hand(h, n - 1)) n--;
    return n > h->nhid ? n : h->nhid;
}
static void say_left(struct filejob *j)
{
    int n = 0;
    j->words[0] = 0;
    for (int i = 0; i < L_N; i++)
        if (j->left >> i & 1) {
            int k = snprintf(j->words + n, sizeof j->words - (size_t)n, "%s%s", n ? ", " : "", words[i]);
            if (k >= (int)sizeof j->words - n) { strcpy(j->words + sizeof j->words - 6, " ..."); break; }
            n += k;
        }
}
static int fail(struct filejob *j, int e, const char *w)
{
    if (!j->why[0]) snprintf(j->why, sizeof j->why, "%s", w);
    return e;
}

/* ================================================================ reading: the zip file */
void *arc_alloc(unsigned long n) { return calloc(1, n); }       /* (what Ahiru's reader asks its program for) */
void arc_free(void *p) { free(p); }
unsigned long arc_crc32(unsigned long c, const void *p, long n) { return zdefl_crc((unsigned)c, p, (unsigned)n); }
void arc_datestamp(int y, int mo, int d, int h, int mi, int s, long *days, long *mins, long *ticks)
{
    (void)y; (void)mo; (void)d; (void)h; (void)mi; (void)s;
    *days = *mins = *ticks = 0;
}
static long rd(void *ctx, unsigned long off, void *buf, long n)
{
    struct zin *z = ctx;
    int k = 0;
    if (sys_lseek(z->fd, (int)off, 0) != (int)off) return -1;
    while (k < n) {
        int r = sys_read(z->fd, (char *)buf + k, (unsigned)(n - k));
        if (r < 0) return -1;
        if (!r) break;
        k += r;
    }
    z->got += (unsigned long)k;
    int pct = z->src.size > 1000 ? (int)(z->got / (z->src.size / 100)) : 100;
    if (z->j->step && pct >= z->pct + 10) { z->pct = pct; z->j->step(pct > 99 ? 99 : pct); }
    return k;
}
#define MEMBERS 4000
static int add(void *ctx, const struct arcent *e)
{
    struct zin *z = ctx;
    if (e->isdir) return 1;
    if (z->n >= MEMBERS || zd_grow(&z->m, z->n, sizeof *z->m)) { z->bad = 1; return 0; }
    z->m[z->n++] = *e;                  /* (a few of 400 bytes: a document has 5 to 50 members) */
    return 1;
}
int zi_open(struct zin *z, struct filejob *j)
{
    memset(z, 0, sizeof *z);
    z->j = j;
    z->fd = sys_open(j->path, O_RDONLY);
    if (z->fd < 0) return fail(j, z->fd, zstrerror(z->fd) ? zstrerror(z->fd) : "not opened");
    int n = sys_lseek(z->fd, 0, 2);
    z->src.read = rd;
    z->src.ctx = z;
    z->src.size = n < 0 ? 0 : (unsigned long)n;
    int r = zip_list(&z->src, add, z);
    if (r == ARC_OK) return 0;
    zi_close(z);
    return z->bad || r == ARC_ENOMEM ? fail(j, -ENOMEM, "not enough memory") : fail(j, -EINVAL, "not a whole document (its zip file is damaged)");
}
void zi_close(struct zin *z)
{
    if (z->fd >= 0) sys_close(z->fd);
    z->fd = -1;
    free(z->m);
    z->m = 0;
    z->n = 0;
}
int zi_find(const struct zin *z, const char *name)
{
    if (*name == '/') name++;
    for (int i = 0; i < z->n; i++) if (samez(z->m[i].name, name)) return i;
    return -1;
}
int zi_like(const struct zin *z, const char *s)
{
    int n = 0, k = (int)strlen(s);
    for (int i = 0; i < z->n; i++) n += same(z->m[i].name, s, k);
    return n;
}

/* ================================================================ XML as elements */
FAST const char *xa_n(const struct xml *x, const char *name, int n)
{
    for (int i = 0; i < x->na; i++)
        if (x->at[i].n == n) {
            const char *p = x->at[i].name;
            int k = n - 1;              /* (from the end: many begin alike) */
            while (k >= 0 && p[k] == name[k]) k--;
            if (k < 0) return x->a.p + x->at[i].at;
        }
    return 0;
}
int xa_num(const char *s, int none)
{
    int v = 0, neg = 0;
    if (!s || !*s) return none;
    if (*s == '-') { neg = 1; s++; }
    for (; isd((u8)*s); s++) if (v < 200000000) v = v * 10 + *s - '0';
    return neg ? -v : v;
}
int xa_yes(const char *s, int none) { return s ? *s == '1' || low(*s) == 't' || samez(s, "on") : none; }
/* text with its &lt; and &#228; as what they stand for, into o; a & without its ; ends it -> the bytes taken, -1 wrong */
static FAST int decode(struct sb *o, const char *s, int n)
{
    int a = 0, i = 0;
    for (;;) {
        while (i < n && s[i] != '&') i++;
        if (i > a) sb_put(o, s + a, i - a);
        if (i == n) return n;
        int k = i + 1, c = 0;
        while (k < n && s[k] != ';' && k - i < 12) k++;
        if (k == n) return i;
        if (s[k] != ';') return -1;
        const char *e = s + i + 1;
        int m = k - i - 1;
        if (m > 1 && *e == '#') {
            int hx = e[1] == 'x', q = 1 + hx;
            for (; q < m; q++) {
                int d = isd((u8)e[q]) ? e[q] - '0' : hx && low(e[q]) >= 'a' && low(e[q]) <= 'f' ? low(e[q]) - 'a' + 10 : -1;
                if (d < 0) return -1;
                c = c * (hx ? 16 : 10) + d;
                if (c > 0x10FFFF) return -1;
            }
            if (!c) return -1;
        } else c = m == 2 && e[1] == 't' ? *e == 'l' ? '<' : *e == 'g' ? '>' : 0 : m == 3 && !memcmp(e, "amp", 3) ? '&' :
                 m == 4 && !memcmp(e, "quot", 4) ? '"' : m == 4 && !memcmp(e, "apos", 4) ? '\'' : 0;
        if (!c) return -1;
        if (c < 0x80) sb_c(o, c);
        else {
            char u[4];
            int q = 0;
            if (c < 0x800) u[q++] = (char)(0xC0 | c >> 6);
            else {
                if (c < 0x10000) u[q++] = (char)(0xE0 | c >> 12);
                else { u[q++] = (char)(0xF0 | c >> 18); u[q++] = (char)(0x80 | (c >> 12 & 63)); }
                u[q++] = (char)(0x80 | (c >> 6 & 63));
            }
            u[q++] = (char)(0x80 | (c & 63));
            sb_put(o, u, q);
        }
        a = i = k + 1;
    }
}
/* what ends a name, by one look: 1 white space, 2 = / */
static const u8 cls[64] = { [' '] = 1, ['\n'] = 1, ['\t'] = 1, ['\r'] = 1, ['='] = 2, ['/'] = 2 };
#define CLS(c) ((u8)(c) < 64 ? cls[(u8)(c)] : 0)
#define blank(c) (CLS(c) == 1)
static int hears(const struct xml *x) { return !(x->skip && x->depth > x->skip); }
static const char *bare(struct xml *x)  /* the innermost element's name, x->len long */
{
    const char *s = x->ns + x->nat[x->depth];
    x->len = x->nn - x->nat[x->depth] - 1;
    if (x->strip) for (int i = 0; i < x->len; i++) if (s[i] == ':') { x->len -= i + 1; return s + i + 1; }
    return s;
}
static void ends(struct xml *x)
{
    if (hears(x)) x->close(x, bare(x));
    x->nn = x->nat[x->depth--];
}
/* a whole tag, s[0] '<' to s[n - 1] '>'; that > stands in a value's quotes: nothing done, -1 */
static FAST int tag(struct xml *x, const char *s, int n)
{
    int i = 1, a;
    if (s[1] == '?' || s[1] == '!') {
        if (n > 11 && !memcmp(s, "<![CDATA[", 9) && x->to && hears(x)) sb_put(x->to, s + 9, n - 12);
        return 0;
    }
    if (s[1] == '/') {
        for (i = a = 2; i < n - 1 && !blank((u8)s[i]); i++) ;
        const char *m = x->ns + x->nat[x->depth];
        if (!x->depth || memcmp(m, s + a, (size_t)(i - a)) || m[i - a]) { x->err = -EINVAL; return 0; }
        ends(x);
        return 0;
    }
    for (a = 1; i < n - 1 && !CLS(s[i]); i++) ;
    if (x->depth == XDEEP || x->nn + i - a + 1 > (int)sizeof x->ns) { x->err = -E2BIG; return 0; }
    if (i == a || (!x->depth && x->roots)) { x->err = -EINVAL; return 0; }
    int was = x->skip;
    x->nat[++x->depth] = x->nn;
    memcpy(x->ns + x->nn, s + a, (size_t)(i - a));
    x->nn += i - a;
    x->ns[x->nn++] = 0;
    x->na = x->a.n = 0;
    if (x->skip && x->depth <= x->skip) x->skip = 0;
    if (hears(x)) {
        if (!room(&x->a, n + 2 * XATTRS)) { x->err = -ENOMEM; return 0; }
        for (;;) {
            while (blank((u8)s[i])) i++;
            if (i >= n - 1 || s[i] == '/') break;
            for (a = i; i < n - 1 && !CLS(s[i]); i++) if (s[i] == ':' && x->strip) a = i + 1;
            int e = i;
            while (blank((u8)s[i])) i++;
            if (s[i] != '=') { x->err = -EINVAL; return 0; }
            for (i++; blank((u8)s[i]); i++) ;
            int q = s[i];
            if (q != '"' && q != '\'') { x->err = -EINVAL; return 0; }
            int v = ++i;
            while (i < n - 1 && s[i] != q) i++;
            if (s[i] != q) { x->skip = was; x->nn = x->nat[x->depth--]; return -1; }
            if (x->na < XATTRS) {       /* (what stands for a character is longer than it: the room is there) */
                char *o = x->a.p + x->a.n;
                x->at[x->na].name = s + a;
                x->at[x->na].n = e - a;
                x->at[x->na++].at = x->a.n;
                for (a = v; a < i && s[a] != '&'; ) *o++ = s[a++];
                x->a.n = (int)(o - x->a.p);
                if (a < i && decode(&x->a, s + a, i - a) != i - a) { x->err = -EINVAL; return 0; }
                x->a.p[x->a.n++] = 0;
            }
            i++;
        }
        if (x->a.err) { x->err = -ENOMEM; return 0; }
        x->roots = 1;
        x->open(x, bare(x));
    }
    if (s[n - 2] == '/') ends(x);
    return 0;
}
/* the end of the tag at s, looked for from *pos on (kept: a piece at a time) -> its length, 0 not there yet */
static FAST int tag_end(const char *s, int n, int *pos, int *quote)
{
    int i = *pos, q = *quote;
    if (n < 2) return 0;
    if (s[1] == '!' || s[1] == '?') {   /* <!-- -->, <![CDATA[ ]]>, <? ?>, <!DOCTYPE [ ]> */
        if (n < 4) return 0;
        for (i = i < 3 ? 3 : i; i < n; i++) {
            if (s[1] == '!' && s[2] != '-' && s[2] != '[') { if (s[i] == '[') q++; else if (s[i] == ']') q--; }
            if (s[i] != '>') continue;
            if (s[1] == '?' ? s[i - 1] == '?' : s[2] == '-' ? i > 5 && s[i - 1] == '-' && s[i - 2] == '-' : s[2] == '[' ? s[i - 1] == ']' && s[i - 2] == ']' : q <= 0) return i + 1;
        }
    } else for (; i < n; i++) {
        int c = s[i];
        if (q) { if (c == q) q = 0; }
        else if (c == '>') return i + 1;
        else if (c == '"' || c == '\'') q = c;
    }
    *pos = i;
    *quote = q;
    return 0;
}
static FAST void text(struct xml *x, const char *s, int n)
{
    if (!x->to || !hears(x)) return;
    int k = decode(x->to, s, n);
    if (k < 0) x->err = -EINVAL;
    else if (k < n) sb_put(&x->part, s + k, n - k);     /* (its & ends in the next piece) */
}
void zx_begin(struct xml *x)
{
    x->depth = x->skip = x->na = x->err = x->nn = x->roots = x->in = 0;
    x->to = 0;
}
int zx_end(struct xml *x)
{
    int cut = x->depth || !x->roots || x->part.n;
    sb_free(&x->a);
    sb_free(&x->part);
    return cut;
}
FAST int zx_feed(struct xml *x, const char *p, int n)
{
    const char *e = p + n;
    while (p < e && !x->err) {
        int k;
        if (x->part.n) {                /* the rest of what the last piece began */
            int amp = x->part.p[0] == '&', stop = amp ? ';' : '>';
            const char *q = p;
            while (q < e && *q != stop && !(amp && *q == '<')) q++;
            if (q < e && *q == stop) q++;
            if (x->part.n + (int)(q - p) > (amp ? 40 : XTAG)) { x->err = amp ? -EINVAL : -E2BIG; break; }
            sb_put(&x->part, p, (int)(q - p));
            p = q;
            if (x->part.err) { x->err = -ENOMEM; break; }
            if (amp) {
                if (x->part.p[x->part.n - 1] != ';') { if (q < e) x->err = -EINVAL; continue; }
                k = x->part.n;
                x->part.n = 0;
                if (decode(x->to, x->part.p, k) != k) x->err = -EINVAL;
            } else if ((k = tag_end(x->part.p, x->part.n, &x->pos, &x->quote))) { x->part.n = 0; if (tag(x, x->part.p, k) && !x->err) x->err = -EINVAL; }
        } else if (*p == '<') {
            if (x->in && x->depth == x->in && e - p > 8 && p[2] == ' ' && (k = x->quick(x, p, e))) { p += k; if (x->err) break; continue; }
            x->pos = 1;
            x->quote = 0;
            const char *q = p + 1;
            while (q < e && *q != '>') q++;     /* (a > within quotes is rare: seen when the tag is read) */
            if (q < e && p[1] != '!' && p[1] != '?' && !tag(x, p, (int)(q - p) + 1)) p = q + 1;
            else if ((k = tag_end(p, (int)(e - p), &x->pos, &x->quote))) { if (tag(x, p, k) && !x->err) x->err = -EINVAL; p += k; }
            else { sb_put(&x->part, p, (int)(e - p)); p = e; }
        } else {
            const char *q = p;
            while (q < e && *q != '<') q++;
            text(x, p, (int)(q - p));
            p = q;
        }
        if (x->a.err || x->part.err || (x->to && x->to->err)) x->err = -ENOMEM;
    }
    return !x->err;
}
static int sink(void *ctx, const void *p, long n) { return zx_feed(ctx, p, (int)n); }
/* a zip bomb: 16 MB and more that were packed 200 times smaller, or 256 MB in all (a sheet's XML packs 10 to 40 times) */
#define BIG (16ul << 20)
#define ALL (256ul << 20)
int zi_xml(struct zin *z, const char *name, struct xml *x)
{
    int i = zi_find(z, name);
    struct arcsink s = { sink, x };
    if (i < 0) return -ENOENT;
    const struct arcent *e = &z->m[i];
    z->total += e->size;
    if ((e->size > BIG && e->size / 200 > e->packed) || e->size > ALL || z->total > ALL)
        return fail(z->j, -EFBIG, "a small file that unpacks to an enormous one: not opened");
    zx_begin(x);
    int r = zip_extract(&z->src, e, &s);
    int cut = zx_end(x);
    if (x->err == -ENOMEM || r == ARC_ENOMEM) return fail(z->j, -ENOMEM, "not enough memory for this document");
    if (x->err == -E2BIG) return fail(z->j, -EINVAL, "damaged (its XML is nested too deeply)");
    if (x->err) return fail(z->j, x->err, "damaged (its XML)");
    if (r == ARC_EUNSUP) return fail(z->j, -EINVAL, "locked with a password, or packed in a way not known here");
    if (r == ARC_ECRC) return fail(z->j, -EINVAL, "damaged (a wrong check sum)");
    if (r || cut) return fail(z->j, -EINVAL, "damaged (cut short)");
    return 0;
}

/* ================================================================ numbers */
int zd_milli(const char *s, const char **end)
{
    int neg = *s == '-', v = 0, k = -1;
    if (neg || *s == '+') s++;
    for (; isd((u8)*s) || (*s == '.' && k < 0); s++) {
        if (*s == '.') { k = 0; continue; }
        if (k >= 3) continue;
        if (v < 20000000) v = v * 10 + *s - '0';
        if (k >= 0) k++;
    }
    for (k = k < 0 ? 0 : k; k < 3; k++) if (v < 200000000) v *= 10;
    if (end) *end = s;
    return neg ? -v : v;
}
FAST int zd_num(const char *s, int n, int round, struct val *v)
{
    int i = 0, err = 0, neg = 0;
    while (n && (u8)s[n - 1] <= ' ') n--;
    while (i < n && (u8)s[i] <= ' ') i++;
    if (i < n && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
    if (i < n && n - i < 11) {                   /* nine digits and a point: most numbers, without the general way */
        const char *p = s + i, *e = s + n;
        unsigned m = 0;
        int d = 0, frac = -1;
        for (; p < e && d < 9; p++) {
            unsigned c = (unsigned)(*p - '0');
            if (c < 10) { m = (m << 3) + (m << 1) + c; d++; frac += frac >= 0; }
            else if (*p == '.' && frac < 0) frac = 0;
            else break;
        }
        if (p == e && d) {
            while (frac > 0) { unsigned q = m / 10; if (q * 10 != m) break; m = q; frac--; }    /* (12.50 is 12.5) */
            v->m = m;
            v->d.e = (short)(m && frac > 0 ? -frac : 0);
            if (m && frac <= 0 && !(m % 10)) dec_strip(&v->d);
            v->neg = (u8)(neg && m);
            v->t = VT_NUM;
            return 1;
        }
    }
    v_int(v, 0);
    if (i >= n || dec_parse(s + i, n - i, '.', &v->d, &err) != n - i || err) return 0;
    int k = dec_ndig(v->m);
    if (round && k > 15) dec_round(&v->d, 15 - k - v->d.e, 0);
    dec_strip(&v->d);
    v->neg = (u8)(neg && v->m);
    v->t = VT_NUM;
    return 1;
}
int zd_width_u(int mi) { int u = (mi * 768 / 1000 - 40 + 3) / 7; return u < 4 ? 4 : u > 2000 ? 2000 : u; }
int zd_u_width(int u) { return ((u * 7 + 40) * 1000 + 384) / 768; }
int zd_shown_look(const struct book *b, int st) { return st && (b->style[st].bg || b->style[st].flags & 0xF0); }
int zd_format(struct filejob *j, const char *c)
{
    char t[256];
    int n = 0, q = 0;
    for (const char *p = c; *p; p++) {
        if (n >= 250) { zd_left(j, L_FORMAT); return 0; }
        if (q) { q = *p != '"'; t[n++] = *p; continue; }
        if (*p == '"') q = 1;
        else if (*p == '\\' && p[1]) { if (strchr(" -()+:", p[1])) p++; else t[n++] = *p++; }       /* (\- is - to us) */
        else if (*p == '[' && (p[1] == '<' || p[1] == '>' || p[1] == '=')) { zd_left(j, L_FORMAT); return 0; }     /* a condition */
        else if (*p == '?' && strchr(p, '/')) { zd_left(j, L_FORMAT); return 0; }       /* a fraction */
        else if (*p == '.' && n && low(t[n - 1]) == 's' && p[1] == '0') { while (p[1] == '0') p++; zd_left(j, L_FORMAT); continue; }
        t[n++] = *p;
    }
    t[n] = 0;
    if (samez(t, "General") || samez(t, "Standard") || samez(t, "\"TRUE\";\"TRUE\";\"FALSE\"") || !n) return 0;
    n = bk_mkfmt(j->b, t);
    return n < 0 ? 0 : n;
}

/* ================================================================ colours by a condition */
int zd_span(const char *s, const char *set, int in)
{
    int n = 0;
    while (s[n] && (strchr(set, s[n]) != 0) == in) n++;
    return n;
}
int zd_rule(struct filejob *j, const struct area *a, const char *op, const char *v, unsigned fg, unsigned bg)
{
    char t[CR_TEXT + 4];
    struct crit q;
    int n = (int)strlen(op), len = (int)strlen(v), ok = 0;
    if (len + n < CR_TEXT && (fg || bg)) {
        strcpy(t, op);
        if (len > 1 && *v == '"' && v[len - 1] == '"') {
            ok = 1;
            for (int i = 1; i < len - 1; i++) { if (v[i] == '"' && v[i + 1] == '"' && i + 1 < len - 1) i++; t[n++] = v[i]; }        /* (LibreOffice does not double them) */
            t[n] = 0;
        } else {
            strcpy(t + n, v);
            fx_crit(t, n + len, '.', &q);
            ok = q.v.t == VT_NUM || q.v.t == VT_BOOL;   /* (a cell or a formula is not one) */
        }
    }
    int r = ok ? bk_rawrule(j->b, a, t, fg, bg) : -EINVAL;
    if (r == -EINVAL) zd_left(j, L_COND);
    return r == -ENOMEM ? r : 0;
}
const char *zd_part(const struct crule *k)
{
    static char t[CR_TEXT];
    int n = k->q.wild && k->q.op == OP_EQ ? k->q.v.len : 0;
    if (n < 3 || k->q.v.s[0] != '*' || k->q.v.s[n - 1] != '*') return 0;
    memcpy(t, k->q.v.s + 1, (size_t)n - 2);
    t[n - 2] = 0;
    return t[zd_span(t, "*?~", 0)] ? 0 : t;
}
void zo_rule(struct zout *o, const struct crule *k, int ods)
{
    static const char *const ops[] = { "=", "<>", "<", ">", "<=", ">=" };
    const char *p = zd_part(k);
    if (ods) zo_esc(o, p ? "contains-text(" : k->q.op == OP_NE ? "!=" : ops[k->q.op - OP_EQ], p ? 14 : k->q.op == OP_NE || k->q.op > OP_GT ? 2 : 1, 1);
    if (!p && k->q.v.t != VT_STR && k->q.v.t != VT_EMPTY) {
        const char *s = k->t + zd_span(k->t, "<>=", 1);
        zo_esc(o, s, (int)strlen(s), 1);
    } else {
        const char *s = p ? p : k->q.v.t == VT_STR ? k->q.v.s : "";
        int n = p ? (int)strlen(p) : k->q.v.t == VT_STR ? k->q.v.len : 0;
        zo_s(o, "&quot;");
        for (int i = 0; i < n; ) { int e = i; while (e < n && s[e] != '"') e++; zo_esc(o, s + i, e - i, 1); if (e < n) zo_s(o, "&quot;&quot;"); i = e + 1; }
        zo_s(o, "&quot;");
    }
    if (p && ods) zo_s(o, ")");
}

/* ================================================================ filters */
struct sheet *zd_filter(struct filejob *j, int sh, const struct area *a)
{
    struct sheet *h = j->b->sh[sh];
    if (h->flt || a->r1 <= a->r0 || !(h->flt = calloc(1, sizeof *h->flt))) return 0;
    h->flt->r0 = a->r0; h->flt->c0 = a->c0; h->flt->r1 = a->r1; h->flt->c1 = a->c1;
    return h;
}
int zd_fcol(struct sheet *h, int at, int kind, int both, int top, int n, const struct sb *t)
{
    struct filter *f = h->flt;
    if (!f || at < 0 || at > f->c1 - f->c0 || fl_col(f, f->c0 + at) || n < 0 || n > 65535 || (kind == FK_COND && (n < 1 || n > 2))) return 0;
    int len = kind == FK_TOP ? 0 : t->n;
    struct fcol *c = malloc(sizeof *c + (size_t)len), **p = &f->col;
    if (!c) return -ENOMEM;
    *c = (struct fcol){ 0, (u16)(f->c0 + at), (u8)kind, (u8)(kind == FK_COND && (both || n < 2)), (u8)top, (u16)n, len };
    if (len) memcpy(c->t, t->p, (size_t)len);
    while (*p) p = &(*p)->next;
    *p = c;
    return 0;
}
int zd_crit(const char *s, char *t, int cap)
{
    struct crit q;
    fx_crit(s, (int)strlen(s), '.', &q);
    if (q.v.t == VT_NUM) dec_text(&q.v.d, 15, '.', t);
    else snprintf(t, (size_t)cap, "%s", q.v.t == VT_STR ? q.v.s : q.v.t == VT_BOOL ? q.v.i ? "TRUE" : "FALSE" : q.v.t == VT_ERR ? fx_errname[q.v.i] : "");
    return q.op;
}

/* ================================================================ charts */
void zc_begin(struct zchart *z, struct zform *f, int sh)
{
    memset(z, 0, (size_t)((char *)z->code - (char *)z));
    z->f = f;
    z->sh = sh;
    z->len = 13;                        /* (its place comes last) */
}
int zc_ref(struct zchart *z, const char *t, struct area *a)     /* a reference as a formula has it: one area -> 1 */
{
    int n = t ? zf_compile(z->f, t, z->sh) : 0;
    return n && n == fx_toklen(z->f->code) && z->f->code[0] >= OP_REF && z->f->code[0] <= OP_AREA && fx_area(z->f->code, z->sh, a);
}
/* a part of a series, in their order: its name (a reference, or a text: lit), its labels, its values; t 0: none */
void zc_part(struct zchart *z, int k, const char *t, int lit)
{
    struct area a;
    u8 *p = z->code + z->len;
    if (z->len > CH_CODE - 300 || z->nser >= CH_SERIES) { z->bad = 1; return; }
    if (t && !lit && zc_ref(z, t, &a)) z->len += ch_ref(p, z->sh, &a);
    else if (t && lit && !k) { int n = (int)strlen(t) < 255 ? (int)strlen(t) : 255; p[0] = OP_STR; p[1] = (u8)n; memcpy(p + 2, t, (size_t)n); z->len += 2 + n; }
    else if (k == 2 || t) z->bad = 1;
    else { p[0] = OP_MISS; z->len++; }
    z->nser += k == 2;
}
/* -> 0, -ENOMEM; one that cannot be drawn here is left out, and said */
int zc_end(struct zchart *z, const struct area *place, const char *title)
{
    struct filejob *j = z->f->j;
    struct area a = *place;
    if (a.r1 >= FX_ROWS) a.r1 = FX_ROWS - 1;
    if (a.c1 >= FX_COLS) a.c1 = FX_COLS - 1;
    if (a.r1 <= a.r0) { if (a.r0) a.r0 = a.r1 - 1; else a.r1 = 1; }
    a.sh = z->sh;
    if (a.r0 < 0 || a.c0 < 0 || a.c1 < a.c0) z->bad = 1;
    if (!z->bad) ch_ref(z->code, z->sh, &a);
    if (z->bad || !z->kind || ch_check(z->code, z->len, z->nser, j->b->nsh)) { zd_left(j, L_CHART); return 0; }
    struct chart *c = ch_new(z->kind, z->flags, title ? title : "", title ? (int)strlen(title) : 0, z->code, z->len, z->nser);
    if (c) for (int i = 0; i < c->tlen; i++) if (c->d[i] < ' ') c->d[i] = ' ';
    int r = c ? bk_rawchart(j->b->sh[z->sh], c) : -ENOMEM;
    if (r == -E2BIG) { zd_left(j, L_CHART); r = 0; }
    return r;
}
int zc_points(const struct book *b, int sh, const u8 *tok)
{
    struct area a;
    int rows, cols;
    if (!fx_area(tok, sh, &a)) return 0;
    bk_extent(b, a.sh, &rows, &cols);
    if (a.r1 >= rows) a.r1 = rows - 1;
    if (a.c1 >= cols) a.c1 = cols - 1;
    if (a.r1 < a.r0 || a.c1 < a.c0) return 0;
    rows = a.r1 - a.r0 + 1;
    cols = a.c1 - a.c0 + 1;
    return rows > 200 || cols > 200 || rows * cols > 200 ? 200 : rows * cols;
}
/* a series' reference for the file: 'a sheet'!$A$1:$A$7, or ods: 'a sheet'.A1:'a sheet'.A7 */
void zc_out(struct zout *o, const struct book *b, int sh, const u8 *tok, int ods)
{
    struct area a;
    if (!fx_area(tok, sh, &a)) { zo_s(o, "#REF!"); return; }
    for (int k = 0; k < (tok[0] == OP_AREA ? 2 : 1); k++) {
        char t[16];
        int r = k ? a.r1 : a.r0;
        if (k) zo_s(o, ":");
        if (!k || ods) {
            zo_s(o, "'");
            for (const char *p = b->sh[a.sh]->name; *p; p++) { if (*p == '\'') zo_s(o, "'"); zo_esc(o, p, 1, 0); }
            zo_s(o, ods ? "'." : "'!");
        }
        fx_colname(k ? a.c1 : a.c0, t);
        if (!ods) zo_s(o, "$");
        zo_s(o, t);
        zo_d(o, ods ? "" : "$", r + 1, "");
    }
}

/* ================================================================ formulas */
int zf_init(struct zform *f, struct filejob *j)
{
    memset(f, 0, sizeof *f);
    f->j = j;
    return (f->code = malloc(FX_CODE)) ? 0 : -ENOMEM;
}
void zf_free(struct zform *f)
{
    for (int i = 0; i < f->nnm; i++) { free(f->nm[i].name); free(f->nm[i].text); }
    for (int i = 0; i < f->nfull; i++) free(f->full[i]);
    free(f->nm);
    free(f->full);
    free(f->code);
    sb_free(&f->t);
    sb_free(&f->u);
    sb_free(&f->q);
}
static int pure(struct zform *f, struct zname *k);
int zf_name(struct zform *f, const char *name, const char *text, int sheet)
{
    if (f->nnm >= 5000 || strlen(name) > 255) return 0;
    if (zd_grow(&f->nm, f->nnm, sizeof *f->nm)) return -ENOMEM;
    struct zname *k = &f->nm[f->nnm];
    k->name = strdup(name);
    k->text = strdup(text);
    k->sheet = sheet;
    k->ok = -1;
    k->kept = 0;
    f->nnm++;
    if (!k->name || !k->text) return -ENOMEM;
    struct area a;                      /* cells of a sheet, named everywhere: the document has the name too */
    if (sheet >= 0 || pure(f, k) != 1 || f->code[0] < OP_REF || f->code[0] > OP_AREA || !fx_area(f->code, 0, &a)) return 0;
    int r = bk_rawname(f->j->b, name, &a);
    k->kept = !r;
    return r == -ENOMEM ? r : 0;
}
int zf_sheet(struct zform *f, int sh, const char *name)
{
    struct book *b = f->j->b;
    char t[32];
    int n = 0, other = 0;
    for (const char *p = name; *p; p++) {       /* (31 bytes here, 31 characters in Excel) */
        int c = (u8)*p, k = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (n + k > 31) { other = 1; break; }
        if (c < ' ' || c == '!' || c == '[' || c == ']') { c = '_'; other = 1; }
        t[n++] = (char)c;
        while (--k && p[1]) t[n++] = *++p;
    }
    if (!n) { t[n++] = '_'; other = 1; }
    t[n] = 0;
    for (int i = 2, had; (had = bk_sheet_find(b, t, n)) >= 0 && had != sh && i < 1000; i++) {   /* two alike now */
        char u[8];
        int k = snprintf(u, sizeof u, "~%d", i), at = n + k > 31 ? 31 - k : n;
        while (at && ((u8)t[at] & 0xC0) == 0x80) at--;
        strcpy(t + at, u);
        n = at + k;
        other = 1;
    }
    int r = sh < b->nsh ? bk_rename(b, sh, t) : bk_sheet_add(b, t, sh);
    if (r < 0) { b->err = 0; return r; }
    if (other) {
        while (f->nfull <= sh) { if (zd_grow(&f->full, f->nfull, sizeof *f->full)) return -ENOMEM; f->full[f->nfull++] = 0; }
        free(f->full[sh]);
        f->full[sh] = strdup(name);
        zd_left(f->j, L_SHEETS);
    }
    return 0;
}
static int wordc(int c) { return isl(c) || isd(c) || c == '_' || c == '.' || c >= 0x80 || c == '\\'; }
static void put_sheet(struct zform *f, struct sb *o, const char *s, int n)      /* a sheet's name (not quoted) and ! */
{
    int sh = -1;
    for (int i = 0; i < f->nfull && sh < 0; i++) if (f->full[i] && (int)strlen(f->full[i]) == n && same(f->full[i], s, n)) sh = i;
    if (sh >= 0) { s = f->j->b->sh[sh]->name; n = (int)strlen(s); }
    sb_c(o, '\'');
    for (int i = 0; i < n; i++) { if (s[i] == '\'') sb_c(o, '\''); sb_c(o, s[i]); }
    sb_puts(o, "'!");
}
/* a name's own text can stand in a formula anywhere: one value, its cells named with $ -> 1 */
static int pure(struct zform *f, struct zname *k)
{
    if (k->ok >= 0) return k->ok;
    int vol, n;
    k->ok = 0;
    sb_zero(&f->u);
    for (const char *p = k->text; *p; ) {       /* (its sheets' names as ours) */
        if (*p == '"') { const char *q = p++; while (*p && *p != '"') p++; p += *p == '"'; sb_put(&f->u, q, (int)(p - q)); continue; }
        if (*p == '\'') {               /* 'a sheet''s name'! */
            f->q.n = 0;
            for (p++; *p && (*p != '\'' || p[1] == '\''); p++) { if (*p == '\'') p++; sb_c(&f->q, *p); }
            if (*p != '\'' || p[1] != '!' || f->q.err) return 0;
            p += 2;
            put_sheet(f, &f->u, f->q.p ? f->q.p : "", f->q.n);
            continue;
        }
        if (wordc((u8)*p)) {
            const char *q = p, *e;
            for (e = q; wordc((u8)*e); e++) ;
            p = e;
            if (*p == '!') { put_sheet(f, &f->u, q, (int)(e - q)); p++; }
            else sb_put(&f->u, q, (int)(e - q));
            continue;
        }
        sb_c(&f->u, *p++);
    }
    if (f->u.err || (n = fx_compile(f->j->b, f->u.p, f->code, FX_CODE, &vol)) <= 0 || f->u.n > 400) return 0;
    for (int i = 0; i < n; i += fx_toklen(f->code + i)) {
        const u8 *t = f->code + i;
        if (t[0] == OP_NAME || t[0] == OP_XFN) return 0;
        if (t[0] < OP_REF || t[0] > OP_AREA) continue;
        unsigned both = FXR_CABS | FXR_RABS, a = gu16(t + 1), b = t[0] == OP_AREA ? gu16(t + 7) : a;
        if (!t[3]) return 0;                    /* (no sheet said: whose cells?) */
        if ((a & b & both) == both) continue;
        if (t[0] == OP_AREA && (a & b & FXR_CABS) && gu32(t + 9) == FX_ROWS - 1) continue;       /* $A:$B */
        if (t[0] == OP_AREA && (a & b & FXR_RABS) && (b & FXR_COL) == FX_COLS - 1) continue;
        return 0;
    }
    free(k->text);
    if (!(k->text = strdup(f->u.p))) { k->text = strdup(""); return 0; }
    return k->ok = fx_toklen(f->code) == n ? 1 : 2;     /* (2: more than one part, it gets brackets) */
}
FAST int zf_compile(struct zform *f, const char *t, int sh)
{
    static const char *const pre[] = { "_xlfn.", "_xlws.", "_xludf.", "COM.MICROSOFT.", "ORG.LIBREOFFICE.", "ORG.OPENOFFICE.", "LEGACY." };
    struct sb *o = &f->t;
    const char *a = t;
    if (!f->nnm && !f->nfull) while (*a && *a != '\'' && *a != '_' && *a != '!' && *a != '{' && !(*a & 0x80) && !(*a == '.' && isl(a[1]))) a++;
    else while (*a) a++;
    if (!*a && !f->nnm && !f->nfull && a - t <= FX_TEXT) goto plain;    /* (nothing in it to change: most formulas) */
    if (strlen(t) > 4 * FX_TEXT) return 0;
    sb_zero(o);
    for (const char *p = t; *p && o->n <= 2 * FX_TEXT; ) {
        int c = (u8)*p;
        if (c == '"') {
            const char *q = p++;
            while (*p && *p != '"') p++;
            p += *p == '"';
            sb_put(o, q, (int)(p - q));
            continue;
        }
        if (c == '\'') {                /* 'a sheet''s name'! */
            f->u.n = 0;
            for (p++; *p && (*p != '\'' || p[1] == '\''); p++) { if (*p == '\'') p++; sb_c(&f->u, *p); }
            if (*p != '\'' || p[1] != '!') return 0;
            p += 2;
            put_sheet(f, o, f->u.p ? f->u.p : "", f->u.n);
            continue;
        }
        if (isl(c) || c == '_' || c >= 0x80 || c == '\\') {
            if (c == '_' || c == 'C' || c == 'O' || c == 'L') for (int i = 0; i < 7; i++) { if (low((u8)p[1]) != low((u8)pre[i][1])) continue; int k = (int)strlen(pre[i]); if (same(p, pre[i], k)) { p += k; i = -1; } }
            const char *q = p, *e;
            while (wordc((u8)*p)) p++;
            if (p == q) continue;
            for (e = p; *e == ' '; e++) ;
            if (*p == '!') { put_sheet(f, o, q, (int)(p - q)); p++; continue; }
            struct zname *hit = 0;
            if (*e != '(' && *p != '$' && (q == t || (q[-1] != '$' && q[-1] != '!')))
                for (int i = 0; i < f->nnm; i++) {
                    struct zname *k = &f->nm[i];
                    if ((k->sheet == sh || (k->sheet < 0 && !hit)) && (int)strlen(k->name) == p - q && same(k->name, q, (int)(p - q))) hit = k;
                }
            if (hit) {
                if (!pure(f, hit)) return 0;
                if (hit->ok > 1) sb_puts(o, "(");
                sb_puts(o, hit->text);
                if (hit->ok > 1) sb_puts(o, ")");
                if (!hit->kept) zd_left(f->j, L_NAME);
                continue;
            }
            sb_put(o, q, (int)(p - q));
            continue;
        }
        sb_c(o, c);
        p++;
    }
    if (o->err || f->u.err) return 0;
    t = o->p;
plain: ;
    int vol, n = fx_compile(f->j->b, t, f->code, FX_CODE, &vol);
    if (n <= 0) return 0;
    for (int i = 0; i < n; i += fx_toklen(f->code + i)) if (f->code[i] == OP_NAME || f->code[i] == OP_XFN) return 0;
    return n;
}
void zf_out(const char *t, struct sb *o, int ods)
{
    static const char *const newer[] = { "IFNA", "XOR", "IFS", "SWITCH", "CONCAT", "TEXTJOIN", "XLOOKUP", "MAXIFS", "MINIFS",
        "ISOWEEKNUM", "DAYS", "BASE", "DECIMAL", "ARABIC", "BITAND", "BITOR", "BITXOR", "BITLSHIFT", "BITRSHIFT" };     /* (from 2: LibreOffice's by Excel's name, to MINIFS) */
    int in = 0;                         /* inside a list's { } */
    sb_zero(o);
    for (const char *p = t; *p; ) {
        int c = (u8)*p, k = 0;
        const char *q = p;
        struct area a;
        if (c == '"') {
            for (p++; *p && *p != '"'; p++) ;
            p += *p == '"';
            sb_put(o, q, (int)(p - q));
            continue;
        }
        int sheet = 0;                  /* the length of a sheet's name before ! */
        if (c == '\'') {
            for (p++; *p && (*p != '\'' || p[1] == '\''); p++) if (*p == '\'') p++;
            p += *p == '\'';
            sheet = (int)(p - q);
        } else if (wordc(c)) {
            while (wordc((u8)*p)) p++;
            if (*p == '!') sheet = (int)(p - q);
            else if (*p == '(') {
                int i = 0, n = (int)(p - q);
                const int all = (int)(sizeof newer / sizeof *newer);
                while (i < all && ((int)strlen(newer[i]) != n || memcmp(newer[i], q, (size_t)n))) i++;
                for (int k = 0; k < n; k++) if (q[k] == '.') i = 2;           /* (STDEV.S: all of those are newer) */
                if (i < all && (!ods || (i >= 2 && i < 9))) sb_puts(o, ods ? "COM.MICROSOFT." : "_xlfn.");
                static const char *const legacy[] = { "NORMSDIST", "NORMSINV", "CHIDIST", "CHIINV", "FDIST", "FINV" };
                for (i = 0; ods && i < 6; i++) if ((int)strlen(legacy[i]) == n && !memcmp(legacy[i], q, (size_t)n)) sb_puts(o, "LEGACY.");
                sb_put(o, q, n);
                continue;
            }
        }
        if (!ods) { if (sheet) p = q + sheet; else if (p == q) p++; sb_put(o, q, (int)(p - q)); continue; }
        if (sheet) p = q + sheet + 1;
        else p = q;
        if ((sheet || wordc(c) || c == '$') && (k = fx_parse_area(p, (int)strlen(p), &a)) > 0) {
            sb_c(o, '[');
            if (sheet) { sb_c(o, '$'); sb_put(o, q, sheet); }
            sb_c(o, '.');
            for (int i = 0; i < k; i++) { sb_c(o, p[i]); if (p[i] == ':') sb_c(o, '.'); }
            sb_c(o, ']');
            p += k;
            continue;
        }
        if (sheet) {                    /* Data!#REF! */
            sb_puts(o, "[.#REF!]");
            if (!strncmp(p, "#REF!", 5)) p += 5;
            continue;
        }
        if (wordc(c)) { while (wordc((u8)*p)) p++; sb_put(o, q, (int)(p - q)); continue; }
        if (c == '{' || c == '}') in = c == '{';
        sb_c(o, c == ',' ? ';' : in && c == ';' ? '|' : c);
        p++;
    }
}
int zd_names_out(struct filejob *j, char (**old)[32])
{
    struct book *b = j->b;
    if (!(*old = malloc((size_t)b->nsh * 32))) return -ENOMEM;
    for (int i = 0; i < b->nsh; i++) memcpy((*old)[i], b->sh[i]->name, 32);
    for (int i = 0; i < b->nsh; i++) {
        char *s = b->sh[i]->name;
        int other = 0, n = (int)strlen(s);
        for (int k = 0; k < n; k++) if (strchr(":\\/?*", s[k]) || (s[k] == '\'' && (!k || k == n - 1))) { s[k] = '_'; other = 1; }
        for (int t = 2; other && t < 1000; t++) {
            int twin = 0;
            for (int k = 0; k < b->nsh; k++) if (k != i && samez(b->sh[k]->name, s)) twin = 1;
            if (!twin) break;
            snprintf(s + (n > 27 ? 27 : n), 5, "~%d", t);
        }
        if (other) zd_left(j, L_SHEETS);
    }
    return 0;
}
void zd_names_back(struct filejob *j, char (*old)[32])
{
    for (int i = 0; old && i < j->b->nsh; i++) memcpy(j->b->sh[i]->name, old[i], 32);
    free(old);
}

/* ================================================================ writing: the zip file */
static void raw(struct zout *o, const void *p, unsigned n)
{
    const char *q = p;
    while (n && !o->err) {
        int r = sys_write(o->fd, q, n);
        if (r <= 0) { o->err = r ? r : -ENOSPC; return; }
        q += r;
        n -= (unsigned)r;
        o->at += (unsigned)r;
    }
}
static int packed(void *ctx, const void *p, unsigned n) { struct zout *o = ctx; o->packed += n; raw(o, p, n); return o->err; }
static u8 *le(u8 *p, unsigned v, int n) { while (n--) { *p++ = (u8)v; v >>= 8; } return p; }
int zo_open(struct zout *o, struct filejob *j)
{
    memset(o, 0, sizeof *o);
    o->j = j;
    o->fd = iff_open(j->path, o->real, o->tmp);
    return o->fd < 0 ? o->err = o->fd : 0;
}
static u8 *header(struct zout *o, u8 *p, int n)         /* what both headers of a member have */
{
    p = le(p, 20, 2);                   /* version 2.0 */
    p = le(p, 0x800, 2);                /* names in UTF-8 */
    p = le(p, o->stored ? 0 : 8, 2);
    p = le(p, 0, 2);
    p = le(p, 0x5C21, 2);               /* 2026-01-01: a document's own date is the file's */
    p = le(p, o->crc, 4);
    p = le(p, o->packed, 4);
    p = le(p, o->size, 4);
    p = le(p, (unsigned)n, 2);
    return le(p, 0, 2);
}
static char mname[80];
void zo_begin(struct zout *o, const char *name, int stored)
{
    u8 h[30];
    int n = (int)strlen(name);
    snprintf(mname, sizeof mname, "%s", name);
    o->crc = o->size = o->packed = 0;
    o->stored = stored;
    o->head = o->at;
    o->bn = 0;
    header(o, le(h, 0x04034B50, 4), n);
    raw(o, h, 30);
    raw(o, name, (unsigned)n);
    if (!stored && !o->err && !(o->z = zdefl_new(ZDEFL_DEFAULT, packed, o))) o->err = -ENOMEM;
}
static void drain(struct zout *o)
{
    if (o->err) o->bn = 0;
    if (!o->bn) return;
    o->crc = zdefl_crc(o->crc, o->b, (unsigned)o->bn);
    o->size += (unsigned)o->bn;
    if (o->stored) packed(o, o->b, (unsigned)o->bn);
    else { int r = zdefl_write(o->z, o->b, (unsigned)o->bn); if (r < 0 && !o->err) o->err = r; }
    o->bn = 0;
}
void zo_end(struct zout *o)
{
    u8 h[64], *p;
    int n = (int)strlen(mname);
    drain(o);
    if (o->z) { int r = o->err ? 0 : zdefl_finish(o->z); if (r < 0 && !o->err) o->err = r; zdefl_free(o->z); o->z = 0; }
    if (o->err) return;
    unsigned at = o->at;                /* the sizes into its header */
    if (sys_lseek(o->fd, (int)o->head + 4, 0) < 0) { o->err = -EIO; return; }
    p = header(o, h, n);
    raw(o, h, (unsigned)(p - h));
    if (sys_lseek(o->fd, (int)at, 0) < 0) { o->err = -EIO; return; }
    o->at = at;
    p = le(h, 0x02014B50, 4);
    p = le(p, 20, 2);
    p = header(o, p, n);
    p = le(p, 0, 2);                    /* no comment, the first disk, no attributes */
    p = le(p, 0, 4);
    p = le(p, 0, 4);
    p = le(p, o->head, 4);
    sb_put(&o->dir, (char *)h, (int)(p - h));
    sb_put(&o->dir, mname, n);
    if (o->dir.err) o->err = -ENOMEM;
    o->n++;
}
int zo_close(struct zout *o)
{
    u8 h[22], *p;
    if (o->fd < 0) return o->err;
    unsigned at = o->at;
    if (o->z) { zdefl_free(o->z); o->z = 0; }
    if (!o->err && o->dir.p) raw(o, o->dir.p, (unsigned)o->dir.n);
    p = le(h, 0x06054B50, 4);
    p = le(p, 0, 4);
    p = le(p, (unsigned)o->n, 2);
    p = le(p, (unsigned)o->n, 2);
    p = le(p, (unsigned)o->dir.n, 4);
    p = le(p, at, 4);
    le(p, 0, 2);
    raw(o, h, 22);
    sb_free(&o->dir);
    int r = sys_close(o->fd);
    if (r < 0 && !o->err) o->err = r;
    if (!o->err) o->err = sys_rename(o->tmp, o->real);
    if (o->err > 0) o->err = 0;
    if (o->err) sys_unlink(o->tmp);
    return o->err;
}
FAST void zo_put(struct zout *o, const char *t, int n)
{
    if (n < (int)sizeof o->b - o->bn) {
        char *d = o->b + o->bn;
        o->bn += n;
        while (n-- > 0) *d++ = *t++;
        return;
    }
    while (n > 0) {
        int k = (int)sizeof o->b - o->bn;
        if (k > n) k = n;
        memcpy(o->b + o->bn, t, (size_t)k);
        o->bn += k;
        t += k;
        n -= k;
        if (o->bn == (int)sizeof o->b) drain(o);
    }
}
void zo_s(struct zout *o, const char *t) { zo_put(o, t, (int)strlen(t)); }
void zo_3(struct zout *o, const char *a, const char *b, const char *c) { zo_s(o, a); zo_s(o, b); zo_s(o, c); }
void zo_d(struct zout *o, const char *a, int v, const char *c)
{
    char t[12];
    int k = 11;
    t[k] = 0;
    do t[--k] = (char)('0' + v % 10); while ((v /= 10) > 0);
    zo_3(o, a, t + k, c);
}
void zo_f(struct zout *o, const char *fmt, ...)
{
    char t[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    zo_s(o, t);
}
FAST void zo_esc(struct zout *o, const char *t, int n, int xls)
{
    int a = 0;
    for (int i = 0; i < n; i++) {
        int c = (u8)t[i];
        if (c > '>' && c != '_') continue;
        const char *w = c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '"' ? "&quot;" : c == '\n' ? "&#10;" : c == '\t' ? "&#9;" : 0;
        int esc = xls && c == '_' && i + 6 < n && t[i + 1] == 'x' && t[i + 6] == '_';   /* (a text that looks like one) */
        if (!w && c >= ' ' && !esc) continue;
        zo_put(o, t + a, i - a);
        a = i + 1;
        if (w) zo_s(o, w);
        else if (xls) zo_f(o, "_x%04X_", c);
    }
    zo_put(o, t + a, n - a);
}

/* ================================================================ a sheet row by row */
/* The columns that hold anything wait in a heap, each under its next block of CHUNK rows with something in it; a
 * block's columns are taken off the top in order and put back under their next block. So a sheet costs what it
 * holds: the blocks that exist, whatever its extent (audit 2026-12-24, desktop-10: every block of 32 rows walked
 * every column up to the last one, so one cell at XFD1048576 was 537 million steps, twice, at every Save as .xlsx or
 * .ods: minutes on a 68030 with no way out). */
unsigned wk_steps;
static int wk_less(const struct wkcol *a, const struct wkcol *b) { return a->t < b->t || (a->t == b->t && a->c < b->c); }
static void wk_down(struct walk *w, int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < w->hn && wk_less(&w->h[l], &w->h[m])) m = l;
        if (r < w->hn && wk_less(&w->h[r], &w->h[m])) m = r;
        if (m == i) return;
        struct wkcol x = w->h[i]; w->h[i] = w->h[m]; w->h[m] = x;
        i = m;
        wk_steps++;
    }
}
static int wk_next(const struct sheet *s, int c, int t)     /* column c's first block from t on that is there, -1 */
{
    for (; t < s->col[c].n; t++, wk_steps++) if (s->col[c].ch[t]) return t;
    return -1;
}
int wk_open(struct walk *w, struct book *b, int sh)
{
    memset(w, 0, sizeof *w);
    w->b = b;
    w->sh = sh;
    bk_extent(b, sh, &w->rows, &w->cols);
    w->row = -1;
    const struct sheet *s = b->sh[sh];
    int live = 0;
    for (int c = 0; c < w->cols && c < s->ncol; c++) live += s->col[c].n > 0;
    w->c = malloc((size_t)(live + 1) * sizeof *w->c);
    w->h = malloc((size_t)(live + 1) * sizeof *w->h);
    if (!w->c || !w->h) { free(w->c); free(w->h); w->c = 0; w->h = 0; return -ENOMEM; }
    for (int c = 0; c < w->cols && c < s->ncol; c++) {
        int t = s->col[c].n > 0 ? wk_next(s, c, 0) : -1;
        if (t >= 0) w->h[w->hn++] = (struct wkcol){ t, c };
    }
    for (int i = w->hn / 2 - 1; i >= 0; i--) wk_down(w, i);
    return 0;
}
void wk_close(struct walk *w) { free(w->c); free(w->h); }
static int something(const struct cell *k) { return k && (k->v.t != VT_EMPTY || k->f || k->style); }
int wk_row(struct walk *w)
{
    const struct sheet *s = w->b->sh[w->sh];
    for (w->row++; w->row < w->rows; w->row++) {
        int t = w->row / CHUNK;
        if (!(w->row % CHUNK)) {        /* the columns that have anything in these 32 rows: the heap's top */
            w->n = 0;
            if (!w->hn) { w->row = w->rows; break; }
            if (w->h[0].t > t) { w->row = w->h[0].t * CHUNK - 1; continue; }    /* (to the next block there is) */
            while (w->hn && w->h[0].t <= t) {
                int c = w->h[0].c, nt = wk_next(s, c, t + 1);
                if (w->h[0].t == t) w->c[w->n++] = c;
                if (nt >= 0) w->h[0].t = nt; else w->h[0] = w->h[--w->hn];
                wk_down(w, 0);
                wk_steps++;
            }
            if (!w->n) { w->row |= CHUNK - 1; continue; }
        }
        for (w->i = 0; w->i < w->n; w->i++, wk_steps++) if (something(bk_cell(w->b, w->sh, w->row, w->c[w->i]))) return w->row;
    }
    return -1;
}
const struct cell *wk_cell(struct walk *w, int *c)
{
    while (w->i < w->n) {
        const struct cell *k = bk_cell(w->b, w->sh, w->row, *c = w->c[w->i++]);
        if (something(k)) return k;
    }
    return 0;
}

/* ================================================================ the part */
static int files(struct filejob *j)
{
    j->why[0] = j->words[0] = 0;
    j->left = 0;
    j->nformula = j->calc = 0;
    int r;
    if (j->write) {
        char (*old)[32] = 0, point = j->b->point;
        r = zd_names_out(j, &old);
        j->b->point = '.';
        if (!r) r = j->kind == ZD_ODS ? ods_write(j) : xlsx_write(j);
        j->b->point = point;
        zd_names_back(j, old);
        if (r) fail(j, r, r == -ENOMEM ? "not enough memory" : zstrerror(r) ? zstrerror(r) : "not written");
    } else {
        if (!(j->b = bk_new())) return fail(j, -ENOMEM, "not enough memory");
        r = j->kind == ZD_ODS ? ods_read(j) : xlsx_read(j);
        if (!r) {
            struct book *b = j->b;
            bk_forget(b);
            b->err = 0;
            bk_settled(b);
            bk_reindex(b);
            b->edits = b->saved = 0;
            if (b->err) r = b->err;
        }
        if (r) {
            fail(j, r, r == -ENOMEM ? "not enough memory for this document" : "damaged");
            bk_free(j->b);
            j->b = 0;
        }
    }
    say_left(j);
    return r;
}
file_fn office_files_start(void);
file_fn office_files_start(void) { return files; }
