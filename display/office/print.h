/* SPDX-License-Identifier: GPL-2.0-only */
/* A sheet as a PDF: how Zenith Office prints (DESIGN D127 4.4). The writer is a part (tools/mkpart.py's ZPT1,
 * /usr/lib/zenith-office/pdf), loaded when a PDF is made and given back after: its entry answers this function. */
#pragma once
#include "fx.h"
#include "chart.h"
struct pdfjob {
    const char *path;                   /* written as PATH.new, then renamed */
    const char *title;                  /* at the top of each page and in the file */
    int sh, landscape;                  /* (the sheet's own setup, struct pageset, goes before margin and fit; it lies on its side when either says so) */
    int margin;                         /* 1/1000 point */
    int fit;                            /* 1: wide sheets made smaller (to 45% at most), then more pages beside */
    void (*page)(int n, int of);        /* told of each page (0: nobody) */
    int pages;                          /* out */
    void (*chart)(const struct book *b, int sh, const struct chart *c, struct chdraw *d, int x, int y, int w, int h);   /* chart.h's (0: none) */
};
typedef int (*pdf_fn)(struct book *b, struct pdfjob *j);        /* 0, -errno (-ENOENT: the font is not there) */
#define PDF_PART "/usr/lib/zenith-office/pdf"
