/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf: the file and its objects (DESIGN D71 12.5; written from ISO 32000-1, sections 7.2-7.8): the lexer, the
 * cross-reference (tables, streams, hybrid files, a file whose xref is broken rebuilt by scanning for "N G obj"),
 * object streams, the stream filters (Flate with the PNG and TIFF predictors, ASCIIHex, ASCII85, RunLength, LZW; DCT
 * left to the caller) and the page tree. An object is read when asked and kept in the document's arena. Every number
 * from the file is checked: a damaged or hostile file gives a reason, never a crash or a hang. */
#include "pdf.h"
#include "miniz.h"

/* ---- the arena ---- */
struct arena { struct arena *next; u32 used, cap; u64 d[]; };
void *pdf_alloc(struct pdf *p, u32 n)
{
    n = (n + 7) & ~7u;                  /* (8: a struct pobj on the PC wants it) */
    struct arena *a = p->ar;
    if (!a || a->used + n > a->cap) {
        u32 cap = n > 16000 ? n : 16000;
        struct arena *b = malloc(sizeof *b + cap);
        if (!b) return 0;
        b->next = a; b->used = 0; b->cap = cap;
        p->ar = a = b;
    }
    void *r = (u8 *)a->d + a->used;
    a->used += n;
    memset(r, 0, n);
    return r;
}
static int rd(struct pdf *p, u32 off, void *b, u32 n)
{
    if (off >= p->size) return 0;
    if (n > p->size - off) n = p->size - off;
    if (sys_lseek(p->fd, (int)off, 0) < 0) return -1;
    u32 got = 0;
    while (got < n) {
        int r = sys_read(p->fd, (u8 *)b + got, n - got);
        if (r <= 0) break;
        got += (u32)r;
    }
    return (int)got;
}

