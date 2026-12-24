/* SPDX-License-Identifier: GPL-2.0-only */
/* A deflate compressor (RFC 1951) made for the 68k (DESIGN D71 12, docs/d71-zenith-tools.md). Written from the RFC.
 * miniz's tdefl (gzip's) takes 6-20 KB of a screen a second on a 14 MHz 68020; this one is meant for screens and files
 * on that processor:
 * - one hash entry a slot, 4 bytes hashed (no chains to walk), the last match's distance tried first (a PNG row above,
 *   a tile of a wallpaper: the same distance again and again);
 * - a match compared four bytes at a time (the 68020 reads longwords at any address); positions inside a match are not
 *   hashed;
 * - in data that does not match (noise) the step grows: one byte in 32 is looked up after 256 misses in a row, and the
 *   bytes stepped over go out as literals;
 * - level 1 writes the fixed Huffman codes straight out (no second pass), level 2 keeps 8K symbols, count them
 *   and write a block with its own codes (lengths at most 15, made by the minimum-redundancy method and then cut).
 * The input is kept in a 64 KB buffer (32 KB of history and what is new) that slides down; the output goes out through
 * the caller's callback in pieces of up to 8 KB. Nothing static: two compressors may work at once. */
#include "libz.h"
#include "zdefl.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef int s32;
struct __attribute__((packed, may_alias)) u32un { u32 v; };
#define RD32(p) (((const struct u32un *)(p))->v)  /* 68020+: one move.l at any address; the PC: little-endian, fine too */

#define WIN 32768u
#define BUFSZ (2 * WIN)
#define HBITS 13
#define HSIZE (1u << HBITS)
#define NTOK 8192
#define OBUF 8192
#define MAXM 258

struct zdefl {
    int level, err, nhead;
    int (*out)(void *, const void *, unsigned);
    void *ctx;
    u8 *in;                     /* BUFSZ + 8: the history and the new bytes */
    u32 len, pos;               /* bytes in the buffer, the next to compress */
    u32 rep;                    /* the last match's distance */
    s32 *head;                  /* HSIZE: the last position of each hash */
    u32 *tok;                   /* NTOK: literal (byte) or (distance << 16 | length), level 2 */
    u32 ntok;
    u8 *o;                      /* OBUF + 64 */
    u32 on, bb;
    int bn;
    int started;                /* level 1: its one fixed block's header written */
    /* the current block's codes: lit/len 286, distance 30 (reversed for the stream, their lengths) */
    u16 lc[288], dc[32];
    u8 ll[288], dl[32];
    u32 freq[320];              /* 286 lit/len + 30 distance counts */
    u32 lit[256];               /* level 1: a literal's fixed code | its length << 16 */
};

/* ---- the tables of RFC 1951 3.2.5 ---- */
static const u16 lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
                               131, 163, 195, 227, 258 };
static const u8 lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                               2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
static u8 lsym[MAXM + 1];       /* a length -> its code - 257 */
static u8 dsym[512];            /* distance - 1 < 256: [d - 1]; else [256 + ((d - 1) >> 7)] */
static int tables;
static void mktables(void)
{
    for (int s = 0; s < 29; s++)
        for (int l = lbase[s]; l < (s == 28 ? 259 : lbase[s + 1]); l++) lsym[l] = (u8)s;
    lsym[258] = 28;
    for (int s = 0; s < 30; s++)
        for (u32 d = dbase[s]; d < (s == 29 ? 32769u : dbase[s + 1]); d++) {
            if (d - 1 < 256) dsym[d - 1] = (u8)s;
            else dsym[256 + ((d - 1) >> 7)] = (u8)s;
        }
    tables = 1;
}
static inline int dist_sym(u32 d) { return d <= 256 ? dsym[d - 1] : dsym[256 + ((d - 1) >> 7)]; }

