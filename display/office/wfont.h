/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: a font's numbers read from its .ttf (wfont.c) */
#pragma once
#include "wdoc.h"
int wf_load(const unsigned char *ttf, unsigned n, struct wface *f);     /* 0, -EINVAL (no TrueType font), -ENOMEM */
void wf_free(struct wface *f);
