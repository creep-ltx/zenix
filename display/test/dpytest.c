// SPDX-License-Identifier: GPL-2.0-only
/* dpytest: a test client of the display server (DESIGN D38 steps 3-4, docs/man/dpytest.txt), driven by commands on
 * its standard input (or, with -f FILE, from FILE as it grows), one a line, so a test script types them
 * (tools/dpy-test.sh, tools/zdesk-test.sh); each answers one line
 * "dpytest: ..." on its standard output:
 *   win NAME W H PEN [X Y]  a window of W x H pixels, filled with PEN, its name in the top left in pen 7 on PEN;
 *                      X Y: the place it asks for (the server keeps it on the screen, D38 "Windows stay on the screen")
 *   text NAME X Y S    the text S at X, Y (pen 1 on 2)
 *   utext NAME X Y S   the same in the desktop's font (DPYF_UI)
 *   font               the desktop's font (DPY_FONT_INFO): "dpytest: font ID HEIGHT BASELINE XSIZE FLAGS NAME|-
 *                      widths of A D W . space"
 *   hole NAME X Y W H  a rectangle of pen 0 inside the window, drawn with it from now on (the chips' drag test)
 *   pens NAME          a patch of all 16 pens in its bottom right, from now on (the chips' drag cannot lift it)
 *   move NAME X Y      (the window manager's) the frame's top left at X, Y
 *   size NAME W H      (the window manager's) the inside W x H
 *   raise NAME | lower NAME | focus NAME | hide NAME | show NAME | close NAME
 *   scroll NAME N      the inside's contents up N lines (O_COPY), the freed lines filled with pen 2
 *   wm                 become the window manager (DPY_WM_HELLO)
 *   info NAME          where the window is: "dpytest: info NAME x y w h ix iy state"
 *   bad NAME           a batch with a broken order: refused, with its offset
 *   time NAME N        N raises of NAME (and of the window under it in turn), then N moves: the mean in microseconds
 *                      (E-clock), the server's whole round trip
 *   events             the events received so far, a line each
 *   stat [LABEL]       the server's counters since the last stat (DPY_STAT), then from 0: "dpytest: stat LABEL blits
 *                      B pixels P glyphs G draws D paints N copies C (0)"
 *   mem                chip and fast RAM free, and the memory of displayd and dpytest (procinfo)
 *   peek X Y           (with -fb) the pretend card's pixel at X, Y: "dpytest: peek X Y HEX", its bytes in memory order
 *   mouse DX DY [B]    the mouse moved DX, DY counts (CON_INPUT's CONI_MOUSE, root's), the buttons B (bit 0 left,
 *                      1 right; none by default), then 3 ticks waited
 *   clicks N GAP       N clicks of the left button, their presses GAP ticks apart (CON_INPUT)
 *   echo N             N times the key A, then Backspace, typed (CON_INPUT) into the active window (a terminal): each
 *                      key's time until the server drew something (DPY_STAT, asked every tick), its echo: "dpytest:
 *                      echo N median M ms max X ms" (D125: a terminal's echo is shown at once)
 *   mget               the mouse's setting and the pointer's place (D61, DPY_MOUSE): "dpytest: mget X Y speed S thresh T
 *                      mult M flags F dclick D hot HX HY"
 *   mset S T M F D [HX HY]  the speed, threshold, multiplier, flags, double-click time (and hot spot) set, the
 *                      picture and colours kept: "dpytest: mset R"
 *   pstat              a card's pointer shows since the last pstat (DPY_STAT's three of D61), then from 0: "dpytest:
 *                      pstat shows N ticks T most M"
 *   quit               the end (DPY_BYE)
 * -fb WxHxB (root, before the connection; DESIGN D43, docs/d43-rtg.md 10): a pretend graphics card of W x H pixels of
 * B bytes (2: R5G6B5, 3: R8G8B8, 4: A8R8G8B8) in fast RAM, its record written into the boot's hardware table as
 * zenixboot RTG writes one, so the display server it starts draws there (it allocates the card itself, so the card
 * lives as long as it draws, and clears the record when it ends).
 * -pi WxH[xMB] (root, before the connection; DESIGN D63, docs/d63-pistorm-gfx.md 11): a pretend Raspberry Pi whose
 * HDMI is W x H (and MB of picture memory, 4 when not given; D70 stage 12): its record (HWFB_TEST | HWFB_PI) written so that the display server it starts, when /etc/screen has a pi line,
 * makes the HVS's window and the picture memory in fast RAM and draws there; the record stays for the next desktop
 * (-pi off clears it, with no display server running). With it:
 *   reg                the pretend HVS's list register (SCALER_DISPLIST1): "dpytest: reg 0xN"
 *   dl N               nine words of its list memory from word N: "dpytest: dl 0xN W0 .. W8"
 *   card               DPY_CARD's GET: "dpytest: card R WxHxBITS flags F out OWxOH screen WxH"
 *   cardset WxHxBITS   DPY_CARD's SET, the same line ("cardset R ...")
 *   peek X Y           the picture's pixel, its bytes in memory order
 *   closeok            from now on a window asked to close (EV_CLOSE: its gadget, the session's Log out) goes
 * EV_EXPOSE is answered by drawing the window again (its fill and name); every event is kept for "events". */
#include "libz.h"
#include "../display.h"
#include "../../kernel/hwinfo.h"
#include "../../kernel/cardproto.h"
#include "testfb.h"
typedef unsigned short u16;
typedef unsigned char u8;

#define NW 8
static struct { char name[16]; int id, pen, w, h, hx, hy, hw, hh, pens; } ws[NW];
static char evlog[2048];
static u32 nev;
static int closeok;                    /* "closeok": a window asked to close (EV_CLOSE) goes */

static void say(const char *fmt, ...)
{
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    sys_write(1, b, (u32)n);
}
static int find(const char *n)
{
    for (int i = 0; i < NW; i++)
        if (ws[i].id && !strcmp(ws[i].name, n))
            return i;
    return -1;
}
static void paint(int i, int x, int y, int w, int h)
{
    dpy_clip(ws[i].id, x, y, w, h);
    dpy_fill(ws[i].id, 0, 0, ws[i].w, ws[i].h, ws[i].pen);
    dpy_text(ws[i].id, 0, 0, 7, ws[i].pen, 0, ws[i].name, (int)strlen(ws[i].name));
    if (ws[i].hw)
        dpy_fill(ws[i].id, ws[i].hx, ws[i].hy, ws[i].hw, ws[i].hh, 0);
    for (int p = 0; ws[i].pens && p < 16; p++)
        dpy_fill(ws[i].id, ws[i].w - 64 + p * 4, ws[i].h - 4, 4, 4, p);
    dpy_clip(ws[i].id, 0, 0, 0, 0);
    dpy_flush();
}
/* D43: the pretend card (-fb): the record written here, the card itself allocated by the display server it starts
 * (so the card lives exactly as long as the server draws on it); its address read back from the record */
