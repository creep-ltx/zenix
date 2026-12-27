/* SPDX-License-Identifier: GPL-2.0-only */
/* The spelling checker (wspell.h; DESIGN D127 4.5, docs/d127-office.md 21): a Hunspell dictionary as tools/mkspell.py
 * packed it (ZSD1). The words stay on the disk, sorted in blocks of 128 that are read when a word is looked up and
 * kept, the last 24 of them; in memory are the blocks' first words, the flag sets and the affix rules. A word is right
 * when it is in the list, or is one of the list with a suffix or prefix its flags allow, or is made of such words as
 * the dictionary's compound flags allow (Swedish), or its parts between hyphens are. Not Hunspell's code, and not all
 * of what Hunspell does: compound rules by pattern (COMPOUNDRULE), two affixes of one kind and conversion tables are
 * left out. A part of the program (/usr/lib/zenith-office/spell); no system calls but files. */
#include "wspell.h"

#define NCACHE 24
#define WMAX 80                         /* a word's most bytes */
struct rule { u8 kind, cross, ls, la, lc, ncont; u16 flag; const u8 *strip, *add, *cond, *cont; };
struct spell {
    int fd;
    unsigned nwords, nblocks, per;
    u8 *mem;                            /* the index, the flag sets, the rules: one piece */
    const u8 *keyidx, *keys, *blkidx, *sets, *aff;
    const u8 **set;                     /* each flag set's place */
    unsigned nset;
    u16 f_need, f_forbid, f_only, f_begin, f_mid, f_end, f_permit, f_nosug, f_keep, f_cpd, f_ucase;
    u8 cmin, cmax, bits;
    const u8 *tryc; unsigned ntry;
    const u8 *rep; unsigned nrep;
    struct rule *rule; unsigned nrule;
    u16 sfx_by[256], pfx_by[256];       /* the first rule whose added text ends (begins) with a byte, + 1; then next[] */
    u16 *next;
    struct { unsigned blk, used; u8 *p; unsigned n; } cache[NCACHE];
    unsigned clock, mem_n, reads;
    char **user; unsigned nuser, cuser; /* the user's own words */
    char userpath[200];
};
static unsigned g16(const u8 *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned g32(const u8 *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }

static void sp_close(struct spell *s)
{
    if (!s) return;
    if (s->fd >= 0) sys_close(s->fd);
    for (int i = 0; i < NCACHE; i++) free(s->cache[i].p);
    for (unsigned i = 0; i < s->nuser; i++) free(s->user[i]);
    free(s->user); free(s->mem); free(s->set); free(s->rule); free(s->next);
    free(s);
}
static int rd(int fd, unsigned at, void *p, unsigned n)
{
    if (sys_lseek(fd, (int)at, 0) != (int)at) return -1;
    for (unsigned k = 0; k < n; ) { int r = sys_read(fd, (char *)p + k, n - k); if (r <= 0) return -1; k += (unsigned)r; }
    return 0;
}
static void user_load(struct spell *s)
{
    unsigned n;
    char *t = s->userpath[0] ? zslurp(s->userpath, 256u << 10, &n) : 0;
    if (!t) return;
    for (char *p = t, *e; *p; p = e) {
        for (e = p; *e && *e != '\n'; e++) ;
        unsigned len = (unsigned)(e - p);
        if (*e) e++;
        if (!len || len >= WMAX) continue;
        if (s->nuser == s->cuser) { unsigned c = s->cuser ? s->cuser * 2 : 32; char **q = realloc(s->user, c * sizeof *q); if (!q) break; s->user = q; s->cuser = c; }
        if (!(s->user[s->nuser] = malloc(len + 1))) break;
        memcpy(s->user[s->nuser], p, len);
        s->user[s->nuser++][len] = 0;
    }
    free(t);
}
static struct spell *sp_open(const char *file, const char *userwords, const char **why)
{
    static const char *bad = "is not a dictionary this program reads", *mem = "not enough memory for it";
    u8 h[52];
    struct spell *s = calloc(1, sizeof *s);
    if (!s) { *why = mem; return 0; }
    s->fd = sys_open(file, O_RDONLY);
    if (s->fd < 0) { *why = "is not installed"; free(s); return 0; }
    *why = bad;
    if (rd(s->fd, 0, h, sizeof h) || memcmp(h, "ZSD1", 4) || g32(h + 4) != 1) { sp_close(s); return 0; }
    s->nwords = g32(h + 8); s->nblocks = g32(h + 12); s->per = g32(h + 16);
    unsigned o_keyidx = g32(h + 20), o_keys = g32(h + 24), n_keys = g32(h + 28), o_blkidx = g32(h + 32), o_sets = g32(h + 36), n_sets = g32(h + 40), o_aff = g32(h + 44), n_aff = g32(h + 48);
    unsigned end = o_aff + n_aff;
    /* everything read is checked: the file may be anything */
    if (!s->nblocks || s->nblocks > 100000 || s->per < 1 || s->per > 4096 || o_keyidx != 52 || o_keys != 52 + 4 * s->nblocks || n_keys > (4u << 20) || o_blkidx < o_keys + n_keys ||
        o_blkidx > o_keys + n_keys + 3 || o_sets != o_blkidx + 4 * (s->nblocks + 1) || n_sets < 2 || n_sets > (2u << 20) || o_aff != o_sets + n_sets || n_aff < 28 || n_aff > (1u << 20)) { sp_close(s); return 0; }
    if (!(s->mem = malloc(end - 52 + 8))) { *why = mem; sp_close(s); return 0; }
    if (rd(s->fd, 52, s->mem, end - 52)) { sp_close(s); return 0; }
    s->mem_n = end - 52;
    s->keyidx = s->mem; s->keys = s->mem + (o_keys - 52); s->blkidx = s->mem + (o_blkidx - 52); s->sets = s->mem + (o_sets - 52); s->aff = s->mem + (o_aff - 52);
    for (unsigned i = 0; i < s->nblocks; i++) { unsigned k = g32(s->keyidx + 4 * i); if (k >= n_keys || k + 1 + s->keys[k] > n_keys) { sp_close(s); return 0; } }
    for (unsigned i = 0; i < s->nblocks; i++) { unsigned a = g32(s->blkidx + 4 * i), b = g32(s->blkidx + 4 * i + 4); if (a < end || b < a || b - a > (256u << 10)) { sp_close(s); return 0; } }
    s->nset = g16(s->sets);
    if (!s->nset || !(s->set = calloc(s->nset, sizeof *s->set))) { *why = mem; sp_close(s); return 0; }
    const u8 *p = s->sets + 2, *e = s->sets + n_sets;
    for (unsigned i = 0; i < s->nset; i++) { if (p >= e || p + 1 + 2 * p[0] > e) { sp_close(s); return 0; } s->set[i] = p; p += 1 + 2 * p[0]; }
    p = s->aff; e = s->aff + n_aff;
    u16 *sp[11] = { &s->f_need, &s->f_forbid, &s->f_only, &s->f_begin, &s->f_mid, &s->f_end, &s->f_permit, &s->f_nosug, &s->f_keep, &s->f_cpd, &s->f_ucase };
    for (int i = 0; i < 11; i++, p += 2) *sp[i] = (u16)g16(p);
    s->cmin = p[0] ? p[0] : 1; s->cmax = p[1] ? p[1] < 8 ? p[1] : 8 : 4; s->bits = p[2];
    p += 4;
#define NEED(n) if ((unsigned)(e - p) < (unsigned)(n)) { sp_close(s); return 0; }
    NEED(2); s->ntry = g16(p); p += 2; NEED(s->ntry); s->tryc = p; p += s->ntry;
    NEED(2); s->nrep = g16(p); p += 2; s->rep = p;
    for (unsigned i = 0; i < s->nrep; i++) { NEED(1); NEED(1 + p[0] + 1); p += 1 + p[0]; NEED(1 + p[0]); p += 1 + p[0]; }
    NEED(2); s->nrule = g16(p); p += 2;
    if (s->nrule > 20000 || !(s->rule = calloc(s->nrule + 1, sizeof *s->rule)) || !(s->next = calloc(s->nrule + 1, sizeof *s->next))) { *why = mem; sp_close(s); return 0; }
    for (unsigned i = 0; i < s->nrule; i++) {
        struct rule *r = &s->rule[i];
        NEED(5);
        r->kind = p[0]; r->cross = p[1]; r->flag = (u16)g16(p + 2); p += 4;
        r->ls = p[0]; NEED(1 + r->ls + 1); r->strip = p + 1; p += 1 + r->ls;
        r->la = p[0]; NEED(1 + r->la + 1); r->add = p + 1; p += 1 + r->la;
        r->lc = p[0]; NEED(1 + r->lc + 1); r->cond = p + 1; p += 1 + r->lc;
        r->ncont = p[0]; NEED(1 + 2 * r->ncont); r->cont = p + 1; p += 1 + 2 * r->ncont;
        if (r->ls > 60 || r->la > 60) { sp_close(s); return 0; }
        /* found by the byte its added text ends with (a suffix) or begins with (a prefix); 0: it adds nothing */
        u16 *by = r->kind ? s->pfx_by : s->sfx_by;
        unsigned c = r->la ? (r->kind ? r->add[0] : r->add[r->la - 1]) : 0;
        s->next[i] = by[c];
        by[c] = (u16)(i + 1);
    }
    for (int i = 0; i < NCACHE; i++) s->cache[i].blk = ~0u;
    if (userwords) snprintf(s->userpath, sizeof s->userpath, "%s", userwords);
    user_load(s);
    *why = 0;
    return s;
}

/* ---- the list ---- */
static const u8 *block(struct spell *s, unsigned b, unsigned *n)
{
    int lru = 0;
    for (int i = 0; i < NCACHE; i++) {
        if (s->cache[i].blk == b) { s->cache[i].used = ++s->clock; *n = s->cache[i].n; return s->cache[i].p; }
        if (s->cache[i].used < s->cache[lru].used) lru = i;
    }
    unsigned at = g32(s->blkidx + 4 * b), len = g32(s->blkidx + 4 * b + 4) - at;
    u8 *p = realloc(s->cache[lru].p, len + 1);
    if (!p) return 0;
    s->cache[lru].p = p;
    s->cache[lru].blk = ~0u;
    if (rd(s->fd, at, p, len)) return 0;
    s->reads++;
    s->cache[lru].blk = b;
    s->cache[lru].n = len;
    s->cache[lru].used = ++s->clock;
    *n = len;
    return p;
}
static int cmp(const u8 *a, unsigned an, const u8 *b, unsigned bn)
{
    unsigned n = an < bn ? an : bn;
    int r = memcmp(a, b, n);
    return r ? r : an < bn ? -1 : an > bn;
}
/* a word of the list -> its flag set's number + 1, 0: not there */
static unsigned lookup(struct spell *s, const u8 *w, unsigned n)
{
    if (!n || n > 120) return 0;
    unsigned lo = 0, hi = s->nblocks;   /* the last block whose first word is not after w */
    while (hi - lo > 1) {
        unsigned m = (lo + hi) / 2;
        const u8 *k = s->keys + g32(s->keyidx + 4 * m);
        if (cmp(k + 1, k[0], w, n) <= 0) lo = m; else hi = m;
    }
    unsigned len;
    const u8 *p = block(s, lo, &len), *e;
    unsigned m = 0;                     /* the bytes the word before shares with w (it stands before w in the order) */
    if (!p) return 0;
    for (e = p + len; p + 2 <= e; ) {
        unsigned pre = p[0], suf = p[1], k = 0;
        const u8 *b = p + 2;
        if (p + 2 + suf + 1 > e) return 0;
        p += 2 + suf;
        unsigned set = *p++;
        if (set == 255) { if (p + 2 > e) return 0; set = g16(p); p += 2; }
        if (pre > m) continue;          /* (it differs from w where the word before did: no byte of it is looked at) */
        while (k < suf && pre + k < n && b[k] == w[pre + k]) k++;
        m = pre + k;
        if (k == suf && m == n) return set < s->nset ? set + 1 : 1;
        if (k < suf && (m == n || b[k] > w[m])) return 0;       /* past where w would stand */
    }
    return 0;
}
static int has(const struct spell *s, unsigned set1, unsigned flag)    /* set1: a set's number + 1 */
{
    if (!flag || !set1) return 0;
    const u8 *p = s->set[set1 - 1];
    for (unsigned i = 0; i < p[0]; i++) if (g16(p + 1 + 2 * i) == flag) return 1;
    return 0;
}
static int cont_has(const struct rule *r, unsigned flag)
{
    for (unsigned i = 0; flag && i < r->ncont; i++) if (g16(r->cont + 2 * i) == flag) return 1;
    return 0;
}
/* ---- UTF-8 by the character ---- */
static unsigned u8get(const u8 *p, unsigned n, unsigned *k)
{
    unsigned c = p[0], l = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (l > n) l = 1;
    if (l == 1) { *k = 1; return c; }
    c &= 0xFFu >> (l + 1);
    for (unsigned i = 1; i < l; i++) c = c << 6 | (p[i] & 0x3F);
    *k = l;
    return c;
}
static unsigned u8put(u8 *o, unsigned c)
{
    if (c < 0x80) { o[0] = (u8)c; return 1; }
    if (c < 0x800) { o[0] = (u8)(0xC0 | c >> 6); o[1] = (u8)(0x80 | (c & 0x3F)); return 2; }
    o[0] = (u8)(0xE0 | c >> 12); o[1] = (u8)(0x80 | (c >> 6 & 0x3F)); o[2] = (u8)(0x80 | (c & 0x3F));
    return 3;
}
static unsigned lower(unsigned c)
{
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c | 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c + (c & 1);
    return c;
}
static unsigned upper(unsigned c)
{
    if (c < 0x80) return c >= 'a' && c <= 'z' ? c - 32 : c;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9) || (c >= 0x430 && c <= 0x44F)) return c - 32;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c & ~1u;
    return c;
}
/* a condition ("[^aeiou]y", "."s) at the end (a suffix's) or the beginning (a prefix's) of text */
static int cond_ok(const u8 *c, unsigned cl, const u8 *t, unsigned tn, int at_end)
{
    /* the condition's characters, counted: each is a character, a dot or a [set] */
    unsigned items = 0, i, k;
    for (i = 0; i < cl; items++) {
        if (c[i] == '[') { while (i < cl && c[i] != ']') i++; i++; }
        else { u8get(c + i, cl - i, &k); i += k; }
    }
    if (!items) return 1;
    unsigned pos = 0;
    if (at_end) {                       /* the text's last `items` characters */
        unsigned chars = 0, j = tn;
        while (j > 0 && chars < items) { j--; while (j > 0 && (t[j] & 0xC0) == 0x80) j--; chars++; }
        if (chars < items) return 0;
        pos = j;
    }
    for (i = 0; i < cl; ) {
        if (pos >= tn) return 0;
        unsigned tc = u8get(t + pos, tn - pos, &k);
        pos += k;
        if (c[i] == '[') {
            int neg = i + 1 < cl && c[i + 1] == '^', in = 0;
            for (i += neg ? 2 : 1; i < cl && c[i] != ']'; i += k) if (u8get(c + i, cl - i, &k) == tc) in = 1;
            i++;
            if (in == neg) return 0;
        } else {
            unsigned cc = u8get(c + i, cl - i, &k);
            i += k;
            if (cc != '.' && cc != tc) return 0;
        }
    }
    return 1;
}
/* is w a word as `role` asks: 0 alone, 1 a compound's first part, 2 a middle one, 3 its last. -> 1; 2: forbidden */
enum { ALONE, BEGIN, MIDDLE, END };
static int flags_ok(const struct spell *s, unsigned set, const struct rule *r, const struct rule *r2, int role)
{
#define HAS(f) (has(s, set, f) || (r && cont_has(r, f)) || (r2 && cont_has(r2, f)))
    if (has(s, set, s->f_forbid)) return 2;
    if (!r && !r2 && has(s, set, s->f_need)) return 0;
    if (role == ALONE) return !HAS(s->f_only);
    unsigned want = role == BEGIN ? s->f_begin : role == MIDDLE ? s->f_mid : s->f_end;
    if (!HAS(want) && !HAS(s->f_cpd)) return 0;
    /* an affix inside a compound only where the dictionary permits it: a suffix not on the last part, a prefix not on the first */
    if (r && !r->kind && role != END && !cont_has(r, s->f_permit)) return 0;
    if (r && r->kind && role != BEGIN && !cont_has(r, s->f_permit)) return 0;
    if (r2 && role != END && !cont_has(r2, s->f_permit)) return 0;
    return 1;
}
static int word_ok(struct spell *s, const u8 *w, unsigned n, int role)
{
    u8 st[WMAX + 64], st2[WMAX + 128];
    if (!n || n > WMAX) return 0;
    unsigned set = lookup(s, w, n);
    if (set) { int r = flags_ok(s, set, 0, 0, role); if (r) return r; }
    /* a suffix taken off: the rules whose added text is the word's end, and those that add nothing */
    for (int pass = 0; pass < 2; pass++)
        for (unsigned i = pass ? s->sfx_by[0] : s->sfx_by[w[n - 1]]; i; i = s->next[i - 1]) {
            const struct rule *r = &s->rule[i - 1];
            if (r->la > n || (r->la == n && !r->ls) || memcmp(w + n - r->la, r->add, r->la)) continue;
            unsigned sn = n - r->la + r->ls;
            if (sn > WMAX) continue;
            memcpy(st, w, n - r->la);
            memcpy(st + n - r->la, r->strip, r->ls);
            if (!cond_ok(r->cond, r->lc, st, sn, 1)) continue;
            set = lookup(s, st, sn);
            if (set && has(s, set, r->flag)) { int k = flags_ok(s, set, r, 0, role); if (k) return k; }
        }
    /* a prefix taken off, and with it a suffix when both rules cross */
    for (int pass = 0; pass < 2; pass++)
        for (unsigned i = pass ? s->pfx_by[0] : s->pfx_by[w[0]]; i; i = s->next[i - 1]) {
            const struct rule *r = &s->rule[i - 1];
            if (r->la > n || (r->la == n && !r->ls) || memcmp(w, r->add, r->la)) continue;
            unsigned sn = n - r->la + r->ls;
            if (sn > WMAX) continue;
            memcpy(st, r->strip, r->ls);
            memcpy(st + r->ls, w + r->la, n - r->la);
            if (!cond_ok(r->cond, r->lc, st, sn, 0)) continue;
            set = lookup(s, st, sn);
            if (set && has(s, set, r->flag)) { int k = flags_ok(s, set, r, 0, role); if (k) return k; }
            if (!r->cross) continue;
            for (int p2 = 0; p2 < 2; p2++)
                for (unsigned j = p2 ? s->sfx_by[0] : s->sfx_by[st[sn - 1]]; j; j = s->next[j - 1]) {
                    const struct rule *q = &s->rule[j - 1];
                    if (!q->cross || q->la > sn || (q->la == sn && !q->ls) || memcmp(st + sn - q->la, q->add, q->la)) continue;
                    unsigned tn = sn - q->la + q->ls;
                    if (tn > WMAX) continue;
                    memcpy(st2, st, sn - q->la);
                    memcpy(st2 + sn - q->la, q->strip, q->ls);
                    if (!cond_ok(q->cond, q->lc, st2, tn, 1)) continue;
                    set = lookup(s, st2, tn);
                    if (set && has(s, set, r->flag) && has(s, set, q->flag)) { int k = flags_ok(s, set, r, q, role); if (k) return k; }
                }
        }
    return 0;
}
static unsigned nchars(const u8 *w, unsigned n) { unsigned c = 0; for (unsigned i = 0; i < n; i++) c += (w[i] & 0xC0) != 0x80; return c; }
/* w made of the list's words as the compound flags allow; parts: how many stand before it */
static int compound(struct spell *s, const u8 *w, unsigned n, int parts)
{
    u8 first[WMAX + 8];
    if (n > WMAX) return 0;
    for (unsigned i = 1; i < n; i++) {
        if ((w[i] & 0xC0) == 0x80) continue;
        if (nchars(w, i) < s->cmin || nchars(w + i, n - i) < s->cmin) continue;
        for (int tri = 0; tri < 2; tri++) {     /* (tri: "fallucka" is fall + lucka, a triple letter written double) */
            unsigned fn = i;
            memcpy(first, w, i);
            if (tri) {
                if (!(s->bits & 2) || i < 2 || w[i - 1] >= 0x80 || w[i - 1] != w[i]) break;
                first[fn++] = w[i];
            }
            if (word_ok(s, first, fn, parts ? MIDDLE : BEGIN) != 1) continue;
            if ((s->bits & 1) && !tri && i >= 2 && w[i - 1] < 0x80 && w[i - 1] == w[i - 2] && w[i] == w[i - 1]) continue;    /* three alike in a row */
            if (word_ok(s, w + i, n - i, END) == 1) {
                if ((s->bits & 4) && fn == n - i && !memcmp(first, w + i, fn)) continue;       /* the same word twice */
                return 1;
            }
            if (parts + 2 < s->cmax && compound(s, w + i, n - i, parts + 1)) return 1;
        }
    }
    return 0;
}
static int in_user(const struct spell *s, const u8 *w, unsigned n)
{
    for (unsigned i = 0; i < s->nuser; i++) if (strlen(s->user[i]) == n && !memcmp(s->user[i], w, n)) return 1;
    return 0;
}
/* one form of a word: in the list, the user's, or a compound */
static int form_ok(struct spell *s, const u8 *w, unsigned n, int deep)
{
    int r = word_ok(s, w, n, ALONE);
    if (r) return r == 1;
    if (in_user(s, w, n)) return 1;
    return deep && (s->f_begin || s->f_cpd) && n >= 2u * s->cmin && compound(s, w, n, 0);
}
static int check_n(struct spell *s, const char *word, int len, int deep)
{
    u8 w[WMAX + 4], v[WMAX + 4];
    unsigned n = 0, k, up = 0, low = 0, chars = 0, first_up = 0;
    if (len <= 0) return 1;
    /* the word as the list has it: a typographic apostrophe is a plain one; none at its ends */
    for (int i = 0; i < len && n < WMAX; ) {
        unsigned c = u8get((const u8 *)word + i, (unsigned)(len - i), &k);
        i += (int)k;
        if (c == 0x2019) c = '\'';
        if (c >= '0' && c <= '9') return 1;     /* (numbers and what has one in it are not words) */
        n += u8put(w + n, c);
    }
    if (n >= WMAX) return 1;
    while (n && (w[n - 1] == '\'' || w[n - 1] == '-' || w[n - 1] == '.')) n--;
    unsigned a = 0;
    while (a < n && (w[a] == '\'' || w[a] == '-')) a++;
    if (a) { memmove(w, w + a, n - a); n -= a; }
    if (!n) return 1;
    if (form_ok(s, w, n, deep)) return 1;
    /* capitals: a sentence's first word and a heading in capitals are the list's small-lettered words */
    for (unsigned i = 0; i < n; i += k, chars++) {
        unsigned c = u8get(w + i, n - i, &k);
        if (lower(c) != c) { up++; if (!chars) first_up = 1; } else if (upper(c) != c) low++;
    }
    if (up) {
        unsigned vn = 0;
        if (first_up && (up == 1 || !low)) {    /* Word or WORD: word */
            for (unsigned i = 0; i < n; i += k) vn += u8put(v + vn, lower(u8get(w + i, n - i, &k)));
            if (form_ok(s, v, vn, deep)) return 1;
        }
        if (!low && up > 1) {           /* WORD: Word */
            vn = 0;
            for (unsigned i = 0; i < n; i += k) { unsigned c = u8get(w + i, n - i, &k); vn += u8put(v + vn, i ? lower(c) : c); }
            if (form_ok(s, v, vn, deep)) return 1;
        }
    }
    /* parts between hyphens, each a word */
    unsigned from = 0;
    for (unsigned i = 1; i + 1 < n; i++)
        if (w[i] == '-' && i > from) {          /* (a part has none inside: one level deep, whatever the word) */
            if (!check_n(s, (const char *)w + from, (int)(i - from), deep)) return 0;
            from = i + 1;
        }
    if (from) return check_n(s, (const char *)w + from, (int)(n - from), deep);
    return 0;
}
static int sp_check(struct spell *s, const char *w, int n) { return check_n(s, w, n, 1); }

