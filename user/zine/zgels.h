/* SPDX-License-Identifier: GPL-2.0-only */
/* zgels.library's side of the guest runtime (docs/d57-zine-guest.md 23.24) */
#pragma once
#define ZGELS_ABI 1
#define ZGELS_VS 32                     /* VSprites shown at once */
struct zgels_rt {
    unsigned abi;
    unsigned char *gfx;                 /* graphics.library */
    void (*vsprites)(unsigned char *vp, unsigned char **v, unsigned n);        /* a screen's VSprites are these now */
};