static struct hwfb *fbrec;
static void fb_end(void)
{
    if (fbrec && (fbrec->flags & HWFB_PI))
        return;                         /* D63: a pretend Pi's record stays for the next desktop (the test clears it) */
    if (fbrec)
        testfb_end();                   /* never taken: the server clears a record it took when it ends */
    fbrec = 0;
}
static void fb_sync(void) { if (fbrec == &testfb_rec) testfb_sync(); }   /* (the card's address once it is ours) */
static int fb_make(const char *spec)
{
    char *e;
    u32 w = (u32)strtol(spec, &e, 10), h = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0,
        b = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0;
    if (*e || w < 320 || w > 2048 || h < 200 || h > 2048 || b < 2 || b > 4) {
        dprintf(2, "dpytest: -fb %s: WxHxB, 320-2048 x 200-2048 x 2, 3 or 4 bytes\n", spec);
        return -1;
    }
    /* the server allocates the card and says where (the kernel's record, DRV_TESTFB) */
    int e2 = testfb_make(w, h, b, b == 2 ? 10 : b == 3 ? 2 : 6);    /* Picasso96's R5G6B5, R8G8B8, A8R8G8B8 */
    if (e2 < 0) {
        dprintf(2, "dpytest: -fb: %s (root's, on a machine whose boot left its hardware table)\n",
                zstrerror(e2) ? zstrerror(e2) : "refused");
        return -1;
    }
    fbrec = &testfb_rec;
    return 0;
}

/* D63: a pretend Pi (-pi OWxOH): the record says the output and its picture memory's size (dl_rtg); the display server
 * makes the HVS's window (hvs) and the memory, and writes where the picture is (base, bpr, bpp) */
static int pi_make(const char *spec)
{
    char *e;
    u32 w = (u32)strtol(spec, &e, 10), h = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0, mb = 4;
    if (*e == 'x') {                    /* (D70 stage 12: WxHxMB, its picture memory: a big HDMI's own size at 32 bits) */
        mb = (u32)strtol(e + 1, &e, 10);
        if (mb < 4 || mb > 64)
            mb = 0;
    }
    struct hwinfo *hw = (struct hwinfo *)HWINFO_ADDR;
    if (!strcmp(spec, "off") && sys_getuid() == 0 && hw->magic == HWINFO_MAGIC) {
        if (hw->fb.flags & HWFB_PI)
            hw->fb.magic = 0;           /* the pretend Pi gone (no display server may be running) */
        sys_exit(0);
    }
    if (*e || !mb || w < 320 || w > 2048 || h < 256 || h > 2048) {
        dprintf(2, "dpytest: -pi %s: WxH[xMB], 320-2048 x 256-2048 (the pretend HDMI), 4-64 MB of picture memory\n",
                spec);
        return -1;
    }
    if (sys_getuid() != 0 || hw->magic != HWINFO_MAGIC) {
        dprintf(2, "dpytest: -pi: root's, on a machine whose boot left its hardware table\n");
        return -1;
    }
    if (hw->fb.magic == HWFB_MAGIC && !(hw->fb.flags & HWFB_TEST)) {
        dprintf(2, "dpytest: -pi: the boot's own card record (zenixboot RTG) is there: not overwritten\n");
        return -1;
    }
    if (hw->fb.magic == HWFB_MAGIC && (hw->fb.flags & HWFB_PI) && hw->fb.hvs) {
        fbrec = &hw->fb;                /* (D65: the kernel's card driver took it: kept as it is) */
        return 0;
    }
    fbrec = &hw->fb;
    fbrec->magic = 0;
    fbrec->base = fbrec->hvs = fbrec->bpr = 0;
    fbrec->width = (u16)w;
    fbrec->height = (u16)h;
    fbrec->bpp = 0;
    fbrec->format = 0;
    fbrec->dl_rtg = (mb << 20) + 4096;  /* the pretend vc4-mem: 4 MB and the 4 KB left free (D65: the consoles' plane
                                         * and the desktop's picture both; the kernel's driver makes it, gfxcard) */
    fbrec->dl_chip = 0;
    fbrec->flags = HWFB_TEST | HWFB_PI;
    fbrec->magic = HWFB_MAGIC;
    return 0;
}
static u32 pi_word(u32 off)             /* a pretend HVS window's word, little-endian as the Pi's */
{
    return fbrec && fbrec->hvs ? __builtin_bswap32(*(volatile u32 *)(fbrec->hvs + off)) : 0xFFFFFFFFu;
}

static void events(void)
{
    struct dpyev e;
    while (dpy_next(&e, 0) > 0) {
        int i = -1;
        for (int k = 0; k < NW; k++)
            if (ws[k].id == e.win)
                i = k;
        if (e.type == EV_EXPOSE && i >= 0)
            paint(i, e.x, e.y, e.w, e.h);
        if (e.type == EV_RESIZE && i >= 0) {
            ws[i].w = e.w;
            ws[i].h = e.h;
        }
        if (e.type == EV_CLOSE && i >= 0 && closeok) {     /* (after "closeok": as a program without unsaved work) */
            dpy_destroy(ws[i].id);
            ws[i].id = 0;
        }
        char l[72];
        int n = snprintf(l, sizeof l, "ev %d %s %d %d %d %d %d", e.type, i >= 0 ? ws[i].name : e.win ? "?" : "scr", e.code, e.x, e.y,
                         e.w, e.h);
        if (e.type == EV_BUTTON && e.arg && n < (int)sizeof l)       /* D61: a double click */
            n += snprintf(l + n, sizeof l - (u32)n, " arg %u", e.arg);
        if (n > (int)sizeof l - 2) n = (int)sizeof l - 2;
        l[n++] = '\n';
        if (nev + (u32)n < sizeof evlog) {
            memcpy(evlog + nev, l, (u32)n);
            nev += (u32)n;
        }
    }
}

