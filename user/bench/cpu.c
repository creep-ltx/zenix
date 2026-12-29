// SPDX-License-Identifier: GPL-2.0-only
/* bench's processor tests: whole-number work of the kinds programs do, each small enough for any machine, each with
 * the answer known beforehand (made by the same C on a PC: tools/bench-host-test.sh), so a wrong result is told. */
#include "bench.h"

static union { bu8 b[8192]; bu16 w[4096]; u32 l[2048]; } A, B;
static u32 rnd_s;
static u32 rnd(void) { u32 x = rnd_s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return rnd_s = x; }

#define ALU 256
WORK u32 bk_alu(void)
{
    u32 x = 2463534242u, y = 1;
    for (u32 i = 0; i < ALU; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; y += x; y ^= i; }
    return y;
}
#define MUL 256
WORK u32 bk_mul(void)
{
    u32 x = 12345, y = 7;
    for (u32 i = 0; i < MUL; i++) { x = x * 1664525u + 1013904223u; y += (u32)(bu16)x * (bu16)(x >> 16); }
    return y;
}
#define DIV 128
WORK u32 bk_div(void)
{
    u32 s = 0, a = 4000000007u, d = 3;
    for (u32 i = 0; i < DIV; i++) { u32 q = a / d, r = a - q * d; s += q ^ r; d += 7919; a -= 65537; }
    return s;
}
/* branches a predictor cannot learn from the address alone: they follow pseudo-random bytes */
static const char *branch_prep(void) { rnd_s = 99; for (u32 i = 0; i < 1024; i++) A.b[i] = (bu8)(rnd() >> 11); return 0; }
WORK u32 bk_branch(void)
{
    u32 a = 0, b = 0, c = 0, d = 0;
    for (u32 i = 0; i < 1024; i++) {
        bu8 v = A.b[i];
        if (v & 1) a += v; else b ^= v + a;
        if (v > 100) { c++; if (v & 4) d += c; } else a -= 3;
    }
    return a ^ b << 8 ^ c << 16 ^ d;
}
static u32 fib(u32 n);
static u32 (*volatile pfib)(u32) = fib;                 /* through memory: the compiler cannot unfold the recursion */
static u32 fib(u32 n) { return n < 2 ? n : pfib(n - 1) + pfib(n - 2); }
WORK u32 bk_call(void) { return pfib(12); }                  /* 465 calls */

