/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 9): the Village Tronic Picasso II and II+ (Cirrus Logic CL-GD5426 / GD5428,
 * Zorro II), /lib/card/picasso2.card. Written from Linux's cirrusfb (the board's registers, its monitor switch, the
 * GD542x's set-up, the CRTC arithmetic, the clock search, the BitBLT) and the Cirrus Logic and VESA documentation;
 * nothing of AmigaOS's. Two pictures in the card's memory, each in its half: the consoles' (8 bits) at 0, the
 * desktop's (8 or 16 bits: DESIGN D70 stage 7) at half the memory; showing one sets its mode and start address. The
 * CPU writes the pictures (linear memory once SR07 bit 0 is set); rectangles are the BitBLT's. -O2: the console's
 * glyphs are drawn through here. */
#include "con.h"

#define VT_MANUF        2167            /* Village Tronic */
#define VT_P2_MEM       11
#define VT_P2_REG       12

/* the ZCRD header (card/start.S, made with CARD_M0 2167, CARD_P0 12: the register board) */

static volatile u8 *R;                  /* the register board: VGA port p at R + p */
static u8 *V;                           /* the memory board */
static u32 vsize;                       /* 1 or 2 MB */
static int chip28;                      /* a GD5428 (else GD5426) */
static int shown = -1;                  /* CARDV_* on the glass */
static u32 waits_said;

static inline void outb(u32 port, u8 v) { R[port] = v; }
static inline u8 inb(u32 port) { return R[port]; }
static void seq(u8 i, u8 v) { outb(0x3C4, i); outb(0x3C5, v); }
static void crt(u8 i, u8 v) { outb(0x3D4, i); outb(0x3D5, v); }
static u8 crt_r(u8 i) { outb(0x3D4, i); return inb(0x3D5); }
static void grf(u8 i, u8 v) { outb(0x3CE, i); outb(0x3CF, v); }
static u8 grf_r(u8 i) { outb(0x3CE, i); return inb(0x3CF); }
static void att(u8 i, u8 v) { (void)inb(0x3DA); outb(0x3C0, i); outb(0x3C0, v); }
#define PEL_D   (0xFFF + 0x3C9)         /* the DAC's data and index-read ports: + 0xFFF on this board (cirrusfb) */
#define PEL_IR  (0xFFF + 0x3C7)

static void wait_us(u32 us)
{
    u32 t0 = cenv->hr_time(), n = ecl_us(us);
    while ((u32)(cenv->hr_time() - t0) < n)
        ;
}

/* the hidden DAC register (cirrusfb's sequence for this board: four reads of the mask, then the write) */
static void hdr_w(u8 v)
{
    outb(0x3C6, 0);
    wait_us(200);
    (void)inb(0x3C8);
    wait_us(200);
    for (int i = 0; i < 4; i++) {
        (void)inb(0x3C6);
        wait_us(200);
    }
    outb(0x3C6, v);
    wait_us(200);
    (void)inb(0x3C8);
    wait_us(200);
    outb(0x3C6, 0xFF);
    wait_us(200);
}

/* ---- the modes (VESA DMT, 60 Hz) ---- */
struct timing { u16 w, h, hfp, hs, hbp, vfp, vs, vbp; u32 khz; u8 pol; };   /* pol: 0x40 h+, 0x80 v+ */
static const struct timing modes_t[] = {
    { 640, 480, 16, 96, 48, 10, 2, 33, 25175, 0 },
    { 800, 600, 40, 128, 88, 1, 4, 23, 40000, 0xC0 },
    { 1024, 768, 24, 136, 160, 3, 6, 29, 65000, 0 },
};
#define NMODES 3

