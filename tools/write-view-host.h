/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/write-view-test.c: what zenith-write's window takes from libz and the kernel beyond tools/host/ztools/libz.h,
 * from the PC's C library (put before every file of that build) */
#pragma once
#include "libz.h"
#include <stdarg.h>
#include <time.h>
#include <stdint.h>
static inline void zopt(int argc, char **argv, const char *usage) { (void)argc; (void)argv; (void)usage; }
static inline void zusage(const char *usage) { fputs(usage, stderr); exit(2); }
static inline void zbadopt(const char *o, const char *usage) { fprintf(stderr, "unknown option %s\n%s", o, usage); exit(2); }
static inline u32 wv_host_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static inline u32 sys_hrtime(void) { return wv_host_ms() * 709u; }
static inline u32 sys_ticks(void) { return wv_host_ms() / 10u; }
static inline u32 sys_time(void) { return 1798000000u; }
static inline int sys_getpid(void) { return 4242; }
#define GQ_LSHIFT 0x0001
#define GQ_RSHIFT 0x0002
#define GQ_CTRL 0x0008
#define GQ_LAMIGA 0x0040
#define GQ_RAMIGA 0x0080
#define GQ_LBUTTON 0x4000
