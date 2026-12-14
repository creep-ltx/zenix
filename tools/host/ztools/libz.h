/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/ztools-host-test.sh: the little of libz.h that display/ztools/{calcnum,pngw,mdr}.c use, from the PC's C library */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
typedef unsigned int u32;
#define ZPATH_MAX 256
static inline const char *zstrerror(int e) { (void)e; return "error"; }
struct zled { char *b; int n, pos, max; };
enum { ZLED_MORE, ZLED_DONE, ZLED_CANCEL, ZLED_EOF, ZLED_OTHER, ZLED_FULL };
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_SLEFT 306
#define ZK_SRIGHT 307
#define ZK_HELP 308
#define ZK_F1 310
#define ZK_CUP 320
#define ZK_CDOWN 321
#define ZK_CLEFT 322
#define ZK_CRIGHT 323