/* VCLK = 14.31818 MHz * n / (d * (1 + p)): cirrusfb's search over n 32..127, d 7..63 */
void cl_clock(long freq, int *nom, int *den, int *div)
{
    long diff = freq;
    *nom = *den = *div = 0;
    for (int n = 32; n < 128; n++) {
        for (int k = 0; k < 2; k++) {
            int d = (int)((14318 * n) / freq) + k, s = 0;
            if (d < 7 || d > 63)
                continue;
            if (d > 31) {
                s = 1;
                d >>= 1;
            }
            long h = ((14318L * n) / d) >> s;
            h = h > freq ? h - freq : freq - h;
            if (h < diff) {
                diff = h;
                *nom = n;
                *den = d;
                *div = s;
            }
        }
    }
}

/* the CRTC words of a timing at a pitch (bytes a row), as cirrusfb_set_par_foo computes them for 8 bits; out[] in the
 * order of crt_regs (tools/card-host-test.c checks them) */
static const u8 crt_regs[] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x09, 0x10, 0x11, 0x12, 0x15, 0x16, 0x18,
                               0x1A, 0x13 };
#define NCRT 17
void cl_crtc(const struct timing *t, u32 pitch, u8 *out)
{
    int hss = t->w + t->hfp, hse = hss + t->hs, htotal = (hse + t->hbp) / 8, hdisp = t->w / 8;
    hss /= 8;
    hse /= 8;
    int vdisp = t->h, vss = vdisp + t->vfp, vse = vss + t->vs, vtotal = vse + t->vbp;
    vdisp -= 1;
    vss -= 1;
    vse -= 1;
    vtotal -= 2;
    htotal -= 5;
    hdisp -= 1;
    hss += 1;
    hse += 1;
    u8 *o = out;
    *o++ = (u8)htotal;
    *o++ = (u8)hdisp;
    *o++ = (u8)(t->w / 8);
    *o++ = (u8)(128 + ((htotal + 5) % 32));
    *o++ = (u8)hss;
    *o++ = (u8)(hse % 32 + (((htotal + 5) & 32) ? 128 : 0));
    *o++ = (u8)vtotal;
    *o++ = (u8)(16 | (vtotal & 256 ? 1 : 0) | (vdisp & 256 ? 2 : 0) | (vss & 256 ? 4 : 0) | ((vdisp + 1) & 256 ? 8 : 0) |
                (vtotal & 512 ? 32 : 0) | (vdisp & 512 ? 64 : 0) | (vss & 512 ? 128 : 0));
    *o++ = (u8)(0x40 | ((vdisp + 1) & 512 ? 0x20 : 0));
    *o++ = (u8)vss;
    *o++ = (u8)(vse % 16 + 64 + 32);
    *o++ = (u8)vdisp;
    *o++ = (u8)(vdisp + 1);
    *o++ = (u8)vtotal;
    *o++ = 0xFF;
    *o++ = (u8)((((htotal + 5) & 64) ? 16 : 0) | (((htotal + 5) & 128) ? 32 : 0) | (vtotal & 256 ? 64 : 0) |
                (vtotal & 512 ? 128 : 0));
    *o++ = (u8)(pitch / 8);
}

/* the pictures: the consoles' (0) and the desktop's (1), each a mode in its half of the memory; bits 8 or 16 */
struct pic { const struct timing *t; u32 off, bpr; u8 bits; };
static struct pic pics[2];
static void start_at(const struct pic *p);
static int hdr_now;                     /* the hidden DAC register as last written (0 at the set-up) */

