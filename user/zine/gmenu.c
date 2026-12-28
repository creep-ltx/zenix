/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's menus (DESIGN D57, docs/d57-zine-guest.md 13.2-13.3): a window's menu strip shown in the
 * desktop's bar (zdesk) as DPY_MENU's text with the D2 bytes (disabled items, check marks, separators, shortcuts,
 * sub-items), a pick (EV_MENU) made into IDCMP_MENUPICK with the FULLMENUNUM after the check marks were set as
 * Intuition sets them, and Right Amiga shortcuts. Written from the RKRM's intuition autodocs and Libraries manual and
 * the NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"

#define NOITEM 0x3F
#define NOSUB 0x1F

/* the text: a growing buffer of at most DPY_MENUBIG bytes; mark is the last whole item's end */
struct mt { u8 *b; u32 n, cap, mark; int full; };
static void put(struct mt *t, u32 c)
{
    if (t->full)
        return;
    if (c >= 0x80) {                    /* Latin-1 as UTF-8 */
        if (t->n + 2 > t->cap) { t->full = 1; return; }
        t->b[t->n++] = (u8)(0xC0 | c >> 6);
        t->b[t->n++] = (u8)(0x80 | (c & 0x3F));
        return;
    }
    if (t->n + 1 > t->cap) { t->full = 1; return; }
    t->b[t->n++] = (u8)c;
}
static void puts_(struct mt *t, const char *s, int max)
{
    for (int i = 0; s && s[i] && i < max; i++) {
        u32 c = (u8)s[i];
        put(t, c < 32 ? ' ' : c);       /* a label's own control bytes would break the text */
    }
}
static const char *ilabel(const u8 *it, int *bar)
{
    *bar = 0;
    u8 *f = (u8 *)P32(it, MI_Fill);
    if (P16(it, MI_Flags) & ITEMTEXT)
        return f ? (const char *)P32(f, IT_Text) : "";
    if (!f || S16(f, 6) <= 4) {         /* no picture, or a line of a few pixels: a separator */
        *bar = 1;
        return "";
    }
    return "?";                         /* a picture item: the bar shows no pictures (step (c)) */
}
static void item(struct mt *t, const u8 *it, int menuoff)
{
    int bar;
    const char *l = ilabel(it, &bar);
    u16 f = P16(it, MI_Flags);
    if (!(f & ITEMENABLED) || menuoff)
        put(t, MNU_OFF);
    if (bar)
        put(t, MNU_BAR);
    else if ((f & CHECKIT) && (f & CHECKED))
        put(t, MNU_CHECKED);
    else if (f & CHECKIT)
        put(t, MNU_CHECKIT);
    puts_(t, l, 60);
    if ((f & COMMSEQ) && P8(it, MI_Command) > 32) {
        put(t, MNU_KEY);
        puts_(t, "RA-", 3);
        put(t, zu_up1(P8(it, MI_Command)));
    }
}
/* the strip as text into t; the cut (13.2) after the last whole item that fits */
static void build(struct mt *t, const u8 *m)
{
    for (int mi = 0; m && mi < 31; mi++, m = (const u8 *)P32(m, MU_Next)) {
        if (mi)
            put(t, '\n');
        int off = !(P16(m, MU_Flags) & MENUENABLED);
        if (off)
            put(t, MNU_OFF);
        puts_(t, (const char *)P32(m, MU_Name), 40);
        if (!t->full)
            t->mark = t->n;
        const u8 *it = (const u8 *)P32(m, MU_First);
        for (int ii = 0; it && ii < 63; ii++, it = (const u8 *)P32(it, MI_Next)) {
            put(t, '\t');
            item(t, it, off);
            const u8 *s = (const u8 *)P32(it, MI_Sub);
            for (int si = 0; s && si < 31; si++, s = (const u8 *)P32(s, MI_Next)) {
                put(t, MNU_SUB);
                item(t, s, off || !(P16(it, MI_Flags) & ITEMENABLED));
            }
            if (t->full)
                return;
            t->mark = t->n;
        }
    }
    if (!t->full)
        t->mark = t->n;
}

