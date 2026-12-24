/* SPDX-License-Identifier: GPL-2.0-only */
/* What the readers and writers of other programs' documents share (zdocint.h), and the part's entry. The zip file is
 * read by Ahiru's reader (zenith-archive's too) a piece at a time, its XML goes through yxml as it is unpacked: a
 * document is never in memory twice. */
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
static const char *const words[L_N] = { "charts", "pictures", "comments", "merged cells (shown apart)", "colours by conditions",
    "lists and rules for what is typed", "filters", "pivot tables", "links", "lines broken within cells", "fonts and text sizes",
    "row heights", "hiding (all is shown)", "macros", "protection", "looks of parts of a text", "some number formats", "kinds of lines and grounds",
    "formulas Sheet cannot compute (their values kept)", "names for cells (formulas name the cells)", "looks of whole rows and columns",
    "placing in the cell's height, indents, turned text", "page setup", "struck-out, raised and lowered text", "the ends of very long texts",
    "cells outside a sheet", "some sheets' names (changed)", "tables' own looks" };
void zd_left(struct filejob *j, int l) { j->left |= 1u << l; }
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
    if (z->j->step && pct >= z->pct + 5) { z->pct = pct; z->j->step(pct > 99 ? 99 : pct); }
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
const char *xa(const struct xml *x, const char *name)
{
    if (x->a.err) return 0;
    for (int i = 0; i < x->na; i++) if (!strcmp(x->a.p + x->at[i][0], name)) return x->a.p + x->at[i][1];
    return 0;
}
int xa_int(const struct xml *x, const char *name, int none)
{
    const char *s = xa(x, name);
    int v = 0, neg = 0;
    if (!s || !*s) return none;
    if (*s == '-') { neg = 1; s++; }
    for (; isd((u8)*s); s++) if (v < 200000000) v = v * 10 + *s - '0';
    return neg ? -v : v;
}
int xa_on(const struct xml *x, const char *name, int none)
{
    const char *s = xa(x, name);
    return s ? *s == '1' || low(*s) == 't' || samez(s, "on") : none;
}
static const char *bare(const struct xml *x, const char *s)
{
    const char *c = x->strip ? strrchr(s, ':') : 0;
    return c ? c + 1 : s;
}
static void tell(struct xml *x)         /* the element waiting for its last attribute */
{
    if (!x->pend) return;
    x->pend = 0;
    if (x->skip && x->depth > x->skip) return;
    x->skip = 0;
    x->open(x, bare(x, x->nm[x->depth]));
}
static int feed(struct xml *x, const u8 *p, long n)
{
    for (const u8 *e = p + n; p < e && !x->err; p++) {
        int r = yxml_parse(&x->y, *p);
        if (r == YXML_OK) continue;
        switch (r) {
        case YXML_CONTENT:
            tell(x);
            if (x->to && !(x->skip && x->depth > x->skip)) sb_puts(x->to, x->y.data);
            break;
        case YXML_ELEMSTART:
            tell(x);
            if (x->depth == XDEEP) { x->err = -E2BIG; break; }
            x->nm[++x->depth] = x->y.elem;
            x->pend = 1;
            x->na = x->a.n = 0;
            break;
        case YXML_ELEMEND:
            tell(x);
            if (!(x->skip && x->depth > x->skip)) x->close(x, bare(x, x->nm[x->depth]));
            x->depth--;
            break;
        case YXML_ATTRSTART:
            x->inat = 0;
            if (x->na < XATTRS && x->a.n < 200000) {
                x->inat = 1;
                x->at[x->na][0] = x->a.n;
                sb_puts(&x->a, bare(x, x->y.attr));
                sb_c(&x->a, 0);
                x->at[x->na][1] = x->a.n;
            }
            break;
        case YXML_ATTRVAL: if (x->inat && x->a.n < 200000) sb_puts(&x->a, x->y.data); break;
        case YXML_ATTREND: if (x->inat) { sb_c(&x->a, 0); x->na++; } break;
        case YXML_PISTART: case YXML_PICONTENT: case YXML_PIEND: break;
        default: x->err = r == YXML_ESTACK ? -E2BIG : -EINVAL;
        }
        if (x->a.err || (x->to && x->to->err)) x->err = -ENOMEM;
    }
    return !x->err;
}
static int sink(void *ctx, const void *p, long n) { return feed(ctx, p, n); }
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
    yxml_init(&x->y, x->stack, sizeof x->stack);
    x->depth = x->skip = x->pend = x->na = x->err = 0;
    x->to = 0;
    x->a.n = x->a.err = 0;
    int r = zip_extract(&z->src, e, &s);
    sb_free(&x->a);
    if (x->err == -ENOMEM || r == ARC_ENOMEM) return fail(z->j, -ENOMEM, "not enough memory for this document");
    if (x->err == -E2BIG) return fail(z->j, -EINVAL, "damaged (its XML is nested too deeply)");
    if (x->err) return fail(z->j, x->err, "damaged (its XML)");
    if (r == ARC_EUNSUP) return fail(z->j, -EINVAL, "locked with a password, or packed in a way not known here");
    if (r == ARC_ECRC) return fail(z->j, -EINVAL, "damaged (a wrong check sum)");
    if (r || yxml_eof(&x->y) != YXML_OK) return fail(z->j, -EINVAL, "damaged (cut short)");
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
int zd_num(const char *s, int n, int round, struct val *v)
{
    int i = 0, err = 0, neg = 0;
    while (n && (u8)s[n - 1] <= ' ') n--;
    while (i < n && (u8)s[i] <= ' ') i++;
    if (i < n && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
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
}
int zf_name(struct zform *f, const char *name, const char *text, int sheet)
{
    if (f->nnm >= 5000 || strlen(name) > 255) return 0;
    if (zd_grow(&f->nm, f->nnm, sizeof *f->nm)) return -ENOMEM;
    struct zname *k = &f->nm[f->nnm];
    k->name = strdup(name);
    k->text = strdup(text);
    k->sheet = sheet;
    k->ok = -1;
    f->nnm++;
    return k->name && k->text ? 0 : -ENOMEM;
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
        if (*p == '\'' || wordc((u8)*p)) {
            const char *q = p + (*p == '\''), *e;
            if (*p == '\'') { for (e = q; *e && *e != '\''; e++) ; p = e + (*e == '\''); }
            else { for (e = q; wordc((u8)*e); e++) ; p = e; }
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
int zf_compile(struct zform *f, const char *t, int sh)
{
    static const char *const pre[] = { "_xlfn.", "_xlws.", "_xludf.", "COM.MICROSOFT.", "ORG.LIBREOFFICE.", "ORG.OPENOFFICE." };
    struct sb *o = &f->t;
    sb_zero(o);
    if (strlen(t) > 4 * FX_TEXT) return 0;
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
            for (int i = 0; i < 6; i++) { int k = (int)strlen(pre[i]); if (same(p, pre[i], k)) { p += k; i = -1; } }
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
                zd_left(f->j, L_NAME);
                continue;
            }
            sb_put(o, q, (int)(p - q));
            continue;
        }
        sb_c(o, c);
        p++;
    }
    if (o->err || f->u.err) return 0;
    int vol, n = fx_compile(f->j->b, o->p, f->code, FX_CODE, &vol);
    if (n <= 0) return 0;
    for (int i = 0; i < n; i += fx_toklen(f->code + i)) if (f->code[i] == OP_NAME || f->code[i] == OP_XFN) return 0;
    return n;
}
void zf_out(const char *t, struct sb *o, int ods)
{
    static const char *const newer[] = { "IFNA", "XOR", "IFS", "SWITCH", "CONCAT", "TEXTJOIN", "XLOOKUP", "ISOWEEKNUM", "DAYS" };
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
                while (i < 9 && ((int)strlen(newer[i]) != n || memcmp(newer[i], q, (size_t)n))) i++;
                if (i < 9 && (!ods || (i >= 2 && i < 7))) sb_puts(o, ods ? "COM.MICROSOFT." : "_xlfn.");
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
        sb_c(o, c == ',' ? ';' : c);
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
    char t[260];
    memset(o, 0, sizeof *o);
    o->j = j;
    if (snprintf(t, sizeof t, "%s.new", j->path) >= (int)sizeof t) return o->err = -ENAMETOOLONG;
    o->fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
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
    char t[260];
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
    snprintf(t, sizeof t, "%s.new", o->j->path);
    if (!o->err) o->err = sys_rename(t, o->j->path);
    if (o->err > 0) o->err = 0;
    if (o->err) sys_unlink(t);
    return o->err;
}
void zo_put(struct zout *o, const char *t, int n)
{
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
void zo_f(struct zout *o, const char *fmt, ...)
{
    char t[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    zo_s(o, t);
}
void zo_esc(struct zout *o, const char *t, int n, int xls)
{
    int a = 0;
    for (int i = 0; i < n; i++) {
        int c = (u8)t[i];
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
int wk_open(struct walk *w, struct book *b, int sh)
{
    memset(w, 0, sizeof *w);
    w->b = b;
    w->sh = sh;
    bk_extent(b, sh, &w->rows, &w->cols);
    w->row = -1;
    return (w->c = malloc((size_t)(w->cols + 1) * sizeof *w->c)) ? 0 : -ENOMEM;
}
void wk_close(struct walk *w) { free(w->c); }
static int something(const struct cell *k) { return k && (k->v.t != VT_EMPTY || k->f || k->style); }
int wk_row(struct walk *w)
{
    const struct sheet *s = w->b->sh[w->sh];
    for (w->row++; w->row < w->rows; w->row++) {
        int t = w->row / CHUNK;
        if (!(w->row % CHUNK)) {        /* the columns that have anything in these 32 rows */
            w->n = 0;
            for (int c = 0; c < w->cols && c < s->ncol; c++) if (t < s->col[c].n && s->col[c].ch[t]) w->c[w->n++] = c;
            if (!w->n) { w->row |= CHUNK - 1; continue; }
        }
        for (w->i = 0; w->i < w->n; w->i++) if (something(bk_cell(w->b, w->sh, w->row, w->c[w->i]))) return w->row;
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
