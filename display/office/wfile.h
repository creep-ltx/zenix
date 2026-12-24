/* SPDX-License-Identifier: GPL-2.0-only */
/* Other programs' documents for zenith-write: Word's .docx and LibreOffice's .odt, read and written (DESIGN D127 5.7,
 * docs/d127-office.md 17.5). Both are zip files of XML; the readers and writers are one part (tools/mkpart.py's ZPT1,
 * /usr/lib/zenith-office/wfiles: docx.c, odt.c, wzip.c on zdoc.c's zip and XML code), loaded for a file and given back
 * after: its entry answers this function. */
#pragma once
#include "wdoc.h"
enum { WK_NONE, WK_DOCX, WK_ODT };
/* what a document has that the other side cannot keep (left's bits; the words are wzip.c's) */
enum { WL_FOOTNOTE, WL_COMMENT, WL_CHANGES, WL_SHAPE, WL_COLUMNS, WL_SECTION, WL_FIELD, WL_FLOAT, WL_MERGE, WL_LINK, WL_TOC, WL_NEST, WL_PICKIND, WL_LONG, WL_CAPS,
       WL_BORDER, WL_NUMFMT, WL_HFRICH, WL_TABS, WL_MATH, WL_STYLES, WL_N };
struct wfilejob {
    const char *path;                   /* written as PATH.new, then renamed */
    int kind, write;                    /* WK_* */
    struct wdoc *d;                     /* read: made here */
    unsigned left;                      /* out: 1 << WL_*: what of the document is not in the file, or not in the document */
    void (*step)(int pct);              /* told now and then (0: nobody) */
    int (*picsize)(const unsigned char *d, unsigned n, int *w, int *h);        /* a picture's pixels (PNG, JPEG) -> 0, -errno */
    char words[700];                    /* out: `left` in words; "" nothing */
    char why[100];                      /* out: what went wrong */
};
typedef int (*wfile_fn)(struct wfilejob *j);    /* 0, -errno (why says it) */
#define WFILES_PART "/usr/lib/zenith-office/wfiles"