static u8 said_cut;
static void send(struct gw *g)
{
    if (!g->id)
        return;
    u8 *strip = (u8 *)P32(g->w, WD_MenuStrip);
    if (!strip) {
        gx_wreq(g, DPY_MENU, 0, 0, 0);
        return;
    }
    if (!g->menutext) {
        g->menutext = (u8 *)gx_alloc(DPY_MENUBIG + 1, MEMF_PUBLIC);
        g->menulen = DPY_MENUBIG;
        if (!g->menutext)
            return;
    }
    struct mt t = { g->menutext, 0, DPY_MENUBIG, 0, 0 };
    build(&t, strip);
    if (t.full && !said_cut++)
        gx_say("the window's menus are longer than the desktop takes (%d bytes): cut", DPY_MENUBIG);
    u32 n = t.full ? t.mark : t.n;
    int r = gx_wreq(g, DPY_MENU, (u32)t.b, n, 0);
    if (r == -EINVAL && n > DPY_MENUMAX) {      /* an older display service: its first limit */
        struct mt u = { g->menutext, 0, DPY_MENUMAX, 0, 0 };
        build(&u, strip);
        gx_wreq(g, DPY_MENU, (u32)u.b, u.full ? u.mark : u.n, 0);
    }
}

/* SetMenuStrip(window a0, menu a1) (-264), ResetMenuStrip (-702), ClearMenuStrip (-54) */
u32 g_SetMenuStrip(u8 *w, u8 *m)
{
    struct gw *g = gx_gw_of(w);
    if (!w)
        return 0;
    P32(w, WD_MenuStrip) = (u32)m;
    if (g)
        send(g);
    return 1;
}
u32 g_ResetMenuStrip(u8 *w, u8 *m) { return g_SetMenuStrip(w, m); }
void g_ClearMenuStrip(u8 *w) { g_SetMenuStrip(w, 0); }

/* the menu, item and sub-item by number (0x1F, 0x3F, 0x1F: none) */
static u8 *nth_menu(u8 *m, u32 n) { for (u32 k = 0; m && k < n; k++) m = (u8 *)P32(m, MU_Next); return m; }
static u8 *nth_item(u8 *it, u32 n) { for (u32 k = 0; it && k < n; k++) it = (u8 *)P32(it, MI_Next); return it; }
/* ItemAddress(menuStrip a0, menuNumber d0) (-144); a sub-item's number of an item without sub-items is the item itself
 * (measured on Kickstart 3.1, 2026-12-27; DesignWorks asks so) */
u32 g_ItemAddress(u8 *strip, u32 num)
{
    if (num == MENUNULL)
        return 0;
    u32 mn = num & 0x1F, in = num >> 5 & 0x3F, sn = num >> 11 & 0x1F;
    u8 *m = nth_menu(strip, mn);
    if (!m || in == NOITEM)
        return 0;
    u8 *it = nth_item((u8 *)P32(m, MU_First), in);
    if (it && sn != NOSUB && P32(it, MI_Sub))
        it = nth_item((u8 *)P32(it, MI_Sub), sn);
    return (u32)it;
}
/* OnMenu(window a0, menuNumber d0) (-192), OffMenu (-180): an item, or with NOITEM the whole menu */
static void onoff(u8 *w, u32 num, int on)
{
    u8 *strip = w ? (u8 *)P32(w, WD_MenuStrip) : 0;
    if (!strip)
        return;
    if ((num >> 5 & 0x3F) == NOITEM) {
        u8 *m = nth_menu(strip, num & 0x1F);
        if (m)
            P16(m, MU_Flags) = (u16)(on ? P16(m, MU_Flags) | MENUENABLED : P16(m, MU_Flags) & ~MENUENABLED);
    } else {
        u8 *it = (u8 *)g_ItemAddress(strip, num);
        if (it)
            P16(it, MI_Flags) = (u16)(on ? P16(it, MI_Flags) | ITEMENABLED : P16(it, MI_Flags) & ~ITEMENABLED);
    }
    struct gw *g = gx_gw_of(w);
    if (g)
        send(g);
}
void g_OnMenu(u8 *w, u32 num) { onoff(w, num, 1); }
void g_OffMenu(u8 *w, u32 num) { onoff(w, num, 0); }