/* ---- bits out, the first bit in the low bit ---- */
static int flush(struct zdefl *z)
{
    if (z->on && !z->err) {
        int r = z->out(z->ctx, z->o, z->on);
        if (r < 0) z->err = r;
    }
    z->on = 0;
    return z->err;
}
#define PUT(v, n) do { bb |= (u32)(v) << bn; bn += (n); if (bn >= 16) { o[on] = (u8)bb; o[on + 1] = (u8)(bb >> 8); on += 2; bb >>= 16; bn -= 16; } } while (0)
#define LOADB u32 bb = z->bb, on = z->on; int bn = z->bn; u8 *o = z->o
#define SAVEB z->bb = bb, z->on = on, z->bn = bn
#define RELOAD bb = z->bb, on = z->on, bn = z->bn
#define ROOM() do { if (on >= OBUF) { SAVEB; if (flush(z)) return; on = 0; } } while (0)
#define ROOMR() do { if (on >= OBUF) { SAVEB; if (flush(z)) return z->err; on = 0; } } while (0)
static void putbits(struct zdefl *z, u32 v, int n)
{
    LOADB;
    PUT(v, n);
    SAVEB;
    if (on >= OBUF) flush(z);
}
static void align(struct zdefl *z)          /* to a byte */
{
    LOADB;
    while (bn > 0) { o[on++] = (u8)bb; bb >>= 8; bn -= 8; }
    bb = 0; bn = 0;
    SAVEB;
}
static u32 rev(u32 c, int n) { u32 r = 0; while (n--) { r = r << 1 | (c & 1); c >>= 1; } return r; }
/* canonical codes from the lengths (RFC 1951 3.2.2), reversed for the stream */
static void codes(const u8 *len, u16 *code, int n)
{
    u16 cnt[16] = { 0 }, next[16];
    for (int i = 0; i < n; i++) cnt[len[i]]++;
    cnt[0] = 0;
    u32 c = 0;
    for (int b = 1; b < 16; b++) { c = (c + cnt[b - 1]) << 1; next[b] = (u16)c; }
    for (int i = 0; i < n; i++)
        if (len[i]) code[i] = (u16)rev(next[len[i]]++, len[i]);
}
static void fixed(struct zdefl *z)
{
    for (int i = 0; i < 288; i++) z->ll[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    for (int i = 0; i < 32; i++) z->dl[i] = 5;
    codes(z->ll, z->lc, 288);
    codes(z->dl, z->dc, 32);
}

/* ---- Huffman code lengths of at most maxb bits for freq[0..n) (0 for an unused symbol) ---- */
static void sortsyms(u32 *a, u16 *s, int n)  /* by count, smallest first: Shell's sort (at most 286) */
{
    static const u16 gaps[] = { 132, 57, 23, 10, 4, 1 };
    for (int g = 0; g < 6; g++)
        for (int i = gaps[g]; i < n; i++) {
            u32 v = a[i]; u16 t = s[i]; int j = i;
            while (j >= gaps[g] && a[j - gaps[g]] > v) { a[j] = a[j - gaps[g]]; s[j] = s[j - gaps[g]]; j -= gaps[g]; }
            a[j] = v; s[j] = t;
        }
}
/* the minimum-redundancy code lengths of sorted counts, in place (Moffat and Katajainen, 1995) */
static void minred(u32 *A, int n)
{
    int root, leaf, next, avbl, used, dpth;
    if (n == 1) { A[0] = 1; return; }
    A[0] += A[1]; root = 0; leaf = 2;
    for (next = 1; next < n - 1; next++) {
        if (leaf >= n || A[root] < A[leaf]) { A[next] = A[root]; A[root++] = (u32)next; }
        else A[next] = A[leaf++];
        if (leaf >= n || (root < next && A[root] < A[leaf])) { A[next] += A[root]; A[root++] = (u32)next; }
        else A[next] += A[leaf++];
    }
    A[n - 2] = 0;
    for (next = n - 3; next >= 0; next--) A[next] = A[A[next]] + 1;
    avbl = 1; used = dpth = 0; root = n - 2; next = n - 1;
    while (avbl > 0) {
        while (root >= 0 && (int)A[root] == dpth) { used++; root--; }
        while (avbl > used) { A[next--] = (u32)dpth; avbl--; }
        avbl = 2 * used; dpth++; used = 0;
    }
}
static void lengths(const u32 *freq, u8 *len, int n, int maxb)
{
    u32 a[288];
    u16 s[288];
    int m = 0;
    for (int i = 0; i < n; i++) { len[i] = 0; if (freq[i]) { a[m] = freq[i]; s[m++] = (u16)i; } }
    if (m < 2) {                /* zero or one symbol: two codes of one bit (every inflater takes a complete code) */
        int one = m ? s[0] : 0;
        len[one] = 1;
        len[one ? 0 : 1] = 1;
        return;
    }
    sortsyms(a, s, m);
    minred(a, m);
    int cnt[33] = { 0 };
    for (int i = 0; i < m; i++) cnt[a[i] > 32 ? 32 : a[i]]++;
    for (int b = maxb + 1; b <= 32; b++) { cnt[maxb] += cnt[b]; cnt[b] = 0; }
    u32 tot = 0;
    for (int b = maxb; b > 0; b--) tot += (u32)cnt[b] << (maxb - b);
    while (tot > (1u << maxb)) {     /* too long: lengthen a shorter code, so a long one can go */
        cnt[maxb]--;
        for (int b = maxb - 1; b > 0; b--)
            if (cnt[b]) { cnt[b]--; cnt[b + 1] += 2; break; }
        tot--;
    }
    int k = m - 1;              /* the most frequent get the shortest */
    for (int b = 1; b <= maxb; b++)
        for (int c = cnt[b]; c > 0; c--) len[s[k--]] = (u8)b;
}

/* ---- a block of the kept symbols with its own codes (level 2) ---- */
static void block_dyn(struct zdefl *z, int last)
{
    u32 *f = z->freq;
    memset(f, 0, sizeof z->freq);
    for (u32 i = 0; i < z->ntok; i++) {
        u32 t = z->tok[i];
        if (t < 256) f[t]++;
        else { f[257 + lsym[t & 0xFFFF]]++; f[286 + dist_sym(t >> 16)]++; }
    }
    f[256] = 1;
    lengths(f, z->ll, 286, 15);
    lengths(f + 286, z->dl, 30, 15);
    int hl = 286, hd = 30;
    while (hl > 257 && !z->ll[hl - 1]) hl--;
    while (hd > 1 && !z->dl[hd - 1]) hd--;
    /* the code lengths as runs (16: repeat the last 3-6, 17: 3-10 zeros, 18: 11-138 zeros) */
    u8 all[320], rl[320], rx[320];
    memcpy(all, z->ll, (u32)hl);
    memcpy(all + hl, z->dl, (u32)hd);
    int n = hl + hd, nr = 0;
    u32 cf[19] = { 0 };
    for (int i = 0; i < n;) {
        int v = all[i], r = 1;
        while (i + r < n && all[i + r] == v) r++;
        i += r;
        if (!v) {
            while (r >= 11) { int k = r > 138 ? 138 : r; rl[nr] = 18; rx[nr++] = (u8)(k - 11); cf[18]++; r -= k; }
            if (r >= 3) { rl[nr] = 17; rx[nr++] = (u8)(r - 3); cf[17]++; r = 0; }
        } else {
            rl[nr] = (u8)v; rx[nr++] = 0; cf[v]++; r--;
            while (r >= 3) { int k = r > 6 ? 6 : r; rl[nr] = 16; rx[nr++] = (u8)(k - 3); cf[16]++; r -= k; }
        }
        while (r-- > 0) { rl[nr] = (u8)v; rx[nr++] = 0; cf[v]++; }
    }
    u8 cl[19];
    u16 cc[19];
    lengths(cf, cl, 19, 7);
    codes(cl, cc, 19);
    static const u8 order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    int hc = 19;
    while (hc > 4 && !cl[order[hc - 1]]) hc--;
    codes(z->ll, z->lc, 286);
    codes(z->dl, z->dc, 30);
    putbits(z, (u32)(last | 2 << 1), 3);
    putbits(z, (u32)(hl - 257) | (u32)(hd - 1) << 5 | (u32)(hc - 4) << 10, 14);
    for (int i = 0; i < hc; i++) putbits(z, cl[order[i]], 3);
    for (int i = 0; i < nr; i++) {
        putbits(z, cc[rl[i]], cl[rl[i]]);
        if (rl[i] == 16) putbits(z, rx[i], 2);
        else if (rl[i] == 17) putbits(z, rx[i], 3);
        else if (rl[i] == 18) putbits(z, rx[i], 7);
    }
    LOADB;
    const u16 *lc = z->lc, *dc = z->dc;
    const u8 *ll = z->ll, *dl = z->dl;
    for (u32 i = 0; i < z->ntok; i++) {
        u32 t = z->tok[i];
        if (t < 256) PUT(lc[t], ll[t]);
        else {
            u32 l = t & 0xFFFF, d = t >> 16;
            int s = lsym[l];
            PUT(lc[257 + s], ll[257 + s]);
            if (lext[s]) PUT(l - lbase[s], lext[s]);
            s = dist_sym(d);
            PUT(dc[s], dl[s]);
            if (dext[s]) PUT(d - dbase[s], dext[s]);
        }
        ROOM();
    }
    PUT(lc[256], ll[256]);
    SAVEB;
    z->ntok = 0;
}

/* ---- the match finder ---- */
#define HASH(v) ((((v) >> 15) ^ ((v) >> 4) ^ (v)) & (HSIZE - 1))
/* level 1: symbols straight out in the fixed codes */
#define EMIT_LIT(c) do { PUT(lc[c], ll[c]); } while (0)
/* the loop, made twice by the compiler: level 1 (dyn 0: the fixed codes straight out) and level 2 (dyn 1: symbols
 * kept); no test of the level inside it */
static inline __attribute__((always_inline)) void run_t(struct zdefl *z, u32 end, const int dyn)
{
    const u8 *p = z->in;
    s32 *head = z->head;
    u32 i = z->pos, rep = z->rep, misses = 0;
    u32 lim = z->len;                           /* matches may reach into bytes past end, not past len */
    LOADB;
    const u16 *lc = z->lc, *dc = z->dc;
    const u8 *ll = z->ll, *dl = z->dl;
    const u32 *lit = z->lit;
    u32 *tok = z->tok, nt = z->ntok;
    while (i < end) {
        u32 ml = 0, md = 0;
        if (i + 4 <= lim) {
            u32 v = RD32(p + i);
            if (rep <= i && RD32(p + i - rep) == v) md = rep;
            else {
                u32 h = HASH(v);
                s32 c = head[h];
                head[h] = (s32)i;
                u32 d = i - (u32)c;
                if (c >= 0 && d - 1 < WIN && RD32(p + c) == v) md = d;
            }
            if (md) {
                const u8 *a = p + i + 4, *b = a - md, *e = p + (lim - i > MAXM ? i + MAXM : lim);
                while (a + 4 <= e && RD32(a) == RD32(b)) { a += 4; b += 4; }
                while (a < e && *a == *b) { a++; b++; }
                ml = (u32)(a - (p + i));
            }
        }
        if (ml >= 4) {
            if (dyn) {
                tok[nt++] = md << 16 | ml;
                if (nt == NTOK) { SAVEB; z->ntok = nt; block_dyn(z, 0); if (z->err) return; RELOAD; nt = 0; }
            } else {
                int s = lsym[ml];
                PUT(lc[257 + s], ll[257 + s]);
                if (lext[s]) PUT(ml - lbase[s], lext[s]);
                s = dist_sym(md);
                PUT(dc[s], dl[s]);
                if (dext[s]) PUT(md - dbase[s], dext[s]);
                ROOM();
            }
            rep = md;
            /* the match's end hashed, so the next row's match can start there */
            if (i + ml + 3 <= lim) { u32 j = i + ml - 1; head[HASH(RD32(p + j))] = (s32)j; }
            i += ml;
            misses = 0;
        } else {
            u32 step = 1 + (misses >> 8 > 31 ? 31 : misses >> 8);
            if (i + step > end) step = end - i;
            misses++;
            const u8 *q = p + i, *qe = q + step;
            i += step;
            if (dyn) {
                if (nt + step < NTOK) { while (q < qe) tok[nt++] = *q++; }
                else while (q < qe) {
                    tok[nt++] = *q++;
                    if (nt == NTOK) { SAVEB; z->ntok = nt; block_dyn(z, 0); if (z->err) return; RELOAD; nt = 0; }
                }
            } else {
                while (q < qe) {
                    u32 lw = lit[*q++];         /* code | length << 16: one load */
                    PUT(lw & 0xFFFF, (int)(lw >> 16));
                }
                ROOM();                         /* (a step of 32 literals is at most 288 bits: OBUF has 64 spare) */
            }
        }
    }
    z->ntok = nt;
    SAVEB;
    if (on >= OBUF) flush(z);
    z->pos = i;
    z->rep = rep;
}
static void run(struct zdefl *z, u32 end)       /* compress in[pos .. end) (end <= len) */
{
    if (z->level >= 2) { run_t(z, end, 1); return; }
    if (!z->started) {
        fixed(z);
        for (int c = 0; c < 256; c++) z->lit[c] = z->lc[c] | (u32)z->ll[c] << 16;
        putbits(z, 1 << 1, 3);                  /* not the last, fixed codes */
        z->started = 1;
    }
    run_t(z, end, 0);
}

/* stored blocks of what is between pos and end (level 0) */
static void stored(struct zdefl *z, u32 end, int last)
{
    while (z->pos < end || last) {
        u32 n = end - z->pos;
        if (n > 65535) n = 65535;
        int fin = last && z->pos + n == end;
        putbits(z, (u32)fin, 3);
        align(z);
        u8 h[4] = { (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8) };
        if (flush(z)) return;
        if (z->out(z->ctx, h, 4) < 0 || (n && z->out(z->ctx, z->in + z->pos, n) < 0)) { z->err = -EIO; return; }
        z->pos += n;
        if (fin) return;
    }
}

struct zdefl *zdefl_new(int level, int (*out)(void *, const void *, unsigned), void *ctx)
{
    if (!tables) mktables();
    struct zdefl *z = malloc(sizeof *z);
    if (!z) return 0;
    memset(z, 0, sizeof *z);
    z->level = level < 0 ? ZDEFL_DEFAULT : level >= ZDEFL_LEVELS ? ZDEFL_LEVELS - 1 : level;
    z->out = out;
    z->ctx = ctx;
    z->rep = 1;
    z->in = malloc(BUFSZ + 8);
    z->o = malloc(OBUF + 64);
    if (z->level) {
        z->head = malloc(HSIZE * sizeof(s32));
        if (z->level >= 2) z->tok = malloc(NTOK * sizeof(u32));
    }
    if (!z->in || !z->o || (z->level && !z->head) || (z->level >= 2 && !z->tok)) { zdefl_free(z); return 0; }
    if (z->head)
        for (u32 i = 0; i < HSIZE; i++) z->head[i] = -1;
    memset(z->in + BUFSZ, 0, 8);
    return z;
}
static void slide(struct zdefl *z)       /* keep WIN bytes of history before pos */
{
    if (z->pos <= WIN + 4) return;
    u32 sh = (z->pos - WIN) & ~3u;          /* (a multiple of 4: libz's memmove then moves longwords) */
    memmove(z->in, z->in + sh, z->len - sh);
    z->len -= sh;
    z->pos -= sh;
    if (z->head)
        for (u32 i = 0; i < HSIZE; i++) z->head[i] = z->head[i] < (s32)sh ? -1 : z->head[i] - (s32)sh;
}
int zdefl_write(struct zdefl *z, const void *p, unsigned n)
{
    const u8 *s = p;
    while (n && !z->err) {
        u32 c = BUFSZ - z->len;
        if (c > n) c = n;
        u8 *d = z->in + z->len;         /* (libz's memcpy copies bytes when the two are not both aligned: a row of a
                                         * PNG is 3 x width + 1 bytes; the 68020 moves longwords at any address) */
        u32 k = c;
        for (; k >= 4; k -= 4, d += 4, s += 4) ((struct u32un *)d)->v = RD32(s);
        while (k--) *d++ = *s++;
        z->len += c;
        n -= c;
        if (z->len == BUFSZ) {
            if (z->level) run(z, z->len - MAXM);
            else stored(z, z->len, 0);
            slide(z);
        }
    }
    return z->err;
}
/* room for n new bytes in the window, written there by the caller (no copy), then zdefl_commit: n at most WIN */
unsigned char *zdefl_room(struct zdefl *z, unsigned n)
{
    if (z->err || n > WIN) return 0;
    if (z->len + n > BUFSZ) {
        if (z->level) run(z, z->len > MAXM ? z->len - MAXM : 0); else stored(z, z->len, 0);
        slide(z);
        if (z->err || z->len + n > BUFSZ) return 0;
    }
    return z->in + z->len;
}
int zdefl_commit(struct zdefl *z, unsigned n)
{
    z->len += n;
    return z->err;
}
/* the last n bytes again (a PNG row like the one above): copied in the window and written as matches of distance n,
 * with no search; n at most WIN / 2 */
int zdefl_repeat(struct zdefl *z, unsigned n)
{
    if (z->err || !n || n > WIN / 2 || z->len < n) {
        /* (fewer bytes than that so far: the plain way) */
        if (z->err || z->len < n) return z->err ? z->err : -EINVAL;
        u8 *t = malloc(n);
        if (!t) return z->err = -ENOMEM;
        memcpy(t, z->in + z->len - n, n);
        int r = zdefl_write(z, t, n);
        free(t);
        return r;
    }
    if (z->len + n > BUFSZ) {           /* room: what waits compressed, the window slid */
        if (z->level) run(z, z->len); else stored(z, z->len, 0);
        slide(z);
        if (z->len + n > BUFSZ || z->err) return z->err ? z->err : -EIO;
    }
    if (!z->level) {                    /* stored: only the bytes */
        u8 *d = z->in + z->len, *s = d - n;
        for (u32 k = n; k--;) *d++ = *s++;
        z->len += n;
        return z->err;
    }
    if (z->pos < z->len || !z->started) run(z, z->len);   /* (what waits first, up to the end; level 1's header) */
    if (z->err) return z->err;
    u8 *d = z->in + z->len;
    const u8 *s = d - n;
    u32 k = n;
    for (; k >= 4; k -= 4, d += 4, s += 4) ((struct u32un *)d)->v = RD32(s);
    while (k--) *d++ = *s++;
    LOADB;
    const u16 *lc = z->lc, *dc = z->dc;
    const u8 *ll = z->ll, *dl = z->dl;
    u32 left = n, ds = dist_sym(n), at = z->len;
    while (left) {
        u32 ml = left > MAXM ? MAXM : left;
        if (left > MAXM && left - MAXM < 3) ml = left - 3;   /* (no piece shorter than 3) */
        if (ml < 3) {                   /* a byte or two: literals */
            for (u32 q = 0; q < ml; q++) {
                u32 c = z->in[at + q];
                if (z->level >= 2) { z->tok[z->ntok++] = c; if (z->ntok == NTOK) { SAVEB; block_dyn(z, 0); if (z->err) return z->err; RELOAD; } }
                else { PUT(lc[c], ll[c]); ROOMR(); }
            }
        } else if (z->level >= 2) {
            z->tok[z->ntok++] = n << 16 | ml;
            if (z->ntok == NTOK) { SAVEB; block_dyn(z, 0); if (z->err) return z->err; RELOAD; }
        } else {
            int sy = lsym[ml];
            PUT(lc[257 + sy], ll[257 + sy]);
            if (lext[sy]) PUT(ml - lbase[sy], lext[sy]);
            PUT(dc[ds], dl[ds]);
            if (dext[ds]) PUT(n - dbase[ds], dext[ds]);
            ROOMR();
        }
        at += ml;
        left -= ml;
    }
    SAVEB;
    z->len += n;
    z->pos = z->len;
    z->rep = n;
    return z->err;
}
int zdefl_finish(struct zdefl *z)
{
    if (z->err) return z->err;
    if (!z->level) stored(z, z->len, 1);
    else {
        run(z, z->len);
        if (z->err) return z->err;
        if (z->level >= 2) block_dyn(z, 1);
        else {
            putbits(z, z->lc[256], z->ll[256]);     /* the fixed block ends; an empty last one */
            putbits(z, 1 | 1 << 1, 3);
            putbits(z, z->lc[256], z->ll[256]);
        }
    }
    align(z);
    return flush(z);
}
void zdefl_free(struct zdefl *z)
{
    if (!z) return;
    free(z->in);
    free(z->o);
    free(z->head);
    free(z->tok);
    free(z);
}
unsigned zdefl_adler(unsigned adler, const void *p, unsigned n)
{
    const u8 *s = p;
    u32 a = adler & 0xFFFF, b = adler >> 16;
    while (n) {
        u32 k = n > 3800 ? 3800 : n;            /* sums that stay below 2^32 before the modulo */
        n -= k;
        while (k >= 4) { a += s[0]; b += a; a += s[1]; b += a; a += s[2]; b += a; a += s[3]; b += a; s += 4; k -= 4; }
        while (k--) { a += *s++; b += a; }
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}
static u32 crct[256];
unsigned zdefl_crc(unsigned crc, const void *p, unsigned n)
{
    const u8 *s = p;
    if (!crct[1])
        for (u32 k = 0; k < 256; k++) { u32 v = k; for (int j = 0; j < 8; j++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crct[k] = v; }
    u32 c = ~crc;
#define CB c = crct[(u8)c ^ *s++] ^ (c >> 8);
    for (; n >= 8; n -= 8) { CB CB CB CB CB CB CB CB }
    while (n--) CB
    return ~c;
}
