/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* What a partition's type says about its filesystem (struct diskinfo's dostype, kernel/diskproto.h): mount(8) picks the
 * server by it, lsblk(8) shows it. */
#include "rdb.h"

/* an MBR partition of a FAT type (diskd's 'MBR' + type byte): 01 04 06 0B 0C 0E, 11 14 16 1B 1C 1E (hidden), EF (D30) */
static int fat_part(u32 dt)
{
    return (dt & 0xFFFFFF00u) == 0x4D425200u && ((dt & 0xFF) == 0xEF || ((dt & 0xE0) == 0 && (0x58525852u >> (dt & 0x1F) & 1)));
}
/* an RDB partition of AmigaDOS's own types, DOS\\0 .. DOS\\7 (D31) */
static int ffs_part(u32 dt) { return (dt & 0xFFFFFFF8u) == 0x444F5300u; }
/* an RDB partition of PFS3's types: PFS\\1 .. PFS\\3, PDS\\1 .. PDS\\3 (D32; the owner's card has PFS\\3) */
static int pfs3_part(u32 dt)
{
    return ((dt & 0xFFFFFF00u) == 0x50465300u || (dt & 0xFFFFFF00u) == 0x50445300u) && (dt & 0xFF) >= 1 && (dt & 0xFF) <= 3;
}
/* its filesystem as mount names it, or 0: none that Zenix mounts */
static const char *ptype_fs(u32 dt)
{
    return dt == DT_EXT2 ? "ext2" : dt == DT_ZENIXFS ? "zenixfs" : fat_part(dt) ? "fat" : ffs_part(dt) ? "ffs" : pfs3_part(dt) ? "pfs3" : 0;
}