static void set_mode(const struct pic *p)
{
    int b16 = p->bits == 16;
    const struct timing *t = p->t;
    for (int pass = 0; pass < 2; pass++) {      /* (cirrusfb: some boards take the registers only the second time) */
        seq(0x00, 0x01);                        /* synchronous reset while the clock changes */
        crt(0x11, 0x20);                        /* the CRTC's first registers unlocked */
        u8 w[NCRT];
        cl_crtc(t, p->bpr, w);
        for (int i = 0; i < NCRT; i++)
            crt(crt_regs[i], w[i]);
        int n, d, s;
        cl_clock((long)t->khz, &n, &d, &s);
        seq(0x0E, (u8)n);                       /* VCLK3 */
        seq(0x1E, (u8)(d << 1 | s));
        crt(0x17, 0xC3);                        /* byte mode, no compatibility wraps */
        crt(0x19, 0x00);
        outb(0x3C2, (u8)(0x03 | 0x0C | t->pol));        /* colour I/O, memory, VCLK3, the timing's sync polarities */
        crt(0x0A, 0x20);                        /* no text cursor */
        crt(0x0B, 0x00);
        seq(0x07, b16 ? 0x27 : 0x21);           /* 8 or 16 bits a pixel, linear memory (the board's SR07, cirrusfb's) */
        seq(0x0F, 0xB0);
        grf(0x05, 0x40);                        /* 256-colour shift */
        grf(0x06, 0x05);
        if (hdr_now != (b16 ? 0xC1 : 0)) {    /* D70: the DAC's 5-6-5 colour (0xC1) or the palette (0) */
            hdr_now = b16 ? 0xC1 : 0;
            hdr_w((u8)hdr_now);
        }
        start_at(p);
        seq(0x00, 0x03);
        seq(0x01, 0x01);                        /* the video on, the full bandwidth bit off */
        att(0x33, 0);                           /* the attribute controller's video on, panning 0 */
        (void)inb(0x3DA);
        outb(0x3C0, 0x20);
    }
}

static void monitor(int card)
{
    R[card ? 0x8000 : 0x9000] = 0xFF;           /* the relay: the card's picture, or the Amiga's */
}

static void start_at(const struct pic *p)
{
    u32 a = p->off / 4;                         /* the start address, 4-byte units (CR0C, CR0D, CR1B bits 0, 2, 3) */
    crt(0x0C, (u8)(a >> 8));
    crt(0x0D, (u8)a);
    crt(0x1B, (u8)(0x22 | (a >> 16 & 1) | (a >> 15 & 0x0C) | ((p->bpr / 8) & 0x100 ? 0x10 : 0)));
}

static const struct timing *on_glass;           /* the mode the card shows now (0: none set yet) */
static u32 glass_bpr;                           /* (D70: its pitch and depth as set_mode last wrote them) */
static u8 glass_bits;
static void view(int what)
{
    if (what == shown)
        return;
    if (what == CARDV_CHIP)
        monitor(0);
    else if (pics[what - 1].t) {
        drv_sync();
        if (pics[what - 1].t == on_glass && pics[what - 1].bpr == glass_bpr && pics[what - 1].bits == glass_bits)
            start_at(&pics[what - 1]);          /* the same mode: no monitor resync */
        else
            set_mode(&pics[what - 1]);
        on_glass = pics[what - 1].t;
        glass_bpr = pics[what - 1].bpr;
        glass_bits = pics[what - 1].bits;
        monitor(1);
    } else
        return;
    shown = what;
}

static void dac(int i, u32 r, u32 g, u32 b)     /* 8-bit guns -> the DAC's 6 */
{
    outb(0x3C8, (u8)i);
    outb(PEL_D, (u8)(r >> 2));
    outb(PEL_D, (u8)(g >> 2));
    outb(PEL_D, (u8)(b >> 2));
}

/* both pictures share the one DAC: the consoles' 16 pens and the desktop's are the same places, so the palette in
 * effect follows the picture shown (kept for each, written at a switch): the consoles' 19, the desktop's up to 256
 * (D70: Zenith's 8-bit picture dithers into a palette of 256; npal1 the highest set + 1); none at 16 bits */
static u32 pal0[19], pal1[256];
static int npal1 = 19;
static void dac_load(int which)
{
    const u32 *p = which ? pal1 : pal0;
    int n = which ? npal1 : 19;
    if (which && pics[1].bits == 16)
        return;
    for (int i = 0; i < n; i++)
        dac(i, p[i] >> 16 & 255, p[i] >> 8 & 255, p[i] & 255);
}

