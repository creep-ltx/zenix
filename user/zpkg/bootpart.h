/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* The AmigaDOS boot partition on the running machine (DESIGN D22 4.5): found through the disk server and the RDB, and
 * given to bootfs.c's checked reader and writer. One copy for zpkg (the system update) and bootconf (the boot menu's
 * settings). */
#include "zpkg.h"
struct zp_dpart { int h; };
struct zp_bootpart { char name[16]; struct zp_ffs f; struct zp_dpart d; };      /* f.u points at d: set again after a copy */
/* the one FFS partition of the RDB with a Zenix folder that holds a kernel, opened for reading: 0; or -ENOMEM; -ENODEV
 * (no disk server); -ENOENT (none); -EEXIST (two: why "ide0p1, ide0p5"); -EINVAL (some could not be checked: why says) */
int zp_bootpart_find(struct zp_bootpart *bp, char *why, zp_u32 whysz);
int zp_bootpart_rw(struct zp_bootpart *bp);     /* opened again for writing: 0, or an error number (-EBUSY: it is mounted) */
void zp_boot_date(zp_u32 date[3]);              /* now, as AmigaDOS's datestamp (local time) */
int zp_mem_src(void *u, zp_u32 off, unsigned char *buf, zp_u32 n);      /* a zp_src over memory */
