// SPDX-License-Identifier: GPL-2.0-only
/* bench's engine (docs/d136-bench.md): one table entry a test. run(n) does the work n times and returns how many of
 * the n came out wrong (0: all right); it is called with ever larger n until one run is long enough for the clock,
 * then several times, and the best run counts (what disturbs a run only ever makes it longer). */
#ifndef BENCH_H
#define BENCH_H
#ifndef BENCH_HOST
#include "../libz.h"
#else
#include <stdint.h>
#include <string.h>
typedef uint32_t u32;
#endif
typedef unsigned char bu8;
typedef unsigned short bu16;
typedef unsigned long long bu64;

/* a test's work, opaque to the compiler: it always gives the same answer, and a compiler that sees that does it once
 * and drops the other rounds (it did, 2026-12-29: branch and bodies, 2^32 too fast) */
#define WORK __attribute__((noipa))

enum { BK_OPS, BK_BYTES, BK_TIME };             /* operations a second, bytes a second, time each (less is better) */
struct btest {
    const char *name;                           /* GROUP.NAME, the key in saved results */
    const char *what;                           /* one line for a person */
    unsigned char kind;                         /* BK_* */
    unsigned char score;                        /* counted in the group's index */
    u32 ops;                                    /* operations or bytes in one of run's n */
    u32 (*run)(u32 n);
    const char *(*prep)(void);                  /* before the runs, not timed: 0, or why the test is left out */
    void (*done)(void);                         /* after them (also when it was wrong) */
};
struct bgroup { const char *name, *title; struct btest *t; int n; };
extern struct btest bench_cpu_t[], bench_mem_t[], bench_soft_t[], bench_hard_t[], bench_sys_t[];
extern const int bench_cpu_n, bench_mem_n, bench_soft_n, bench_hard_n, bench_sys_n;
int bench_hard_on(void);                        /* the FPU for this process: 0, or why not (-errno) */
u32 bench_mem_kb(void);                         /* the buffer the memory tests used */
int bench_mem_chip(void);                       /* it is chip memory (no fast memory free) */
#endif