/* ---- D55: a screen of its own (docs/d55-screens.md): two pictures of interleaved planes in one chip RAM region ---- */
static struct dpyscr sd;
static u8 *smem;
static u32 sbytes;
static u32 spal(int i)                  /* the test's palette: tools/screen-test.sh works the same out */
{
    return (u32)(((i * 7) & 15) * 17) << 16 | (u32)(((i * 11 + 5) & 15) * 17) << 8 | (u32)(((i * 13 + 9) & 15) * 17);
}
static void spattern(int pic, int fetch)
{
    u32 pl = sd.w / 8u, base = (u32)pic * sd.bpr * sd.h;
    memset(smem + base, 0, (u32)sd.bpr * sd.h);
    for (u32 y = 0; y < sd.h; y++)
        for (u32 x = 0; x < sd.w; x++) {
            u32 pen = fetch ? (x / 8 == (y / 4) % pl) : (x / (sd.w / 8) + (y / 32) * 8 + (u32)pic) % (1u << sd.depth);
            for (u32 k = 0; k < sd.depth; k++)
                if (pen >> k & 1)
                    smem[base + y * sd.bpr + k * pl + x / 8] |= (u8)(0x80 >> (x & 7));
        }
}
static int scrcmd(char **w, int n)
{
    if (!strcmp(w[0], "scr") && n >= 6) {   /* scr W H DEPTH FLAGS NCOP [fetch] */
        static u32 pal[256];
        memset(&sd, 0, sizeof sd);
        sd.w = (u16)atoi(w[1]); sd.h = (u16)atoi(w[2]); sd.depth = (u16)atoi(w[3]); sd.flags = (u16)atoi(w[4]);
        sd.ncop = (u16)atoi(w[5]);
        sd.bpr = (u16)(sd.w / 8 * sd.depth);
        sd.pstride = sd.w / 8u;
        sbytes = 2u * sd.bpr * sd.h + (sd.flags & DPYSF_SPRITES ? 2048 : 0);
        static u32 shave;
        if (smem && sbytes > shave) {   /* a bigger screen: a bigger region (the old one is no screen's now) */
            sys_memfree(smem);
            smem = 0;
        }
        if (!smem && !(smem = sys_memalloc_chip(shave = sbytes))) { say("dpytest: scr no chip RAM\n"); return 1; }
        spattern(0, n >= 7 && !strcmp(w[6], "fetch"));
        spattern(1, 0);
        for (int i = 0; i < 256; i++)
            pal[i] = spal(i);
        sd.planes = (u32)smem;
        sd.bytes = sbytes;
        sd.ncol = (u16)(sd.depth >= 5 || (sd.flags & DPYSF_SPRITES) ? 32 : 1 << sd.depth);
        sd.palette = (u32)pal;
        say("dpytest: scr %d\n", dpy_screen(&sd));
        return 1;
    }
    if (!strcmp(w[0], "scrpal") && n >= 3) {
        u32 v = (u32)strtol(w[2], 0, 16);
        say("dpytest: scrpal %d\n", dpy_scr_set(SS_PALETTE, (u32)atoi(w[1]) | 1u << 16, (u32)&v, 0) >= 0);
        return 1;
    }
    if (!strcmp(w[0], "scrcop") && n >= 2) {    /* bars: a red ramp in colour 0, lines 0-31; badN: a refused list */
        static struct dpycop l[80];
        int k = 0, ncount = -1;
        const char *what = w[1];
#define C(o, A, B, CC) (l[k].op = (o), l[k].a = (u16)(A), l[k].b = (u16)(B), l[k].c = (u16)(CC), k++)
        if (!strcmp(what, "bars")) {
            for (int y = 0; y < 32; y++) { C(CO_WAIT, y, 0, 0); C(CO_COLOUR, 0, (y * 8) & 0xFF, 0); }
            C(CO_WAIT, 32, 0, 0); C(CO_COLOUR, 0, spal(0) >> 16, spal(0) & 0xFFFF);
        } else if (!strncmp(what, "group", 5)) {
            /* group6, group7: that many colours at line 10's start; group13, group15 as CO_COLOUR12; the screen's own again
             * from line 42: written together 6 and 13 fit a line, 7 and 15 do not */
            int g = atoi(what + 5), op = g > 7 ? CO_COLOUR12 : CO_COLOUR;
            C(CO_WAIT, 10, 0, 0);
            for (int j = 0; j < g; j++) C(op, j, 0x10 + 8 * j, (0xF1 - 9 * j) << 8 | (3 * j + 5));
            C(CO_WAIT, 11, 0, 0);
            for (int j = 0; j < 16; j++) {
                if (j % 4 == 0) C(CO_WAIT, 42 + j / 4, 0, 0);
                C(CO_COLOUR, j, spal(j) >> 16, spal(j) & 0xFFFF);
            }
        } else if (!strcmp(what, "bad1")) { C(CO_WAIT, 10, 0, 0); C(CO_WAIT, 5, 0, 0); }
        else if (!strcmp(what, "bad2")) { C(CO_WAIT, 0, 0, 0); C(CO_PLANE, 0, sbytes >> 16, sbytes & 0xFFFF); }
        else if (!strcmp(what, "bad3")) { C(CO_WAIT, 8, 0, 0); C(CO_MOD, -400, -400, 0); }
        else if (!strcmp(what, "bad4")) { C(CO_WAIT, 0, 0, 0); C(CO_PLANE, 0, 0, 2); }
        else if (!strcmp(what, "bad5")) { C(CO_WAIT, 0, 0, 0); C(CO_COLOUR, 0, 0, 0); C(CO_PLANE, 0, 0, 0); }
        else if (!strcmp(what, "bad6")) {
            C(CO_WAIT, 40, 0, 0);
            for (int j = 0; j < 30; j++) C(CO_COLOUR, j, 0, 0);
            C(CO_WAIT, 41, 0, 0);
        } else if (!strcmp(what, "bad7")) { C(9, 0, 0, 0); }
        else if (!strcmp(what, "bad8")) { C(CO_WAIT, 0, 0, 0); ncount = sd.ncop + 1; }
        else if (!strcmp(what, "bad9")) {           /* colours late on a line, then pointers at the next: too late */
            C(CO_WAIT, 40, 300, 0);
            for (int j = 0; j < 3; j++) C(CO_COLOUR, j, 0, 0);
            C(CO_WAIT, 41, 0, 0); C(CO_PLANE, 0, 0, 0);
        } else if (!strcmp(what, "bad10")) { C(CO_WAIT, 8, 0, 0); C(CO_PLANE, 0, 0x7FFF, 0xFFF8); }
        else if (!strcmp(what, "mirror")) {         /* lines 128 on: the picture's lines 127 back up (a negative modulo) */
            C(CO_WAIT, 128, 0, 0);
            for (int p = 0; p < sd.depth; p++) C(CO_PLANE, p, 0, 127u * sd.bpr + (u32)p * sd.pstride);
            C(CO_MOD, -(int)(sd.bpr + sd.w / 8), -(int)(sd.bpr + sd.w / 8), 0);
        }
#undef C
        int bad, r = dpy_scr_set(SS_COPPER, (u32)l, (u32)(ncount >= 0 ? ncount : k), &bad);
        say("dpytest: scrcop %s %s at %d\n", what, r >= 0 ? "ok" : r == -EINVAL ? "refused" : "error", r >= 0 ? -2 : bad);
        return 1;
    }
    if (!strcmp(w[0], "scrcol") && n >= 2) {    /* N colours in place from the first on */
        static u32 v[16];
        int c = atoi(w[1]) & 15;
        for (int j = 0; j < c; j++)
            v[j] = 0x204060u + (u32)j * 0x0D0905u;
        say("dpytest: scrcol n %d\n", dpy_scr_set(SS_COLOURS, (u32)c << 16, (u32)v, 0) >= 0);
        return 1;
    }
    if (!strcmp(w[0], "scrcol")) {              /* the bars' colours in place: a green ramp, then one too many */
        static u32 v[34];
        for (int y = 0; y < 32; y++)
            v[y] = (u32)((y * 8) & 0xFF) << 8;
        v[32] = spal(0);
        int ok = dpy_scr_set(SS_COLOURS, 0 | 33u << 16, (u32)v, 0) >= 0;    /* the 33 CO_COLOURs, WAITs passed over */
        int bad, r = dpy_scr_set(SS_COLOURS, 0 | 34u << 16, (u32)v, &bad);  /* one more than there are */
        say("dpytest: scrcol %d too-many %d\n", ok, r == -EINVAL && bad == 33);
        return 1;
    }
    if (!strcmp(w[0], "scrplanes") && n >= 2) {
        say("dpytest: scrplanes %d\n", dpy_scr_set(SS_PLANES, (u32)atoi(w[1]) * sd.bpr * sd.h, 0, 0) >= 0);
        return 1;
    }
    if (!strcmp(w[0], "scrcopp") && n >= 2) {   /* the mirror's pointers to picture N; then what must be refused */
        u32 v[5], i;
        for (i = 0; i < 5; i++)
            v[i] = (u32)atoi(w[1]) * sd.bpr * sd.h + 127u * sd.bpr + (i & 3) * sd.pstride;
        int ok = dpy_scr_set(SS_COPPLANES, sd.depth << 16, (u32)v, 0) >= 0, b1, b2;
        int r1 = dpy_scr_set(SS_COPPLANES, 5u << 16, (u32)v, &b1);      /* one more than there are */
        v[3] = sd.bytes - 8;                                            /* its fetch runs out of the memory */
        int r2 = dpy_scr_set(SS_COPPLANES, 4u << 16, (u32)v, &b2);
        v[3] = 4;                                                       /* (AGA: multiples of 8) */
        int r3 = dpy_scr_set(SS_COPPLANES, 4u << 16, (u32)v, 0), r4 = dpy_scr_set(SS_COPPLANES, 9999, (u32)v, 0);
        say("dpytest: scrcopp %d no %d %d %d %d\n", ok, r1 == -EINVAL && b1 == 4, r2 == -EINVAL && b2 == 4, r3 == -EINVAL, r4 == -EINVAL);
        return 1;
    }
    if (!strcmp(w[0], "scrtwo") && n >= 2) {    /* D139 16: both halves to picture N in one frame, by two calls; the second's time */
        u32 v[4], off = (u32)atoi(w[1]) * sd.bpr * sd.h, t = 0;
        int ok = 1;
        for (int p = 0; p < 4; p++)
            v[p] = off + 127u * sd.bpr + (u32)p * sd.pstride;
        for (int j = 0; j < 10; j++) {
            int f = sys_vblank(CONV_ASK);
            f = dpy_vwait((unsigned)f + 3);
            u32 t0 = sys_hrtime();
            while (sys_hrtime() - t0 < 1800)    /* (2.5 ms: below the lists' jump) */
                ;
            int a = dpy_scr_set(SS_PLANES, off, 0, 0);
            t0 = sys_hrtime();
            int b = dpy_scr_set(SS_COPPLANES, sd.depth << 16, (u32)v, 0);
            t += sys_hrtime() - t0;
            ok &= a >= 0 && b == a;             /* (the same frame) */
        }
        say("dpytest: scrtwo %d ok %d us %u\n", atoi(w[1]), ok, t * 141 / 1000);
        return 1;
    }
    if (!strcmp(w[0], "scrcopt")) {             /* the time of a flip of a band's pointers in a list of 290 instructions */
        static struct dpycop l[290];
        u32 v[8], t[2] = { 0, 0 };
        int k = 0, bad = 0;
        for (int y = 0; k + 2 + sd.depth <= 290; y++) {
            l[k++] = (struct dpycop){ CO_WAIT, (u16)y, 0, 0 };
            for (int p = 0; y == 64 && p < sd.depth; p++) {
                v[p] = 64u * sd.bpr + (u32)p * sd.pstride;
                l[k++] = (struct dpycop){ CO_PLANE, (u16)p, (u16)(v[p] >> 16), (u16)v[p] };
            }
            l[k++] = (struct dpycop){ CO_COLOUR12, 0, 0, (u16)y };
        }
        for (int j = 0; j < 20; j++) {
            u32 t0 = sys_hrtime();
            int c = j < 10 ? dpy_scr_set(SS_COPPER, (u32)l, (u32)k, 0) : dpy_scr_set(SS_COPPLANES, sd.depth << 16, (u32)v, 0);
            t[j / 10] += sys_hrtime() - t0;
            bad |= c < 0;
            if (c >= 0)
                dpy_vwait((unsigned)c + 1);
        }
        say("dpytest: scrcopt %d instructions bad %d: SS_COPPER %u us, SS_COPPLANES %u us\n", k, bad, t[0] * 141 / 1000, t[1] * 141 / 1000);
        return 1;
    }
    if (!strcmp(w[0], "sprites") && n >= 2) {   /* D139: two sets of eight after the pictures: sprite k 16 x 16, its left half
                                                 * the first colour of its pair's, its right half the second */
        int set = !strcmp(w[1], "1"), last = n >= 3 ? atoi(w[2]) : 8;
        u32 t[8], base = 2u * sd.bpr * sd.h;
        for (int q = 0; q < 2; q++)
            for (int k = 0; k < 8; k++) {
                u32 at = base + (u32)(q * 8 + k) * 80;
                u32 *l = (u32 *)(smem + at);
                *l++ = dpy_sprite_at(q ? 300 - 39 * k : 16 + 36 * k, q ? 100 + 10 * k : 200 + 4 * k, 16);
                for (int y = 0; y < 16; y++)
                    *l++ = 0xFF0000FF;
                *l = 0;
                if (q == set)
                    t[k] = k < last ? at : ~0u;
            }
        if (!strcmp(w[1], "bad")) {
            static const u32 no[4] = { 2049, 0xFFFFFFF0u, 0, 4 };       /* odd; far outside; just at the end; by 4 (AGA: 8) */
            int r[4];
            for (int i = 0; i < 4; i++) {
                for (int k = 0; k < 8; k++) t[k] = ~0u;
                t[3] = i == 2 ? sd.bytes : base * (i != 1) + no[i];
                r[i] = dpy_scr_set(SS_SPRITES, (u32)t, 0, 0);
            }
            t[3] = ~0u;
            say("dpytest: sprbad %d %d %d %d a2 %d\n", r[0], r[1], r[2], r[3], dpy_scr_set(SS_SPRITES, (u32)t, 1, 0));
            return 1;
        }
        int r = set ? dpy_scr_set(SS_PLANES, (u32)sd.bpr * sd.h, (u32)t, 0) : dpy_scr_set(SS_SPRITES, (u32)t, 0, 0);
        say("dpytest: sprites %s %d\n", w[1], r < 0 ? r : 0);
        return 1;
    }
    if (!strcmp(w[0], "scrfront") && n >= 2) { say("dpytest: scrfront %d\n", dpy_scr_set(SS_FRONT, (u32)atoi(w[1]), 0, 0)); return 1; }
    if (!strcmp(w[0], "scrclose")) { say("dpytest: scrclose %d\n", dpy_scr_close()); return 1; }
    if (!strcmp(w[0], "scrfree")) { say("dpytest: scrfree %d\n", smem ? sys_memfree(smem) : -1); return 1; }
    if (!strcmp(w[0], "scrbig")) {              /* a plane stride past the memory (a sum that would overflow) */
        struct dpyscr q = sd;
        q.depth = 2;
        q.pstride = 0x7FFFFFF8u;
        say("dpytest: scrbig %d\n", dpy_screen(&q));
        return 1;
    }
    if (!strcmp(w[0], "scrnotmine")) {          /* planes that are not a region of ours: refused */
        struct dpyscr q = sd;
        q.planes = (u32)smem + 16;
        say("dpytest: scrnotmine %d\n", dpy_screen(&q));
        return 1;
    }
    if (!strcmp(w[0], "vblank") && n >= 2) {    /* N frames waited for, against the E-clock */
        int k = atoi(w[1]);
        u32 c0 = (u32)dpy_vcount(), t0 = sys_hrtime(), c = c0;
        for (int j = 0; j < k; j++)
            c = (u32)dpy_vwait(c + 1);
        u32 t1 = sys_hrtime();
        u32 t2 = sys_hrtime();
        int far = dpy_vwait(c + 1000);          /* not reached: the wait ends after 100 ms */
        u32 t3 = sys_hrtime();
        say("dpytest: vblank %u frames %u ticks far %d %u ticks\n", c - c0, t1 - t0, far >= 0 && (u32)far < c + 1000, t3 - t2);
        return 1;
    }
    return 0;
}

