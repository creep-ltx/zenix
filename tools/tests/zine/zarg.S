/* SPDX-License-Identifier: GPL-2.0-only */
/* zarg: its return code is the length of its arguments, the line's end counted (d0 at the entry): a letter that is two
 * bytes in Zenix's UTF-8 is one in the Latin-1 an AmigaOS program reads. */
#include "zt.i"
    .text
    rts