/* ---- the blitter ---- */
void drv_sync(void)
{
    u32 t0 = cenv->hr_time(), lim = cenv->eclock_hz / 10;
    while (grf_r(0x31) & 0x08)            /* (bit 3: the BitBLT is busy, cirrusfb's wait) */
        if ((u32)(cenv->hr_time() - t0) > lim) {
            if (!waits_said++)
                cenv->log("card: the Picasso II's blitter did not finish in 100 ms (said once)\n");
            grf(0x31, 0x04);                    /* reset it */
            grf(0x31, 0x00);
            return;
        }
}

static void blt(u32 w, u32 h, u32 src, u32 dst, u32 pitch, u8 mode, u8 rop)
{
    drv_sync();
    grf(0x24, (u8)pitch); grf(0x25, (u8)(pitch >> 8));
    grf(0x26, (u8)pitch); grf(0x27, (u8)(pitch >> 8));
    grf(0x20, (u8)(w - 1)); grf(0x21, (u8)((w - 1) >> 8));
    grf(0x22, (u8)(h - 1)); grf(0x23, (u8)((h - 1) >> 8));
    grf(0x28, (u8)dst); grf(0x29, (u8)(dst >> 8)); grf(0x2A, (u8)(dst >> 16));
    grf(0x2C, (u8)src); grf(0x2D, (u8)(src >> 8)); grf(0x2E, (u8)(src >> 16));
    grf(0x30, mode);
    grf(0x32, rop);
    grf(0x31, 0x02);
}

static void fill_at(const struct pic *p, int x, int y, int w, int h, u32 pen)
{
    if (w <= 0 || h <= 0)
        return;
    drv_sync();
    grf(0x00, (u8)pen);                         /* the colour expand's background and foreground: one colour */
    grf(0x01, (u8)pen);
    blt((u32)w, (u32)h, 0, p->off + (u32)y * p->bpr + (u32)x, p->bpr, 0x80, 0x0D);
}

void drv_fill(int x, int y, int w, int h, u32 pen) { fill_at(&pics[0], x, y, w, h, pen); }

void drv_copy(int sx, int sy, int dx, int dy, int w, int h)
{
    const struct pic *p = &pics[0];
    if (w <= 0 || h <= 0)
        return;
    u32 s = p->off + (u32)sy * p->bpr + (u32)sx, d = p->off + (u32)dy * p->bpr + (u32)dx;
    u8 mode = 0;
    if (sy < dy || (sy == dy && sx < dx)) {     /* an overlap downwards: from the end, backwards */
        mode = 1;
        s += (u32)(h - 1) * p->bpr + (u32)(w - 1);
        d += (u32)(h - 1) * p->bpr + (u32)(w - 1);
    }
    blt((u32)w, (u32)h, s, d, p->bpr, mode, 0x0D);
}

static const struct timing *find(int w, int h)
{
    for (int i = 0; i < NMODES; i++)
        if (modes_t[i].w == w && modes_t[i].h == h)
            return &modes_t[i];
    return 0;
}

static int fits(const struct timing *t) { return (u32)t->w * t->h <= vsize / 2; }

int drv_consize(int *w, int *h)
{
    const struct timing *t = *w ? find(*w, *h) : &modes_t[1];     /* the default: 800 x 600, the desktop's too */
    if (!t || !fits(t))
        return -EINVAL;
    *w = t->w;
    *h = t->h;
    return 0;
}

int drv_conpic(int w, int h, struct conpic *out)
{
    const struct timing *t = find(w, h);
    if (!t || !fits(t))
        return -EINVAL;
    drv_sync();
    pics[0].t = t;
    pics[0].off = 0;
    pics[0].bpr = t->w;
    pics[0].bits = 8;
    out->base = V;
    out->bpr = t->w;
    out->w = t->w;
    out->h = t->h;
    if (shown == CARDV_CON) {           /* a new size while shown: set again */
        shown = -1;
        on_glass = 0;
        view(CARDV_CON);
    }
    return 0;
}

