// SPDX-License-Identifier: GPL-2.0-only
/* chipdata: a program whose .data and .bss are in chip RAM (tools/mkzexe.py --chipdata; DESIGN D139 14): the blitter reaches
 * them by their names, and a screen's planes may be one (`chipdata screen`: it stays open until killed). Built and run by
 * tools/blit-test.sh; each check prints "blittest chipdata NAME: PASS" or FAIL */
#include "libz.h"
#include "../../../display/dblit.h"
#include "../../../display/display.h"
#include "../../../display/proto.h"

typedef unsigned char u8;
typedef unsigned short u16;
#define W 4                             /* words a line */
#define H 32
static u16 art[W * H] = { 0x8001, 0x1234, 0xFFFF, 0x0F0F, [W * H - 1] = 0xA55A };
static u16 pic[W * H], *const where[] = { art, pic };   /* (the constants' part pointing into the data's) */
static u16 *there[] = { pic, art };     /* (the data's part into itself) */
static const u16 rom[W * H] = { 1, 2, 3 };
static void result(const char *n, int ok) { dprintf(1, "blittest chipdata %s: %s\n", n, ok ? "PASS" : "FAIL"); }
static int chip(const void *p) { return (u32)p < (2u << 20); }
#define PICSZ (40 * 128)
static u8 shown[2 * PICSZ] __attribute__((aligned(8))) = { [8] = 0xFF };    /* two pictures of one plane */

static int show(u32 at, u32 bytes)
{
    static const u32 pal[2] = { 0x000000, 0xFFFFFF };
    struct dpyscr s;
    memset(&s, 0, sizeof s);
    s.size = sizeof s;
    s.w = 320;
    s.h = 128;
    s.depth = 1;
    s.planes = at;
    s.bytes = s.pstride = bytes;
    s.bpr = 40;
    s.ncol = 2;
    s.palette = (u32)pal;
    return dpy_screen(&s);
}

static int screens(void)
{
    if (dpy_open("chipdata") < 0) {
        result("the display server", 0);
        return 1;
    }
    result("a screen on an array", show((u32)shown, PICSZ) >= 0);
    result("closed", dpy_scr_close() >= 0);
    result("one on the array's second half", show((u32)shown + PICSZ, PICSZ) >= 0);
    dpy_scr_close();
    result("more than the block refused", show((u32)shown, 1u << 20) == -EINVAL);
    result("constants refused", show(((u32)rom + 7) & ~7u, PICSZ) == -EINVAL);
    result("again, to be killed", show((u32)shown, PICSZ) >= 0);
    for (;;)
        dpy_vwait(5);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "screen"))
        return screens();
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
