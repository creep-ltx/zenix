/* SPDX-License-Identifier: GPL-2.0-only */
/* Other programs' documents: Excel's .xlsx and LibreOffice's .ods, read and written (DESIGN D127 5.7). Both are zip
 * files of XML; the readers and writers are one part (tools/mkpart.py's ZPT1, /usr/lib/zenith-office/files), loaded
 * for a file and given back after: its entry answers this function. */
#pragma once
#include "fx.h"
enum { ZD_NONE, ZD_XLSX, ZD_ODS };
/* what a document has that the other side cannot keep (left's bits; the words are zdoc.c's) */
enum { L_CHART, L_PICTURE, L_COMMENT, L_MERGE, L_COND, L_VALID, L_FILTER, L_PIVOT, L_LINK, L_WRAP, L_FONT, L_HEIGHT, L_HIDDEN, L_MACRO,
       L_PROTECT, L_RICH, L_FORMAT, L_LINES, L_FORMULA, L_NAME, L_AREAS, L_ALIGN, L_PRINT, L_STRIKE, L_LONG, L_PLACE, L_SHEETS, L_TABLES, L_CHPART, L_N };
struct filejob {
    const char *path;                   /* written as PATH.new, then renamed */
    int kind, write;                    /* ZD_* */
    struct book *b;                     /* read: made here, computed as the file says */
    unsigned left;                      /* out: 1 << L_*: what of the document is not in the file, or not in the book */
    int nformula;                       /* read: formulas kept as their values only */
    int calc;                           /* read: some formula came without its value: compute them all */
    void (*step)(int pct);              /* told now and then (0: nobody) */
    char words[700];                    /* out: `left` in words, "charts, merged cells"; "" nothing */
    char why[100];                      /* out: what went wrong */
};
typedef int (*file_fn)(struct filejob *j);      /* 0, -errno (why says it) */
#define FILES_PART "/usr/lib/zenith-office/files"
