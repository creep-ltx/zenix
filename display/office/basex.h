/* SPDX-License-Identifier: GPL-2.0-only */
/* Base's way to Sheet's files, other programs' and PDF (DESIGN D127 19.5): a part (tools/mkpart.py's ZPT1,
 * /usr/lib/zenith-office/sheets) that holds Sheet's cells and loads the parts `files` and `pdf` itself; loaded for one
 * job and given back. Base hands it what is on the screen cell by cell, or gets a sheet's cells back as CSV text. */
#pragma once
#include "zdb.h"
enum { BX_EXPORT, BX_PDF, BX_IMPORT };
enum { BXK_SHEET, BXK_XLSX, BXK_ODS };  /* (zdoc.h's ZD_*) */
struct bxjob {
    int op, kind, landscape;
    const char *path, *title;
    int rows, cols;                     /* export, PDF: row 0 is the headings */
    int (*cell)(int r, int c, struct zval *v, char *buf, int cap);      /* -> 1: v is its value (a text in buf or the program's own) */
    int (*width)(int c);                /* a column's, 1/8 digits */
    int (*places)(int c);               /* a number column's decimals (255: as they are) */
    void (*step)(int pct);
    char *csv; int ncsv;                /* import: the first sheet as CSV (malloc's), dates as 2026-12-24 */
    int pages;                          /* PDF: how many */
    char why[100];
};
typedef int (*basex_fn)(struct bxjob *j);       /* 0, -errno (why says it) */
#define SHEETS_PART "/usr/lib/zenith-office/sheets"
