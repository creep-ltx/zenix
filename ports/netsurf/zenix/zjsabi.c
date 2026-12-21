/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120, docs/d120-js-module.md 3.3) the program's functions that return a float, as the JavaScript part
 * calls them: the program is soft-float (a float comes back in D0), the part's FPU build expects FP0. So the part
 * holds its own browser_window_get_scale, which asks the program for the float's bits as an integer (zweb.c's
 * zweb_bw_scale_bits) and makes the float here, in the part's own convention. Built into both parts (the soft one
 * too: one path to test). tools/mkpart.py's float check refuses any other such import. */
#include <stdint.h>
#include <string.h>
struct browser_window;
uint32_t zweb_bw_scale_bits(struct browser_window *bw);

float browser_window_get_scale(struct browser_window *bw);
float browser_window_get_scale(struct browser_window *bw)
{
    uint32_t b = zweb_bw_scale_bits(bw);
    float f;
    memcpy(&f, &b, sizeof f);
    return f;
}
