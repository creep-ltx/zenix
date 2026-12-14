/* SPDX-License-Identifier: GPL-2.0-only */
/* What term and zenith-term share besides the cell model (D70 stage 11: one copy): a key as the bytes the program on
 * the pseudo-terminal reads, and paths dropped on the window typed for it. */
#pragma once
#include "../display.h"
/* the key event e as kernel/kbd.c sends it to a raw-mode program (ckm: cursor-key mode) into s (16 bytes) -> its
 * bytes, 0 none */
int tio_key(const struct dpyev *e, int ckm, char *s);
/* the paths of drop handle (DND_PATHS) given to put in one piece, each quoted for the shell and a blank after it */
void tio_drop(int handle, void (*put)(const char *s, int n));