static int words(char *l, char **w, int max)
{
    int n = 0;
    while (*l && n < max) {
        while (*l == ' ') *l++ = 0;
        if (!*l) break;
        w[n++] = l;
        while (*l && *l != ' ') l++;
    }
    return n;
}

static void command(char *line)
{
    char *w[8];
    int n = words(line, w, 8), i = n > 1 ? find(w[1]) : -1, r = 0;
    if (!n)
        return;
    if (scrcmd(w, n))
        return;
    if (!strcmp(w[0], "win") && n >= 5) {
        int k = -1;
        for (int j = 0; j < NW; j++)
            if (!ws[j].id) { k = j; break; }
        if (k < 0) { say("dpytest: no room\n"); return; }
        int id = dpy_window(WK_NORMAL, w[1], n >= 7 ? atoi(w[5]) : -1, n >= 7 ? atoi(w[6]) : -1, atoi(w[2]), atoi(w[3]), 0);
        if (id < 0) { say("dpytest: win %s: %d\n", w[1], id); return; }
        strncpy(ws[k].name, w[1], 15);
        ws[k].id = id;
        ws[k].pen = atoi(w[4]);
        ws[k].w = atoi(w[2]);
        ws[k].h = atoi(w[3]);
        paint(k, 0, 0, ws[k].w, ws[k].h);
        say("dpytest: win %s id %d\n", w[1], id);
        return;
    }
    if (!strcmp(w[0], "stat")) {       /* the server's counters since the last stat, then from 0 */
        u32 st[12];
        memset(st, 0, sizeof st);
        int r = dpy_call(DPY_STAT, (u32)st, 3, 0, 0);
        say("dpytest: stat %s blits %u pixels %u glyphs %u draws %u paints %u copies %u moves %u movet %u shows %u "
            "showt %u waitt %u late %u (%d)\n", n > 1 ? w[1] : "-", st[0], st[1], st[2], st[3], st[4], st[5], st[6],
            st[7], st[8], st[9], st[10], st[11], r);
        return;
    }
    if (!strcmp(w[0], "wm")) { say("dpytest: wm %d\n", dpy_call(DPY_WM_HELLO, 0, 0, 0, 0)); return; }
    if (!strcmp(w[0], "mode")) {       /* mode [hires|lace]: DPY_MODE (D38 "Screen modes"); none: only asked */
        int want = n < 2 ? DPYM_ASK : !strcmp(w[1], "lace") ? DPYM_LACE : DPYM_HIRES;
        int r = dpy_mode(want);
        events();                       /* EV_SCREEN: dpy_w, dpy_h follow; the windows' exposes drawn */
        say("dpytest: mode %d screen %ux%u\n", r, dpy_w, dpy_h);
        return;
    }
    if (!strcmp(w[0], "closeok")) { closeok = 1; return; }
    if (!strcmp(w[0], "events")) { events(); sys_write(1, evlog, nev); nev = 0; say("dpytest: events end\n"); return; }
    if (!strcmp(w[0], "mem")) {
        u32 mi[4];
        sys_meminfo(mi);
        say("dpytest: mem chip %u KB fast %u KB free\n", mi[0] >> 10, mi[1] >> 10);
        struct uproc pr;
        for (u32 k = 0; k < 64; k++)
            if (sys_procinfo(k, &pr) == 0 && pr.state && pr.state != 5 &&
                (!strcmp(pr.name, "displayd") || !strcmp(pr.name, "dpytest")))
                say("dpytest: mem %s %u KB\n", pr.name, pr.mem >> 10);
        return;
    }
    if (!strcmp(w[0], "font")) {       /* the desktop's font's metrics (DPY_FONT_INFO) */
        static struct dpyfont f;
        int r = dpy_font(DPYF_UI, &f);
        say("dpytest: font %d %u %u %u %u %u %s widths %u %u %u %u %u\n", r, f.id, f.height, f.baseline, f.xsize,
            f.flags, f.name[0] ? f.name : "-", f.adv['A'], f.adv['D'], f.adv['W'], f.adv['.'], f.adv[' ']);
        return;
    }
    if (!strcmp(w[0], "quit")) { dpy_close(); fb_end(); say("dpytest: quit\n"); sys_exit(0); }
    if (!strcmp(w[0], "reg")) {         /* D63: the pretend HVS's list register */
        say("dpytest: reg 0x%x\n", pi_word(0x24));
        return;
    }
    if (!strcmp(w[0], "dl") && n >= 2) { /* D63: words of its list memory from N */
        u32 k = (u32)strtoul(w[1], 0, 0);
        if (k > 4096 - 9)
            k = 4096 - 9;               /* (inside the list memory) */
        say("dpytest: dl 0x%x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n", k, pi_word(0x4000 + 4 * k),
            pi_word(0x4004 + 4 * k), pi_word(0x4008 + 4 * k), pi_word(0x400C + 4 * k), pi_word(0x4010 + 4 * k),
            pi_word(0x4014 + 4 * k), pi_word(0x4018 + 4 * k), pi_word(0x401C + 4 * k), pi_word(0x4020 + 4 * k));
        return;
    }
    if (!strcmp(w[0], "card") || (!strcmp(w[0], "cardset") && n >= 2)) {     /* D63: DPY_CARD */
        static struct dpycard c;
        memset(&c, 0, sizeof c);
        c.size = sizeof c;
        int set = w[0][4] == 's';
        if (set) {
            char *e;
            c.w = (u16)strtol(w[1], &e, 10);
            c.h = (u16)(*e == 'x' ? strtol(e + 1, &e, 10) : 0);
            c.bits = (u8)(*e == 'x' ? strtol(e + 1, &e, 10) : 0);
        }
        int r = dpy_card(&c, set);
        say("dpytest: %s %d %ux%ux%u flags %u out %ux%u screen %ux%u\n", w[0], r, c.w, c.h, c.bits, c.flags, c.ow,
            c.oh, dpy_w, dpy_h);
        return;
    }
    if (!strcmp(w[0], "scale")) {       /* D66: DPY_SCALE (none: only asked; auto; halves), then the screen's size */
        int a = n < 2 ? 0 : !strcmp(w[1], "auto") ? DPYSC_AUTO : atoi(w[1]);
        int r = dpy_scaleset(a);
        events();                       /* (EV_SCREEN: dpy_w, dpy_h, dpy_scale follow) */
        say("dpytest: scale %d q %d auto %d screen %ux%u dpy_scale %u\n", r < 0 ? r : 0, r < 0 ? 0 : r & 0xFF,
            r >= 0 && (r & DPYSCF_AUTO) ? 1 : 0, dpy_w, dpy_h, dpy_scale);
        return;
    }
    if (!strcmp(w[0], "ppm") && n >= 2) {      /* D66: the card's desktop picture (8 bits) as a PGM of its pens, FILE,
                                         * and their colours (the 16 pens, the pointer's 3) as FILE.pal, for screenshots */
        struct ucard u;
        static struct dpymouse ms;
        unsigned short pal[16];
        memset(&u, 0, sizeof u);
        u.size = sizeof u;
        if (sys3(89, CON_CARD, (u32)&u, CARD_INFO) < 0 || !u.dw || u.bits != 8 || dpy_palette(pal, 16) < 0 ||
            dpy_call(DPY_MOUSE, (u32)&ms, DPYMO_GET, 0, 0) < 0) {
            say("dpytest: ppm: no 8-bit card desktop\n");
            return;
        }
        int fd = sys_open(w[1], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0) {
            say("dpytest: ppm: %s: %d\n", w[1], fd);
            return;
        }
        char h[32];
        int k = snprintf(h, sizeof h, "P5\n%u %u\n255\n", u.dw, u.dh);
        sys_write(fd, h, (u32)k);
        u8 *row = malloc(u.dw);         /* (the file server takes our own memory, not the card's) */
        for (u32 y = 0; row && y < u.dh; y++) {
            memcpy(row, (const u8 *)u.base + y * u.bpr, u.dw);
            sys_write(fd, row, u.dw);
        }
        free(row);
        sys_close(fd);
        char pn[80];
        snprintf(pn, sizeof pn, "%s.pal", w[1]);
        if ((fd = sys_open(pn, O_WRONLY | O_CREAT | O_TRUNC)) >= 0) {
            for (int i = 0; i < 19; i++)
                dprintf(fd, "%03x\n", i < 16 ? pal[i] : ms.colour[i - 16]);
            sys_close(fd);
        }
        say("dpytest: ppm %s %ux%u\n", w[1], u.dw, u.dh);
        return;
    }
    if (!strcmp(w[0], "ptrcount")) {   /* D66: the pointer's pixels on an 8-bit card desktop (its colours are 16-18) */
        struct ucard u;
        memset(&u, 0, sizeof u);
        u.size = sizeof u;
        sys_sleep(50);
        if (sys3(89, CON_CARD, (u32)&u, CARD_INFO) < 0 || !u.dw || u.bits != 8) {
            say("dpytest: ptrcount: no 8-bit card desktop\n");
            return;
        }
        u32 c = 0;
        for (u32 y = 0; y < u.dh; y++)
            for (u32 x = 0; x < u.dw; x++) {
                u8 v = ((const u8 *)u.base)[y * u.bpr + x];
                c += v >= 16 && v <= 18;
            }
        say("dpytest: ptrcount %u\n", c);
        return;
    }
    if (!strcmp(w[0], "peek") && n >= 3) {
        u32 x = (u32)atoi(w[1]), y = (u32)atoi(w[2]);
        struct ucard u;                 /* D65: the desktop's picture, as the kernel's driver made it (any card) */
        memset(&u, 0, sizeof u);
        u.size = sizeof u;
        int drv = sys3(89, CON_CARD, (u32)&u, CARD_INFO) == 0 && u.dw;
        if (drv || (fbrec && (fbrec->flags & HWFB_PI))) {
            if (!drv || x >= u.dw || y >= u.dh) {
                say("dpytest: peek: no card, or outside it\n");
                return;
            }
            u32 bpp = u.bits / 8u;
            const u8 *p = (const u8 *)u.base + y * u.bpr + x * bpp;
            char hx[9];
            for (u32 k = 0; k < bpp; k++)
                snprintf(hx + 2 * k, 3, "%02X", p[k]);
            say("dpytest: peek %u %u %s\n", x, y, hx);
            return;
        }
        fb_sync();
        if (!fbrec || !fbrec->base || x >= fbrec->width || y >= fbrec->height) {
            say("dpytest: peek: no card, or outside it\n");
            return;
        }
        const u8 *p = (const u8 *)fbrec->base + y * fbrec->bpr + x * fbrec->bpp;
        char hx[9];
        for (u32 k = 0; k < fbrec->bpp; k++)
            snprintf(hx + 2 * k, 3, "%02X", p[k]);
        say("dpytest: peek %u %u %s\n", x, y, hx);
        return;
    }
    if (!strcmp(w[0], "mget") || (!strcmp(w[0], "mset") && n >= 6)) {
        static struct dpymouse ms;
        int r = dpy_call(DPY_MOUSE, (u32)&ms, DPYMO_GET, 0, 0);
        if (w[0][1] == 's' && r == 0) {
            ms.speed = (u16)atoi(w[1]); ms.thresh = (u8)atoi(w[2]); ms.mult = (u16)atoi(w[3]);
            ms.flags = (u8)atoi(w[4]); ms.dclick = (u16)atoi(w[5]);
            if (n >= 8) { ms.hotx = (signed char)atoi(w[6]); ms.hoty = (signed char)atoi(w[7]); }
            say("dpytest: mset %d\n", dpy_call(DPY_MOUSE, (u32)&ms, DPYMO_SET, 0, 0));
            return;
        }
        say("dpytest: mget %d %d speed %u thresh %u mult %u flags %u dclick %u hot %d %d (%d)\n", ms.x, ms.y, ms.speed,
            ms.thresh, ms.mult, ms.flags, ms.dclick, ms.hotx, ms.hoty, r);
        return;
    }
    if (!strcmp(w[0], "pstat")) {
        u32 st[15];
        memset(st, 0, sizeof st);
        int r = dpy_call(DPY_STAT, (u32)st, 5, 0, 0);
        say("dpytest: pstat shows %u ticks %u most %u (%d)\n", st[12], st[13], st[14], r);
        return;
    }
    if (!strcmp(w[0], "clicks") && n >= 3) {     /* N left clicks, their presses GAP ticks apart */
        int k = atoi(w[1]), gap = atoi(w[2]), r = 0;
        for (int j = 0; j < k; j++) {
            u8 down[3] = { 0, 0, 1 }, up[3] = { 0, 0, 0 };
            r |= sys_coninput(0, CONI_MOUSE, down, 3);
            sys_sleep(3);
            r |= sys_coninput(0, CONI_MOUSE, up, 3);
            sys_sleep((u32)(gap > 3 ? gap - 3 : 3));
        }
        say("dpytest: clicks %d\n", r);
        return;
    }
    if (!strcmp(w[0], "echo") && n >= 2) {      /* N times A and Backspace: each one's time until something is drawn */
        int k = atoi(w[1]), m = 0;
        static u32 t[64];
        if (k < 1) k = 1;
        if (k > 32) k = 32;
        for (int j = 0; j < 2 * k; j++) {
            u32 st[12];
            dpy_call(DPY_STAT, (u32)st, 3, 0, 0);       /* (the counters from 0) */
            u8 key[2] = { j & 1 ? 0x41 : 0x20, j & 1 ? 0xC1 : 0xA0 };
            u32 t0 = sys_hrtime(), tk = sys_ticks();
            sys_coninput(0, CONI_RAW, key, 2);
            for (;;) {
                sys_sleep(1);
                memset(st, 0, sizeof st);
                dpy_call(DPY_STAT, (u32)st, 3, 0, 0);
                if (st[0] || st[1] || st[2] || (u32)(sys_ticks() - tk) > 50)
                    break;
            }
            t[m++] = (u32)(sys_hrtime() - t0) / 709u;   /* (ms: the PAL E-clock's; NTSC's 1 % faster) */
            sys_sleep(10);
        }
        for (int a = 1; a < m; a++)
            for (int b = a; b > 0 && t[b - 1] > t[b]; b--) { u32 x = t[b]; t[b] = t[b - 1]; t[b - 1] = x; }
        say("dpytest: echo %d median %u ms max %u ms\n", m, t[m / 2], t[m - 1]);
        return;
    }
    if (!strcmp(w[0], "mouse") && n >= 3) {
        u8 r[3] = { (u8)atoi(w[1]), (u8)atoi(w[2]), (u8)(n > 3 ? atoi(w[3]) : 0) };
        say("dpytest: mouse %d\n", sys_coninput(0, CONI_MOUSE, r, 3));
        sys_sleep(3);
        return;
    }
    if (!strcmp(w[0], "joyset") && n >= 2) {    /* (DESIGN D139: the pretend joystick, root's) */
        u8 b = (u8)strtol(w[1], 0, 16);
        say("dpytest: joyset %d\n", sys_coninput(0, CONI_JOY, &b, 1));
        sys_sleep(3);
        return;
    }
    if (!strcmp(w[0], "joyget")) {       /* (the answer before it too: that one's line may have gone to a hidden console) */
        static int was;
        int v = dpy_joy();
        say("dpytest: joy %s %d (before %d)\n", n > 1 ? w[1] : "", v, was);
        was = v;
        return;
    }
    if (i < 0) { say("dpytest: no window %s\n", n > 1 ? w[1] : ""); return; }
    int id = ws[i].id;
    if (!strcmp(w[0], "text") && n >= 5) {
        dpy_text(id, atoi(w[2]), atoi(w[3]), 1, 2, 0, w[4], (int)strlen(w[4]));
        r = dpy_flush();
    } else if (!strcmp(w[0], "utext") && n >= 5) {
        static struct dpyfont f;
        dpy_font(DPYF_UI, &f);
        dpy_textf(id, &f, atoi(w[2]), atoi(w[3]), 1, 2, 0, w[4], (int)strlen(w[4]));
        r = dpy_flush();
    } else if (!strcmp(w[0], "hole") && n >= 6) {
        ws[i].hx = atoi(w[2]); ws[i].hy = atoi(w[3]); ws[i].hw = atoi(w[4]); ws[i].hh = atoi(w[5]);
        paint(i, 0, 0, ws[i].w, ws[i].h);
    } else if (!strcmp(w[0], "pens")) {
        ws[i].pens = 1;
        paint(i, 0, 0, ws[i].w, ws[i].h);
    } else if (!strcmp(w[0], "move") && n >= 4) {
        struct dpyinfo in;
        dpy_info(id, &in);
        r = dpy_call(DPY_WM_PLACE, (u32)id, (u32)atoi(w[2]) << 16 | (u16)atoi(w[3]), (u32)in.w << 16 | in.h, 0);
    } else if (!strcmp(w[0], "size") && n >= 4) {
        struct dpyinfo in;
        dpy_info(id, &in);
        r = dpy_call(DPY_WM_PLACE, (u32)id, (u32)(u16)in.x << 16 | (u16)in.y, (u32)atoi(w[2]) << 16 | (u16)atoi(w[3]), 0);
    } else if (!strcmp(w[0], "raise")) r = dpy_call(DPY_WM_STACK, (u32)id, 0, 0, 0);
    else if (!strcmp(w[0], "lower")) r = dpy_call(DPY_WM_STACK, (u32)id, 1, 0, 0);
    else if (!strcmp(w[0], "focus")) r = dpy_call(DPY_WM_FOCUS, (u32)id, 0, 0, 0);
    else if (!strcmp(w[0], "hide")) r = dpy_call(DPY_WM_HIDE, (u32)id, HIDE_MINIMISE, 0, 0);
    else if (!strcmp(w[0], "show")) r = dpy_call(DPY_WM_SHOW, (u32)id, 0, 0, 0);
    else if (!strcmp(w[0], "close")) { r = dpy_destroy(id); ws[i].id = 0; }
    else if (!strcmp(w[0], "scroll") && n >= 3) {
        int k = atoi(w[2]);
        dpy_copy(id, 0, k, ws[i].w, ws[i].h - k, 0, 0);
        dpy_fill(id, 0, ws[i].h - k, ws[i].w, k, 2);
        r = dpy_flush();
    } else if (!strcmp(w[0], "scalecheck")) {  /* D66: an 8 x 8 block of the window's inside (from 20, 20) on an 8-bit
                                         * card: every card pixel of each logical pixel is the window's pen */
        struct dpyinfo in;
        struct ucard u;
        memset(&u, 0, sizeof u);
        u.size = sizeof u;
        events();                       /* (its exposes painted, then a moment for the server's show) */
        sys_sleep(50);
        int q = dpy_scaleset(0);
        r = dpy_info(id, &in);
        if (r || q < 0 || sys3(89, CON_CARD, (u32)&u, CARD_INFO) < 0 || !u.dw || u.bits != 8) {
            say("dpytest: scalecheck: no 8-bit card desktop\n");
            return;
        }
        q &= 0xFF;
        int bad = 0, px = 0, first = -1;
        for (int y = in.iy + 20; y < in.iy + 28; y++)
            for (int x = in.ix + 20; x < in.ix + 28; x++)
                for (int Y = (y * q + 1) / 2; Y < ((y + 1) * q + 1) / 2; Y++)
                    for (int X = (x * q + 1) / 2; X < ((x + 1) * q + 1) / 2; X++) {
                        px++;
                        if (X < u.dw && Y < u.dh && ((const u8 *)u.base)[Y * u.bpr + X] != ws[i].pen && !bad++)
                            first = ((const u8 *)u.base)[Y * u.bpr + X];
                    }
        say("dpytest: scalecheck %s q %d inside %d,%d card pixels %d wrong %d (%d)\n", w[1], q, in.ix, in.iy, px, bad, first);
        return;
    } else if (!strcmp(w[0], "info")) {
        struct dpyinfo in;
        r = dpy_info(id, &in);
        if (!r) {
            say("dpytest: info %s %d %d %d %d %d %d %d\n", w[1], in.x, in.y, in.w, in.h, in.ix, in.iy, in.state);
            return;
        }
    } else if (!strcmp(w[0], "bad")) {
        static unsigned short o[] = { O_FILL << 8 | 6, 0, 0, 8, 8, 1, O_TEXT << 8 | 7, 0, 0, 0, 7, 0, 300 };
        struct umsg m;
        memset(&m, 0, sizeof m);
        m.type = DPY_DRAW; m.a[0] = (u32)id; m.a[1] = (u32)o; m.a[2] = sizeof o;
        int sp = sys_port_find(DPY_PORTNAME);
        r = sys_call(sp, &m);
        say("dpytest: bad %d at %d\n", r, (int)m.a[3]);
        return;
    } else if (!strcmp(w[0], "time") && n >= 3) {
        int k = atoi(w[2]), other = -1;
        for (int j = 0; j < NW; j++)
            if (ws[j].id && j != i) other = j;
        u32 t0 = sys_hrtime();
        for (int j = 0; j < k; j++) {
            dpy_call(DPY_WM_STACK, (u32)(j & 1 && other >= 0 ? ws[other].id : id), 0, 0, 0);
            events();
        }
        u32 t1 = sys_hrtime();
        struct dpyinfo in;
        dpy_info(id, &in);
        for (int j = 0; j < k; j++) {
            dpy_call(DPY_WM_PLACE, (u32)id, (u32)(u16)(in.x + (j & 1 ? 0 : 16)) << 16 | (u16)in.y, (u32)in.w << 16 | in.h, 0);
            events();
        }
        u32 t2 = sys_hrtime();
        /* E-clock ticks (709,379 Hz on PAL) to microseconds */
        say("dpytest: time %s raise %u us move %u us (%d each, an emulator's figure)\n", w[1],
            (u32)((u32)(t1 - t0) / (u32)k * 1000u / 709u), (u32)((u32)(t2 - t1) / (u32)k * 1000u / 709u), k);
        return;
    } else { say("dpytest: what is %s?\n", w[0]); return; }
    say("dpytest: %s %s %d\n", w[0], w[1], r);
}