/* ---- the lexer ---- */
static int isws(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0; }
static int isdel(int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
static void skipws(struct plex *l)
{
    while (l->i < l->n) {
        u8 c = l->b[l->i];
        if (c == '%') { while (l->i < l->n && l->b[l->i] != '\n' && l->b[l->i] != '\r') l->i++; }
        else if (isws(c)) l->i++;
        else break;
    }
}
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
/* a number: integers kept whole (isint), reals as 16.16 (saturated) */
static void number(struct plex *l, struct pobj *o)
{
    int neg = 0, seen = 0;
    if (l->b[l->i] == '-' || l->b[l->i] == '+') { neg = l->b[l->i] == '-'; l->i++; }
    s64 ip = 0;
    u32 fr = 0, scale = 1;
    while (l->i < l->n && l->b[l->i] >= '0' && l->b[l->i] <= '9') { if (ip < 0x7FFFFFFF) ip = ip * 10 + (l->b[l->i] - '0'); l->i++; seen = 1; }
    o->t = PO_NUM;
    if (l->i < l->n && l->b[l->i] == '.') {
        l->i++;
        while (l->i < l->n && l->b[l->i] >= '0' && l->b[l->i] <= '9') {
            if (scale < 100000) { fr = fr * 10 + (u32)(l->b[l->i] - '0'); scale *= 10; }
            l->i++;
        }
        if (ip > 32767) ip = 32767;
        s32 v = (s32)(ip << 16) + (s32)(((u64)fr << 16) / scale);
        o->v = neg ? -v : v;
        o->isint = 0;
        return;
    }
    (void)seen;
    o->isint = 1;
    o->v = (s32)(neg ? -ip : ip);
}
static char *pstr(struct plex *l, const u8 *s, u32 n)
{
    char *d = pdf_alloc(l->p, n + 1);
    if (d && n) memcpy(d, s, n);
    return d;
}
/* a name and a literal string: functions of their own, so their buffers are not in every level of plex_obj */
static __attribute__((noinline)) int plex_name(struct plex *l, struct pobj *o)
{
    l->i++;
    u32 s = l->i;
    char nb[128];
    u32 k = 0;
    while (l->i < l->n && !isws(l->b[l->i]) && !isdel(l->b[l->i])) {
        int ch = l->b[l->i++];
        if (ch == '#' && l->i + 1 < l->n && hexv(l->b[l->i]) >= 0 && hexv(l->b[l->i + 1]) >= 0) {
            ch = hexv(l->b[l->i]) << 4 | hexv(l->b[l->i + 1]);
            l->i += 2;
        }
        if (k < sizeof nb - 1) nb[k++] = (char)ch;
    }
    (void)s;
    o->t = PO_NAME;
    o->s.s = pstr(l, (const u8 *)nb, k);
    o->s.len = k;
    return o->s.s != 0;
}
static __attribute__((noinline)) int plex_string(struct plex *l, struct pobj *o)
{
    l->i++;
    u32 cap = 64, k = 0;
    u8 *d = malloc(cap);
    int lvl = 1;
    while (d && l->i < l->n) {
        int ch = l->b[l->i++];
        if (ch == '(') lvl++;
        else if (ch == ')' && --lvl == 0) break;
        else if (ch == '\\' && l->i < l->n) {
            ch = l->b[l->i++];
            if (ch == 'n') ch = '\n'; else if (ch == 'r') ch = '\r'; else if (ch == 't') ch = '\t';
            else if (ch == 'b') ch = '\b'; else if (ch == 'f') ch = '\f';
            else if (ch == '\r') { if (l->i < l->n && l->b[l->i] == '\n') l->i++; continue; }
            else if (ch == '\n') continue;
            else if (ch >= '0' && ch <= '7') {
                int v = ch - '0';
                for (int j = 0; j < 2 && l->i < l->n && l->b[l->i] >= '0' && l->b[l->i] <= '7'; j++) v = v * 8 + (l->b[l->i++] - '0');
                ch = v & 255;
            }
        }
        if (k == cap) { u8 *n2 = realloc(d, cap * 2); if (!n2) { free(d); d = 0; break; } d = n2; cap *= 2; }
        d[k++] = (u8)ch;
    }
    if (!d) return 0;
    if (lvl) l->more = l->i >= l->n;
    o->t = PO_STR;
    o->s.s = pstr(l, d, k);
    o->s.len = k;
    free(d);
    return o->s.s != 0;
}
/* An array's or a dictionary's members while it is read: one stack of them in the heap for every level (audit
 * 2026-12-24, desktop-03: each level kept 32 or 64 of them in its frame, 1,336 bytes a level to 32 levels deep on a
 * 16 KB stack; 32 nested "[" in a page wrote past its end). A level pushes onto the stack from where it began and
 * takes its members off at its end, so a level's frame is a few words (tools/stack-check.py holds the sum against
 * PLEX_DEPTH). The stack is given back when it grew large. */
#define PLEX_DEPTH 24
#define PDF_GET_DEPTH 8
static struct pobj *scr;
static u32 scr_n, scr_cap;
static int scr_push(const struct pobj *o)
{
    if (scr_n == scr_cap) {
        u32 nc = scr_cap ? scr_cap * 2 : 64;
        struct pobj *nb = realloc(scr, nc * sizeof *nb);
        if (!nb) return 0;
        scr = nb;
        scr_cap = nc;
    }
    scr[scr_n++] = *o;
    return 1;
}
static int plex_seq(struct plex *l, struct pobj *o, int depth, int dict)
{
    u32 base = scr_n, max = dict ? 8192 : 65536, n = 0;
    int ok = 0;
    for (;;) {
        struct pobj m;
        skipws(l);
        if (l->i >= l->n) { l->more = 1; break; }
        if (dict ? l->b[l->i] == '>' && l->i + 1 < l->n && l->b[l->i + 1] == '>' : l->b[l->i] == ']') { l->i += dict ? 2 : 1; ok = 1; break; }
        if (n >= max) break;
        if (!plex_obj(l, &m, depth + 1)) break;
        if ((dict && (n & 1) == 0 && m.t != PO_NAME) || m.t == PO_OP) break;
        if (!scr_push(&m)) break;
        n++;
    }
    if (ok) {
        if (dict) n &= ~1u;
        o->t = dict ? PO_DICT : PO_ARR;
        o->n = dict ? (u16)(n / 2) : n > 65535 ? 65535 : (u16)n;
        o->a = pdf_alloc(l->p, n * sizeof *o->a + 1);
        if (o->a) memcpy(o->a, scr + base, n * sizeof *o->a);
        ok = o->a != 0;
    }
    scr_n = base;
    if (!base && scr_cap > 1024) { free(scr); scr = 0; scr_cap = 0; }
    return ok;
}
int plex_obj(struct plex *l, struct pobj *o, int depth)
{
    memset(o, 0, sizeof *o);
    skipws(l);
    if (l->i >= l->n) { l->more = 1; return 0; }
    if (depth > PLEX_DEPTH) return 0;
    u8 c = l->b[l->i];
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.') {
        number(l, o);
        /* N G R: a reference */
        if (o->isint && o->v >= 0) {
            u32 save = l->i;
            skipws(l);
            if (l->i < l->n && l->b[l->i] >= '0' && l->b[l->i] <= '9') {
                struct pobj g;
                number(l, &g);
                skipws(l);
                if (g.isint && l->i < l->n && l->b[l->i] == 'R' && (l->i + 1 >= l->n || isws(l->b[l->i + 1]) || isdel(l->b[l->i + 1]))) {
                    l->i++;
                    u32 num = (u32)o->v;
                    o->t = PO_REF;
                    o->r.num = num;
                    o->r.gen = (u32)g.v;
                    return 1;
                }
            }
            if (l->i >= l->n) l->more = 1;
            l->i = save;
        }
        return 1;
    }
    if (c == '/') return plex_name(l, o);
    if (c == '(') return plex_string(l, o);
    if (c == '<' && l->i + 1 < l->n && l->b[l->i + 1] == '<') { l->i += 2; return plex_seq(l, o, depth, 1); }
    if (c == '<') {                     /* a hex string */
        l->i++;
        u32 s = l->i;
        while (l->i < l->n && l->b[l->i] != '>') l->i++;
        if (l->i >= l->n) { l->more = 1; return 0; }
        u32 k = 0;
        char *d = pdf_alloc(l->p, (l->i - s) / 2 + 2);
        if (!d) return 0;
        int hi = -1;
        for (u32 j = s; j < l->i; j++) {
            int h = hexv(l->b[j]);
            if (h < 0) continue;
            if (hi < 0) hi = h; else { d[k++] = (char)(hi << 4 | h); hi = -1; }
        }
        if (hi >= 0) d[k++] = (char)(hi << 4);
        l->i++;
        o->t = PO_STR;
        o->s.s = d;
        o->s.len = k;
        return 1;
    }
    if (c == '[') { l->i++; return plex_seq(l, o, depth, 0); }
    if (c == ']' || c == ')' || c == '>' || c == '{' || c == '}') { l->i++; o->t = PO_OP; o->s.s = "?"; o->s.len = 1; return 1; }
    /* a keyword: true, false, null, or an operator */
    u32 s = l->i;
    while (l->i < l->n && !isws(l->b[l->i]) && !isdel(l->b[l->i])) l->i++;
    u32 k = l->i - s;
    if (!k) { l->i++; o->t = PO_OP; o->s.s = "?"; o->s.len = 1; return 1; }
    if (k == 4 && !memcmp(l->b + s, "true", 4)) { o->t = PO_BOOL; o->v = 1; return 1; }
    if (k == 5 && !memcmp(l->b + s, "false", 5)) { o->t = PO_BOOL; return 1; }
    if (k == 4 && !memcmp(l->b + s, "null", 4)) { o->t = PO_NULL; return 1; }
    o->t = PO_OP;
    o->s.s = (char *)l->b + s;          /* (an operator: into the bytes, valid while they are) */
    o->s.len = k;
    if (l->i >= l->n) l->more = 1;
    return 1;
}

