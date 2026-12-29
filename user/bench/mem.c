// SPDX-License-Identifier: GPL-2.0-only
/* bench's memory tests: reading, writing and copying with MOVEM (what a fast memcpy uses) in the program's memory and
 * in chip memory, and the time one load takes when each address comes from the load before it (no prefetch, no
 * overlap), for blocks that fit the caches and blocks that do not. */
#include "bench.h"

static u32 *buf, *chip;
static u32 size, csize;                         /* bytes; the buffer's halves are copied one to the other */
static void *raw, *craw;

/* a buffer larger than every cache where there is memory for it: 4 MB with 16 MB free, else 256 KB, else 32 KB */
static const char *mem_prep(void)
{
    static const u32 want[3] = { 4u << 20, 256u << 10, 32u << 10 };
    u32 mi[5];
    if (buf) return 0;
    if (sys_meminfo5(mi) < 0) return "no memory figures";
    u32 fr = mi[1] > 512u << 10 ? mi[1] : mi[0];     /* fast memory where there is some, else chip */
    for (int i = 0; i < 3; i++)
        if (fr / 4 >= want[i] && (raw = sys_memalloc(want[i] + 64))) {
            size = want[i];
            buf = (u32 *)(((u32)raw + 63) & ~63u);
            for (u32 k = 0; k < size / 4; k++) buf[k] = k * 2654435761u;
            return 0;
        }
    return "not enough memory free";
}
static const char *chip_prep(void)
{
    if (chip) return 0;
    for (csize = 32768; csize >= 8192; csize /= 2)
        if ((craw = sys_memalloc_chip(csize + 64))) {
            chip = (u32 *)(((u32)craw + 63) & ~63u);
            for (u32 k = 0; k < csize / 4; k++) chip[k] = k * 2654435761u;
            return 0;
        }
    return "no chip memory free";
}
u32 bench_mem_kb(void) { return size >> 10; }
int bench_mem_chip(void) { return buf && (u32)buf < 0x200000; }

#define REGS "%%d2-%%d7/%%a2-%%a3"
#define CLOB "d2", "d3", "d4", "d5", "d6", "d7", "a2", "a3", "cc", "memory"
static void rd(const u32 *p, u32 n)             /* n: 128-byte blocks */
{
    __asm__ volatile("1:\tmovem.l (%0)+," REGS "\n\tmovem.l (%0)+," REGS "\n\tmovem.l (%0)+," REGS "\n\tmovem.l (%0)+," REGS
                     "\n\tsubq.l #1,%1\n\tbne.s 1b" : "+a"(p), "+d"(n) : : CLOB);
}
static void wr(u32 *p, u32 n)
{
    __asm__ volatile("move.l #0x5A5AA5A5,%%d2\n\tmove.l %%d2,%%d3\n\tmove.l %%d2,%%d4\n\tmove.l %%d2,%%d5\n\tmove.l %%d2,%%d6\n\t"
                     "move.l %%d2,%%d7\n\tmove.l %%d2,%%a2\n\tmove.l %%d2,%%a3\n1:\tmovem.l " REGS ",(%0)\n\tmovem.l " REGS ",32(%0)\n\t"
                     "movem.l " REGS ",64(%0)\n\tmovem.l " REGS ",96(%0)\n\tlea 128(%0),%0\n\tsubq.l #1,%1\n\tbne.s 1b"
                     : "+a"(p), "+d"(n) : : CLOB);
}
static void cp(u32 *d, const u32 *s, u32 n)
{
    __asm__ volatile("1:\tmovem.l (%1)+," REGS "\n\tmovem.l " REGS ",(%0)\n\tmovem.l (%1)+," REGS "\n\tmovem.l " REGS ",32(%0)\n\t"
                     "movem.l (%1)+," REGS "\n\tmovem.l " REGS ",64(%0)\n\tmovem.l (%1)+," REGS "\n\tmovem.l " REGS ",96(%0)\n\t"
                     "lea 128(%0),%0\n\tsubq.l #1,%2\n\tbne.s 1b" : "+a"(d), "+a"(s), "+d"(n) : : CLOB);
}
/* one n is 32 KB (chip: 8 KB), walking on through the buffer; the bytes are looked at in a few places */
#define STEP 32768u
#define CSTEP 8192u
static u32 at;
static u32 *next(u32 *b, u32 sz, u32 step) { at += step; if (at + step > sz) at = 0; return b + at / 4; }
static u32 bad4(const u32 *p, u32 step, u32 v) { return p[0] != v || p[step / 8] != v || p[step / 4 - 1] != v; }