/* a pick (13.3): check marks as Intuition sets them, then MENUPICK with the FULLMENUNUM; one pick a message */
static void picked(struct gw *g, u32 mn, u32 in, u32 sn, u32 qual)
{
    u8 *strip = (u8 *)P32(g->w, WD_MenuStrip), *m = nth_menu(strip, mn);
    if (!m || !(P16(m, MU_Flags) & MENUENABLED))
        return;
    u8 *list = (u8 *)P32(m, MU_First), *it = nth_item(list, in);
    if (!it || !(P16(it, MI_Flags) & ITEMENABLED))
        return;
    u32 idx = in;
    if (sn != NOSUB) {
        list = (u8 *)P32(it, MI_Sub);
        it = nth_item(list, sn);
        idx = sn;
        if (!it || !(P16(it, MI_Flags) & ITEMENABLED))
            return;
    } else if (P32(it, MI_Sub))
        return;                         /* an item with sub-items is picked by one of them */
    u16 f = P16(it, MI_Flags);
    int changed = 0;
    if (f & CHECKIT) {
        if ((f & MENUTOGGLE) && (f & CHECKED))
            P16(it, MI_Flags) = (u16)(f & ~CHECKED);
        else
            P16(it, MI_Flags) = (u16)(f | CHECKED);   /* (without MENUTOGGLE only set: the autodoc) */
        u32 ex = P32(it, MI_Exclude);
        u32 k = 0;
        for (u8 *o = list; o && k < 32; o = (u8 *)P32(o, MI_Next), k++)
            if (k != idx && (ex >> k & 1) && (P16(o, MI_Flags) & CHECKIT))
                P16(o, MI_Flags) &= (u16)~CHECKED;
        changed = 1;
    }
    P16(it, MI_NextSelect) = MENUNULL;
    if (changed)
        send(g);                        /* the bar's menus closed with the pick: the new marks shown next time */
    gx_post(g, IDCMP_MENUPICK, mn | in << 5 | sn << 11, qual, 0);
}

void gx_menu_pick(struct gw *g, u32 menu, u32 arg, u32 qual)
{
    u32 in = arg & 0xFF, sub = arg >> 8 & 0xFF;
    if (menu == 255) {                  /* (15.9) zdesk's null pick and its verify, only for a window with menus */
        if (!P32(g->w, WD_MenuStrip))
            return;
        if (arg == 0xFFFF)              /* MENUPICK_NULL: IDCMP_MENUPICK with MENUNULL */
            gx_post(g, IDCMP_MENUPICK, MENUNULL, qual, 0);
        else if (arg == 0xFFFE)         /* MENUPICK_VERIFY: IDCMP_MENUVERIFY, MENUHOT; the menus do not wait */
            gx_post(g, 0x2000u, 1, qual, 0);
        return;
    }
    picked(g, menu, in, sub ? sub - 1 : NOSUB, qual);
}

/* Right Amiga + a key: the first item or sub-item with that Command letter, whatever its case; a disabled one ends the
 * search with MENUNULL (both measured on 3.2.1). 1 if one was found (the key is then not given to the program as well) */
int gx_menu_key(struct gw *g, u32 ch, u32 qual)
{
    u8 *m = (u8 *)P32(g->w, WD_MenuStrip);
    if (!m || ch < 33 || ch > 255)
        return 0;
    u32 want = zu_up1(ch);
    for (u32 mn = 0; m && mn < 31; mn++, m = (u8 *)P32(m, MU_Next)) {
        if (!(P16(m, MU_Flags) & MENUENABLED))
            continue;
        u8 *it = (u8 *)P32(m, MU_First);
        for (u32 in = 0; it && in < 63; in++, it = (u8 *)P32(it, MI_Next)) {
            int on = (P16(it, MI_Flags) & ITEMENABLED) != 0;
            if ((P16(it, MI_Flags) & COMMSEQ) && zu_up1(P8(it, MI_Command)) == want && !P32(it, MI_Sub)) {
                if (!on)
                    goto off;
                picked(g, mn, in, NOSUB, qual);
                return 1;
            }
            u8 *s = (u8 *)P32(it, MI_Sub);
            for (u32 sn = 0; s && sn < 31; sn++, s = (u8 *)P32(s, MI_Next))
                if ((P16(s, MI_Flags) & COMMSEQ) && zu_up1(P8(s, MI_Command)) == want) {
                    if (!on || !(P16(s, MI_Flags) & ITEMENABLED))
                        goto off;
                    picked(g, mn, in, sn, qual);
                    return 1;
                }
        }
    }
    return 0;
off:
    gx_post(g, IDCMP_MENUPICK, MENUNULL, qual, 0);
    return 1;
}