/* ---- values ---- */
s32 pdf_num(struct pobj *o, s32 d)
{
    if (!o || o->t != PO_NUM) return d;
    if (o->isint) return o->v > 32767 ? FX(32767) : o->v < -32767 ? -FX(32767) : FX(o->v);
    return o->v;
}
int pdf_int(struct pobj *o, int d)
{
    if (!o || o->t != PO_NUM) return d;
    return o->isint ? o->v : o->v >> 16;
}
int pdf_isname(struct pobj *o, const char *n) { return o && o->t == PO_NAME && !strcmp(o->s.s, n); }
struct pobj *pdf_res(struct pdf *p, struct pobj *o)
{
    for (int k = 0; o && o->t == PO_REF && k < 16; k++) o = pdf_get(p, o->r.num);
    return o && o->t == PO_REF ? 0 : o;
}
struct pobj *pdf_dget(struct pdf *p, struct pobj *d, const char *key)
{
    d = pdf_res(p, d);
    if (!d || (d->t != PO_DICT && d->t != PO_STREAM)) return 0;
    for (u32 i = 0; i < d->n; i++)
        if (d->a[2 * i].t == PO_NAME && !strcmp(d->a[2 * i].s.s, key)) return pdf_res(p, &d->a[2 * i + 1]);
    return 0;
}

/* ---- an object at an offset of the file ---- */
static u32 find_end(struct pdf *p, u32 from)  /* a stream's end by its "endstream" (a wrong /Length) */
{
    u8 *b = malloc(4096 + 9);
    if (!b) return from;
    for (u32 o = from; o < p->size; o += 4096) {
        int n = rd(p, o, b, 4096 + 9);
        if (n <= 0) break;
        for (int i = 0; i + 9 <= n; i++)
            if (b[i] == 'e' && !memcmp(b + i, "endstream", 9)) {
                u32 e = o + (u32)i;
                while (e > from && (b[e - o - 1] == '\n' || b[e - o - 1] == '\r') && e - o - 1 < 4096 + 9) e--;
                free(b);
                return e;
            }
    }
    free(b);
    return p->size;
}
static struct pobj *read_at(struct pdf *p, u32 off, u32 want)
{
    for (u32 win = 2048; win <= (1u << 20); win *= 4) {
        u8 *b = malloc(win);
        if (!b) return 0;
        int n = rd(p, off, b, win);
        if (n <= 0) { free(b); return 0; }
        struct plex l = { p, b, (u32)n, 0, 0 };
        struct pobj num, gen, kw, *o = pdf_alloc(p, sizeof *o);
        if (!o || !plex_obj(&l, &num, 0) || !plex_obj(&l, &gen, 0) || !plex_obj(&l, &kw, 0) ||
            num.t != PO_NUM || kw.t != PO_OP || kw.s.len != 3 || memcmp(kw.s.s, "obj", 3) ||
            (want && (u32)num.v != want)) {
            int more = l.more && (u32)n == win;
            free(b);
            if (more) continue;
            return 0;
        }
        if (!plex_obj(&l, o, 0)) {
            int more = l.more && (u32)n == win;
            free(b);
            if (more) continue;
            return 0;
        }
        if (o->t == PO_DICT) {
            u32 save = l.i;
            struct pobj s;
            if (plex_obj(&l, &s, 0) && s.t == PO_OP && s.s.len == 6 && !memcmp(s.s.s, "stream", 6)) {
                u32 d = l.i;
                if (d < (u32)n && b[d] == '\r') d++;
                if (d < (u32)n && b[d] == '\n') d++;
                o->t = PO_STREAM;
                o->soff = off + d;
                free(b);
                /* its length: /Length (may be another object, read now), checked against the file */
                p->depth++;
                struct pobj *len = p->depth < 8 ? pdf_dget(p, o, "Length") : 0;
                p->depth--;
                int L = pdf_int(len, -1);
                if (L < 0 || (u32)L > p->size - o->soff) L = (int)(find_end(p, o->soff) - o->soff);
                else {                   /* (a /Length that does not end at "endstream" is looked for) */
                    u8 e[24];
                    int k = rd(p, o->soff + (u32)L, e, 24), ok = 0;
                    for (int j = 0; j + 9 <= k && j < 12; j++) if (!memcmp(e + j, "endstream", 9)) ok = 1;
                    if (!ok) L = (int)(find_end(p, o->soff) - o->soff);
                }
                o->slen = (u32)L;
                return o;
            }
            l.i = save;
        }
        free(b);
        if (o->t == PO_OP) return 0;
        if (o->t == PO_STR || o->t == PO_NAME) {}   /* (copied into the arena already) */
        return o;
    }
    return 0;
}
static struct pobj *from_objstm(struct pdf *p, u32 stm, u32 idx, u32 want)
{
    if (stm >= p->nobj || (p->type[stm] & 0x7F) != 1 || p->depth > 4) return 0;
    p->depth++;
    struct pobj *s = pdf_get(p, stm);
    p->depth--;
    if (!s || s->t != PO_STREAM) return 0;
    int n = pdf_int(pdf_dget(p, s, "N"), 0), first = pdf_int(pdf_dget(p, s, "First"), -1);
    if (n <= 0 || n > 100000 || first < 0 || idx >= (u32)n) return 0;
    u32 len;
    u8 *d = pdf_stream(p, s, &len);
    if (!d) return 0;
    struct plex l = { p, d, len, 0, 0 };
    struct pobj a, b, *o = 0;
    u32 off = 0;
    int found = 0;
    for (u32 i = 0; i <= idx; i++) {
        if (!plex_obj(&l, &a, 0) || !plex_obj(&l, &b, 0) || a.t != PO_NUM || b.t != PO_NUM) break;
        if (i == idx && (u32)a.v == want) { off = (u32)b.v; found = 1; }
    }
    if (found && (u32)first + off < len) {
        struct plex m = { p, d, len, (u32)first + off, 0 };
        o = pdf_alloc(p, sizeof *o);
        if (o && (!plex_obj(&m, o, 0) || o->t == PO_OP)) o = 0;
        /* (strings and names are in the arena; an operator would point into d: refused above) */
    }
    free(d);
    return o;
}
struct pobj *pdf_get(struct pdf *p, u32 num)
{
    if (num >= p->nobj || !p->type[num]) return 0;
    if (p->cache[num]) return p->cache[num];
    if (p->depth > PDF_GET_DEPTH) return 0;     /* (an object found through another: tools/stack-check.py) */
    if (p->type[num] & 0x80) return 0;         /* (being read: a loop of references ends here) */
    int t = p->type[num];
    p->type[num] |= 0x80;
    p->depth++;
    struct pobj *o = t == 1 ? read_at(p, p->off[num], num) : from_objstm(p, p->off[num], p->gen[num], num);
    p->depth--;
    p->type[num] = (u8)t;
    p->cache[num] = o;
    return o;
}

