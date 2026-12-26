/* SPDX-License-Identifier: GPL-2.0-only */
/* kernel/crashlog.c on the PC, the recorder's two registers played by an array (tools/crashlog-host-test.sh; D132) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
struct hwinfo { u32 magic, flags; };
static struct hwinfo hwt;
#define HWINFO_K (&hwt)
#define HWINFO_MAGIC 0x5A485731
#define HW_DT 1
#define KCOLD
static int masked;
static u16 irq_save(void) { masked++; return 0; }
static void irq_restore(u16 s) { (void)s; masked--; }
#define CRASHLOG_HOST
#include "../kernel/crashlog.c"

static u32 rec[8][0x4000], jc2;         /* a run's longs, [2] its size; [0] 0: none kept */
static int asked, bad;
u32 e68_jitctrl2(void) { asked++; if (masked != 1) bad++; return jc2; }
u32 e68_rec(u32 at)
{
    u32 i = at & 0xFFFFFF, run = at >> 24;
    if (masked != 1 || run > 15 || !(jc2 & REC_BIT)) bad++;     /* a register that is not there would end the system */
    return run > 7 || i >= 0x4000 || i * 4 >= (rec[run][2] > 65536 ? 65536 : rec[run][2]) ? 0 : rec[run][i];
}
static int fails, passes;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (ok) passes++; else fails++; }

int main(void)
{
    static u8 want[65536], got[70000];
    static const u32 sizes[3] = { 19632, 48, 65536 };
    srand(132);
    check(!crash_size(0) && !crash_read(0, got, 100) && !asked, "no hardware table: nothing there, no register asked for");
    hwt.magic = HWINFO_MAGIC;
    check(!crash_size(0) && !asked, "a real CPU: the same");
    hwt.flags = HW_DT;
    check(!crash_size(0) && asked && !bad, "an Emu68 without the recorder: asked once, its registers left alone");
    jc2 = 0xFFFFFFFF;
    check(!crash_size(0) && !crash_size(7), "the recorder with no run kept: nothing there");
    for (int r = 0; r < 3; r++) {
        for (u32 i = 0; i < 0x4000; i++) rec[r][i] = (u32)rand() << 16 ^ (u32)rand();
        rec[r][0] = REC_MAGIC; rec[r][2] = sizes[r];
    }
    int same = 1, over = 0;
    for (int r = 0; r < 3; r++) {
        u32 n = sizes[r];
        for (u32 i = 0; i < n; i++) want[i] = (u8)(rec[r][i / 4] >> (24 - 8 * (i & 3)));
        same &= crash_size((u32)r) == n;
        for (int k = 0; k < 40; k++) {  /* whole, then in pieces of any length: the file's place goes on */
            u32 at = 0;
            memset(got, 0xEE, sizeof got);
            for (;;) {
                u32 ask = !k ? 70000 : (u32)rand() % (k < 20 ? 9 : 3000) + 1;
                if (ask > sizeof got - at) ask = sizeof got - at;
                long g = crash_read((u32)r << 24 | at, got + at, ask);
                if (g <= 0) { same &= !g; break; }
                over |= (u32)g > ask;
                at += (u32)g;
            }
            same &= at == n && !memcmp(got, want, n) && got[n] == 0xEE;
        }
    }
    check(same && !over, "three recordings of 19632, 48 and 65536 bytes read whole and in pieces of every length: the same bytes, none past the end");
    rec[0][2] = 65540; rec[1][2] = 44; rec[2][2] = 50;
    check(!crash_size(0) && !crash_size(1) && !crash_size(2), "a size that cannot be is refused");
    check(!crash_read(5u << 24, got, 10) && !crash_read(0xFFFFFF, got, 10), "a run not kept, a place past the end: 0 bytes");
    check(!bad && !masked, "every register read with the interrupts masked, and only where it exists");
    printf("crashlog-host-test: %d passed, %d failed\n", passes, fails);
    return fails != 0;
}