static const char USAGE[] = "usage: dpytest [-fb WxHxB | -pi WxH[xMB]] [-f FILE]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    /* -f FILE: the commands from FILE, read as it grows (the shell stays free for the test's other commands) */
    int a = 1;
    if (argc > a + 1 && !strcmp(argv[a], "-fb")) {
        if (fb_make(argv[a + 1]) < 0)
            return 2;
        a += 2;
    } else if (argc > a + 1 && !strcmp(argv[a], "-pi")) {
        if (pi_make(argv[a + 1]) < 0)
            return 2;
        a += 2;
    }
    int in = 0, file = argc > a + 1 && !strcmp(argv[a], "-f");
    if (file && (in = sys_open(argv[a + 1], O_RDONLY)) < 0) {
        dprintf(2, "dpytest: %s: %s\n", argv[a + 1], zwhy("cannot open"));
        fb_end();
        return 1;
    }
    int r = dpy_open("dpytest");
    say("dpytest: open %d screen %ux%u depth %u\n", r, dpy_w, dpy_h, dpy_depth);
    fb_sync();
    if (fbrec && !(fbrec->flags & HWFB_PI))
        say("dpytest: card %ux%ux%u at 0x%x\n", fbrec->width, fbrec->height, fbrec->bpp, fbrec->base);
    if (r < 0) {
        fb_end();
        return 1;
    }
    char line[128];
    u32 len = 0;
    for (;;) {
        struct pollfd p[2] = { { in, POLLIN, 0 }, { dpy_port(), POLLPORT | POLLRDBAND, 0 } };
        if (file)
            sys_evwait(&p[1], 1, 20);
        else
            sys_evwait(p, 2, -1);
        events();
        if (file || (p[0].revents & POLLIN)) {
            char c[64];
            int k = sys_read(in, c, sizeof c);
            if (k < 0 || (k == 0 && !file)) { dpy_close(); fb_end(); return 0; }
            for (int j = 0; j < k; j++) {
                if (c[j] == '\n' || c[j] == '\r') {
                    line[len] = 0;
                    command(line);
                    len = 0;
                } else if (len < sizeof line - 1)
                    line[len++] = c[j];
            }
        }
    }
}