/* ---- what a wrong word could be ---- */
struct sug { struct spell *s; char (*out)[SPELL_WORD]; int n, max, deep; };
static void offer(struct sug *g, const u8 *w, unsigned n)
{
    if (g->n >= g->max || !n || n >= SPELL_WORD) return;
    for (int i = 0; i < g->n; i++) if (strlen(g->out[i]) == n && !memcmp(g->out[i], w, n)) return;
    if (!check_n(g->s, (const char *)w, (int)n, g->deep)) return;
    /* not what the dictionary marks as not to be offered */
    unsigned set = lookup(g->s, w, n);
    if (set && has(g->s, set, g->s->f_nosug)) return;
    memcpy(g->out[g->n], w, n);
    g->out[g->n++][n] = 0;
}
static int sp_suggest(struct spell *s, const char *word, int len, char out[][SPELL_WORD], int max)
{
    u8 w[WMAX + 4], c[WMAX + 16];
    unsigned n = (unsigned)len, k, k2;
    struct sug g = { s, out, 0, max, 0 };
    if (len <= 0 || len >= WMAX - 8) return 0;
    memcpy(w, word, n);
    for (g.deep = 0; g.deep < 2 && g.n < 3; g.deep++) {         /* words of the list first; compounds when those are few */
        /* the dictionary's own table of common mistakes */
        const u8 *p = s->rep;
        for (unsigned i = 0; i < s->nrep; i++) {
            const u8 *a = p + 1, *b = a + p[0] + 1;
            unsigned la = p[0], lb = b[-1];
            p = b + lb;
            for (unsigned at = 0; la && at + la <= n; at++) {
                if (memcmp(w + at, a, la) || n - la + lb >= WMAX) continue;
                memcpy(c, w, at); memcpy(c + at, b, lb); memcpy(c + at + lb, w + at + la, n - at - la);
                offer(&g, c, n - la + lb);
            }
        }
        /* a capital too few or too many */
        { unsigned ch = u8get(w, n, &k), o = u8put(c, lower(ch) != ch ? lower(ch) : upper(ch)); memcpy(c + o, w + k, n - k); offer(&g, c, o + n - k); }
        /* two letters the wrong way round */
        for (unsigned i = 0; i < n; i += k) {
            u8get(w + i, n - i, &k);
            if (i + k >= n) break;
            u8get(w + i + k, n - i - k, &k2);
            memcpy(c, w, n); memcpy(c + i, w + i + k, k2); memcpy(c + i + k2, w + i, k);
            offer(&g, c, n);
        }
        /* a letter too many: from the word's end (a word's first letter is seldom the wrong one) */
        for (unsigned i = n; i > 0; ) { i--; while (i > 0 && (w[i] & 0xC0) == 0x80) i--; u8get(w + i, n - i, &k); memcpy(c, w, i); memcpy(c + i, w + i + k, n - i - k); offer(&g, c, n - k); }
        /* a letter that should stand twice */
        for (unsigned i = 0; i < n; i += k) { u8get(w + i, n - i, &k); memcpy(c, w, i + k); memcpy(c + i + k, w + i, n - i); offer(&g, c, n + k); }
        /* a letter missing, then a wrong letter: the dictionary's letters, the most usual first */
        for (int wrong = 0; wrong < 2; wrong++)
            for (unsigned t = 0; t < s->ntry && g.n < max; t += k2) {
                unsigned tc = u8get(s->tryc + t, s->ntry - t, &k2);
                if (tc < 0x80 && (tc | 32) < 'a') continue;      /* (letters: a hyphen or a full stop put in is no better word) */
                for (unsigned i = 0; i <= n; i += k) {
                    k = 1;
                    if (i < n) u8get(w + i, n - i, &k);
                    if (wrong && i >= n) break;
                    memcpy(c, w, i); memcpy(c + i, s->tryc + t, k2); memcpy(c + i + k2, w + i + (wrong ? k : 0), n - i - (wrong ? k : 0));
                    offer(&g, c, n + k2 - (wrong ? k : 0));
                }
            }
        /* two words run together */
        for (unsigned i = 1; i < n && g.n < max; i++) {
            if ((w[i] & 0xC0) == 0x80 || nchars(w, i) < 2 || nchars(w + i, n - i) < 2 || !check_n(s, (const char *)w, (int)i, 0) || !check_n(s, (const char *)w + i, (int)(n - i), 0)) continue;
            if (n + 1 >= SPELL_WORD) break;
            int dup = 0;
            memcpy(c, w, i); c[i] = ' '; memcpy(c + i + 1, w + i, n - i);
            for (int q = 0; q < g.n; q++) if (strlen(g.out[q]) == n + 1 && !memcmp(g.out[q], c, n + 1)) dup = 1;
            if (!dup) { memcpy(g.out[g.n], c, n + 1); g.out[g.n++][n + 1] = 0; }
        }
    }
    return g.n;
}
static int sp_add(struct spell *s, const char *w, int n)
{
    if (n <= 0 || n >= WMAX) return -EINVAL;
    if (in_user(s, (const u8 *)w, (unsigned)n)) return 0;
    if (s->nuser == s->cuser) { unsigned c = s->cuser ? s->cuser * 2 : 32; char **q = realloc(s->user, c * sizeof *q); if (!q) return -ENOMEM; s->user = q; s->cuser = c; }
    if (!(s->user[s->nuser] = malloc((unsigned)n + 1))) return -ENOMEM;
    memcpy(s->user[s->nuser], w, (unsigned)n);
    s->user[s->nuser++][n] = 0;
    if (!s->userpath[0]) return 0;
    int fd = sys_open(s->userpath, O_WRONLY | O_CREAT | O_APPEND);
    if (fd < 0) return fd;
    int r = sys_write(fd, w, (unsigned)n);
    if (r >= 0) r = sys_write(fd, "\n", 1);
    sys_close(fd);
    return r < 0 ? r : 0;
}
static unsigned sp_mem(struct spell *s, unsigned *reads)
{
    unsigned m = (unsigned)sizeof *s + s->mem_n + s->nset * (unsigned)sizeof *s->set + (s->nrule + 1) * (unsigned)(sizeof *s->rule + sizeof *s->next);
    for (int i = 0; i < NCACHE; i++) if (s->cache[i].p) m += s->cache[i].n;
    if (reads) *reads = s->reads;
    return m;
}
static const struct spellapi api = { sp_open, sp_close, sp_check, sp_suggest, sp_add, sp_mem };
const struct spellapi *office_spell_start(void);
const struct spellapi *office_spell_start(void) { return &api; }
