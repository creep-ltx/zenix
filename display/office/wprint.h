/* SPDX-License-Identifier: GPL-2.0-only */
/* A document of zenith-write as a PDF: how it is printed (DESIGN D127 4.4, docs/d127-office.md 20.5). The writer is a
 * part (tools/mkpart.py's ZPT1, /usr/lib/zenith-office/wpdf: pdfw.c and wprint.c), loaded when a PDF is made and given
 * back after: its entry answers this function. The pages are the program's own lines and pages (wlay.c), walked again. */
#pragma once
#include "wdoc.h"
struct wpdfjob {
    const char *path;                   /* written as PATH.new, then renamed */
    const char *title;
    struct wlay *l;                     /* every page found (wl_paginate) */
    const char *face[WFA_N];            /* the .ttf of each face (0: WFA_SANS's) */
    const char *date;                   /* for &D */
    void (*page)(int n, int of);        /* told of each page (0: nobody) */
    /* a picture's pixels for the paper: w x h of 0x00RRGGBB (malloc's; 0: it cannot be shown) */
    unsigned *(*picture)(const struct wobj *o, int *w, int *h);
    int pages;                          /* out */
};
typedef int (*wpdf_fn)(struct wpdfjob *j);      /* 0, -errno (-ENOENT: a font is not there) */
#define WPDF_PART "/usr/lib/zenith-office/wpdf"
