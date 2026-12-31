/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 10): the Raspberry Pi 4's VideoCore under Emu68 (the PiStorm), /lib/card/vc4.card:
 * D63's HVS driver grown into the kernel. The words of a plane are display/server/hvslist.c's (linked here as in
 * pidisplay); the consoles are list C (0x860) with their palette at 0x880, the desktop lists A and B (0x820, 0x840)
 * with D63's palette at 0x900; the C790's list (the chipset's picture) is the one the register held when the driver
 * was loaded, kept in the "ZCON" record at 0x801-0x802 as D63 keeps it. Pictures in vc4-mem: the consoles' first, the
 * desktop's after it. A test's pretend Pi (dpytest -pi) gets an HVS window and picture memory of kernel memory. */
#include "con.h"
#include "../display/server/hvslist.h"

static struct hvspi pi;
static u32 creg;                        /* SCALER_DISPLIST1's address */
static u32 chip_dl;                     /* the C790's list, 0 not known */
static u32 desk_dl;                     /* the desktop's list now (A or B), 0 none */
static struct hvsplane dpl;             /* the desktop's plane */
static int shown = -1;
static u8 said_chip;
static struct cardops ops;

static void reg_w(u32 v) { hvs_wr(creg, v); }
static u32 reg_r(void) { return hvs_rd(creg); }

/* after a write of the register: the HVS has taken it when its frame count moves (60 ms at most; a pretend Pi's
 * never moves) */
static void frame_wait(void)
{
    if (!pi.soc)
        return;
    u32 f = hvs_frame(&pi), t0 = cenv->hr_time(), lim = cenv->eclock_hz * 6 / 100;
    while (hvs_frame(&pi) == f)
        if ((u32)(cenv->hr_time() - t0) > lim) {
            cenv->log("card: the HVS's frame count did not move in 60 ms\n");
            return;
        }
}

/* a list about to be rewritten is shown: the blank list first, and the HVS lets go of it */
static void unshow(u32 dl)
{
    if (reg_r() == dl) {
        hvs_wr(hvs_dl(&pi, HVS_DL_BLANK), HVS_DL_END);
        reg_w(HVS_DL_BLANK);
        frame_wait();
    }
}

static void view(int what)
{
    u32 v = what == CARDV_CON ? HVS_DL_C : what == CARDV_DESK ? desk_dl : chip_dl;
    if (!v) {
        if (what == CARDV_CHIP && !said_chip++)
            cenv->log("card: the C790's list is not known: the HDMI keeps the card's picture\n");
        return;
    }
    reg_w(v);
    shown = what;
}

/* ---- the consoles' picture ---- */
static void con_default(u32 *w, u32 *h)          /* the HDMI over the largest whole factor leaving 640 across */
{
    u32 f = pi.ow / 640;
    if (!f)
        f = 1;
    *w = pi.ow / f;
    *h = pi.oh / f;
}

static int con_ok(u32 w, u32 h)
{
    return w >= HVS_MINW && h >= HVS_MINH && w <= pi.ow && h <= pi.oh && w <= 8 * CON_COLS && h <= 8 * CON_ROWS &&
           hvs_bpr(w, 8) * h <= pi.vc4size / 2;
}
/* the desktop's picture: after the consoles' largest (1024 x 800 at 8 bits) with 4 MB or more, else after the consoles'
 * own picture, so a new consoles' size never meets it there */
#define CON_MAXBYTES (1024u * 800u)
static u32 desk_off(void)                /* (whole pages: the display server's grant is page-granular) */
{
    return pi.vc4size >= (4u << 20) ? CON_MAXBYTES : ((pi.vc4size / 2) + 4095u) & ~4095u;
}

/* the defaults (auto) only with a monitor on the HDMI: a valid EDID (a test's pretend Pi counts as one); a PiStorm
 * whose monitor is on the Amiga's RGB port keeps its consoles there */
static int monitor(void)
{
    struct hvsedid e;
    return (ops.flags & CARDF_TEST) || (pi.edid && hvs_edid(pi.edid, 128, &e) == 0);
}
int drv_consize(int *w, int *h)
{
    u32 cw = (u32)*w, ch = (u32)*h;
    if (!cw && !monitor())
        return -ENODEV;
    if (!cw)
        con_default(&cw, &ch);
    if (!con_ok(cw, ch))
        return -EINVAL;
    *w = (int)cw;
    *h = (int)ch;
    return 0;
}

int drv_conpic(int w, int h, struct conpic *out)
{
    u32 cw = (u32)w, ch = (u32)h;
    if (!con_ok(cw, ch))
        return -EINVAL;

    struct hvsplane pl = { cw, ch, 8, hvs_bpr(cw, 8), (u32)pi.vc4, pi.ow, pi.oh, HVS_DL_CPAL };
    unshow(HVS_DL_C);
    if (hvs_put(&pi, &pl, HVS_DL_C) < 0) {
        cenv->log("card: the HVS's list memory at 0x%x does not keep what is written\n", (u32)hvs_dl(&pi, 0));
        if (shown == CARDV_DESK)
            view(CARDV_DESK);
        else if (chip_dl)
            view(CARDV_CHIP);           /* (never the torn list C) */
        else
            reg_w(HVS_DL_BLANK);
        return -EIO;
    }
    out->base = (u8 *)pi.vc4;
    out->bpr = pl.bpr;
    out->w = (u16)cw;
    out->h = (u16)ch;
    if (shown == CARDV_CON || reg_r() == HVS_DL_BLANK)
        view(CARDV_CON);
    return 0;
}

void drv_conpal(const u16 *p)
{
    for (int i = 0; i < 16; i++)
        hvs_wr(hvs_dl(&pi, HVS_DL_CPAL + (u32)i), hvs_argb(p[i]));
}

/* the CPU draws in vc4-mem (written through: the HVS sees every store) */
void drv_fill(int x, int y, int w, int h, u32 pen)
{
    u32 v = pen & 0xFF;
    v |= v << 8;
    v |= v << 16;
    for (int r = 0; r < h; r++) {
        u8 *p = cpic.base + (u32)(y + r) * cpic.bpr + (u32)x, *e = p + w;
        while (p < e && ((u32)p & 3))
            *p++ = (u8)v;
        while (p + 4 <= e) {
            *(u32 *)p = v;
            p += 4;
        }
        while (p < e)
            *p++ = (u8)v;
    }
}

static void row_copy(u8 *d, const u8 *s, int w)
{
    if (!(((u32)d | (u32)s | (u32)w) & 3))
        for (int i = 0; i < w; i += 4)
            *(u32 *)(d + i) = *(const u32 *)(s + i);
    else
        for (int i = 0; i < w; i++)
            d[i] = s[i];
}

void drv_copy(int sx, int sy, int dx, int dy, int w, int h)
{
    u32 bpr = cpic.bpr;
    if (dy < sy || (dy == sy && dx <= sx))
        for (int r = 0; r < h; r++)
            row_copy(cpic.base + (u32)(dy + r) * bpr + (u32)dx, cpic.base + (u32)(sy + r) * bpr + (u32)sx, w);
    else
        for (int r = h - 1; r >= 0; r--)
            row_copy(cpic.base + (u32)(dy + r) * bpr + (u32)dx, cpic.base + (u32)(sy + r) * bpr + (u32)sx, w);
}

void drv_sync(void) { }

/* ---- the modes ---- */
static int modes(struct ucardmode *m, int max)
{
    struct hvsedid e;
    int have_e = pi.edid && hvs_edid(pi.edid, 128, &e) == 0;
    struct hvsmode hm[HVS_MAXMODES];
    int n = hvs_modes(pi.ow, pi.oh, pi.vc4size - desk_off(), have_e ? &e : 0, hm, HVS_MAXMODES), k = 0;
    u32 cw, ch;
    con_default(&cw, &ch);
    int cdone = 0;
    for (int i = 0; i < n && k < max; i++) {
        m[k].w = hm[i].w;
        m[k].h = hm[i].h;
        m[k].bits = hm[i].bits;
        m[k].flags = (hm[i].flags & HVSM_NATIVE ? UCMF_NATIVE | (monitor() ? UCMF_DESK : 0) : 0) |
                     (hm[i].flags & HVSM_PREF ? UCMF_PREF : 0);     /* (no default without a monitor's EDID) */
        if (con_ok(hm[i].w, hm[i].h))
            m[k].flags |= UCMF_CON;
        if (hm[i].w == cw && hm[i].h == ch && con_ok(cw, ch) && monitor()) {
            m[k].flags |= UCMF_CDEF;
            cdone = 1;
        }
        m[k].pad = 0;
        k++;
    }
    if (!cdone && k < max && con_ok(cw, ch) && monitor()) {     /* the consoles' default, if no list size is it */
        m[k].w = (u16)cw;
        m[k].h = (u16)ch;
        m[k].bits = UCMB_8;
        m[k].flags = UCMF_CON | UCMF_CDEF;
        m[k].pad = 0;
        k++;
    }
    return k;
}

/* ---- the desktop's picture ---- */
static int desk_set(int w, int h, int bits, struct ucard *u)
{
    u32 dw = (u32)w, dh = (u32)h, db = bits ? (u32)bits : 8;
    if (!w && !monitor())
        return -ENODEV;
    if (!w)
        dw = pi.ow, dh = pi.oh;
    if (dw < HVS_MINW || dh < HVS_MINH || !hvs_format(db))
        return -EINVAL;
    u32 cb = desk_off();
    if (!hvs_size_ok(dw, dh, db, pi.ow, pi.oh, pi.vc4size - cb))
        return -E2BIG;
    u32 at = desk_dl == HVS_DL_A ? HVS_DL_B : HVS_DL_A, base = (u32)pi.vc4 + cb;
    struct hvsplane pl = { dw, dh, db, hvs_bpr(dw, db), base, pi.ow, pi.oh, 0 };
    if (shown == CARDV_DESK)            /* the picture shown is about to be drawn over: the background meanwhile */
        unshow(desk_dl);
    if (hvs_put(&pi, &pl, at) < 0) {
        cenv->log("card: the HVS's list memory at 0x%x does not keep what is written\n", (u32)hvs_dl(&pi, 0));
        if (shown >= 0)
            view(shown);
        return -EIO;
    }
    desk_dl = at;
    dpl = pl;
    u->base = base;
    u->bpr = pl.bpr;
    u->bits = (u8)db;
    u->format = (u8)hvs_format(db);
    u->dw = (u16)dw;
    u->dh = (u16)dh;
    if (shown == CARDV_DESK)
        view(CARDV_DESK);
    return 0;
}

static void desk_pal(int first, int n, const u32 *rgb)
{
    for (int i = 0; i < n && first + i < 256; i++)
        hvs_wr(hvs_dl(&pi, HVS_DL_PAL + (u32)(first + i)), 0xFF000000u | (rgb[i] & 0xFFFFFF));
}

const struct cardops *card_entry(const struct cardenv *env)
{
    cenv = env;
    const struct hwinfo *hw = env->hw;
    struct hwinfo *wh = (struct hwinfo *)hw;
    if (hw->magic != HWINFO_MAGIC)
        return 0;
    if (hw->fb.magic == HWFB_MAGIC && (hw->fb.flags & (HWFB_TEST | HWFB_PI)) == (HWFB_TEST | HWFB_PI)) {
        /* a test's pretend Pi: the HVS's window and the picture memory are kernel memory, named in the record */
        u32 size = hw->fb.dl_rtg >= (1u << 20) && hw->fb.dl_rtg <= (8u << 20) ? hw->fb.dl_rtg : (2u << 20);
        u8 *hv = env->alloc(HVS_WINDOW), *vm = env->alloc(size + 16);
        if (!hv || !vm) {
            env->free(hv);
            env->free(vm);
            env->log("card: no memory for a pretend Pi\n");
            return 0;
        }
        memset(hv, 0, HVS_WINDOW);
        memset(vm, 0x5A, size + 16);
        pi.hvs = (u32)hv;
        pi.soc = 0;
        pi.vc4 = ((u32)vm + 15) & ~15u;
        pi.vc4size = size;
        pi.ow = hw->fb.width;
        pi.oh = hw->fb.height;
        pi.edid = 0;
        hvs_wr(pi.hvs + HVS_DISPLIST1, 0x2E8);  /* what AmigaOS leaves on the HDMI: the C790's list, as on the A1200 */
        wh->fb.hvs = (u32)hv;
        wh->fb.base = pi.vc4;
        ops.flags = CARDF_PI | CARDF_TEST;
    } else {
        const char *no = hvs_find(hw, env->hwdisp, &pi);
        if (no) {
            if ((hw->flags & (HW_DT | HW_BCM2711)) == (HW_DT | HW_BCM2711))
                env->log("card: the Pi's screen: %s\n", no);
            return 0;
        }
        if (!hvs_running(&pi)) {
            env->log("card: the HVS's channel 1 (the HDMI) is not running\n");
            return 0;
        }
        ops.flags = CARDF_PI;
    }
    creg = (u32)pi.hvs + HVS_DISPLIST1;
    if (pi.vc4size < (1u << 20)) {
        env->log("card: vc4-mem of %u KB is too small\n", pi.vc4size >> 10);
        return 0;
    }
    if (hw->fb.magic == HWFB_MAGIC && (hw->fb.flags & HWFB_HVS) && hw->fb.hvs == creg)
        hvs_con_keep(&pi, hw->fb.dl_chip);      /* zenixboot RTG's record: the C790's list, D43 5 (the register shows
                                                 * VideoCore.card's Picasso96 list then, not the console) */
    else
        hvs_con_keep(&pi, reg_r());             /* (kept unless it is 0 or one of Zenix's own words) */
    chip_dl = hvs_con(&pi);
    if (chip_dl)
        ops.flags |= CARDF_CHIP;
    ops.name = "VideoCore VI (HVS)";
    ops.vram = pi.vc4size;
    ops.ow = (u16)pi.ow;
    ops.oh = (u16)pi.oh;
    ops.modes = modes;
    ops.con_geom = con_geom;
    ops.con_set = con_set;
    ops.con_cells = con_cells;
    ops.con_ucell = con_ucell;
    ops.con_fill = con_fill;
    ops.con_move = con_move;
    ops.con_jump = con_jump;
    ops.con_clear = con_clear;
    ops.con_show = con_show;
    ops.con_line = con_line;
    ops.con_panic = con_panic;
    ops.con_size = con_size;
    ops.desk_set = desk_set;
    ops.desk_pal = desk_pal;
    ops.view = view;
    con_ow = (u16)pi.ow;                /* (D66: the HDMI enlarges a smaller consoles' picture) */
    env->log("card: VideoCore VI, HDMI %ux%u, vc4-mem %u KB at 0x%x, the C790's list 0x%x%s\n", pi.ow, pi.oh,
             pi.vc4size >> 10, (u32)pi.vc4, chip_dl, ops.flags & CARDF_TEST ? " (a test's pretend Pi)" : "");
    return &ops;
}
