/* SPDX-License-Identifier: GPL-2.0-only */
/* Base's tables over the record store (zdb.h; DESIGN D127 19, docs/d127-office.md): the catalog (tables with their
 * fields, saved queries), records, indexes that are the sorted orders, queries, totals, CSV.
 *
 * The catalog is a tree of ('T' or 'Q', u32 number) -> a description. A table's records are a tree of u32 number ->
 * (u8 field, u8 ZV_*, value)...; the tree's own word is the last number given. An index is a tree of keys only: a
 * byte 0x10 (0xF0: the field is empty, so those come last), the value in a form that sorts by its bytes, the record's
 * number. A value is read as its field's kind whatever it was kept as, so a field's kind changes without a pass over
 * the records. */
#include "zdb.h"

const char *const zb_kindname[ZFK_N] = { "", "Text", "Number", "Date", "Yes or no", "Choice", "Long text", "Link", "Calculated" };
const char *const zb_opname[ZO_N] = { "", "is", "is not", "contains", "begins with", "is more than", "is less than", "is at least", "is at most", "is empty", "is not empty" };
const char *const zb_templates[3] = { "Addresses", "A record collection", "An inventory" };

#ifndef ZDB_INLINES                     /* (the tests read zdb.c and this file as one) */
static inline unsigned g16(const u8 *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline void p16(u8 *p, unsigned v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static inline unsigned g32(const u8 *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static inline void p32(u8 *p, unsigned v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
#define ckey zb_ckey
#else
#define ckey zb_ckey
#define scan zb_scan
#endif
int zb_sortmem = 1 << 20, zb_heaps;

const char *zb_why(int e)
{
    switch (e) {
    case -ENOMEM: return "not enough memory";
    case -EEXIST: return "the name is taken";
    case -E2BIG: return "too large";
    case -ENOSPC: return "no more room";
    case -EIO: return "the file is damaged, or the disk failed";
    case -EINVAL: return "not a Base file, or damaged";
    case -ENOTSUP: return "made by a later Base";
    case -EINTR: return "stopped";
    case -EFBIG: return "the file is full (2 GB)";
    case -ENOENT: return "not there";
    }
    return zstrerror(e) ? zstrerror(e) : "failed";
}

/* ================================================================ dates, texts, numbers */
int zb_day(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468 + 25569;
}
void zb_ymd(int day, int *y, int *m, int *d)
{
    int z = day - 25569 + 719468;
    if (z < 0) z = 0;
    int era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yoe + era * 400 + (*m <= 2);
}
/* a byte as it sorts and compares: no case in ASCII and Latin-1, and the Swedish order of a-ring and a-umlaut */
static inline u8 fold(u8 prev, u8 c)
{
    if (c >= 'A' && c <= 'Z') return (u8)(c + 32);
    if (prev != 0xC3 || c < 0x80) return c;
    if (c <= 0x9E && c != 0x97) c = (u8)(c + 0x20);
    return c == 0xA4 ? 0xA5 : c == 0xA5 ? 0xA4 : c;
}
static int zhas(const char *s, char c, size_t n) { for (size_t i = 0; i < n; i++) if (s[i] == c) return 1; return 0; }
static int tcmp(const char *a, int an, const char *b, int bn)
{
    u8 pa = 0, pb = 0;
    for (int i = 0; i < an && i < bn; i++) {
        u8 x = fold(pa, (u8)a[i]), y = fold(pb, (u8)b[i]);
        if (x != y) return x < y ? -1 : 1;
        pa = (u8)a[i];
        pb = (u8)b[i];
    }
    return an < bn ? -1 : an > bn;
}
static int thas(const char *h, int hn, const char *s, int n, int begins)      /* s inside h (begins: at its start) */
{
    if (!n) return 1;
    u8 first = fold(0, (u8)s[0]);
    for (int i = 0; i + n <= hn; i++) {
        if ((u8)s[0] < 0x80 && fold(0, (u8)h[i]) != first) { if (begins) break; continue; }     /* (the usual case, without a call) */
        if (!tcmp(h + i, n, s, n)) return 1;
        if (begins) break;
    }
    return 0;
}
static int numparse(const char *s, int n, struct dec *d)
{
    int neg = 0, err = 0, k;
    char point = '.';
    while (n && *s == ' ') s++, n--;
    while (n && s[n - 1] == ' ') n--;
    if (n && (*s == '-' || *s == '+')) { neg = *s == '-'; s++; n--; }
    if (!n || n > 60) return 0;
    if (zhas(s, ',', (size_t)n) && !zhas(s, '.', (size_t)n)) point = ',';
    k = dec_parse(s, n, point, d, &err);
    if (k != n || err) return 0;
    d->neg = (u8)(neg && d->m);
    d->t = 0;
    return 1;
}
static int intat(const char *s, int n, int *i, int *v)
{
    int k = *i, x = 0;
    while (k < n && s[k] >= '0' && s[k] <= '9' && k - *i < 5) x = x * 10 + s[k++] - '0';
    if (k == *i) return 0;
    *v = x;
    *i = k;
    return 1;
}
static int dateparse(const char *s, int n, int *day)
{
    static const u8 ml[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int i = 0, a, b, c, y, m, d;
    char s1;
    while (n && *s == ' ') s++, n--;
    while (n && s[n - 1] == ' ') n--;
    if (!intat(s, n, &i, &a) || i >= n) return 0;
    s1 = s[i++];
    if (!intat(s, n, &i, &b) || i >= n || s[i++] != s1 || !intat(s, n, &i, &c) || i != n) return 0;
    if (s1 == '-' && a > 31) y = a, m = b, d = c;
    else if (s1 == '/' || s1 == '.' || s1 == '-') { d = a; m = b; y = c < 70 ? 2000 + c : c < 100 ? 1900 + c : c; }
    else return 0;
    if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > ml[m - 1]) return 0;
    if (m == 2 && d == 29 && (y % 4 || (y % 100 == 0 && y % 400))) return 0;
    *day = zb_day(y, m, d);
    return 1;
}
static int boolparse(const char *s, int n, int *v)
{
    static const char *const w[] = { "no", "yes", "n", "y", "false", "true", "0", "1", "nej", "ja", "", "x" };
    while (n && *s == ' ') s++, n--;
    while (n && s[n - 1] == ' ') n--;
    for (int i = 0; i < 12; i++) if ((int)strlen(w[i]) == n && n && !tcmp(s, n, w[i], n)) { *v = i & 1; return 1; }
    return 0;
}
static int numtext(const struct zbase *b, const struct dec *d0, int places, char *o)
{
    struct dec d = *d0;
    if (places != 255) dec_round(&d, places, 0);
    int n = dec_text(&d, DEC_DIGITS, b->point, o), frac = -1;
    if (places == 255 || !places || places > 12 || zhas(o, 'E', (size_t)n)) return n;
    for (int i = 0; i < n; i++) if (o[i] == b->point) frac = n - 1 - i;
    if (frac < 0) { o[n++] = b->point; frac = 0; }
    while (frac++ < places) o[n++] = '0';
    o[n] = 0;
    return n;
}
static int datetext(int day, char *o)
{
    int y, m, d;
    zb_ymd(day, &y, &m, &d);
    return snprintf(o, 16, "%04d-%02d-%02d", y, m, d);
}

/* ================================================================ records */
static int vsize(const u8 *p, int left)        /* a value's bytes with its two in front; -1: not one */
{
    int n;
    if (left < 2) return -1;
    switch (p[1]) {
    case ZV_TEXT: if (left < 4) return -1; n = 4 + (int)g16(p + 2); break;
    case ZV_NUM: if (left < 3) return -1; n = 5 + (p[2] & 15); if ((p[2] & 15) > 8) return -1; break;
    case ZV_DATE: case ZV_LINK: n = 6; break;
    case ZV_BOOL: n = 3; break;
    default: return -1;
    }
    return n <= left ? n : -1;
}
int zr_get(const u8 *rec, int len, int fid, struct zval *v)
{
    memset(v, 0, sizeof *v);
    for (int i = 0, n; i < len; i += n) {
        const u8 *p = rec + i;
        if ((n = vsize(p, len - i)) < 0) return 0;
        if (p[0] != fid) continue;
        v->kind = p[1];
        if (p[1] == ZV_TEXT) { v->s = (const char *)p + 4; v->n = n - 4; }
        else if (p[1] == ZV_NUM) {
            v->d.neg = p[2] >> 7;
            v->d.e = (short)g16(p + 3);
            for (int k = 0; k < (p[2] & 15); k++) v->d.m = v->d.m << 8 | p[5 + k];
            if (v->d.m >= 1000000000000000000ull || v->d.e > DEC_EMAX || v->d.e < -DEC_EMAX) return v->kind = 0;
        } else if (p[1] == ZV_BOOL) v->i = p[2] != 0;
        else v->i = (int)g32(p + 2);
        return 1;
    }
    return 0;
}
int zr_set(u8 *rec, int len, int cap, int fid, const struct zval *v)
{
    int n, o = 0;
    for (int i = 0; i < len; i += n) {          /* the old one out; what cannot be read is cut off */
        if ((n = vsize(rec + i, len - i)) < 0) break;
        if (rec[i] != fid) { memmove(rec + o, rec + i, (size_t)n); o += n; }
    }
    u8 *p = rec + o;
    if (v->kind == ZV_NONE || (v->kind == ZV_TEXT && !v->n)) return o;
    if (o + 16 + (v->kind == ZV_TEXT ? v->n : 0) > cap || (v->kind == ZV_TEXT && v->n > ZB_TEXT)) return -E2BIG;
    p[0] = (u8)fid;
    p[1] = (u8)v->kind;
    if (v->kind == ZV_TEXT) { p16(p + 2, (unsigned)v->n); memcpy(p + 4, v->s, (size_t)v->n); return o + 4 + v->n; }
    if (v->kind == ZV_NUM) {
        int k = 0;
        for (unsigned long long m = v->d.m; m; m >>= 8) k++;
        p[2] = (u8)(k | (v->d.neg ? 0x80 : 0));
        p16(p + 3, (unsigned)v->d.e & 0xFFFF);
        for (int j = 0; j < k; j++) p[5 + j] = (u8)(v->d.m >> (8 * (k - 1 - j)));
        return o + 5 + k;
    }
    if (v->kind == ZV_BOOL) { p[2] = (u8)(v->i != 0); return o + 3; }
    p32(p + 2, (unsigned)v->i);
    return o + 6;
}
struct zfield *zb_field(struct ztable *t, int fid)
{
    for (int i = 0; i < t->nf; i++) if (t->f[i].id == fid) return &t->f[i];
    return 0;
}
int zb_table_find(const struct zbase *b, unsigned id)
{
    for (int i = 0; i < b->nt; i++) if (b->t[i]->id == id) return i;
    return -1;
}
static void idkey(u8 k[4], unsigned id) { p32(k, id); }
int zb_count(struct zbase *b, int t) { return bt_count(b->db, b->t[t]->root); }
int zb_read(struct zbase *b, int t, unsigned id, u8 *rec, int cap)
{
    u8 k[4];
    idkey(k, id);
    return bt_get(b->db, b->t[t]->root, k, 4, rec, cap);
}
/* a record read for a moment: in sm when it fits, else malloc's (*big, freed by the caller) -> its length */
static int readtmp(struct zbase *b, int t, unsigned id, u8 *sm, int cap, u8 **big, const u8 **rec)
{
    int n = zb_read(b, t, id, sm, cap);
    *big = 0;
    *rec = sm;
    if (n <= cap) return n;
    if (!(*big = malloc((size_t)n))) return -ENOMEM;
    *rec = *big;
    return zb_read(b, t, id, *big, n);
}
int zb_value(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, struct zval *v, char *buf, int cap)
{
    if (f->kind == ZFK_CALC) return b->calc ? b->calc(b, t, f, rec, len, v, buf, cap) : 0;
    if (!zr_get(rec, len, f->id, v)) return 0;
    switch (f->kind) {
    case ZFK_NUM:
        if (v->kind == ZV_NUM) return 1;
        if (v->kind == ZV_TEXT) { if (!numparse(v->s, v->n, &v->d)) return 0; }
        else if (v->kind == ZV_LINK) return 0;
        else dec_seti(&v->d, v->i);
        v->kind = ZV_NUM;
        return 1;
    case ZFK_DATE:
        if (v->kind == ZV_DATE) return 1;
        if (v->kind == ZV_TEXT) { if (!dateparse(v->s, v->n, &v->i)) return 0; }
        else if (v->kind == ZV_NUM) v->i = dec_trunc(&v->d);
        else return 0;
        v->kind = ZV_DATE;
        return 1;
    case ZFK_BOOL:
        if (v->kind == ZV_BOOL) return 1;
        if (v->kind == ZV_TEXT) { if (!boolparse(v->s, v->n, &v->i)) return 0; }
        else if (v->kind == ZV_NUM) v->i = v->d.m != 0;
        else return 0;
        v->kind = ZV_BOOL;
        return 1;
    case ZFK_LINK:
        return v->kind == ZV_LINK;
    default:
        if (v->kind == ZV_TEXT) return v->n > 0;
        if (cap < 48 || v->kind == ZV_LINK) return 0;
        v->n = v->kind == ZV_NUM ? numtext(b, &v->d, 255, buf) : v->kind == ZV_DATE ? datetext(v->i, buf) : snprintf(buf, 8, "%s", v->i ? "Yes" : "No");
        v->s = buf;
        v->kind = ZV_TEXT;
        return 1;
    }
}
static int valtext(struct zbase *b, const struct zfield *f, const struct zval *v, char *o, int cap)
{
    char t[48];
    int n;
    if (v->kind == ZV_TEXT) { n = v->n < cap - 1 ? v->n : cap - 1; while (n < v->n && n > 0 && ((u8)v->s[n] & 0xC0) == 0x80) n--; memcpy(o, v->s, (size_t)n); o[n] = 0; return n; }
    if (v->kind == ZV_NUM) n = numtext(b, &v->d, f->dec, t);
    else if (v->kind == ZV_DATE) n = datetext(v->i, t);
    else if (v->kind == ZV_BOOL) n = snprintf(t, sizeof t, "%s", v->i ? "Yes" : "No");
    else n = snprintf(t, sizeof t, "#%d", v->i);
    if (n > cap - 1) n = cap - 1;
    memcpy(o, t, (size_t)n);
    o[n] = 0;
    return n;
}
int zb_text(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, char *o, int cap)
{
    struct zval v;
    char buf[48];
    o[0] = 0;
    if (cap < 2 || !zb_value(b, t, f, rec, len, &v, buf, sizeof buf)) return 0;
    if (v.kind != ZV_LINK) return valtext(b, f, &v, o, cap);
    int tt = zb_table_find(b, f->tab), n;
    const struct zfield *g = tt < 0 ? 0 : zb_field(b->t[tt], f->show);
    u8 sm[600], *big;
    const u8 *r;
    if (!g || g->kind == ZFK_LINK || (n = readtmp(b, tt, (unsigned)v.i, sm, sizeof sm, &big, &r)) < 0) return 0;      /* (a link that leads nowhere shows nothing) */
    n = zb_text(b, b->t[tt], g, r, n, o, cap);  /* (one step only: the field shown is no link) */
    free(big);
    return n;
}
struct linkfind { struct zbase *b; struct ztable *t; const struct zfield *g; const char *s; int n; unsigned hit, begins; int nbegins; };
static int scan(struct zbase *b, int t, int (*fn)(void *ctx, unsigned id, const u8 *rec, int len), void *ctx);
static int link_look(void *ctx, unsigned id, const u8 *rec, int len)
{
    struct linkfind *l = ctx;
    char o[200];
    int n = zb_text(l->b, l->t, l->g, rec, len, o, sizeof o);
    if (n == l->n && !tcmp(o, n, l->s, n)) { l->hit = id; return 1; }
    if (n > l->n && !tcmp(o, l->n, l->s, l->n) && !l->nbegins++) l->begins = id;
    return 0;
}
int zb_parse(struct zbase *b, struct ztable *t, const struct zfield *f, const char *s, int n, struct zval *v, char *buf, int cap)
{
    (void)buf; (void)cap; (void)t;
    memset(v, 0, sizeof *v);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n') && f->kind != ZFK_LONG) n--;
    if (!n) return 0;
    switch (f->kind) {
    case ZFK_NUM:
        if (!numparse(s, n, &v->d)) { snprintf(b->why, sizeof b->why, "%s takes a number", f->name); return -EINVAL; }
        v->kind = ZV_NUM;
        return 0;
    case ZFK_DATE:
        if (n == 5 && !tcmp(s, 5, "today", 5) && b->today) v->i = b->today();
        else if (!dateparse(s, n, &v->i)) { snprintf(b->why, sizeof b->why, "%s takes a date, as 2026-12-24 or 24/12/2026", f->name); return -EINVAL; }
        v->kind = ZV_DATE;
        return 0;
    case ZFK_BOOL:
        if (!boolparse(s, n, &v->i)) { snprintf(b->why, sizeof b->why, "%s takes yes or no", f->name); return -EINVAL; }
        v->kind = ZV_BOOL;
        return 0;
    case ZFK_LINK: {
        int tt = zb_table_find(b, f->tab), id = 0, i = 1;
        struct linkfind l = { b, tt < 0 ? 0 : b->t[tt], tt < 0 ? 0 : zb_field(b->t[tt], f->show), s, n, 0, 0, 0 };
        if (!l.g) { snprintf(b->why, sizeof b->why, "%s links to a table that is gone", f->name); return -EINVAL; }
        if (s[0] == '#' && intat(s, n, &i, &id) && i == n) l.hit = (unsigned)id;
        else scan(b, tt, link_look, &l);
        if (!l.hit && l.nbegins == 1) l.hit = l.begins;
        if (!l.hit && l.nbegins) { snprintf(b->why, sizeof b->why, "%d records of %s begin with that", l.nbegins, l.t->name); return -EINVAL; }
        if (!l.hit) { snprintf(b->why, sizeof b->why, "No record of %s is called that", l.t->name); return -EINVAL; }
        v->kind = ZV_LINK;
        v->i = (int)l.hit;
        return 0; }
    case ZFK_CALC:
        snprintf(b->why, sizeof b->why, "%s is calculated", f->name);
        return -EINVAL;
    default:
        if (n > ZB_TEXT) { snprintf(b->why, sizeof b->why, "A text takes %d bytes at most", ZB_TEXT); return -EINVAL; }
        v->kind = ZV_TEXT;
        v->s = s;
        v->n = n;
        return 0;
    }
}

/* ================================================================ the catalog */
static void ckey(u8 k[5], int kind, unsigned id) { k[0] = (u8)kind; p32(k + 1, id); }
static void field_free(struct zfield *f) { free(f->choices); f->choices = 0; }
static void table_free(struct ztable *t)
{
    if (!t) return;
    for (int i = 0; i < t->nf; i++) field_free(&t->f[i]);
    free(t->f);
    free(t);
}
static int choices_len(const char *c) { int n = 0; while (c && c[n]) n += (int)strlen(c + n) + 1; return n; }
#define TDEF 48
#define FDEF 46
static int table_pack(const struct ztable *t, u8 **out)
{
    int n = TDEF;
    for (int i = 0; i < t->nf; i++) n += FDEF + choices_len(t->f[i].choices);
    if (n > ZDB_VAL) return -E2BIG;
    u8 *p = calloc(1, (size_t)n), *q;
    if (!p) return -ENOMEM;
    p[0] = 1; p[1] = (u8)t->nf; p[2] = t->nextfid; p[3] = t->sort; p[4] = t->desc;
    p32(p + 8, t->root);
    memcpy(p + 12, t->name, ZB_NAME);
    q = p + TDEF;
    for (int i = 0; i < t->nf; i++) {
        const struct zfield *f = &t->f[i];
        int c = choices_len(f->choices);
        q[0] = f->id; q[1] = f->kind; q[2] = f->tab; q[3] = f->show; q[4] = f->dec;
        p16(q + 6, f->width);
        p32(q + 8, f->index);
        memcpy(q + 12, f->name, ZB_NAME);
        p16(q + 44, (unsigned)c);
        if (c) memcpy(q + FDEF, f->choices, (size_t)c);
        q += FDEF + c;
    }
    *out = p;
    return n;
}
static struct ztable *table_unpack(const u8 *p, int n, unsigned id, unsigned npages, int *nomem)
{
    if (n < TDEF || p[1] > ZB_FIELDS) return 0;
    struct ztable *t = calloc(1, sizeof *t);
    if (!t || !(t->f = calloc((size_t)p[1] + 1, sizeof *t->f))) { free(t); *nomem = 1; return 0; }
    t->id = id;
    t->nextfid = p[2]; t->sort = p[3]; t->desc = p[4] != 0;
    t->root = g32(p + 8);
    memcpy(t->name, p + 12, ZB_NAME - 1);
    const u8 *q = p + TDEF;
    for (int i = 0; i < p[1]; i++) {
        struct zfield *f = &t->f[i];
        int c;
        if (q + FDEF > p + n || (c = (int)g16(q + 44)) > n - (int)(q - p) - FDEF) break;
        f->id = q[0]; f->kind = q[1] >= ZFK_N || !q[1] ? ZFK_TEXT : q[1]; f->tab = q[2]; f->show = q[3]; f->dec = q[4];
        f->width = (u16)g16(q + 6);
        f->index = g32(q + 8);
        if (f->index >= npages) f->index = 0;
        memcpy(f->name, q + 12, ZB_NAME - 1);
        if (c && !(f->choices = calloc(1, (size_t)c + 2))) { *nomem = 1; table_free(t); return 0; }     /* (never shown, and saved, without its list) */
        if (c) memcpy(f->choices, q + FDEF, (size_t)c);
        if (!f->id || zb_field(t, f->id)) { field_free(f); break; }     /* (a number twice: the rest is not taken) */
        t->nf++;
        q += FDEF + c;
    }
    if (!t->root || t->root >= npages) { table_free(t); return 0; }
    return t;
}
#define QDEF 40
static struct zquery *query_unpack(const u8 *p, int n, unsigned id)
{
    if (n < QDEF || p[3] > ZB_CONDS || n < QDEF + p[3] * 64) return 0;
    struct zquery *q = calloc(1, sizeof *q);
    if (!q) return 0;
    q->id = id;
    q->table = p[1]; q->any = p[2]; q->ncond = p[3]; q->sort = p[4]; q->desc = p[5]; q->group = p[6]; q->totals = p[7];
    memcpy(q->name, p + 8, ZB_NAME - 1);
    for (int i = 0; i < q->ncond; i++) { memcpy(&q->c[i], p + QDEF + 64 * i, 64); q->c[i].text[61] = 0; }
    return q;
}
static int step_end(struct zbase *b, int r)     /* a step of its own ends: saved, or undone */
{
    if (r < 0) { if (b->db->tx == 1) zdb_rollback(b->db); else { b->db->tx--; if (!b->db->err) b->db->err = r; } return r; }
    int e = zdb_commit(b->db);
    return e < 0 ? e : r;
}
int zb_table_save(struct zbase *b, int t)
{
    u8 *p, k[5];
    int n = table_pack(b->t[t], &p);
    if (n < 0) return n;
    ckey(k, 'T', b->t[t]->id);
    zdb_begin(b->db);
    n = bt_put(b->db, b->db->cat, k, 5, p, n);
    free(p);
    return step_end(b, n);
}
/* the catalog read again: at open, and after a step was undone (what is in memory may be the undone state) */
static int catalog(struct zbase *b)
{
    struct btcur c;
    u8 k[ZDB_KEY], *v = malloc(ZDB_VAL);
    int r, n, nomem = 0;
    for (int i = 0; i < b->nt; i++) table_free(b->t[i]);
    for (int i = 0; i < b->nq; i++) free(b->q[i]);
    b->nt = b->nq = 0;
    if (!v) return -ENOMEM;
    for (r = bt_seek(b->db, &c, b->db->cat, "", 0); r > 0; r = bt_next(b->db, &c)) {
        if (bt_key(b->db, &c, k) != 5 || (n = bt_val(b->db, &c, v, ZDB_VAL)) < 0) continue;
        if (k[0] == 'T' && b->nt < ZB_TABLES) { if ((b->t[b->nt] = table_unpack(v, n, g32(k + 1), b->db->npages, &nomem))) b->nt++; else if (nomem) { r = -ENOMEM; break; } }
        else if (k[0] == 'Q' && b->nq < ZB_QUERIES) { if ((b->q[b->nq] = query_unpack(v, n, g32(k + 1)))) b->nq++; }
    }
    free(v);
    return r;
}
static int undone(struct zbase *b, int r) { if (r < 0 && !b->db->tx) catalog(b); return r; }
int zb_commit(struct zbase *b) { return undone(b, zdb_commit(b->db)); }
struct zbase *zb_open(const struct zdb_io *io, int cache, int create, unsigned seed, int *err)
{
    struct zbase *b = calloc(1, sizeof *b);
    if (!b) { *err = -ENOMEM; return 0; }
    b->point = '.';
    if (!(b->db = zdb_open(io, cache, create, seed, err))) { free(b); return 0; }
    if ((*err = catalog(b)) < 0) { zb_close(b); return 0; }
    return b;
}
void zb_close(struct zbase *b)
{
    if (!b) return;
    for (int i = 0; i < b->nt; i++) table_free(b->t[i]);
    for (int i = 0; i < b->nq; i++) free(b->q[i]);
    zdb_close(b->db);
    free(b);
}
static void links_stale(struct zbase *b, int t);
static int name_ok(const char *s) { int n = (int)strlen(s); return n > 0 && n < ZB_NAME && s[0] != ' '; }
int zb_table_add(struct zbase *b, const char *name)
{
    unsigned id = 1;
    if (!name_ok(name)) return -EINVAL;
    if (b->nt >= ZB_TABLES) return -ENOSPC;
    for (int i = 0; i < b->nt; i++) { if (!tcmp(b->t[i]->name, (int)strlen(b->t[i]->name), name, (int)strlen(name))) return -EEXIST; if (b->t[i]->id >= id) id = b->t[i]->id + 1; }
    u8 k[5] = { 'N' }, v[4];
    if (bt_get(b->db, b->db->cat, k, 5, v, 4) == 4 && g32(v) >= id) id = g32(v) + 1;     /* (a number is never given twice: links name tables by it) */
    if (id > 255) return -ENOSPC;
    struct ztable *t = calloc(1, sizeof *t);
    if (!t || !(t->f = calloc(1, sizeof *t->f))) { free(t); return -ENOMEM; }
    snprintf(t->name, ZB_NAME, "%s", name);
    t->id = id;
    t->nextfid = 1;
    zdb_begin(b->db);
    t->root = bt_create(b->db);
    p32(v, id);
    bt_put(b->db, b->db->cat, k, 5, v, 4);
    b->t[b->nt++] = t;
    int r = zb_table_save(b, b->nt - 1);
    r = step_end(b, r < 0 ? r : b->db->err);
    if (r < 0) { b->nt--; table_free(t); return undone(b, r); }
    return b->nt - 1;
}
int zq_del(struct zbase *b, int q)
{
    u8 k[5];
    ckey(k, 'Q', b->q[q]->id);
    zdb_begin(b->db);
    int r = step_end(b, bt_del(b->db, b->db->cat, k, 5));
    if (r < 0 && r != -ENOENT) return undone(b, r);
    free(b->q[q]);
    memmove(b->q + q, b->q + q + 1, (size_t)(--b->nq - q) * sizeof *b->q);
    return 0;
}
int zb_table_del(struct zbase *b, int t)
{
    struct ztable *T = b->t[t];
    u8 k[5];
    ckey(k, 'T', T->id);
    zdb_begin(b->db);
    links_stale(b, t);
    for (int i = 0; i < T->nf; i++) if (T->f[i].index) bt_drop(b->db, T->f[i].index);
    bt_drop(b->db, T->root);
    bt_del(b->db, b->db->cat, k, 5);
    for (int i = b->nq - 1; i >= 0; i--) if (b->q[i]->table == T->id) zq_del(b, i);
    int r = step_end(b, b->db->err);
    if (r < 0) return undone(b, r);
    table_free(T);
    memmove(b->t + t, b->t + t + 1, (size_t)(--b->nt - t) * sizeof *b->t);
    return 0;
}
int zb_table_rename(struct zbase *b, int t, const char *name)
{
    if (!name_ok(name)) return -EINVAL;
    for (int i = 0; i < b->nt; i++) if (i != t && !tcmp(b->t[i]->name, (int)strlen(b->t[i]->name), name, (int)strlen(name))) return -EEXIST;
    snprintf(b->t[t]->name, ZB_NAME, "%s", name);
    return undone(b, zb_table_save(b, t));
}
static char *choices_make(const char *s, int n)        /* a list with commas, or with NULs, as the NUL-separated one */
{
    char *c = calloc(1, (size_t)n + 3);
    int o = 0;
    if (!c) return 0;
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && s[e] != ',' && s[e]) e++;
        int a = i, z = e;
        while (a < z && s[a] == ' ') a++;
        while (z > a && s[z - 1] == ' ') z--;
        if (z > a) { memcpy(c + o, s + a, (size_t)(z - a)); o += z - a + 1; }
        i = e + 1;
    }
    return c;
}
int zb_field_add(struct zbase *b, int t, const char *name, int kind, const char *choices, int nchoices, int tab, int show)
{
    struct ztable *T = b->t[t];
    if (!name_ok(name) || kind < 1 || kind >= ZFK_N || nchoices > ZB_CHOICES) return -EINVAL;
    if (T->nf >= ZB_FIELDS || T->nextfid >= 250) return -ENOSPC;
    for (int i = 0; i < T->nf; i++) if (!tcmp(T->f[i].name, (int)strlen(T->f[i].name), name, (int)strlen(name))) return -EEXIST;
    struct zfield *f = realloc(T->f, (size_t)(T->nf + 1) * sizeof *f);
    if (!f) return -ENOMEM;
    T->f = f;
    f += T->nf;
    memset(f, 0, sizeof *f);
    snprintf(f->name, ZB_NAME, "%s", name);
    f->id = T->nextfid++;
    f->kind = (u8)kind;
    f->tab = (u8)tab;
    f->show = (u8)show;
    f->dec = 255;
    if (choices && nchoices && !(f->choices = choices_make(choices, nchoices))) return -ENOMEM;
    T->nf++;
    int r = zb_table_save(b, t);
    if (r < 0) { T->nf--; field_free(f); return undone(b, r); }
    return T->nf - 1;
}
int zb_choice_add(struct zbase *b, int t, int f, const char *s, int n)
{
    struct zfield *F = &b->t[t]->f[f];
    int len = choices_len(F->choices);
    for (const char *c = F->choices; c && *c; c += strlen(c) + 1) if (!tcmp(c, (int)strlen(c), s, n)) return 0;
    if (len + n + 2 > ZB_CHOICES || zhas(s, ',', (size_t)n)) return 0;       /* (the list is full: the value is kept all the same) */
    char *c = realloc(F->choices, (size_t)(len + n + 3));
    if (!c) return -ENOMEM;
    memcpy(c + len, s, (size_t)n);
    c[len + n] = c[len + n + 1] = 0;
    F->choices = c;
    return zb_table_save(b, t);
}
int zb_choices_set(struct zbase *b, int t, int f, const char *s, int n)
{
    struct zfield *F = &b->t[t]->f[f];
    if (n > ZB_CHOICES) return -E2BIG;
    char *c = choices_make(s, n);
    if (!c) return -ENOMEM;
    free(F->choices);
    F->choices = c;
    return undone(b, zb_table_save(b, t));
}
int zb_field_del(struct zbase *b, int t, int f)
{
    struct ztable *T = b->t[t];
    zdb_begin(b->db);
    if (T->f[f].index) bt_drop(b->db, T->f[f].index);
    if (T->sort == T->f[f].id) T->sort = 0;
    struct zfield old = T->f[f];
    memmove(T->f + f, T->f + f + 1, (size_t)(--T->nf - f) * sizeof *T->f);
    int r = step_end(b, zb_table_save(b, t));
    if (r < 0) return undone(b, r);
    field_free(&old);
    return 0;
}
int zb_field_move(struct zbase *b, int t, int f, int to)
{
    struct ztable *T = b->t[t];
    if (to < 0 || to >= T->nf || to == f) return 0;
    struct zfield x = T->f[f];
    if (to > f) memmove(T->f + f, T->f + f + 1, (size_t)(to - f) * sizeof x);
    else memmove(T->f + to + 1, T->f + to, (size_t)(f - to) * sizeof x);
    T->f[to] = x;
    return undone(b, zb_table_save(b, t));
}
int zb_field_set(struct zbase *b, int t, int f, const char *name, int kind)
{
    struct ztable *T = b->t[t];
    struct zfield *F = &T->f[f];
    if (name) {
        if (!name_ok(name)) return -EINVAL;
        for (int i = 0; i < T->nf; i++) if (i != f && !tcmp(T->f[i].name, (int)strlen(T->f[i].name), name, (int)strlen(name))) return -EEXIST;
        snprintf(F->name, ZB_NAME, "%s", name);
    }
    zdb_begin(b->db);
    if (kind && kind != F->kind) {
        if (kind < 1 || kind >= ZFK_N) { step_end(b, -EINVAL); return -EINVAL; }
        if (F->index) { bt_drop(b->db, F->index); F->index = 0; }       /* (its keys were the other kind's) */
        F->kind = (u8)kind;
    }
    return undone(b, step_end(b, zb_table_save(b, t)));
}

/* ================================================================ indexes */
#define KTEXT 40
/* the key a record has in a field's index -> its length */
static int ikey(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, unsigned id, u8 *k)
{
    struct zval v;
    char buf[200];
    int n = 1;
    k[0] = 0x10;
    if (f->kind == ZFK_LINK) {          /* by the text shown of the record it leads to */
        v.kind = ZV_TEXT;
        v.s = buf;
        if (!(v.n = zb_text(b, t, f, rec, len, buf, sizeof buf))) v.kind = 0;
    } else if (!zb_value(b, t, f, rec, len, &v, buf, sizeof buf)) v.kind = 0;
    switch (v.kind) {
    case ZV_TEXT: {
        u8 prev = 0;
        for (int i = 0; i < v.n && n <= KTEXT; i++) { k[n++] = fold(prev, (u8)v.s[i]); prev = (u8)v.s[i]; }
        k[n++] = 0;
        break; }
    case ZV_NUM: {
        struct dec d = v.d;
        if (!d.m) { k[n++] = 0x80; break; }
        int nd = dec_ndig(d.m), e = d.e + nd + 0x8000;
        unsigned long long m = d.m;
        for (int i = nd; i < DEC_DIGITS; i++) m *= 10;
        u8 x = d.neg ? 0xFF : 0;
        k[n++] = d.neg ? 0x40 : 0xC0;
        k[n++] = (u8)(e >> 8) ^ x;
        k[n++] = (u8)e ^ x;
        for (int i = 7; i >= 0; i--) k[n++] = (u8)(m >> (8 * i)) ^ x;
        break; }
    case ZV_DATE: p32(k + n, (unsigned)v.i ^ 0x80000000u); n += 4; break;
    case ZV_BOOL: k[n++] = (u8)v.i; break;
    default: k[0] = 0xF0;
    }
    p32(k + n, id);
    return n + 4;
}
static void shellsort(unsigned *off, int n, const u8 *keys)     /* keys: u8 length, bytes */
{
    static const int gaps[] = { 86961, 33936, 13776, 4592, 1968, 861, 336, 112, 48, 21, 7, 3, 1 };
    for (int g = 0; g < 13; g++) {
        int gap = gaps[g];
        for (int i = gap; i < n; i++) {
            unsigned x = off[i];
            int j = i;
            for (; j >= gap; j -= gap) {
                const u8 *a = keys + off[j - gap], *c = keys + x;
                int m = a[0] < c[0] ? a[0] : c[0], r = memcmp(a + 1, c + 1, (size_t)m);
                if (r < 0 || (!r && a[0] <= c[0])) break;
                off[j] = off[j - gap];
            }
            off[j] = x;
        }
    }
}
/* keys gathered and put in order, a heap of them at a time */
struct sorter { u8 *keys; unsigned *off; int n, used, cap, max; };
static int sorter_new(struct sorter *s, int want)
{
    memset(s, 0, sizeof *s);
    for (s->cap = want; s->cap >= 16384; s->cap /= 2) {
        s->max = s->cap / 24;
        if ((s->keys = malloc((size_t)s->cap)) && (s->off = malloc((size_t)s->max * sizeof *s->off))) return 0;
        free(s->keys);
        s->keys = 0;
    }
    return -ENOMEM;
}
static int sorter_full(const struct sorter *s) { return s->n >= s->max || s->used + ZDB_KEY + 1 > s->cap; }
static void sorter_add(struct sorter *s, const u8 *k, int n)
{
    s->off[s->n++] = (unsigned)s->used;
    s->keys[s->used] = (u8)n;
    memcpy(s->keys + s->used + 1, k, (size_t)n);
    s->used += n + 1;
}
static void sorter_free(struct sorter *s) { free(s->keys); free(s->off); }
struct ixbuild { struct zbase *b; struct ztable *t; struct zfield *f; struct sorter s; unsigned root; };
static int ix_flush(struct ixbuild *x)
{
    shellsort(x->s.off, x->s.n, x->s.keys);
    zb_heaps += x->s.n > 0;
    for (int i = 0; i < x->s.n; i++) {
        const u8 *k = x->s.keys + x->s.off[i];
        int r = bt_put(x->b->db, x->root, k + 1, k[0], "", 0);
        if (r < 0) return r;
    }
    x->s.n = x->s.used = 0;
    return 0;
}
static int ix_rec(void *ctx, unsigned id, const u8 *rec, int len)
{
    struct ixbuild *x = ctx;
    u8 k[ZDB_KEY];
    int n = ikey(x->b, x->t, x->f, rec, len, id, k);
    sorter_add(&x->s, k, n);
    return sorter_full(&x->s) ? ix_flush(x) : 0;
}
/* every record of a table in the order entered: fn -> not 0: the scan ends with that */
static int scan(struct zbase *b, int t, int (*fn)(void *ctx, unsigned id, const u8 *rec, int len), void *ctx)
{
    struct btcur c;
    u8 k[ZDB_KEY], *rec = malloc(ZB_REC);
    int r, n, done = 0, of = zb_count(b, t);
    unsigned last = 0;
    if (!rec) return -ENOMEM;
    for (r = bt_seek(b->db, &c, b->t[t]->root, "", 0); r > 0;) {
        if (bt_key(b->db, &c, k) != 4 || (n = bt_val(b->db, &c, rec, ZB_REC)) < 0) { r = -EIO; break; }
        last = g32(k);
        if (n > ZB_REC) n = ZB_REC;
        if ((r = fn(ctx, last, rec, n))) break;
        if (!(++done & 255) && b->step && b->step(done, of)) { r = -EINTR; break; }
        r = bt_next(b->db, &c);
        if (r == -ESTALE) { idkey(k, last + 1); r = bt_seek(b->db, &c, b->t[t]->root, k, 4); }  /* (fn wrote: on from the next number) */
    }
    free(rec);
    return r;
}
int zb_index(struct zbase *b, int t, int f, int on)
{
    struct ztable *T = b->t[t];
    struct zfield *F = &T->f[f];
    struct ixbuild x = { b, T, F, { 0 }, 0 };
    int r;
    if (!on == !F->index) return 0;
    zdb_begin(b->db);
    if (!on) { bt_drop(b->db, F->index); F->index = 0; return undone(b, step_end(b, zb_table_save(b, t))); }
    if ((r = sorter_new(&x.s, zb_sortmem)) < 0) return step_end(b, r);
    x.root = bt_create(b->db);
    r = x.root ? scan(b, t, ix_rec, &x) : b->db->err;
    if (r >= 0) r = ix_flush(&x);
    sorter_free(&x.s);
    if (r >= 0) { F->index = x.root; r = zb_table_save(b, t); }
    r = step_end(b, r > 0 ? 0 : r);
    if (r < 0) { F->index = 0; return undone(b, r); }
    return 0;
}
/* the indexes of link fields that show a field of table t: their keys are that table's texts, which just changed */
static void links_stale(struct zbase *b, int t)
{
    for (int i = 0; i < b->nt; i++) {
        int any = 0;
        for (int j = 0; j < b->t[i]->nf; j++) {
            struct zfield *f = &b->t[i]->f[j];
            if (f->kind == ZFK_LINK && f->tab == b->t[t]->id && f->index) { bt_drop(b->db, f->index); f->index = 0; any = 1; }
        }
        if (any) zb_table_save(b, i);
    }
}
static int reindex(struct zbase *b, int t, unsigned id, const u8 *old, int oldn, const u8 *rec, int len)
{
    struct ztable *T = b->t[t];
    u8 k1[ZDB_KEY], k2[ZDB_KEY];
    for (int i = 0; i < T->nf; i++) {
        struct zfield *f = &T->f[i];
        if (!f->index) continue;
        int n1 = old ? ikey(b, T, f, old, oldn, id, k1) : 0, n2 = rec ? ikey(b, T, f, rec, len, id, k2) : 0;
        if (n1 == n2 && !memcmp(k1, k2, (size_t)n1)) continue;
        if (n1) bt_del(b->db, f->index, k1, n1);
        if (n2) bt_put(b->db, f->index, k2, n2, "", 0);
    }
    return b->db->err;
}
int zb_write(struct zbase *b, int t, unsigned *id, const u8 *rec, int len)
{
    struct ztable *T = b->t[t];
    u8 k[4], sm[600], *big = 0;
    const u8 *old = 0;
    int oldn = 0, r;
    if (len > ZB_REC) return -E2BIG;
    zdb_begin(b->db);
    unsigned last = bt_user(b->db, T->root);
    if (!*id) *id = last + 1;
    else if ((oldn = readtmp(b, t, *id, sm, sizeof sm, &big, &old)) < 0) { old = 0; if (oldn != -ENOENT) return step_end(b, oldn); }
    if (*id > last) bt_setuser(b->db, T->root, *id);
    idkey(k, *id);
    reindex(b, t, *id, old, oldn, rec, len);
    free(big);
    r = bt_put(b->db, T->root, k, 4, rec, len);
    links_stale(b, t);
    return undone(b, step_end(b, r < 0 ? r : b->db->err));
}
int zb_delete(struct zbase *b, int t, unsigned id)
{
    u8 k[4], sm[600], *big;
    const u8 *old;
    zdb_begin(b->db);
    int n = readtmp(b, t, id, sm, sizeof sm, &big, &old);
    if (n < 0) return step_end(b, n);
    idkey(k, id);
    reindex(b, t, id, old, n, 0, 0);
    free(big);
    n = bt_del(b->db, b->t[t]->root, k, 4);
    links_stale(b, t);
    return undone(b, step_end(b, n < 0 ? n : b->db->err));
}

/* ================================================================ views: a table's rows in an order */
static unsigned view_tree(const struct zview *v) { const struct ztable *T = v->b->t[v->t]; return v->sort < 0 ? T->root : T->f[v->sort].index; }
int zv_count(struct zview *v)
{
    struct zdb *db = v->b->db;
    if (v->ids) return v->n;
    if (v->seq == db->seq && v->n >= 0) return v->n;
    if (v->sort >= 0 && !view_tree(v)) {        /* (the index went: a linked table changed) */
        int r = zb_index(v->b, v->t, v->sort, 1);
        if (r < 0) return r;
    }
    int n = bt_count(db, v->b->t[v->t]->root);
    if (n < 0) return n;
    if (v->sort >= 0) { u8 k = 0xF0; v->nfull = bt_rank(db, view_tree(v), &k, 1); if (v->nfull < 0) return v->nfull; }
    v->seq = db->seq;
    v->cur_rank = -1;
    return v->n = n;
}
int zv_open(struct zview *v, struct zbase *b, int t, int sortfield, int desc)
{
    memset(v, 0, sizeof *v);
    v->b = b;
    v->t = t;
    v->sort = sortfield;
    v->desc = desc;
    v->n = v->cur_rank = -1;
    int n = zv_count(v);
    return n < 0 ? n : 0;
}
void zv_free(struct zview *v) { free(v->ids); v->ids = 0; }
int zv_id(struct zview *v, int row, unsigned *id)
{
    struct zdb *db = v->b->db;
    u8 k[ZDB_KEY];
    int n = zv_count(v), r, rank;
    if (n < 0) return n;
    if (row < 0 || row >= n) return 0;
    if (v->ids) { *id = v->ids[row]; return 1; }
    if (v->sort < 0) rank = v->desc ? n - 1 - row : row;
    else rank = v->desc && row < v->nfull ? v->nfull - 1 - row : row;
    if (v->cur_rank >= 0 && v->cur.seq == db->seq && v->cur.ok && rank >= v->cur_rank - 1 && rank <= v->cur_rank + 1)
        r = rank == v->cur_rank ? 1 : rank > v->cur_rank ? bt_next(db, &v->cur) : bt_prev(db, &v->cur);
    else r = bt_seek_rank(db, &v->cur, view_tree(v), rank);
    if (r <= 0 || (n = bt_key(db, &v->cur, k)) < 4) { v->cur_rank = -1; return r < 0 ? r : n < 0 ? n : 0; }
    v->cur_rank = rank;
    *id = g32(k + n - 4);
    return 1;
}
int zv_row(struct zview *v, unsigned id, const u8 *rec, int len)
{
    struct ztable *T = v->b->t[v->t];
    u8 k[ZDB_KEY];
    int n = zv_count(v), rank;
    if (n < 0) return -1;
    if (v->ids) { for (int i = 0; i < n; i++) if (v->ids[i] == id) return i; return -1; }
    if (v->sort < 0) { idkey(k, id); rank = bt_rank(v->b->db, T->root, k, 4); return rank < 0 ? -1 : v->desc ? n - 1 - rank : rank; }
    rank = bt_rank(v->b->db, view_tree(v), k, ikey(v->b, T, &T->f[v->sort], rec, len, id, k));
    return rank < 0 ? -1 : v->desc && rank < v->nfull ? v->nfull - 1 - rank : rank;
}
int zv_next(struct zview *v, int row, int dir, const u8 *bits, unsigned nbits)
{
    unsigned id;
    for (int r = row + dir, n = zv_count(v); r >= 0 && r < n; r += dir) {
        if (zv_id(v, r, &id) <= 0) break;
        if (id < nbits && bits[id >> 3] >> (id & 7) & 1) return r;
    }
    return -1;
}

/* ================================================================ queries */
struct pcond {
    const struct zfield *f;
    int op, tn, numok, dateok, boolok, day, yes;
    struct dec num;
    char text[62];
    u8 *bits; unsigned nbits;           /* a link: the records of the other table that the condition holds for */
};
struct prep { struct zbase *b; struct ztable *t; int n, any; struct pcond *c; };
static int match1(struct zbase *b, struct ztable *t, const struct pcond *p, const u8 *rec, int len)
{
    struct zval v;
    char buf[48], tb[64];
    int c;
    if (!p->f) return 0;
    int has = zb_value(b, t, p->f, rec, len, &v, buf, sizeof buf);
    if (p->op == ZO_EMPTY) return !has;
    if (p->op == ZO_FULL) return has;
    if (p->bits) return has && (unsigned)v.i < p->nbits && (p->bits[(unsigned)v.i >> 3] >> (v.i & 7) & 1);
    if (!has || v.kind == ZV_LINK) return p->op == ZO_NOT;
    if (p->op == ZO_HAS || p->op == ZO_BEGINS) {
        if (v.kind != ZV_TEXT) { v.n = valtext(b, p->f, &v, tb, sizeof tb); v.s = tb; }
        return thas(v.s, v.n, p->text, p->tn, p->op == ZO_BEGINS);
    }
    if (v.kind == ZV_NUM) { if (!p->numok) return p->op == ZO_NOT; c = dec_cmp(&v.d, &p->num); }
    else if (v.kind == ZV_DATE) { if (!p->dateok) return p->op == ZO_NOT; c = v.i < p->day ? -1 : v.i > p->day; }
    else if (v.kind == ZV_BOOL) { if (!p->boolok) return p->op == ZO_NOT; c = v.i - p->yes; }
    else c = tcmp(v.s, v.n, p->text, p->tn);
    switch (p->op) {
    case ZO_IS: return !c;
    case ZO_NOT: return c != 0;
    case ZO_GT: return c > 0;
    case ZO_LT: return c < 0;
    case ZO_GE: return c >= 0;
    case ZO_LE: return c <= 0;
    }
    return 0;
}
static int matches(const struct prep *p, const u8 *rec, int len)
{
    for (int i = 0; i < p->n; i++) if (match1(p->b, p->t, &p->c[i], rec, len) == p->any) return p->any;
    return !p->any || !p->n;
}
struct linkprep { struct zbase *b; struct ztable *t; struct pcond c; u8 *bits; unsigned nbits; };
static int link_rec(void *ctx, unsigned id, const u8 *rec, int len)
{
    struct linkprep *l = ctx;
    if (id < l->nbits && match1(l->b, l->t, &l->c, rec, len)) l->bits[id >> 3] |= (u8)(1 << (id & 7));
    return 0;
}
static int prep1(struct zbase *b, struct ztable *t, struct pcond *p, int fid, int op, const char *text)
{
    memset(p, 0, sizeof *p);
    p->f = zb_field(t, fid);
    p->op = op;
    snprintf(p->text, sizeof p->text, "%s", text);
    p->tn = (int)strlen(p->text);
    p->numok = numparse(p->text, p->tn, &p->num);
    p->dateok = dateparse(p->text, p->tn, &p->day);
    p->boolok = boolparse(p->text, p->tn, &p->yes);
    if (!p->f || p->f->kind != ZFK_LINK || op == ZO_EMPTY || op == ZO_FULL) return 0;
    int tt = zb_table_find(b, p->f->tab);
    struct linkprep l = { b, tt < 0 ? 0 : b->t[tt], *p, 0, 0 };
    if (tt < 0 || !(l.c.f = zb_field(l.t, p->f->show)) || l.c.f->kind == ZFK_LINK) { p->f = 0; return 0; }
    l.nbits = bt_user(b->db, l.t->root) + 1;
    if (!(l.bits = calloc(1, l.nbits / 8 + 1))) return -ENOMEM;
    int r = scan(b, tt, link_rec, &l);
    p->bits = l.bits;
    p->nbits = l.nbits;
    return r < 0 ? r : 0;
}
static void prep_free(struct prep *p) { for (int i = 0; p->c && i < p->n; i++) free(p->c[i].bits); free(p->c); }
static int prep_query(struct prep *p, struct zbase *b, struct ztable *t, const struct zquery *q)
{
    int r = 0;
    p->b = b; p->t = t; p->any = q->any != 0; p->n = 0;
    if (!(p->c = calloc((size_t)q->ncond + 1, sizeof *p->c))) return -ENOMEM;
    for (int i = 0; i < q->ncond && i < ZB_CONDS && r >= 0; i++, p->n++) r = prep1(b, t, &p->c[i], q->c[i].fid, q->c[i].op, q->c[i].text);
    return r;
}
int zq_match(struct zbase *b, struct ztable *t, const struct zquery *q, const u8 *rec, int len)
{
    struct prep p;
    int r = prep_query(&p, b, t, q);
    if (r >= 0) r = matches(&p, rec, len);
    prep_free(&p);
    return r;
}
struct runctx { struct prep p; unsigned *ids; int n, cap; struct sorter s; const struct zfield *sf; int sorting; u8 *bits; unsigned nbits; };
static int run_rec(void *ctx, unsigned id, const u8 *rec, int len)
{
    struct runctx *x = ctx;
    u8 k[ZDB_KEY];
    if (!matches(&x->p, rec, len)) return 0;
    if (x->bits) { if (id < x->nbits) x->bits[id >> 3] |= (u8)(1 << (id & 7)); return 0; }
    if (x->n == x->cap) {
        unsigned *p = realloc(x->ids, (size_t)(x->cap = x->cap * 2 + 256) * sizeof *p);
        if (!p) return -ENOMEM;
        x->ids = p;
    }
    x->ids[x->n++] = id;
    if (x->sorting) { if (sorter_full(&x->s)) x->sorting = 0; else sorter_add(&x->s, k, ikey(x->p.b, x->p.t, x->sf, rec, len, id, k)); }
    return 0;
}
static void reverse(unsigned *a, int n) { for (int i = 0; i < n / 2; i++) { unsigned x = a[i]; a[i] = a[n - 1 - i]; a[n - 1 - i] = x; } }
int zv_run(struct zview *v, struct zbase *b, const struct zquery *q)
{
    int t = zb_table_find(b, q->table), r, nfull = 0;
    struct runctx x;
    memset(v, 0, sizeof *v);
    memset(&x, 0, sizeof x);
    if (t < 0) return -ENOENT;
    struct ztable *T = b->t[t];
    x.sf = q->sort ? zb_field(T, q->sort) : 0;
    v->b = b; v->t = t; v->sort = x.sf ? (int)(x.sf - T->f) : -1; v->desc = q->desc; v->cur_rank = -1;
    if ((r = prep_query(&x.p, b, T, q)) < 0) goto out;
    if (x.sf && sorter_new(&x.s, zb_sortmem) == 0) x.sorting = 1;
    if ((r = scan(b, t, run_rec, &x)) < 0) goto out;
    if (x.sf && x.sorting) {
        shellsort(x.s.off, x.s.n, x.s.keys);
        for (int i = 0; i < x.n; i++) { const u8 *k = x.s.keys + x.s.off[i]; x.ids[i] = g32(k + 1 + k[0] - 4); nfull += k[1] != 0xF0; }
    } else if (x.sf) {                  /* too many to sort here: through the field's index, the chosen ones marked */
        struct btcur c;
        u8 k[ZDB_KEY];
        int f = (int)(x.sf - T->f), n = 0, kn;
        x.nbits = bt_user(b->db, T->root) + 1;
        if (!(x.bits = calloc(1, x.nbits / 8 + 1))) { r = -ENOMEM; goto out; }
        for (int i = 0; i < x.n; i++) x.bits[x.ids[i] >> 3] |= (u8)(1 << (x.ids[i] & 7));
        if ((r = zb_index(b, t, f, 1)) < 0) goto out;
        for (r = bt_seek(b->db, &c, T->f[f].index, "", 0); r > 0 && n < x.n; r = bt_next(b->db, &c)) {
            if ((kn = bt_key(b->db, &c, k)) < 5) { r = -EIO; break; }
            unsigned id = g32(k + kn - 4);
            if (id < x.nbits && x.bits[id >> 3] >> (id & 7) & 1) { x.ids[n++] = id; nfull += k[0] != 0xF0; }
        }
        if (r < 0) goto out;
        x.n = n;
    } else nfull = x.n;
    if (q->desc) reverse(x.ids, nfull);
    if (!x.ids && !(x.ids = malloc(sizeof *x.ids))) { r = -ENOMEM; goto out; }
    v->ids = x.ids;
    v->n = x.n;
    v->nfull = nfull;
    x.ids = 0;
    r = 0;
out:
    free(x.ids);
    free(x.bits);
    if (x.s.keys) sorter_free(&x.s);
    prep_free(&x.p);
    return r;
}
int zb_find(struct zbase *b, int t, const char *what, u8 **bits, unsigned *nbits)
{
    struct ztable *T = b->t[t];
    struct runctx x;
    int r = 0, n = 0;
    memset(&x, 0, sizeof x);
    x.p.b = b; x.p.t = T; x.p.any = 1;
    x.nbits = bt_user(b->db, T->root) + 1;
    if (!(x.p.c = calloc((size_t)T->nf + 1, sizeof *x.p.c)) || !(x.bits = calloc(1, x.nbits / 8 + 1))) r = -ENOMEM;
    for (int i = 0; i < T->nf && r >= 0; i++, x.p.n++) r = prep1(b, T, &x.p.c[i], T->f[i].id, ZO_HAS, what);
    if (r >= 0) r = scan(b, t, run_rec, &x);
    prep_free(&x.p);
    if (r < 0) { free(x.bits); return r; }
    for (unsigned i = 0; i < x.nbits / 8 + 1; i++) for (u8 m = x.bits[i]; m; m &= (u8)(m - 1)) n++;
    *bits = x.bits;
    *nbits = x.nbits;
    return n;
}
int zq_save(struct zbase *b, struct zquery *q)
{
    u8 p[QDEF + 64 * ZB_CONDS], k[5];
    int at = -1;
    unsigned id = 1;
    if (!name_ok(q->name)) return -EINVAL;
    for (int i = 0; i < b->nq; i++) {
        if (b->q[i]->id >= id) id = b->q[i]->id + 1;
        if (!tcmp(b->q[i]->name, (int)strlen(b->q[i]->name), q->name, (int)strlen(q->name))) at = i;
    }
    if (at < 0 && b->nq >= ZB_QUERIES) return -ENOSPC;
    q->id = at >= 0 ? b->q[at]->id : id;
    memset(p, 0, sizeof p);
    p[0] = 1; p[1] = q->table; p[2] = q->any; p[3] = q->ncond; p[4] = q->sort; p[5] = q->desc; p[6] = q->group; p[7] = q->totals;
    memcpy(p + 8, q->name, ZB_NAME);
    for (int i = 0; i < q->ncond; i++) memcpy(p + QDEF + 64 * i, &q->c[i], 64);
    ckey(k, 'Q', q->id);
    zdb_begin(b->db);
    int r = step_end(b, bt_put(b->db, b->db->cat, k, 5, p, QDEF + 64 * q->ncond));
    if (r < 0) return undone(b, r);
    if (at < 0) { if (!(b->q[b->nq] = malloc(sizeof *q))) return -ENOMEM; at = b->nq++; }
    *b->q[at] = *q;
    return at;
}
int zq_words(struct zbase *b, const struct zquery *q, char *o, int cap)
{
    int t = zb_table_find(b, q->table), n = 0;
    o[0] = 0;
    for (int i = 0; t >= 0 && i < q->ncond && n < cap - 1; i++) {
        const struct zfield *f = zb_field(b->t[t], q->c[i].fid);
        int op = q->c[i].op < ZO_N ? q->c[i].op : 0;
        n += snprintf(o + n, (size_t)(cap - n), "%s%s %s%s%s", i ? q->any ? " or " : " and " : "", f ? f->name : "?", zb_opname[op], op < ZO_EMPTY ? " " : "", op < ZO_EMPTY ? q->c[i].text : "");
    }
    return n < cap ? n : cap - 1;
}

/* ================================================================ totals */
struct totctx { struct zbase *b; struct ztable *t; const struct zfield *g; struct ztotals *o; short *slot; u8 *bits; unsigned nbits; };
static int tot_rec(void *ctx, unsigned id, const u8 *rec, int len)
{
    struct totctx *x = ctx;
    struct ztotals *o = x->o;
    char key[200], buf[48];
    int n, i;
    if (x->bits && !(id < x->nbits && x->bits[id >> 3] >> (id & 7) & 1)) return 0;
    key[0] = 0;
    n = x->g ? (int)strlen(key + 0 * zb_text(x->b, x->t, x->g, rec, len, key, sizeof key)) : 0;        /* (up to a NUL inside a damaged text) */
    unsigned h = 2166136261u;
    u8 prev = 0;
    for (i = 0; i < n; i++) { h = (h ^ fold(prev, (u8)key[i])) * 16777619u; prev = (u8)key[i]; }
    for (h &= 4095; (i = x->slot[h]) >= 0; h = (h + 1) & 4095) if ((int)strlen(o->row[i].key) == n && !tcmp(o->row[i].key, n, key, n)) break;
    if (i < 0) {
        if (o->nrow >= ZB_GROUPS) { o->more++; return 0; }
        struct ztotrow *r = &o->row[i = o->nrow];
        memset(r, 0, sizeof *r);
        r->key = malloc((size_t)n + 1);
        r->sum = calloc((size_t)o->nnum * 3 + 1, sizeof *r->sum);
        r->cnt = calloc((size_t)o->nnum + 1, sizeof *r->cnt);
        if (!r->key || !r->sum || !r->cnt) { free(r->key); free(r->sum); free(r->cnt); return -ENOMEM; }
        r->min = r->sum + o->nnum;
        r->max = r->min + o->nnum;
        memcpy(r->key, key, (size_t)n + 1);
        if (x->g) r->skn = ikey(x->b, x->t, x->g, rec, len, id, r->sk) - 4;
        x->slot[h] = (short)o->nrow++;
    }
    struct ztotrow *r = &o->row[i];
    r->n++;
    for (int j = 0; j < o->nnum; j++) {
        struct zval v;
        const struct zfield *f = zb_field(x->t, o->fid[j]);
        if (!f || !zb_value(x->b, x->t, f, rec, len, &v, buf, sizeof buf) || v.kind != ZV_NUM) continue;
        v.d.t = 0;
        if (!r->cnt[j]++) r->sum[j] = r->min[j] = r->max[j] = v.d;
        else {
            dec_add(&r->sum[j], &v.d);
            if (dec_cmp(&v.d, &r->min[j]) < 0) r->min[j] = v.d;
            if (dec_cmp(&v.d, &r->max[j]) > 0) r->max[j] = v.d;
        }
    }
    return 0;
}
void zq_totals_free(struct ztotals *o)
{
    for (int i = 0; o->row && i < o->nrow; i++) { free(o->row[i].key); free(o->row[i].sum); free(o->row[i].cnt); }
    free(o->row);
    free(o->fid);
    memset(o, 0, sizeof *o);
}
int zq_totals(struct zbase *b, struct zview *v, int groupfid, struct ztotals *o)
{
    struct ztable *T = b->t[v->t];
    struct totctx x = { b, T, groupfid ? zb_field(T, groupfid) : 0, o, malloc(4096 * sizeof(short)), 0, 0 };
    int r = 0;
    memset(o, 0, sizeof *o);
    o->fid = calloc((size_t)T->nf + 1, 1);
    o->row = calloc(ZB_GROUPS, sizeof *o->row);
    if (!x.slot || !o->fid || !o->row) { free(x.slot); zq_totals_free(o); return -ENOMEM; }
    memset(x.slot, -1, 4096 * sizeof(short));
    for (int i = 0; i < T->nf; i++) if (T->f[i].kind == ZFK_NUM || T->f[i].kind == ZFK_CALC) o->fid[o->nnum++] = T->f[i].id;
    if (v->ids) {                       /* a query's rows: the table read in its order, the chosen records marked */
        x.nbits = bt_user(b->db, T->root) + 1;
        if (!(x.bits = calloc(1, x.nbits / 8 + 1))) r = -ENOMEM;
        for (int i = 0; i < v->n && !r; i++) if (v->ids[i] < x.nbits) x.bits[v->ids[i] >> 3] |= (u8)(1 << (v->ids[i] & 7));
    }
    if (!r) r = scan(b, v->t, tot_rec, &x);
    free(x.bits);
    free(x.slot);
    if (r < 0) { zq_totals_free(o); return r; }
    for (int gap = o->nrow / 2; gap > 0; gap = gap == 2 ? 1 : gap * 5 / 11)     /* the groups in their field's order */
        for (int i = gap; i < o->nrow; i++) {
            struct ztotrow t = o->row[i];
            int j = i;
            for (; j >= gap; j -= gap) {
                const struct ztotrow *a = &o->row[j - gap];
                int m = a->skn < t.skn ? a->skn : t.skn, c = memcmp(a->sk, t.sk, (size_t)m);
                if (c < 0 || (!c && a->skn <= t.skn)) break;
                o->row[j] = *a;
            }
            o->row[j] = t;
        }
    return 0;
}
int zq_total_text(struct zbase *b, struct ztable *t, const struct ztotals *o, int row, int col, char *out, int cap)
{
    const struct ztotrow *r = &o->row[row];
    char num[48];
    out[0] = 0;
    if (row < 0 || row >= o->nrow || col < 0 || col >= 2 + 4 * o->nnum || cap < 48) return 0;
    if (col == 0) return snprintf(out, (size_t)cap, "%.*s", cap - 1, r->key);
    if (col == 1) return snprintf(out, (size_t)cap, "%d", r->n);
    int j = (col - 2) / 4, k = (col - 2) % 4;
    const struct zfield *f = zb_field(t, o->fid[j]);
    struct dec d = k == 2 ? r->min[j] : k == 3 ? r->max[j] : r->sum[j];
    int places = f ? f->dec : 255;
    if (!r->cnt[j]) return 0;
    if (k == 1) {                       /* an average: two places, or the field's when it has more */
        struct dec n = dec_of(r->cnt[j]);
        dec_div(&d, &n);
        if (places == 255 || places < 2) { dec_round(&d, 2, 0); dec_strip(&d); places = 255; }
    }
    memcpy(out, num, (size_t)numtext(b, &d, places, num) + 1);
    return (int)strlen(out);
}

/* ================================================================ CSV */
struct csvin {
    struct zbase *b; int t, rows, head, err; unsigned tid;
    char *row; int n, cap;              /* the line's cells, a NUL after each */
    int cells, inq, wasq, any;
    char sep;
    int full[ZB_FIELDS], num[ZB_FIELDS], date[ZB_FIELDS], yes[ZB_FIELDS], longest[ZB_FIELDS];
    const char *name;
    u8 *rec;
};
static int utf8ok(const u8 *s, int n)
{
    for (int i = 0; i < n;) {
        int k = s[i] < 0x80 ? 1 : (s[i] & 0xE0) == 0xC0 ? 2 : (s[i] & 0xF0) == 0xE0 ? 3 : (s[i] & 0xF8) == 0xF0 ? 4 : 0;
        if (!k || i + k > n) return 0;
        for (int j = 1; j < k; j++) if ((s[i + j] & 0xC0) != 0x80) return 0;
        i += k;
    }
    return 1;
}
static int csv_table(struct csvin *x, int head)
{
    char nm[ZB_NAME + 8];
    const char *c = x->row;
    int k = 2, r;
    snprintf(nm, ZB_NAME, "%s", x->name[0] ? x->name : "Table");
    while ((r = zb_table_add(x->b, nm)) == -EEXIST && k < 100) snprintf(nm, sizeof nm, "%.26s %d", x->name, k++);
    if (r < 0) return r;
    x->t = r;
    x->tid = x->b->t[r]->id;
    for (int i = 0; i < x->cells && i < ZB_FIELDS; i++, c += strlen(c) + 1) {
        char f[ZB_NAME + 8];
        int n = head ? (int)strlen(c) : 0;
        while (n && c[n - 1] == ' ') n--;
        while (n && *c == ' ') c++, n--;
        if (n > ZB_NAME - 1) { n = ZB_NAME - 1; while (n && ((u8)c[n] & 0xC0) == 0x80) n--; }
        if (n && utf8ok((const u8 *)c, n)) snprintf(f, sizeof f, "%.*s", n, c); else snprintf(f, sizeof f, "Field %d", i + 1);
        for (k = 2; (r = zb_field_add(x->b, x->t, f, ZFK_TEXT, 0, 0, 0, 0)) == -EEXIST && k < 100; k++) snprintf(f, sizeof f, "Field %d (%d)", i + 1, k);
        if (r < 0) return r;
    }
    return 0;
}
static int csv_row(struct csvin *x)
{
    struct ztable *T;
    const char *c = x->row;
    struct dec d;
    int len = 0, r, v;
    unsigned id = 0;
    if (x->cells == 1 && !x->row[0] && !x->wasq) return 0;      /* an empty line */
    if (x->t < 0) {
        int head = 1;
        for (int i = 0; i < x->cells; i++, c += strlen(c) + 1) if (numparse(c, (int)strlen(c), &d) || !*c) head = 0;
        if ((r = csv_table(x, head)) < 0) return r;
        x->head = head;
        if (head) return 0;
        c = x->row;
    }
    if (x->cells > ZB_FIELDS) return -E2BIG;    /* (said, never cut) */
    T = x->b->t[x->t];
    for (int i = 0; i < x->cells; i++, c += strlen(c) + 1) {
        int n = (int)strlen(c);
        char *conv = 0;
        if (i >= T->nf) {
            char f[ZB_NAME];
            snprintf(f, sizeof f, "Field %d", i + 1);
            if ((r = zb_field_add(x->b, x->t, f, ZFK_TEXT, 0, 0, 0, 0)) < 0) return r;
            T = x->b->t[x->t];
        }
        if (!n) continue;
        if (!utf8ok((const u8 *)c, n)) {        /* Latin-1, as old programs wrote it */
            if (!(conv = malloc((size_t)n * 2 + 1))) return -ENOMEM;
            int o = 0;
            for (int j = 0; j < n; j++) { u8 ch = (u8)c[j]; if (ch < 0x80) conv[o++] = (char)ch; else { conv[o++] = (char)(0xC0 | ch >> 6); conv[o++] = (char)(0x80 | (ch & 63)); } }
            n = o;
        }
        if (n > ZB_TEXT) { free(conv); return -E2BIG; }
        const char *s = conv ? conv : c;
        struct zval val = { ZV_TEXT, s, n, { 0 }, 0 };
        x->full[i]++;
        if (numparse(s, n, &d) && s[0] != '+' && !(s[0] == '0' && n > 1 && s[1] >= '0' && s[1] <= '9')) x->num[i]++;
        if (dateparse(s, n, &v)) x->date[i]++;
        if (n > 1 && boolparse(s, n, &v)) x->yes[i]++;
        if (n > x->longest[i]) x->longest[i] = n;
        len = zr_set(x->rec, len, ZB_REC, T->f[i].id, &val);
        free(conv);
        if (len < 0) return len;
    }
    if (!(x->rows % 200)) { if (x->rows && (r = zdb_commit(x->b->db)) < 0) return r; zdb_begin(x->b->db); }
    x->rows++;
    if (!(x->rows & 255) && x->b->step && x->b->step(x->rows, 0)) return -EINTR;
    return zb_write(x->b, x->t, &id, x->rec, len);
}
static int csv_put(struct csvin *x, char c)
{
    if (x->n + 2 > x->cap) return -E2BIG;
    x->row[x->n++] = c;
    return 0;
}
int zb_csv_in(struct zbase *b, const char *name, zb_rd rd, void *ctx, int *rows)
{
    struct csvin *x = calloc(1, sizeof *x);
    char buf[2048];
    int n, r = 0, first = 1;
    if (!x || !(x->row = malloc(x->cap = 70000)) || !(x->rec = malloc(ZB_REC))) { if (x) free(x->row); free(x); return -ENOMEM; }
    x->b = b; x->t = -1; x->name = name; x->cells = 1;
    while (r >= 0 && (n = rd(ctx, buf, sizeof buf)) > 0) {
        int i = 0;
        if (first) {                    /* what stands between the cells: the sign the first line has most of */
            int cnt[4] = { 0 }, q = 0, best = 0;
            static const char seps[4] = { ',', ';', '\t', '|' };
            if (n >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) i = 3;
            for (int j = i; j < n && (q || buf[j] != '\n'); j++) { if (buf[j] == '"') q = !q; for (int k = 0; k < 4 && !q; k++) cnt[k] += buf[j] == seps[k]; }
            for (int k = 1; k < 4; k++) if (cnt[k] > cnt[best]) best = k;
            x->sep = seps[best];
            first = 0;
        }
        for (; i < n && r >= 0; i++) {
            char c = buf[i];
            x->any = 1;
            if (x->inq) {
                if (c != '"') r = csv_put(x, c);
                else if (i + 1 < n ? buf[i + 1] == '"' : 0) { r = csv_put(x, c); i++; }
                else x->inq = 0;        /* (a doubled quote split by the chunk's end reads as the cell's end and a new quoted part: the same text) */
            } else if (c == '"') { if (x->wasq && x->n && x->row[x->n - 1]) r = csv_put(x, c); x->inq = x->wasq = 1; }
            else if (c == x->sep) { r = csv_put(x, 0); x->cells++; }
            else if (c == '\n') {
                if ((r = csv_put(x, 0)) >= 0) r = csv_row(x);
                x->n = 0; x->cells = 1; x->wasq = x->any = 0;
            } else if (c != '\r' && c) r = csv_put(x, c);
        }
    }
    if (n < 0 && r >= 0) r = n;
    if (r >= 0 && x->any && (r = csv_put(x, 0)) >= 0) r = csv_row(x);
    if (r >= 0 && x->t < 0) r = -ENOENT;
    if (x->rows) { int e = r < 0 ? (zdb_rollback(b->db), catalog(b), 0) : zdb_commit(b->db); if (r >= 0) r = e; }
    if (r >= 0) {                       /* each field's kind: what all its values are */
        struct ztable *T = b->t[x->t];
        for (int i = 0; i < T->nf; i++) {
            int f = x->full[i];
            T->f[i].kind = !f ? ZFK_TEXT : x->num[i] == f ? ZFK_NUM : x->date[i] == f ? ZFK_DATE : x->yes[i] == f ? ZFK_BOOL : x->longest[i] > 120 ? ZFK_LONG : ZFK_TEXT;
        }
        r = zb_table_save(b, x->t);
    }
    if (r < 0 && x->tid && !b->db->dead && zb_table_find(b, x->tid) >= 0) zb_table_del(b, zb_table_find(b, x->tid));    /* (no half a table) */
    *rows = x->rows;
    n = x->t;
    free(x->row); free(x->rec); free(x);
    return r < 0 ? r : n;
}
struct csvout { zb_wr wr; void *ctx; char buf[1024]; int n, err; };
static void out(struct csvout *o, const char *p, int n)
{
    while (n && !o->err) {
        int k = n < (int)sizeof o->buf - o->n ? n : (int)sizeof o->buf - o->n;
        memcpy(o->buf + o->n, p, (size_t)k);
        o->n += k; p += k; n -= k;
        if (o->n == sizeof o->buf) { o->err = o->wr(o->ctx, o->buf, o->n); o->n = 0; }
    }
}
static void out_cell(struct csvout *o, const char *s, int n, char sep)
{
    int q = 0;
    for (int i = 0; i < n; i++) if (s[i] == sep || s[i] == '"' || s[i] == '\n' || s[i] == '\r') q = 1;
    if (n && (s[0] == ' ' || s[n - 1] == ' ')) q = 1;
    if (!q) { out(o, s, n); return; }
    out(o, "\"", 1);
    for (int i = 0; i < n; i++) { if (s[i] == '"') out(o, "\"", 1); out(o, s + i, 1); }
    out(o, "\"", 1);
}
int zb_csv_out(struct zbase *b, struct zview *v, char sep, zb_wr wr, void *ctx)
{
    struct ztable *T = b->t[v->t];
    struct csvout *o = calloc(1, sizeof *o);
    int cap = ZB_TEXT + 1, n = zv_count(v), r = 0;
    char *t = malloc((size_t)cap);
    u8 *rec = malloc(ZB_REC);
    unsigned id;
    if (!o || !t || !rec || n < 0) { free(o); free(t); free(rec); return n < 0 ? n : -ENOMEM; }
    o->wr = wr; o->ctx = ctx;
    for (int i = 0; i < T->nf; i++) { if (i) out(o, &sep, 1); out_cell(o, T->f[i].name, (int)strlen(T->f[i].name), sep); }
    out(o, "\n", 1);
    for (int row = 0; row < n && r >= 0 && !o->err; row++) {
        int len;
        if ((r = zv_id(v, row, &id)) <= 0 || (len = zb_read(b, v->t, id, rec, ZB_REC)) < 0) continue;
        for (int i = 0; i < T->nf; i++) { if (i) out(o, &sep, 1); out_cell(o, t, zb_text(b, T, &T->f[i], rec, len, t, cap), sep); }
        out(o, "\n", 1);
        if (!(row & 255) && b->step && b->step(row, n)) r = -EINTR;
    }
    if (r >= 0 && !o->err && o->n) o->err = wr(ctx, o->buf, o->n);
    if (r >= 0) r = o->err;
    free(o); free(t); free(rec);
    return r < 0 ? r : 0;
}

/* ================================================================ the templates of an empty first start */
struct tfield { const char *name; u8 kind, dec; const char *choices; };
static int tmake(struct zbase *b, const char *name, const struct tfield *f, int n, int link)
{
    int t = zb_table_add(b, name), r;
    if (t < 0) return t;
    for (int i = 0; i < n; i++) {
        int isl = f[i].kind == ZFK_LINK;
        r = zb_field_add(b, t, f[i].name, f[i].kind, f[i].choices, f[i].choices ? (int)strlen(f[i].choices) : 0, isl ? (int)b->t[link]->id : 0, isl ? b->t[link]->f[0].id : 0);
        if (r < 0) return r;
        b->t[t]->f[r].dec = f[i].dec;
    }
    r = zb_table_save(b, t);
    return r < 0 ? r : t;
}
int zb_template(struct zbase *b, int which)
{
    static const struct tfield addr[] = { { "Name", ZFK_TEXT, 255, 0 }, { "Street", ZFK_TEXT, 255, 0 }, { "Postcode", ZFK_TEXT, 255, 0 }, { "Town", ZFK_TEXT, 255, 0 },
        { "Country", ZFK_TEXT, 255, 0 }, { "Telephone", ZFK_TEXT, 255, 0 }, { "E-mail", ZFK_TEXT, 255, 0 }, { "Birthday", ZFK_DATE, 255, 0 },
        { "Group", ZFK_CHOICE, 255, "Family,Friends,Work" }, { "Notes", ZFK_LONG, 255, 0 } };
    static const struct tfield artists[] = { { "Name", ZFK_TEXT, 255, 0 }, { "Country", ZFK_TEXT, 255, 0 }, { "Notes", ZFK_LONG, 255, 0 } };
    static const struct tfield records[] = { { "Title", ZFK_TEXT, 255, 0 }, { "Artist", ZFK_LINK, 255, 0 }, { "Year", ZFK_NUM, 0, 0 },
        { "Format", ZFK_CHOICE, 255, "LP,Single,CD,Cassette,File" }, { "Genre", ZFK_CHOICE, 255, "Rock,Pop,Electronic,Classical,Jazz,Other" },
        { "Rating", ZFK_NUM, 0, 0 }, { "Bought", ZFK_DATE, 255, 0 }, { "Price", ZFK_NUM, 2, 0 }, { "Lent out", ZFK_BOOL, 255, 0 }, { "Notes", ZFK_LONG, 255, 0 } };
    static const struct tfield things[] = { { "Item", ZFK_TEXT, 255, 0 }, { "Room", ZFK_CHOICE, 255, "Living room,Kitchen,Bedroom,Hall,Garage,Cellar,Attic" },
        { "Category", ZFK_CHOICE, 255, "Furniture,Electronics,Computers,Tools,Clothes,Books,Other" }, { "Bought", ZFK_DATE, 255, 0 }, { "Price", ZFK_NUM, 2, 0 },
        { "Value now", ZFK_NUM, 2, 0 }, { "Serial number", ZFK_TEXT, 255, 0 }, { "Warranty until", ZFK_DATE, 255, 0 }, { "Insured", ZFK_BOOL, 255, 0 }, { "Notes", ZFK_LONG, 255, 0 } };
    int r;
    zdb_begin(b->db);
    if (which == 0) r = tmake(b, "Addresses", addr, 10, 0);
    else if (which == 1) { r = tmake(b, "Artists", artists, 3, 0); if (r >= 0) r = tmake(b, "Records", records, 10, r); }
    else r = tmake(b, "Things", things, 10, 0);
    return undone(b, step_end(b, r < 0 ? r : 0));
}