void drv_conpal(const u16 *p)
{
    for (int i = 0; i < 16; i++) {
        u32 r = (p[i] >> 8 & 15) * 17, g = (p[i] >> 4 & 15) * 17, b = (p[i] & 15) * 17;
        pal0[i] = r << 16 | g << 8 | b;
    }
    if (shown == CARDV_CON)
        dac_load(0);
}

/* D70: 16 bits when twice the pixels fit in the desktop's half (2 MB: 640 x 480 and 800 x 600) */
static int fits16(const struct timing *t) { return (u32)t->w * t->h * 2 <= vsize / 2; }

static int modes(struct ucardmode *m, int max)
{
    int n = 0;
    for (int i = 0; i < NMODES && n < max; i++)
        if (fits(&modes_t[i])) {
            m[n].w = modes_t[i].w;
            m[n].h = modes_t[i].h;
            m[n].bits = (u8)(UCMB_8 | (fits16(&modes_t[i]) ? UCMB_16 : 0));
            m[n].flags = UCMF_CON | (i == 1 ? UCMF_DESK | UCMF_CDEF : 0);
            m[n].pad = 0;
            n++;
        }
    return n;
}

static int desk_set(int w, int h, int bits, struct ucard *u)
{
    const struct timing *t = w ? find(w, h) : &modes_t[1];
    if (!bits)
        bits = 8;
    if (!t || !fits(t) || (bits != 8 && bits != 16) || (bits == 16 && !fits16(t)))
        return -EINVAL;
    int was = shown == CARDV_DESK;
    pics[1].t = t;
    pics[1].off = vsize / 2;
    pics[1].bpr = t->w * (u32)(bits / 8);
    pics[1].bits = (u8)bits;
    u->base = (u32)V + vsize / 2;
    u->bpr = pics[1].bpr;
    u->bits = (u8)bits;
    u->format = bits == 16 ? 4 : 1;     /* R5G6B5PC: the chip's order, the low byte first (QEMU's model the same) */
    u->dw = t->w;
    u->dh = t->h;
    if (was) {
        shown = -1;
        on_glass = 0;
        view(CARDV_DESK);
        dac_load(1);                    /* (D70: from 16 bits back to 8, the desktop's palette again) */
    }
    return 0;
}

static void desk_pal(int first, int n, const u32 *rgb)
{
    for (int i = 0; i < n && first + i < 256; i++)
        pal1[first + i] = rgb[i] & 0xFFFFFF;
    if (first + n > npal1)
        npal1 = first + n > 256 ? 256 : first + n;
    if (shown == CARDV_DESK)
        dac_load(1);
}

static void view_pal(int what)
{
    int old = shown;
    view(what);
    if (shown != old && shown != CARDV_CHIP)
        dac_load(shown - 1);
}

static struct cardops ops = {
    0, 0, 0, 0, 0, modes,
    con_geom, con_set, con_cells, con_ucell, con_fill, con_move, con_jump, con_clear, con_show, con_line, con_panic, con_size,
    desk_set, desk_pal, view_pal,
};
static char name[24];

