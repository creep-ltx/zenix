/* SPDX-License-Identifier: GPL-2.0-only */
/* The display tests' pretend card (dpytest, ztgallery, zenproof -fb), through the kernel (SYS_drv DRV_TESTFB): the
 * record goes into the kernel's hardware table and the low one, the display server makes the card when it takes it
 * and offers it to us read only (SYS_shm), and we read the record back from the kernel. So it works with memory
 * protection on, which keeps every program out of the low table at 0x1100 and out of the server's memory. Needs
 * libz.h and kernel/hwinfo.h first. */
#pragma once
#include "../../kernel/netproto.h"      /* DRV_TESTFB */

static struct hwfb testfb_rec;          /* the record as we last read it; base 0 until the card is ours to read */
static u32 testfb_had;                  /* the card we hold (SHM_TAKE done) */

/* ask for a W x H card of B bytes a pixel in Picasso96's format FORMAT: 0, or the kernel's -errno (root only) */
static int testfb_make(u32 w, u32 h, u32 b, u32 format)
{
    struct hwfb r;
    memset(&r, 0, sizeof r);
    r.width = (unsigned short)w;
    r.height = (unsigned short)h;
    r.bpr = w * b;
    r.bpp = (unsigned char)b;
    r.format = (unsigned char)format;
    r.flags = HWFB_TEST;
    r.magic = HWFB_MAGIC;
    int e = sys_drv(DRV_TESTFB, (u32)&r, TESTFB_SET);
    if (e == 0)
        testfb_rec = r;
    return e;
}

/* the record now, its base only once the card can be read (shared with us, or no protection: SHM_TAKE is 0) */
static struct hwfb *testfb_sync(void)
{
    struct hwfb r;
    if (sys_drv(DRV_TESTFB, (u32)&r, TESTFB_GET) < 0 || r.magic != HWFB_MAGIC || !(r.flags & HWFB_TEST))
        return &testfb_rec;             /* (the server ended: the card we hold stays ours, as it was) */
    if (r.base && r.base != testfb_had) {
        int t = -1;
        for (int i = 0; i < 50 && (t = sys_shm(SHM_TAKE, (void *)r.base, 0)) < 0; i++)
            sys_sleep(1);               /* (the server offers it right after it says where it is) */
        if (t == 0)
            testfb_had = r.base;
    }
    if (r.base != testfb_had)
        r.base = 0;
    testfb_rec = r;
    return &testfb_rec;
}

/* the end: a record no server took is taken back (a server clears the one it took when it ends) */
static void testfb_end(void)
{
    struct hwfb r;
    if (sys_drv(DRV_TESTFB, (u32)&r, TESTFB_GET) == (int)sizeof r && r.magic == HWFB_MAGIC && (r.flags & HWFB_TEST) &&
        !r.base) {
        r.magic = 0;
        sys_drv(DRV_TESTFB, (u32)&r, TESTFB_SET);
    }
}
