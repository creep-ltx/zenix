/* SPDX-License-Identifier: GPL-2.0-only */
/* The window that asks what a filter shows of a column (DESIGN D127, docs/d127-office.md 16.2): a part
 * (tools/mkpart.py's ZPT1, /usr/lib/zenith-office/filter), loaded for the question and given back after it. */
#pragma once
#include "fx.h"
struct filterjob {
    struct book *b;
    int sh, col;                        /* the sheet's filter's column asked about */
    void (*done)(int how, struct fcol *f);      /* how 0: cancelled; 1: f (malloc's; 0: all is shown) is the column's from now on */
};
typedef int (*filter_fn)(struct filterjob *j);  /* the window opened -> 0, -errno; j 0: closed, without a word */
#define FILTER_PART "/usr/lib/zenith-office/filter"
