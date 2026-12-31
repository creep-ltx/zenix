// SPDX-License-Identifier: GPL-2.0-only
/* chipdata: a program whose .data and .bss are in chip RAM (tools/mkzexe.py --chipdata; DESIGN D139 14): the blitter reaches
 * them by their names. Built and run by tools/blit-test.sh; each check prints "blittest chipdata NAME: PASS" or FAIL */
#include "libz.h"
#include "../../../display/dblit.h"

typedef unsigned short u16;
#define W 4                             /* words a line */
#define H 32
static u16 art[W * H] = { 0x8001, 0x1234, 0xFFFF, 0x0F0F, [W * H - 1] = 0xA55A };
static u16 pic[W * H], *const where[] = { art, pic };   /* (the constants' part pointing into the data's) */
static u16 *there[] = { pic, art };     /* (the data's part into itself) */
static const u16 rom[W * H] = { 1, 2, 3 };
static void result(const char *n, int ok) { dprintf(1, "blittest chipdata %s: %s\n", n, ok ? "PASS" : "FAIL"); }
static int chip(const void *p) { return (u32)p < (2u << 20); }
int main(void)
{
    result("places", chip(art) && chip(pic) && where[0] == art && there[0] == pic && where[1] == pic && there[1] == art);
    result("contents", art[1] == 0x1234 && art[W * H - 1] == 0xA55A && !pic[0] && !pic[W * H - 1]);
    struct ublit b;
    memset(&b, 0, sizeof b);
    b.con0 = 0x09F0;                    /* A to D */
    b.afwm = b.alwm = 0xFFFF;
    b.apt = (u32)art;
    b.dpt = (u32)pic;
    b.size = H << 6 | W;
    int r = sys_blit(&b, 1 | CONB_WAIT);
    result("art to picture", r == 0 && !memcmp(art, pic, sizeof art));
    b.apt = (u32)rom;                   /* (constants stay with the code: fast RAM here) */
    result("constants not in chip RAM", !chip(rom) && sys_blit(&b, 1 | CONB_WAIT) == -EFAULT);
    return 0;
}
