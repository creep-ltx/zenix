/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* A proportional gadget's knob, one axis (DESIGN D57, docs/d57-zine-guest.md 16.4): shared by Intuition's own prop
 * gadgets in the guest runtime (ggad.c) and BOOPSI's propgclass (libs/boopsi.c), so the two always agree. Pots and
 * bodies are 0..0xFFFF as in a PropInfo (intuition/intuition.h). */

/* the room len, a body and a pot -> the knob's offset and size (rounded up, as measured on AmigaOS 3.2.1, 23.4; at
 * least 6 pixels, at most the room) */
static inline void zp_knob(int len, unsigned body, unsigned pot, int *off, int *size)
{
    int k = (int)(((unsigned)len * body + 0xFFFEu) / 0xFFFFu);
    if (k < 6) k = 6;
    if (k > len) k = len;
    *size = k;
    *off = (int)((unsigned)(len - k) * pot / 0xFFFFu);
}

/* a knob of a given size (a program's own picture) in the room len: its offset */
static inline int zp_off(int len, int size, unsigned pot)
{
    return len > size ? (int)((unsigned)(len - size) * pot / 0xFFFFu) : 0;
}

/* a page: how far a click beside the knob moves the pot, so that the next bodyful shows (HPotRes, VPotRes) */
static inline unsigned short zp_page(unsigned body)
{
    unsigned p = body >= 0xFFFFu ? 0xFFFFu : 0xFFFFu * body / (0xFFFFu - body);
    return (unsigned short)(p > 0xFFFFu ? 0xFFFFu : p);
}

/* the knob's place pos in the room len (knob size ksize) -> its pot */
static inline unsigned zp_pot_at(int pos, int len, int ksize)
{
    if (len - ksize <= 0)
        return 0;
    if (pos < 0) pos = 0;
    if (pos > len - ksize) pos = len - ksize;
    return (unsigned)pos * 0xFFFFu / (unsigned)(len - ksize);
}