/* ---- streams: the filters ---- */
static u8 *inflate(struct pdf *p, const u8 *s, u32 n, u32 *outn)
{
    tinfl_decompressor *d = malloc(sizeof *d);
    u32 cap = n * 4 + 1024, len = 0;
    if (cap > p->maxstream) cap = p->maxstream;
    u8 *o = malloc(cap);
    if (!d || !o) { free(d); free(o); return 0; }
    tinfl_init(d);
    size_t ip = 0;
    for (;;) {
        size_t inb = n - ip, outb = cap - len;
        tinfl_status st = tinfl_decompress(d, s + ip, &inb, o, o + len, &outb,
                                           TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
        ip += inb;
        len += (u32)outb;
        if (st == TINFL_STATUS_DONE) break;
        if (st == TINFL_STATUS_HAS_MORE_OUTPUT) {
            if (cap >= p->maxstream) { snprintf(p->why, sizeof p->why, "a stream larger than %u KB", p->maxstream >> 10); break; }
            u32 nc = cap * 2 > p->maxstream ? p->maxstream : cap * 2;
            u8 *q = realloc(o, nc);
            if (!q) break;
            o = q;
            cap = nc;
            continue;
        }
        break;                          /* (a damaged stream: what came out is kept, as readers do) */
    }
    free(d);
    *outn = len;
    return o;
}
static u8 *predict(u8 *d, u32 *n, int pred, int colors, int bpc, int cols)
{
    if (pred < 2) return d;
    if (colors < 1 || colors > 32 || bpc < 1 || bpc > 16 || cols < 1 || cols > 100000) return d;
    u32 bpp = ((u32)colors * (u32)bpc + 7) / 8, row = ((u32)colors * (u32)bpc * (u32)cols + 7) / 8;
    if (pred == 2) {                    /* TIFF: 8 bits only */
        if (bpc != 8) return d;
        for (u32 o = 0; o + row <= *n; o += row)
            for (u32 i = bpp; i < row; i++) d[o + i] = (u8)(d[o + i] + d[o + i - bpp]);
        return d;
    }
    u32 rows = *n / (row + 1);
    u8 *out = malloc(rows * row + 1);
    if (!out) return d;
    for (u32 r = 0; r < rows; r++) {
        const u8 *in = d + r * (row + 1) + 1;
        u8 *cur = out + r * row, *up = r ? cur - row : 0;
        int f = d[r * (row + 1)];
        for (u32 i = 0; i < row; i++) {
            int a = i >= bpp ? cur[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0, x = in[i];
            if (f == 1) x += a;
            else if (f == 2) x += b;
            else if (f == 3) x += (a + b) / 2;
            else if (f == 4) { int pp = a + b - c, pa = pp > a ? pp - a : a - pp, pb = pp > b ? pp - b : b - pp, pc = pp > c ? pp - c : c - pp;
                               x += pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
            cur[i] = (u8)x;
        }
    }
    free(d);
    *n = rows * row;
    return out;
}
static u8 *ahex(const u8 *s, u32 n, u32 *on)
{
    u8 *o = malloc(n / 2 + 2);
    u32 k = 0;
    int hi = -1;
    for (u32 i = 0; o && i < n && s[i] != '>'; i++) {
        int h = hexv(s[i]);
        if (h < 0) continue;
        if (hi < 0) hi = h; else { o[k++] = (u8)(hi << 4 | h); hi = -1; }
    }
    if (o && hi >= 0) o[k++] = (u8)(hi << 4);
    *on = k;
    return o;
}
static u8 *a85(const u8 *s, u32 n, u32 *on)
{
    u32 cap = 4 * n + 8, k = 0, v = 0;      /* ('z' is 4 bytes from 1) */
    u8 *o = malloc(cap);
    int c = 0;
    if (!o) return 0;
    for (u32 i = 0; i < n; i++) {
        int ch = s[i];
        if (ch == '~') break;
        if (isws(ch)) continue;
        if (ch == 'z' && !c) { if (k + 4 > cap) break; memset(o + k, 0, 4); k += 4; continue; }
        if (ch < '!' || ch > 'u') continue;
        v = v * 85 + (u32)(ch - '!');
        if (++c == 5) {
            if (k + 4 > cap) break;
            o[k++] = (u8)(v >> 24); o[k++] = (u8)(v >> 16); o[k++] = (u8)(v >> 8); o[k++] = (u8)v;
            v = 0; c = 0;
        }
    }
    if (c > 1) {
        for (int j = c; j < 5; j++) v = v * 85 + 84;
        for (int j = 0; j < c - 1 && k < cap; j++) o[k++] = (u8)(v >> (24 - 8 * j));
    }
    *on = k;
    return o;
}
static u8 *rle(struct pdf *p, const u8 *s, u32 n, u32 *on)
{
    u32 cap = n * 2 + 64, k = 0;
    u8 *o = malloc(cap);
    for (u32 i = 0; o && i < n;) {
        int L = s[i++];
        if (L == 128) break;
        u32 cnt = L < 128 ? (u32)L + 1 : 257u - (u32)L;
        if (k + cnt > cap) {
            if (cap >= p->maxstream) break;
            u8 *q = realloc(o, cap * 2);
            if (!q) break;
            o = q; cap *= 2;
        }
        if (L < 128) { if (i + cnt > n) cnt = n - i; memcpy(o + k, s + i, cnt); i += cnt; }
        else { if (i >= n) break; memset(o + k, s[i++], cnt); }
        k += cnt;
    }
    *on = k;
    return o;
}
static u8 *lzw(struct pdf *p, const u8 *s, u32 n, u32 *on, int early)
{
    u16 *prefix = malloc(4096 * 2);
    u8 *suffix = malloc(4096), *stack = malloc(4096);
    u32 cap = n * 3 + 256, k = 0;
    u8 *o = malloc(cap);
    if (!prefix || !suffix || !stack || !o) { free(prefix); free(suffix); free(stack); free(o); return 0; }
    u32 bits = 9, next = 258, bitbuf = 0, nb = 0, i = 0;
    int old = -1;
    u8 first = 0;
    for (;;) {
        while (nb < bits && i < n) { bitbuf = bitbuf << 8 | s[i++]; nb += 8; }
        if (nb < bits) break;
        u32 code = (bitbuf >> (nb - bits)) & ((1u << bits) - 1);
        nb -= bits;
        if (code == 256) { bits = 9; next = 258; old = -1; continue; }
        if (code == 257) break;
        u32 sp = 0, c = code;
        if (old < 0) { if (code > 255) break; first = (u8)code; stack[sp++] = first; }
        else {
            if (c > next || (c == next && old < 0)) break;
            if (c == next) { stack[sp++] = first; c = (u32)old; }
            while (c > 255 && sp < 4095) { stack[sp++] = suffix[c]; c = prefix[c]; }
            stack[sp++] = (u8)c;
            first = (u8)c;
            if (next < 4096) { prefix[next] = (u16)old; suffix[next] = first; next++; }
        }
        old = (int)code;
        if (k + sp > cap) {
            if (cap >= p->maxstream) break;
            u8 *q = realloc(o, cap * 2);
            if (!q) break;
            o = q; cap *= 2;
        }
        while (sp) o[k++] = stack[--sp];
        if (next + (u32)early >= (1u << bits) && bits < 12) bits++;
    }
    free(prefix); free(suffix); free(stack);
    *on = k;
    return o;
}
u8 *pdf_stream(struct pdf *p, struct pobj *s, u32 *len)
{
    *len = 0;
    if (!s || s->t != PO_STREAM) return 0;
    if (s->slen > p->maxstream) { snprintf(p->why, sizeof p->why, "a stream of %u KB (too big)", s->slen >> 10); return 0; }
    u8 *d = malloc(s->slen + 1);
    if (!d) return 0;
    u32 n = (u32)rd(p, s->soff, d, s->slen);
    struct pobj *f = pdf_dget(p, s, "Filter"), *dp = pdf_dget(p, s, "DecodeParms");
    int nf = !f ? 0 : f->t == PO_ARR ? f->n : 1;
    for (int k = 0; k < nf && d; k++) {
        struct pobj *fk = f->t == PO_ARR ? pdf_res(p, &f->a[k]) : f;
        struct pobj *pk = !dp ? 0 : dp->t == PO_ARR ? (k < dp->n ? pdf_res(p, &dp->a[k]) : 0) : dp;
        if (!fk || fk->t != PO_NAME) break;
        const char *nm = fk->s.s;
        u8 *o = 0;
        u32 on = 0;
        if (!strcmp(nm, "FlateDecode") || !strcmp(nm, "Fl")) {
            o = inflate(p, d, n, &on);
            if (o) o = predict(o, &on, pdf_int(pdf_dget(p, pk, "Predictor"), 1), pdf_int(pdf_dget(p, pk, "Colors"), 1),
                               pdf_int(pdf_dget(p, pk, "BitsPerComponent"), 8), pdf_int(pdf_dget(p, pk, "Columns"), 1));
        } else if (!strcmp(nm, "ASCIIHexDecode") || !strcmp(nm, "AHx")) o = ahex(d, n, &on);
        else if (!strcmp(nm, "ASCII85Decode") || !strcmp(nm, "A85")) o = a85(d, n, &on);
        else if (!strcmp(nm, "RunLengthDecode") || !strcmp(nm, "RL")) o = rle(p, d, n, &on);
        else if (!strcmp(nm, "LZWDecode") || !strcmp(nm, "LZW")) {
            o = lzw(p, d, n, &on, pdf_int(pdf_dget(p, pk, "EarlyChange"), 1));
            if (o) o = predict(o, &on, pdf_int(pdf_dget(p, pk, "Predictor"), 1), pdf_int(pdf_dget(p, pk, "Colors"), 1),
                               pdf_int(pdf_dget(p, pk, "BitsPerComponent"), 8), pdf_int(pdf_dget(p, pk, "Columns"), 1));
        } else {                        /* DCT, JPX, JBIG2, CCITT: left to the caller, said in why */
            snprintf(p->why, sizeof p->why, "%s", nm);
            if (k < nf - 1) { free(d); return 0; }
            *len = n;
            return d;
        }
        free(d);
        d = o;
        n = on;
    }
    if (d) { p->why[0] = 0; *len = n; }
    return d;
}

/* ---- the cross-reference ---- */
static int grow(struct pdf *p, u32 n)
{
    if (n <= p->nobj) return 0;
    if (n > PDF_MAXOBJ) return -1;
    u32 *off = realloc(p->off, n * 4);
    if (off) p->off = off;
    u16 *gen = realloc(p->gen, n * 2);
    if (gen) p->gen = gen;
    u8 *type = realloc(p->type, n);
    if (type) p->type = type;
    struct pobj **c = realloc(p->cache, n * sizeof *c);
    if (c) p->cache = c;
    u8 *sn = realloc(p->seen, n);
    if (sn) p->seen = sn;
    if (!off || !gen || !type || !c || !sn) return -1;
    memset(p->type + p->nobj, 0, n - p->nobj);
    memset(p->seen + p->nobj, 0, n - p->nobj);
    memset(p->cache + p->nobj, 0, (n - p->nobj) * sizeof *c);
    p->nobj = n;
    return 0;
}
static void set(struct pdf *p, u32 num, int type, u32 off, u32 gen)
{
    if (num >= p->nobj || p->seen[num]) return;    /* (the newest section is read first: it wins) */
    p->seen[num] = 1;
    p->type[num] = (u8)type;
    p->off[num] = off;
    p->gen[num] = (u16)gen;
}
static int xref_table(struct pdf *p, u32 off, struct pobj **trailer)
{
    for (u32 win = 65536; win <= (16u << 20); win *= 4) {
        u8 *b = malloc(win);
        if (!b) return -1;
        int n = rd(p, off, b, win);
        struct plex l = { p, b, (u32)(n < 0 ? 0 : n), 4, 0 };
        struct pobj a, c;
        int ok = 1;
        for (;;) {
            u32 save = l.i;
            if (!plex_obj(&l, &a, 0)) { ok = 0; break; }
            if (a.t == PO_OP && a.s.len == 7 && !memcmp(a.s.s, "trailer", 7)) break;
            if (a.t != PO_NUM || !plex_obj(&l, &c, 0) || c.t != PO_NUM || a.v < 0 || c.v < 0) { ok = 0; break; }
            u32 start = (u32)a.v, cnt = (u32)c.v;
            if (start + cnt > PDF_MAXOBJ || start + cnt < start) { ok = 0; break; }
            if (grow(p, start + cnt) < 0) { ok = 0; break; }
            skipws(&l);
            for (u32 i = 0; i < cnt; i++) {
                if (l.i + 18 > l.n) { l.more = 1; ok = 0; break; }
                const u8 *e = l.b + l.i;
                u32 o = 0, g = 0;
                for (int j = 0; j < 10; j++) o = o * 10 + (u32)(e[j] >= '0' && e[j] <= '9' ? e[j] - '0' : 0);
                for (int j = 11; j < 16; j++) g = g * 10 + (u32)(e[j] >= '0' && e[j] <= '9' ? e[j] - '0' : 0);
                if (e[17] == 'n' && o < p->size) set(p, start + i, 1, o, g);
                else if (e[17] == 'f') set(p, start + i, 0, 0, 0);
                l.i += 18;
                while (l.i < l.n && (l.b[l.i] == ' ' || l.b[l.i] == '\r' || l.b[l.i] == '\n')) l.i++;
            }
            (void)save;
            if (!ok) break;
        }
        if (ok) {
            struct pobj *t = pdf_alloc(p, sizeof *t);
            if (t && plex_obj(&l, t, 0) && t->t == PO_DICT) { *trailer = t; free(b); return 0; }
            ok = 0;
        }
        int more = l.more && (u32)n == win;
        free(b);
        if (!more) return -1;
    }
    return -1;
}
static int xref_stream(struct pdf *p, u32 off, struct pobj **trailer)
{
    struct pobj *s = read_at(p, off, 0);
    if (!s || s->t != PO_STREAM || !pdf_isname(pdf_dget(p, s, "Type"), "XRef")) return -1;
    int size = pdf_int(pdf_dget(p, s, "Size"), 0);
    if (size <= 0 || size > PDF_MAXOBJ || grow(p, (u32)size) < 0) return -1;
    struct pobj *w = pdf_dget(p, s, "W"), *idx = pdf_dget(p, s, "Index");
    if (!w || w->t != PO_ARR || w->n < 3) return -1;
    int W[3];
    for (int i = 0; i < 3; i++) { W[i] = pdf_int(pdf_res(p, &w->a[i]), -1); if (W[i] < 0 || W[i] > 8) return -1; }
    u32 rl = (u32)(W[0] + W[1] + W[2]), len;
    if (!rl) return -1;
    u8 *d = pdf_stream(p, s, &len);
    if (!d) return -1;
    u32 pos = 0, nsec = idx && idx->t == PO_ARR ? idx->n / 2 : 1;
    for (u32 k = 0; k < nsec; k++) {
        u32 start = idx && idx->t == PO_ARR ? (u32)pdf_int(&idx->a[2 * k], 0) : 0;
        u32 cnt = idx && idx->t == PO_ARR ? (u32)pdf_int(&idx->a[2 * k + 1], 0) : (u32)size;
        for (u32 i = 0; i < cnt && pos + rl <= len; i++, pos += rl) {
            u32 f[3] = { 1, 0, 0 };
            const u8 *e = d + pos;
            for (int j = 0; j < 3; j++) {
                if (!W[j]) continue;
                u32 v = 0;
                for (int q = 0; q < W[j]; q++) v = v << 8 | *e++;
                f[j] = v;
            }
            u32 num = start + i;
            if (num >= p->nobj) continue;
            if (f[0] == 1 && f[1] < p->size) set(p, num, 1, f[1], f[2]);
            else if (f[0] == 2) set(p, num, 2, f[1], f[2]);
            else if (f[0] == 0) set(p, num, 0, 0, 0);
        }
    }
    free(d);
    *trailer = s;
    return 0;
}
/* the whole file scanned for "N G obj" (and the last trailer): a file whose xref is missing or wrong */
static int rebuild(struct pdf *p)
{
    u8 *b = malloc(65536 + 64);
    if (!b) return -1;
    struct pobj *trailer = 0;
    for (u32 o = 0; o < p->size; o += 65536) {
        int n = rd(p, o, b, 65536 + 64);
        if (n <= 0) break;
        for (int i = 0; i < n && i < 65536; i++) {
            if (b[i] == 'o' && i + 3 <= n && !memcmp(b + i, "obj", 3) && i >= 4 && isws(b[i - 1])) {
                int j = i - 1;
                while (j > 0 && isws(b[j])) j--;
                int ge = j;
                while (j >= 0 && b[j] >= '0' && b[j] <= '9') j--;
                if (j == ge) continue;
                int gs = j + 1;
                while (j >= 0 && isws(b[j])) j--;
                int ne = j;
                while (j >= 0 && b[j] >= '0' && b[j] <= '9') j--;
                if (j == ne || (j >= 0 && !isws(b[j]) && !isdel(b[j]))) continue;
                u32 num = 0;
                for (int q = j + 1; q <= ne; q++) num = num * 10 + (u32)(b[q] - '0');
                (void)gs;
                if (num == 0 || num >= PDF_MAXOBJ) continue;
                if (grow(p, num + 1) < 0) break;
                p->type[num] = 1;               /* (the last one in the file wins: as an update) */
                p->off[num] = o + (u32)j + 1;
                p->gen[num] = 0;
            } else if (b[i] == 't' && i + 7 <= n && !memcmp(b + i, "trailer", 7)) {
                struct plex l = { p, b, (u32)n, (u32)i + 7, 0 };
                struct pobj *t = pdf_alloc(p, sizeof *t);
                if (t && plex_obj(&l, t, 0) && t->t == PO_DICT) trailer = t;
            }
        }
    }
    free(b);
    if (!trailer) {                     /* no trailer: the catalog found among the objects */
        for (u32 i = 1; i < p->nobj; i++) {
            struct pobj *o = p->type[i] ? pdf_get(p, i) : 0;
            if (o && o->t == PO_DICT && pdf_isname(pdf_dget(p, o, "Type"), "Catalog")) {
                trailer = pdf_alloc(p, sizeof *trailer);
                if (!trailer) return -1;
                trailer->t = PO_DICT;
                trailer->n = 1;
                trailer->a = pdf_alloc(p, 2 * sizeof *trailer->a);
                if (!trailer->a) return -1;
                trailer->a[0].t = PO_NAME; trailer->a[0].s.s = "Root"; trailer->a[0].s.len = 4;
                trailer->a[1].t = PO_REF; trailer->a[1].r.num = i;
                break;
            }
        }
    }
    p->trailer = trailer;
    return trailer ? 0 : -1;
}
static int read_xref(struct pdf *p)
{
    u8 tail[1024];
    u32 t0 = p->size > 1024 ? p->size - 1024 : 0;
    int n = rd(p, t0, tail, 1024);
    u32 start = 0;
    int found = 0;
    for (int i = n - 9; i >= 0; i--)
        if (!memcmp(tail + i, "startxref", 9)) {
            struct plex l = { p, tail, (u32)n, (u32)i + 9, 0 };
            struct pobj o;
            if (plex_obj(&l, &o, 0) && o.t == PO_NUM && o.isint && o.v >= 0) { start = (u32)o.v; found = 1; }
            break;
        }
    if (!found) return -1;
    u32 offs[32];
    int nsec = 0;
    struct pobj *first = 0;
    for (u32 off = start; nsec < 32;) {
        for (int k = 0; k < nsec; k++) if (offs[k] == off) { off = 0; break; }   /* (a loop of /Prev) */
        if (!off || off >= p->size) break;
        offs[nsec++] = off;
        u8 kw[4];
        struct pobj *tr = 0;
        int r = rd(p, off, kw, 4) == 4 && !memcmp(kw, "xref", 4) ? xref_table(p, off, &tr) : xref_stream(p, off, &tr);
        if (r < 0 || !tr) return -1;
        if (!first) first = tr;
        struct pobj *xs = pdf_dget(p, tr, "XRefStm");    /* a hybrid file: its stream too */
        if (xs && xs->t == PO_NUM) { struct pobj *t2; xref_stream(p, (u32)pdf_int(xs, 0), &t2); }
        struct pobj *pv = pdf_dget(p, tr, "Prev");
        off = pv && pv->t == PO_NUM && pv->isint && pv->v > 0 ? (u32)pv->v : 0;
    }
    p->trailer = first;
    return first ? 0 : -1;
}

/* ---- the pages ---- */
static void inherit_box(struct pdf *p, struct pobj *node, s32 *box)
{
    struct pobj *b = pdf_dget(p, node, "CropBox");
    if (!b || b->t != PO_ARR || b->n != 4) b = pdf_dget(p, node, "MediaBox");
    if (b && b->t == PO_ARR && b->n == 4)
        for (int i = 0; i < 4; i++) box[i] = pdf_num(pdf_res(p, &b->a[i]), box[i]);
}
static void walk(struct pdf *p, struct pobj *node, struct pobj *res, s32 *box, int rot, int depth, u32 *cap)
{
    if (!node || depth > 32 || p->npages >= 20000) return;
    struct pobj *r = pdf_dget(p, node, "Resources");
    if (r) res = r;
    s32 b[4] = { box[0], box[1], box[2], box[3] };
    inherit_box(p, node, b);
    struct pobj *ro = pdf_dget(p, node, "Rotate");
    if (ro) rot = pdf_int(ro, 0);
    struct pobj *kids = pdf_dget(p, node, "Kids");
    if (kids && kids->t == PO_ARR) {
        for (u32 i = 0; i < kids->n; i++) {
            struct pobj *k = pdf_res(p, &kids->a[i]);
            if (k == node) continue;
            walk(p, k, res, b, rot, depth + 1, cap);
        }
        return;
    }
    if (p->npages == *cap) {
        u32 nc = *cap ? *cap * 2 : 16;
        struct pobj **pg = realloc(p->page, nc * sizeof *pg), **rs = pg ? realloc(p->pres, nc * sizeof *rs) : 0;
        if (pg) p->page = pg;
        if (rs) p->pres = rs;
        s32 (*bx)[4] = rs ? realloc(p->box, nc * sizeof *bx) : 0;
        if (bx) p->box = bx;
        u16 *rt = bx ? realloc(p->rot, nc * sizeof *rt) : 0;
        if (rt) p->rot = rt;
        if (!pg || !rs || !bx || !rt) return;
        *cap = nc;
    }
    rot = ((rot % 360) + 360) % 360;
    p->page[p->npages] = node;
    p->pres[p->npages] = res;
    memcpy(p->box[p->npages], b, sizeof b);
    p->rot[p->npages] = (u16)(rot / 90 * 90);
    p->npages++;
}

int pdf_open(struct pdf *p, const char *path)
{
    memset(p, 0, sizeof *p);
    p->maxstream = 4u << 20;
    p->fd = sys_open(path, O_RDONLY);
    if (p->fd < 0) { snprintf(p->why, sizeof p->why, "%s", zstrerror(p->fd) ? zstrerror(p->fd) : "cannot open"); return p->fd; }
    struct ustat st;
    if (sys_fstat(p->fd, &st) < 0) { pdf_close(p); return -EIO; }
    p->size = st.size;
    u8 h[8];
    if (rd(p, 0, h, 8) < 5 || memcmp(h, "%PDF-", 5)) {
        u8 *b = malloc(1024);           /* (the header may come after some bytes: within the first KB) */
        int n = b ? rd(p, 0, b, 1024) : 0, ok = 0;
        for (int i = 0; i + 5 <= n && !ok; i++) ok = !memcmp(b + i, "%PDF-", 5);
        free(b);
        if (!ok) { snprintf(p->why, sizeof p->why, "not a PDF file"); pdf_close(p); return -EINVAL; }
    }
    if (read_xref(p) < 0 || !pdf_dget(p, p->trailer, "Root")) {
        for (u32 i = 0; i < p->nobj; i++) p->cache[i] = 0;    /* (the arena keeps what was read; references only) */
        p->nobj = 0;
        if (rebuild(p) < 0) { snprintf(p->why, sizeof p->why, "the file's structure is damaged beyond repair"); pdf_close(p); return -EINVAL; }
    }
    if (pdf_dget(p, p->trailer, "Encrypt")) {
        p->encrypted = 1;
        snprintf(p->why, sizeof p->why, "an encrypted PDF (not supported yet)");
        pdf_close(p);
        return -EACCES;
    }
    struct pobj *root = pdf_dget(p, p->trailer, "Root"), *pages = pdf_dget(p, root, "Pages");
    s32 box[4] = { 0, 0, FX(612), FX(792) };
    u32 cap = 0;
    walk(p, pages, 0, box, 0, 0, &cap);
    if (!p->npages) { snprintf(p->why, sizeof p->why, "no pages found"); pdf_close(p); return -EINVAL; }
    return 0;
}
void pdf_close(struct pdf *p)
{
    if (p->fd >= 0) sys_close(p->fd);
    p->fd = -1;
    free(p->off); free(p->gen); free(p->type); free(p->cache); free(p->seen);
    p->seen = 0;
    free(p->page); free(p->pres); free(p->box); free(p->rot);
    p->off = 0; p->gen = 0; p->type = 0; p->cache = 0; p->page = 0; p->pres = 0; p->box = 0; p->rot = 0;
    p->nobj = p->npages = 0;
    for (struct arena *a = p->ar, *n; a; a = n) { n = a->next; free(a); }
    p->ar = 0;
}
