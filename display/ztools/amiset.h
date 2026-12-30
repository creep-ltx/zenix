/* SPDX-License-Identifier: GPL-2.0-only */
/* The settings of Amiga programs in a window (docs/d57-zine-guest.md 27.4), part of zenith-amiga: each change goes
 * through `zine set`, `zine assign` or `zine add` (the prefix tool), which also say what is set. */
#pragma once
/* the window for the menu line label that starts the program path (label 0: only what holds for all programs), in the
 * place of one that is open; changed() after each change */
void amiset_open(const char *label, const char *path, void (*changed)(void));
void amiset_tick(void);     /* once a round of the program's loop: a stack typed and left is taken */
void amiset_close(void);