const struct cardops *card_entry(const struct cardenv *env)
{
    cenv = env;
    const struct hwinfo *hw = env->hw;
    u32 reg = 0, mem = 0, msize = 0;
    for (u32 i = 0; i < hw->nboards && i < HW_MAXBOARDS; i++) {
        const struct hwboard *b = &hw->board[i];
        if (!b->addr || (b->cd_flags & 1))
            continue;                   /* (a board AmigaOS shut up) */
        if (b->manufacturer == VT_MANUF && b->product == VT_P2_REG && b->size >= 0x10000)
            reg = b->addr;
        if (b->manufacturer == VT_MANUF && b->product == VT_P2_MEM && b->size >= 0x100000)
            mem = b->addr, msize = b->size;
    }
    if (!reg || !mem)
        return 0;
    R = (volatile u8 *)reg;
    V = (u8 *)mem;
    /* the board's set-up (cirrusfb's init_vgachip for the Picasso) */
    R[0x1000] = 0;                              /* the board's vertical-blank interrupt (INT2) off */
    outb(0x3C2, 0x0F);                          /* colour I/O (the CRTC at 0x3D4), the memory on, VCLK3 */
    crt(0x11, (u8)((crt_r(0x11) & ~0x10) | 0x20));  /* the CRTC's: disabled, none pending */
    seq(0x1F, 0x22);                            /* the memory clock (cirrusfb's SR1F for this board) */
    R[0x9000] = 0xFF;                           /* the Amiga's picture while the card is set up */
    wait_us(500);
    outb(0x46E8 & 0xFFFF, 0x10);
    outb(0x102, 0x01);
    outb(0x46E8 & 0xFFFF, 0x08);
    outb(0x3C3, 0x01);
    seq(0x00, 0x03);
    seq(0x01, 0x21);                            /* the video off while it is set up */
    seq(0x06, 0x12);                            /* the extensions unlocked */
    u8 id = crt_r(0x27) & 0xFC;
    if (id != 0x90 && id != 0x98) {
        env->log("card: the Picasso II's chip answers id 0x%x, not a GD5426 or GD5428: not used\n", id);
        R[0x9000] = 0xFF;
        return 0;
    }
    chip28 = id == 0x98;
    seq(0x16, 0x0F);
    seq(0x0F, 0xB0);
    seq(0x02, 0xFF);
    seq(0x03, 0x00);
    seq(0x04, 0x0A);
    seq(0x07, 0x21);
    for (u8 i = 0x10; i <= 0x13; i++)
        seq(i, 0);
    seq(0x17, 0x00);
    seq(0x18, 0x02);
    crt(0x08, 0x00);
    crt(0x0E, 0x00);
    crt(0x0F, 0x00);
    crt(0x14, 0x00);
    crt(0x1B, 0x02);
    grf(0x00, 0); grf(0x01, 0); grf(0x02, 0); grf(0x03, 0); grf(0x04, 0);
    grf(0x07, 0x0F); grf(0x08, 0xFF);
    grf(0x09, 0); grf(0x0A, 0); grf(0x0B, 0);   /* no banking: the memory linear */
    grf(0x31, 0x04);                            /* the blitter reset */
    grf(0x31, 0x00);
    for (u8 i = 0; i < 16; i++)
        att(i, i);
    att(0x10, 0x41);                            /* graphics, 8-bit pixels */
    att(0x11, 0x00);
    att(0x12, 0x0F);
    att(0x13, 0x00);
    att(0x14, 0x00);
    hdr_w(0);
    outb(0x3C6, 0xFF);
    /* the memory: 2 MB when a word at 1 MB does not show at 0 */
    vsize = 0x100000;
    if (msize >= 0x200000) {
        volatile u32 *a = (volatile u32 *)V, *b = (volatile u32 *)(V + 0x100000);
        u32 sa = *a;
        *a = 0x5A43524Cu;
        *b = 0x12345678u;
        if (*a == 0x5A43524Cu && *b == 0x12345678u)
            vsize = 0x200000;
        *a = sa;
    }
    const char *n = chip28 ? "Picasso II+, GD5428" : "Picasso II, GD5426";
    for (int i = 0; n[i] && i < 23; i++)
        name[i] = n[i];
    ops.name = name;
    ops.vram = vsize;
    ops.flags = CARDF_CHIP;             /* (the monitor switch) */
    for (int i = 0; i < 19; i++)
        pal0[i] = pal1[i] = i == 7 ? 0xBBBBBB : 0;
    env->log("card: %s, %u KB at 0x%x, registers at 0x%x\n", name, vsize >> 10, mem, reg);
    return &ops;
}
