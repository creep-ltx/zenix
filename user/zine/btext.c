/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's blob: a program's text on the display while it has no picture of its own (docs/d29-zine.md 16.55). AmigaOS's
 * Shell window shows what a program prints before it opens its screen; demos print a page and wait for the mouse. Here
 * the text goes onto a page of one hires plane, 80 columns in topaz 8 on black, shown in the blank display's place
 * (Copper list 2) while no screen is open and intuition's View is the one loaded. The page lies at the top of chip RAM,
 * is made at the first text, and is given back when the program's AllocMem finds no room. `zine` prints the same text
 * after the session, as before. */
#include "blob.h"

#define COLS 80
#define ROWH 8
#define LISTSZ 160                      /* the Copper list, behind the plane */
static u8 *page;
static u8 cx, cy, rows, seq, off;       /* seq: 1 after ESC, 2 in a CSI; off: given back, not made again */
static u16 par[2];
static u8 np;

static int visible(void)
{
    return !Z.shown && *(u32 *)(Z.lib[1] + ZO_GfxBase_ActiView) == IB_VIEWLORD(Z.lib[3]);
}

/* the blank display is on: the page over it, if there is one and it is its turn */
void zb_text_show(void)
{
    if (page && visible())
        COP2LC = (u32)page + (u32)rows * ROWH * COLS;
}

/* AllocMem found no room: the page's 20 KB; 1 when there was one */
int zb_text_drop(void)
{
    u8 *p = page;
    off = 1;
    if (!p)
        return 0;
    if (visible())
        COP2LC = ZBLANK;
    page = 0;
    zx_FreeMem((u32)p, (u32)rows * ROWH * COLS + LISTSZ);
    return 1;
}

u32 zb_text_mem(u32 *n)
{
    *n = (u32)rows * ROWH * COLS + LISTSZ;
    return (u32)page;
}

static int make(void)
{
    u32 size;
    rows = Z.pal ? 32 : 25;
    size = (u32)rows * ROWH * COLS;
    if (off || !(page = (u8 *)zm_alloc(size + LISTSZ, MEMF_CHIP | MEMF_CLEAR | MEMF_REVERSE))) {
        off = 1;
        return 0;
    }
    u16 *l = (u16 *)(page + size);
    static const u16 set[] = { 0x08E, 0x2C81, 0x090, 0x2CC1, 0x092, 0x003C, 0x094, 0x00D4, 0x102, 0, 0x104, 0, 0x108, 0, 0x10A, 0,
        0x180, 0, 0x182, 0x0AAA, 0x100, 0x9200, 0xFFFF, 0xFFFE };
    zg_spr_ptrs(l);
    l += 32;
    *l++ = 0x0E0, *l++ = (u16)((u32)page >> 16), *l++ = 0x0E2, *l++ = (u16)(u32)page;
    zmemcpy(l, set, sizeof set);
    if (!Z.pal)
        l[3] = 0xF4C1;
    return 1;
}

static void clear(u32 from, u32 n)      /* text rows */
{
    zmemset(page + from * ROWH * COLS, 0, n * ROWH * COLS);
}

static void newline(void)
{
    cx = 0;
    if (++cy < rows)
        return;
    cy = (u8)(rows - 1);
    u32 *d = (u32 *)page, *s = (u32 *)(page + ROWH * COLS);
    for (u32 n = (u32)cy * ROWH * COLS / 4; n; n--)
        *d++ = *s++;
    clear(cy, 1);
}

static void glyph(u8 c)
{
    const u8 *tf = zd_topaz;
    u8 lo = tf[ZO_TextFont_tf_LoChar];
    if (c < lo || c > tf[ZO_TextFont_tf_HiChar])
        c = '?';
    if (cx >= COLS)
        newline();
    const u8 *s = *(const u8 *const *)(tf + ZO_TextFont_tf_CharData) + (c - lo);
    u8 *d = page + (u32)cy * ROWH * COLS + cx++;
    for (int r = 0; r < ROWH; r++, s += *(const u16 *)(tf + ZO_TextFont_tf_Modulo), d += COLS)
        *d = *s;
}

/* the end of a control sequence: the cursor's moves and the clearing; colours and the rest change nothing */
static void control(u8 c)
{
    u32 a = par[0] ? par[0] : 1, b = par[1] ? par[1] : 1;
    if (c == 'H') {
        cy = (u8)((a > rows ? rows : a) - 1);
        cx = (u8)((b > COLS ? COLS : b) - 1);
    } else if (c == 'A')
        cy = (u8)(a > cy ? 0 : cy - a);
    else if (c == 'B')
        cy = (u8)(cy + a >= rows ? rows - 1u : cy + a);
    else if (c == 'C')
        cx = (u8)(cx + a >= COLS ? COLS - 1u : cx + a);
    else if (c == 'D')
        cx = (u8)(a > cx ? 0 : cx - a);
    else if (c == 'J' || c == 'K') {    /* to the end of the line; J the rows below too */
        for (u32 r = 0; r < ROWH && cx < COLS; r++)
            zmemset(page + ((u32)cy * ROWH + r) * COLS + cx, 0, COLS - cx);
        if (c == 'J' && cy + 1 < rows)
            clear(cy + 1u, rows - cy - 1u);
    }
}

/* the program's own text (not ZINE's messages): kept for `zine`, and onto the page */
u32 zb_text(const char *t, u32 n)
{
    zb_out(t, n);
    if (!n || (!page && (!visible() || !make())))
        return n;
    for (u32 i = 0; i < n; i++) {
        u8 c = (u8)t[i];
        if (seq == 1 && c == '[')
            seq = 2, np = 0, par[0] = par[1] = 0;
        else if (seq == 1)
            seq = 0;
        else if (seq == 2) {
            if (c >= '0' && c <= '9' && np < 2)
                par[np] = (u16)(par[np] > 999 ? 999 : par[np] * 10 + c - '0');
            else if (c == ';')
                np++;
            else if (c >= 0x40)
                seq = 0, control(c);
        } else if (c == 0x1B)
            seq = 1;
        else if (c == 0x9B)
            seq = 2, np = 0, par[0] = par[1] = 0;
        else if (c == '\n')
            newline();
        else if (c == '\r')
            cx = 0;
        else if (c == '\b')
            cx -= cx != 0;
        else if (c == '\t')
            cx = (u8)((cx & ~7) + 8);
        else if (c == '\f')
            clear(0, rows), cx = cy = 0;
        else if (c >= ' ' && (c < 0x7F || c >= 0xA0))
            glyph(c);
    }
    zb_text_show();
    return n;
}