static u32 run_read(u32 n) { do rd(next(buf, size, STEP), STEP / 128); while (--n); return 0; }
static u32 run_write(u32 n) { u32 *p, b = 0; do { p = next(buf, size, STEP); wr(p, STEP / 128); b += bad4(p, STEP, 0x5A5AA5A5u); } while (--n); return b; }
static u32 copied(u32 *b, u32 sz, u32 step, u32 n)
{
    u32 bad = 0, h = sz / 2;
    step /= 2;
    do {
        u32 *s = next(b, h, step), *d = s + h / 4;
        cp(d, s, step / 128);
        bad += d[0] != s[0] || d[step / 4 - 1] != s[step / 4 - 1];
        s[0]++;                                 /* the next round has something new to carry */
    } while (--n);
    return bad;
}
static u32 run_copy(u32 n) { return copied(buf, size, STEP, n); }
static u32 run_cread(u32 n) { do rd(next(chip, csize, CSTEP), CSTEP / 128); while (--n); return 0; }
static u32 run_cwrite(u32 n) { u32 *p, b = 0; do { p = next(chip, csize, CSTEP); wr(p, CSTEP / 128); b += bad4(p, CSTEP, 0x5A5AA5A5u); } while (--n); return b; }
static u32 run_ccopy(u32 n) { return copied(chip, csize, CSTEP, n); }

/* the chain: every 32nd byte of the block holds the address of another, all in one ring in a mixed order */
static u32 *head;
static const char *chain(u32 *b, u32 bytes)
{
    u32 n = bytes / 32, r = 1;
    for (u32 i = 0; i < n; i++) b[i * 8] = i;
    for (u32 i = n - 1; i; i--) {               /* Sattolo: one ring through all of them */
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        u32 j = r % i, t = b[i * 8];
        b[i * 8] = b[j * 8]; b[j * 8] = t;
    }
    for (u32 i = 0; i < n; i++) b[i * 8] = (u32)(b + b[i * 8] * 8);
    head = b;
    return 0;
}
static const char *ring(u32 bytes) { const char *e = mem_prep(); return e ? e : bytes > size ? "not enough memory free" : chain(buf, bytes); }
static const char *lat128(void) { return ring(128); }
static const char *lat2k(void) { return ring(2048); }
static const char *lat6k(void) { return ring(6144); }
static const char *lat32k(void) { return ring(32768); }
static const char *lat256k(void) { return ring(256u << 10); }
static const char *lat4m(void) { return ring(4u << 20); }
static const char *latchip(void) { const char *e = chip_prep(); return e ? e : chain(chip, csize); }
#define L4 "move.l (%0),%0\n\tmove.l (%0),%0\n\tmove.l (%0),%0\n\tmove.l (%0),%0\n\t"
static u32 run_lat(u32 n)
{
    u32 *p = head;
    __asm__ volatile("1:\t" L4 L4 L4 L4 L4 L4 L4 L4 "subq.l #1,%1\n\tbne.s 1b" : "+a"(p), "+d"(n) : : "cc", "memory");
    return p < head || p >= head + (4u << 18);  /* still inside the buffer */
}
static void chip_done(void) { if (craw) sys_memfree(craw); craw = chip = 0; }
static void mem_done(void) { if (raw) sys_memfree(raw); raw = buf = 0; }

struct btest bench_mem_t[] = {
    { "mem.read",       "reading",                      BK_BYTES, 1, STEP,      run_read, mem_prep, 0 },
    { "mem.write",      "writing",                      BK_BYTES, 1, STEP,      run_write, mem_prep, 0 },
    { "mem.copy",       "copying",                      BK_BYTES, 1, STEP / 2,  run_copy, mem_prep, 0 },
    { "mem.lat-128",    "a load, block of 128 bytes",   BK_TIME,  1, 32,        run_lat, lat128, 0 },
    { "mem.lat-2k",     "a load, block of 2 KB",        BK_TIME,  1, 32,        run_lat, lat2k, 0 },
    { "mem.lat-6k",     "a load, block of 6 KB",        BK_TIME,  1, 32,        run_lat, lat6k, 0 },
    { "mem.lat-32k",    "a load, block of 32 KB",       BK_TIME,  1, 32,        run_lat, lat32k, 0 },
    { "mem.lat-256k",   "a load, block of 256 KB",      BK_TIME,  0, 32,        run_lat, lat256k, 0 },
    { "mem.lat-4m",     "a load, block of 4 MB",        BK_TIME,  0, 32,        run_lat, lat4m, mem_done },
    { "mem.chip-read",  "chip memory: reading",         BK_BYTES, 1, CSTEP,     run_cread, chip_prep, 0 },
    { "mem.chip-write", "chip memory: writing",         BK_BYTES, 1, CSTEP,     run_cwrite, chip_prep, 0 },
    { "mem.chip-copy",  "chip memory: copying",         BK_BYTES, 1, CSTEP / 2, run_ccopy, chip_prep, 0 },
    { "mem.chip-lat",   "chip memory: a load",          BK_TIME,  1, 32,        run_lat, latchip, chip_done },
};
const int bench_mem_n = sizeof bench_mem_t / sizeof bench_mem_t[0];
