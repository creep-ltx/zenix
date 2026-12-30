/* SPDX-License-Identifier: GPL-2.0-only */
/* The colours AmigaOS gives a new ColorMap (docs/d57-zine-guest.md 28, measured on 3.1): colour i of 256 as 12 bits.
 * 16-31 are greys; from 32 seven brightnesses each of 32 tints, blue changing slowest. A new screen has the
 * Workbench's first four and the pointer's 17-19 instead (def_scr). */
static unsigned def_col(unsigned i)
{
    static const unsigned short first[16] = { 0x000, 0xF00, 0x0F0, 0xFF0, 0x00F, 0xF0F, 0x0FF, 0xFFF,
                                              0x620, 0xE50, 0x9F1, 0xEB0, 0x55F, 0x92F, 0x0F8, 0xCCC };
    static const unsigned char tint[4] = { 16, 8, 12, 4 }, lev[7] = { 4, 2, 6, 3, 1, 5, 7 };
    if (i < 16)
        return first[i];
    if (i < 32)
        return (i - 16) * 0x111;
    unsigned k = (i - 32) / 7, l = lev[(i - 32) % 7], c = 0;
    for (int s = 0; s < 6; s += 2) {
        unsigned v = tint[k >> s & 3] * l / 4;
        c = c << 4 | (v > 15 ? 15 : v);
    }
    return c;
}
static inline unsigned def_scr(unsigned i)
{
    static const unsigned short wb[4] = { 0xAAA, 0x000, 0xFFF, 0x68B }, ptr[3] = { 0xE44, 0x000, 0xEEC };
    return i < 4 ? wb[i] : i - 17 < 3 ? ptr[i - 17] : def_col(i);
}