#define SIEVE 8191
WORK u32 bk_sieve(void)
{
    u32 c = 0;
    memset(A.b, 1, SIEVE);
    for (u32 i = 0; i < SIEVE; i++)
        if (A.b[i]) { u32 p = i + i + 3; for (u32 k = i + p; k < SIEVE; k += p) A.b[k] = 0; c++; }
    return c;
}
#define SORT 1000
WORK u32 bk_sort(void)                                       /* heap sort: the same work whatever the order */
{
    u32 *v = A.l, n = SORT, i = SORT / 2, x, h = 0;
    rnd_s = 4711;
    for (u32 k = 0; k < SORT; k++) v[k] = rnd();
    for (;;) {
        if (i) x = v[--i];
        else { if (--n == 0) break; x = v[n]; v[n] = v[0]; }
        u32 p = i, c;
        while ((c = 2 * p + 1) < n) {
            if (c + 1 < n && v[c + 1] > v[c]) c++;
            if (v[c] <= x) break;
            v[p] = v[c]; p = c;
        }
        v[p] = x;
        if (!i && n == 1) break;
    }
    for (u32 k = 1; k < SORT; k++) if (v[k - 1] > v[k]) return 0;
    for (u32 k = 0; k < SORT; k += 37) h = h * 31 + v[k];
    return h;
}
#define MAT 20
WORK u32 bk_matrix(void)
{
    static int a[MAT][MAT], b[MAT][MAT], c[MAT][MAT];
    u32 h = 0;
    for (int i = 0; i < MAT; i++) for (int j = 0; j < MAT; j++) { a[i][j] = i * 3 - j; b[i][j] = j * 5 + i; }
    for (int i = 0; i < MAT; i++) for (int j = 0; j < MAT; j++) {
        int s = 0;
        for (int k = 0; k < MAT; k++) s += a[i][k] * b[k][j];
        c[i][j] = s;
    }
    for (int i = 0; i < MAT; i++) h = h * 33 + (u32)c[i][MAT - 1 - i];
    return h;
}
/* text: 4 KB of words, folded to lower case, split and counted in a hash table */
#define TEXT 4096
static const char *text_prep(void)
{
    rnd_s = 31337;
    for (u32 i = 0; i < TEXT;) {
        u32 l = 1 + (rnd() >> 7) % 9, up = (rnd() >> 9 & 7) == 0;
        while (l-- && i < TEXT - 1) { A.b[i++] = (bu8)((up ? 'A' : 'a') + (rnd() >> 13) % 6); up = 0; }
        A.b[i++] = (rnd() >> 8 & 15) ? ' ' : '\n';
    }
    return 0;
}
WORK u32 bk_text(void)
{
    u32 words = 0, lines = 0, h = 5381, m = 0;
    memset(B.w, 0, 512);
    for (u32 i = 0; i < TEXT; i++) {
        bu8 c = A.b[i];
        if (c >= 'A' && c <= 'Z') c = (bu8)(c + 32);
        if (c == ' ' || c == '\n') {
            if (c == '\n') lines++;
            if (h != 5381) { words++; B.w[(h ^ h >> 8) & 255]++; h = 5381; }
        } else h = (h << 5) + h + c;
    }
    for (u32 i = 0; i < 256; i++) m = m * 7 + B.w[i];
    return m ^ words << 12 ^ lines;
}
static u32 crct[256];
static const char *crc_prep(void)
{
    for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; crct[i] = c; }
    return text_prep();
}
WORK u32 bk_crc(void)
{
    u32 c = ~0u;
    for (const bu8 *p = A.b, *e = p + TEXT; p < e;) c = crct[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
/* unpacking: the text packed once by a plain LZ77 (a control bit an item: a byte, or 12 bits back and 4 bits length) */
static const char *lz_prep(void)
{
    bu8 *o = B.b, *ctl = 0;
    u32 bit = 8;
    text_prep();
    for (u32 i = 0; i < TEXT;) {
        u32 best = 0, at = 0;
        for (u32 d = 1; d <= i && d < 1024; d++) {
            u32 l = 0;
            while (l < 18 && i + l < TEXT && A.b[i + l] == A.b[i + l - d]) l++;
            if (l > best) { best = l; at = d; }
        }
        if (bit == 8) { ctl = o++; *ctl = 0; bit = 0; }
        if (best >= 3) {
            *ctl |= (bu8)(1 << bit);
            *o++ = (bu8)at; *o++ = (bu8)(at >> 8 << 4 | (best - 3));
            i += best;
        } else *o++ = A.b[i++];
        bit++;
    }
    return 0;
}
WORK u32 bk_lz(void)
{
    const bu8 *s = B.b;
    bu8 *d = A.b, *e = d + TEXT;
    while (d < e) {
        u32 c = *s++;
        for (int k = 0; k < 8 && d < e; k++, c >>= 1)
            if (c & 1) {
                u32 o = s[0] | (u32)(s[1] >> 4) << 8, l = (s[1] & 15u) + 3;
                const bu8 *f = d - o;
                s += 2;
                do *d++ = *f++; while (--l);
            } else *d++ = *s++;
    }
    u32 h = 0;
    for (u32 i = 7; i < TEXT; i += 171) h = h * 33 + A.b[i];
    return h;
}
/* a binary tree of 300 keys, built and searched: pointers followed, a compare and a branch at each */
#define TREE 300
WORK u32 bk_tree(void)
{
    static struct node { u32 key; struct node *l, *r; } v[TREE], *root;
    u32 deep = 0;
    root = 0;
    rnd_s = 777;
    for (u32 i = 0; i < TREE; i++) {
        struct node **p = &root, *n = &v[i];
        u32 k = rnd();
        while (*p) p = k < (*p)->key ? &(*p)->l : &(*p)->r;
        n->key = k; n->l = n->r = 0; *p = n;
    }
    rnd_s = 777;
    for (u32 i = 0; i < TREE; i++) {
        u32 k = rnd();
        struct node *n = root;
        while (n && n->key != k) { n = k < n->key ? n->l : n->r; deep++; }
        if (!n) return 0;
    }
    return deep;
}

#ifdef BENCH_HOST
#define WANT(k, v) static u32 want_##k;
#else
#define WANT(k, v) static const u32 want_##k = v;
#endif
#include "want-cpu.h"
#define RUN(k) static u32 run_##k(u32 n) { u32 bad = 0; do bad += bk_##k() != want_##k; while (--n); return bad; }
RUN(alu) RUN(mul) RUN(div) RUN(branch) RUN(call) RUN(sieve) RUN(sort) RUN(matrix) RUN(text) RUN(crc) RUN(lz) RUN(tree)

struct btest bench_cpu_t[] = {
    { "cpu.alu",    "shifts, adds, exclusive ors",      BK_OPS,   1, ALU * 8,  run_alu, 0, 0 },
    { "cpu.mul",    "multiplications, 16 and 32 bit",   BK_OPS,   1, MUL * 2,  run_mul, 0, 0 },
    { "cpu.div",    "divisions, 32 bit",                BK_OPS,   1, DIV,      run_div, 0, 0 },
    { "cpu.branch", "unpredictable branches",           BK_OPS,   1, 1024 * 2, run_branch, branch_prep, 0 },
    { "cpu.call",   "function calls (recursion)",       BK_OPS,   1, 465,      run_call, 0, 0 },
    { "cpu.sieve",  "prime sieve, rounds",              BK_OPS,   1, 1,        run_sieve, 0, 0 },
    { "cpu.sort",   "sorting, numbers",                 BK_OPS,   1, SORT,     run_sort, 0, 0 },
    { "cpu.matrix", "matrix 20 x 20, whole numbers",    BK_OPS,   1, 1,        run_matrix, 0, 0 },
    { "cpu.tree",   "tree: insert and find",            BK_OPS,   1, TREE * 2, run_tree, 0, 0 },
    { "cpu.text",   "text: fold, split, count words",   BK_BYTES, 1, TEXT,     run_text, text_prep, 0 },
    { "cpu.crc",    "checksum (CRC-32)",                BK_BYTES, 1, TEXT,     run_crc, crc_prep, 0 },
    { "cpu.unpack", "unpacking (LZ)",                   BK_BYTES, 1, TEXT,     run_lz, lz_prep, 0 },
};
const int bench_cpu_n = sizeof bench_cpu_t / sizeof bench_cpu_t[0];
