/* SPDX-License-Identifier: GPL-2.0-only */
/* ScummVM on Zenix: the display and the sound server (zscumm.h, docs/d140-scummvm.md 8) */
#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include "libz.h"
#include "display.h"
#include "sndlib.h"
#include "zscumm.h"

/* ---- the picture ---- */
static int mode = -2, win = -1;             /* ZP_WINDOW, ZP_SCREEN, -2 none */
static int pw, ph;                          /* the picture */
static int ww, wh, dx, dy, dw, dh, tall;    /* a window: its inside; where the picture is in it */
static int deep, scale;                     /* the server stretches (a deep screen); scale: a whole number of times (0: not) */
static unsigned pal[256];
static unsigned char *planes;               /* a screen: 8 planes, each line's one after the other */
static int sbpr, soff, sh;                  /* a plane's line in bytes; the picture's first line; the screen's lines */
static int mx, my;
static char title[DPY_TITLE];
static int gone;                            /* -errno: the display server ended, or dropped us */
static unsigned asked;                      /* (ticks) when it last answered something */
static unsigned char down[16];              /* the keys down, a bit each; the buttons */
static int btns, lost;                      /* lost: events were dropped: what is down is let go, the window asked for again */
/* an answer of the server's: it ended, or another one runs now, which does not know our window */
static int heard(int r)
{
    asked = sys_ticks();
    if (r == -ECONNRESET || r == -ENOTCONN || r == -ENOENT)
        gone = r;
    return r;
}

const char *zp_error(int e) { return strerror(e < 0 ? -e : e); }

static void place(int w, int h)             /* the picture in a window of w x h: as large as fits, in the middle */
{
    ww = w, wh = h;
    int th = tall ? ph * 6 / 5 : ph;
    if (deep) {
        dw = w, dh = th * w / pw;
        if (dh > h)
            dh = h, dw = pw * h / th;
        scale = dw % pw || dw / pw > 4 || dh != ph * (dw / pw) ? 0 : dw / pw;       /* (the server's fastest way) */
    } else {
        scale = w / pw < h / ph ? w / pw : h / ph;
        scale = scale < 1 ? 1 : scale > 4 ? 4 : scale;
        dw = pw * scale, dh = ph * scale;
    }
    dw = dw < 1 ? 1 : dw, dh = dh < 1 ? 1 : dh;
    dx = (w - dw) / 2, dy = (h - dh) / 2;
}
static void margins(void)                   /* the window around the picture: black */
{
    if (dy > 0)
        dpy_rfill(win, 0, 0, ww, dy, 0xFF000000u);
    if (dy + dh < wh)
        dpy_rfill(win, 0, dy + dh, ww, wh - dy - dh, 0xFF000000u);
    if (dx > 0)
        dpy_rfill(win, 0, 0, dx, wh, 0xFF000000u);
    if (dx + dw < ww)
        dpy_rfill(win, dx + dw, 0, ww - dx - dw, wh, 0xFF000000u);
    dpy_flush();
}
static int open_window(void)
{
    struct dpycaps c;
    struct dpywin d;
    if (dpy_caps(&c) < 0 || !(c.flags & DPYCAP_PIXELS))
        return -ENODEV;
    deep = !!(c.flags & DPYCAP_PIXFMT);
    memset(&d, 0, sizeof d);
    int n = pw > 320 ? 1 : 2, th = tall && deep ? ph * 6 / 5 : ph;
    while (n > 1 && (pw * n > dpy_w || th * n > dpy_h - 24))
        n--;
    d.size = sizeof d;
    d.kind = WK_GUEST;                      /* the server's frame, and a pointer of our own (none: the game draws it) */
    d.flags = WF_FRAME | WF_MOTION | WF_RMB;
    d.x = d.y = -1;
    d.w = (unsigned short)(pw * n), d.h = (unsigned short)(th * n);
    d.minw = (unsigned short)pw, d.minh = (unsigned short)ph;
    strlcpy(d.title, title, sizeof d.title);
    if ((win = dpy_newwin(&d)) < 0)
        return win;
    static struct dpyptr none;
    none.size = DPYPTR_FIRST;
    dpy_call(DPY_WIN_SET, (unsigned)win, WS_POINTER, (unsigned)&none, 0);
    place(d.w, d.h);
    return ZP_WINDOW;
}
static int open_screen(void)
{
    struct dpyscr s;
    int w = pw > 320 ? 640 : 320, tries[3], n = 0, r = -ENODEV;
    if (pw > 640)
        return -EINVAL;
    if (pw > 320)
        tries[n++] = 512, tries[n++] = 400;
    else
        tries[n++] = 256, tries[n++] = 200;
    sbpr = w / 8;
    for (int i = 0; i < n; i++) {
        sh = tries[i];
        if (sh < ph && i + 1 < n)
            continue;
        unsigned bytes = (unsigned)(sbpr * 8 * (sh > ph ? sh : ph));
        if (!(planes = sys_memalloc_chip(bytes)))
            return -ENOMEM;
        memset(planes, 0, bytes);
        memset(&s, 0, sizeof s);
        s.size = sizeof s;
        s.w = (unsigned short)w, s.h = (unsigned short)sh, s.depth = 8;
        s.flags = DPYSF_MOTION | (pw > 320 ? DPYSF_LACE : 0) | DPYSF_OVERCARD;
        s.planes = (unsigned)planes, s.bytes = bytes, s.pstride = (unsigned)sbpr, s.bpr = (unsigned short)(sbpr * 8);
        s.ncol = 256, s.palette = (unsigned)pal;
        if ((r = dpy_screen(&s)) >= 0) {
            soff = sh > ph ? (sh - ph) / 2 : 0;
            return ZP_SCREEN;
        }
        sys_memfree(planes), planes = 0;
    }
    return r;
}
static volatile sig_atomic_t told;          /* a signal asks for the end: as the window's close gadget; a second one ends it */
static void end(int s) { signal(s, SIG_DFL), told = 1; }
static int deepdesk(void)                   /* (dpy_depth says 4 on a card too: the desktop's 16 pens) */
{
    struct dpycaps c;
    return dpy_caps(&c) >= 0 && (c.flags & DPYCAP_PIXFMT);
}
int zp_open(const char *t, int w, int h, int how, int high)
{
    static int up;
    if (!up) {
        int r = dpy_open("scummvm");
        if (r < 0)
            return r;
        up = 1;
        signal(SIGTERM, end), signal(SIGHUP, end), signal(SIGINT, end);
    }
    zp_close();
    memset(down, 0, sizeof down), btns = 0;
    pw = w, ph = h, tall = high;
    strlcpy(title, t, sizeof title);
    if (how == ZP_AUTO)
        how = deepdesk() ? ZP_WINDOW : ZP_SCREEN;
    int r = how == ZP_WINDOW ? open_window() : open_screen();
    if (r < 0) {                            /* the other way, before giving up */
        int q = how == ZP_WINDOW ? open_screen() : open_window();
        if (q >= 0)
            fprintf(stderr, "scummvm: %s: %s; %s instead\n", how == ZP_WINDOW ? "window" : "own screen", zp_error(r),
                    how == ZP_WINDOW ? "its own screen" : "a window");
        r = q < 0 ? r : q;
    }
    if (r >= 0)
        mode = r, mx = pw / 2, my = ph / 2;
    if (mode == ZP_WINDOW)
        margins();
    return r;
}
void zp_close(void)
{
    if (mode == ZP_SCREEN) {
        dpy_scr_close();
        sys_memfree(planes), planes = 0;
    } else if (win >= 0)
        dpy_destroy(win);
    win = -1, mode = -2;
}
void zp_title(const char *t)
{
    strlcpy(title, t, sizeof title);
    if (mode == ZP_WINDOW)
        dpy_title(win, title);
}
int zp_palette_live(void) { return mode == ZP_SCREEN; }
void zp_palette(const unsigned *rgb)
{
    int a = 0, b = 255;
    while (a < 256 && pal[a] == rgb[a]) a++;
    while (b > a && pal[b] == rgb[b]) b--;
    if (a > 255)
        return;
    memcpy(pal + a, rgb + a, (unsigned)(b - a + 1) * 4);
    if (mode == ZP_SCREEN)
        heard(dpy_scr_set(SS_PALETTE, (unsigned)(a | (b - a + 1) << 16), (unsigned)(pal + a), 0));
}
/* 32 pixels a round to 8 planes: the bits exchanged between pairs of longs, 16, 8, 4, 2 and 1 apart */
#define SW(a, b, n, m) (t = ((b >> n) ^ a) & m, a ^= t, b ^= t << n)
static void to_planes(const unsigned char *px, int bpr, int x, int y, int w, int h)
{
    for (; h > 0; h--, y++, px += bpr) {
        const unsigned *s = (const unsigned *)(const void *)px;
        unsigned *o = (unsigned *)(void *)(planes + (soff + y) * sbpr * 8 + x / 8);
        int step = sbpr / 4;
        for (int n = w / 32; n > 0; n--, s += 8, o++) {
            unsigned t, a = s[0], b = s[2], c = s[4], d = s[6], e = s[1], f = s[3], g = s[5], i = s[7];
            /* a, c, e, g, ...: longs 0, 4, 1, 5, ... are 16 pixels apart */
            SW(a, c, 16, 0xFFFFu); SW(b, d, 16, 0xFFFFu); SW(e, g, 16, 0xFFFFu); SW(f, i, 16, 0xFFFFu);
            SW(a, b, 8, 0xFF00FFu); SW(c, d, 8, 0xFF00FFu); SW(e, f, 8, 0xFF00FFu); SW(g, i, 8, 0xFF00FFu);
            /* now a's bytes are pixels 0, 8, 16, 24; b's 1, 9, ..; c 2; d 3; e 4; f 5; g 6; i 7 */
            SW(a, e, 4, 0x0F0F0F0Fu); SW(b, f, 4, 0x0F0F0F0Fu); SW(c, g, 4, 0x0F0F0F0Fu); SW(d, i, 4, 0x0F0F0F0Fu);
            SW(a, c, 2, 0x33333333u); SW(b, d, 2, 0x33333333u); SW(e, g, 2, 0x33333333u); SW(f, i, 2, 0x33333333u);
            SW(a, b, 1, 0x55555555u); SW(c, d, 1, 0x55555555u); SW(e, f, 1, 0x55555555u); SW(g, i, 1, 0x55555555u);
            volatile unsigned *q = o;
            *q = i, q += step, *q = g, q += step, *q = f, q += step, *q = e, q += step;
            *q = d, q += step, *q = c, q += step, *q = b, q += step, *q = a;
        }
    }
}
void zp_push(const unsigned char *px, int bpr, int x, int y, int w, int h)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (w > pw - x) w = pw - x;
    if (h > ph - y) h = ph - y;
    if (w <= 0 || h <= 0)
        return;
    if (mode == ZP_SCREEN) {
        if (y + soff + h > sh)
            h = sh - y - soff;
        int a = x & ~31, b = (x + w + 31) & ~31;
        to_planes(px + y * bpr + a, bpr, a, y, b - a, h);
    } else if (mode == ZP_WINDOW && !scale) {
        struct dpypixels p;
        memset(&p, 0, sizeof p);
        p.size = sizeof p, p.format = PIXF_LUT8, p.scale = 1;
        p.data = (unsigned)px, p.pal = (unsigned)pal, p.bpr = (unsigned short)bpr;
        p.w = (unsigned short)pw, p.h = (unsigned short)ph;
        p.dx = (short)dx, p.dy = (short)dy, p.dw = (unsigned short)dw, p.dh = (unsigned short)dh;
        int x0 = x * dw / pw, y0 = y * dh / ph, x1 = ((x + w) * dw + pw - 1) / pw, y1 = ((y + h) * dh + ph - 1) / ph;
        p.cx = (short)(dx + x0), p.cy = (short)(dy + y0);
        p.cw = (unsigned short)(x1 - x0), p.ch = (unsigned short)(y1 - y0);
        heard(dpy_call(DPY_PIXELS, (unsigned)win, (unsigned)&p, 0, 0));
    } else if (mode == ZP_WINDOW)
        heard(dpy_pixels(win, px + y * bpr + x, bpr, w, h, pal, dx + x * scale, dy + y * scale, scale));
}

/* ---- keys and the mouse ---- */
static int utf8(const unsigned char *c)
{
    if (c[0] < 0x80) return c[0];
    if (c[0] < 0xE0) return (c[0] & 31) << 6 | (c[1] & 63);
    if (c[0] < 0xF0) return (c[0] & 15) << 12 | (c[1] & 63) << 6 | (c[2] & 63);
    return 0;
}
int zp_event(struct zpev *o)
{
    if (told) {
        told = 0;
        memset(o, 0, sizeof *o);
        o->type = ZP_CLOSE;
        return 1;
    }
    if (gone)
        return gone;
    if (sys_ticks() - asked > 200) {        /* nothing drawn for two seconds: is it there? */
        struct dpyinfo in;
        dpy_flush();
        heard(mode == ZP_WINDOW ? dpy_info(win, &in) : dpy_scr_set(SS_PALETTE, 1u << 16, (unsigned)pal, 0));
    }
    struct dpyev e;
    int r;
    if (dpy_lost())
        lost = 1;
    if (lost) {                             /* events were dropped (the ring was full while a game loaded) */
        memset(o, 0, sizeof *o);
        o->x = mx, o->y = my, o->up = 1;
        for (int i = 0; i < 128; i++)
            if (down[i >> 3] & 1 << (i & 7)) {
                down[i >> 3] &= (unsigned char)~(1 << (i & 7));
                o->type = ZP_KEY, o->code = i;
                return 1;
            }
        for (int i = 1; i <= 3; i++)
            if (btns & 1 << i) {
                btns &= ~(1 << i);
                o->type = ZP_BUTTON, o->code = i;
                return 1;
            }
        lost = 0;
        struct dpyinfo in;
        if (mode == ZP_WINDOW && heard(dpy_info(win, &in)) >= 0) {
            place(in.w, in.h);
            margins();
        }
        o->type = ZP_REDRAW;
        return 1;
    }
    while ((r = dpy_next(&e, 0)) > 0) {
        memset(o, 0, sizeof *o);
        if (e.type == EV_KEY || e.type == EV_BUTTON || e.type == EV_MOTION) {
            int x = e.x, y = e.y;
            if (mode == ZP_SCREEN)
                y -= soff;
            else
                x = (x - dx) * pw / dw, y = (y - dy) * ph / dh;
            if (e.type != EV_KEY) {
                mx = x < 0 ? 0 : x >= pw ? pw - 1 : x;
                my = y < 0 ? 0 : y >= ph ? ph - 1 : y;
            }
            o->x = mx, o->y = my;
            o->shift = !!(e.qual & (GQ_LSHIFT | GQ_RSHIFT)), o->ctrl = !!(e.qual & GQ_CTRL);
            o->alt = !!(e.qual & (GQ_LALT | GQ_RALT)), o->amiga = !!(e.qual & (GQ_LAMIGA | GQ_RAMIGA));
            o->caps = !!(e.qual & GQ_CAPS), o->repeat = !!(e.qual & GQ_REPEAT);
            o->code = e.code & 127, o->up = e.code >> 7;
            o->type = e.type == EV_KEY ? ZP_KEY : e.type == EV_BUTTON ? ZP_BUTTON : ZP_MOTION;
            if (e.type == EV_KEY) {
                o->ch = utf8(e.ch);
                down[o->code >> 3] = (unsigned char)(o->up ? down[o->code >> 3] & ~(1 << (o->code & 7)) : down[o->code >> 3] | 1 << (o->code & 7));
            } else if (e.type == EV_BUTTON && o->code < 4)
                btns = o->up ? btns & ~(1 << o->code) : btns | 1 << o->code;
            return 1;
        }
        if (e.type == EV_CLOSE) {
            o->type = ZP_CLOSE;
            return 1;
        }
        if (mode == ZP_WINDOW && (e.type == EV_RESIZE || e.type == EV_EXPOSE)) {
            if (e.type == EV_RESIZE)
                place(e.w, e.h);
            margins();
            o->type = ZP_REDRAW;
            return 1;
        }
    }
    return r;
}

/* ---- time: the kernel's 100 Hz count (the E-clock's 32 bits are around in two hours) ---- */
unsigned zp_ms(void)
{
    static unsigned first;
    static int had;
    unsigned t = sys_ticks();
    if (!had)
        first = t, had = 1;
    return (t - first) * 10;
}
void zp_sleep(unsigned ms) { sys_sleep(ms < 10 ? 1 : ms / 10); }

/* ---- sound: a ring the server reads from (D141), so that a game's pause in drawing is heard by nobody ---- */
#define RING 8192                           /* frames */
#define HALF 40                             /* ms the server plays at a time */
#define AHEAD 200                           /* ms mixed before they are heard */
static int h = -1, port = -1;
static unsigned rate, eclk = 709379, fed, tried;
static unsigned quiet;                      /* no stream (the channels are another's, the server ended): mixed for nobody, by the clock */
/* for ZENIX_SCUMMVM_STATS: gaps heard; the longest time between two looks; E-clock ticks of mixing (in 64ths) */
static unsigned late, looked, longest, mixing, began;
static struct { struct sndring r; signed char left[RING], right[RING]; } ring __attribute__((aligned(4)));

static int stream(void)
{
    char name[16];
    quiet = tried = sys_ticks();
    if ((h = snd_open(rate, SNDF_STEREO, 64, HALF)) < 0)
        return h;
    struct upostbuf b = { (unsigned)&ring, sizeof ring, sys_port_find(SND_PORT) };
    struct sndinfo i;
    int e = 0;
    memset(&i, 0, sizeof i);
    snd_info(&i, 0);
    eclk = i.eclock ? i.eclock : 709379;
    memset(&ring.r, 0, sizeof ring.r);
    ring.r.head = ring.r.from = fed;
    snprintf(name, sizeof name, "snd.%d", sys_getpid());
    if (port < 0)
        e = port = sys_port_create(name);
    if (e >= 0 && (e = sys_post(POST_BUF, port, &b)) >= 0)
        e = snd_ring(h, port, RING);
    if (e < 0)
        snd_close(h), h = e;
    return e < 0 ? e : 0;
}
int zp_sound(unsigned hz)
{
    rate = hz;
    return stream();
}
int zp_sound_room(void)
{
    if (!rate)
        return 0;
    if (h < 0) {
        unsigned now = sys_ticks(), dt = now - quiet;
        if (now - tried < 100 || stream() < 0) {        /* (a game waits for its music and its voices to end) */
            quiet = now;
            return (int)((dt < 20 ? dt : 20) * rate / 100);
        }
    }
    volatile struct sndring *v = &ring.r;
    unsigned from, n, t, on;
    do
        from = v->from, t = v->start, on = v->state, n = on ? v->count : 0;
    while (from != v->from || t != v->start);   /* (the server wrote them meanwhile) */
    t = sys_hrtime() - t;
    if (on && t / (eclk / 1000) > 1000) {   /* it has said nothing for a second: it ended; again with a new one */
        snd_close(h), h = -1, quiet = sys_ticks();
        return 0;
    }
    t = t / (eclk / 1000) > 2 * HALF ? n : (t >> 3) * rate / (eclk >> 3);
    unsigned ahead = fed - (from + (t < n ? t : n)), lead = AHEAD * rate / 1000, now = sys_ticks();
    if (looked && now - looked > longest)
        longest = now - looked;
    looked = now;
    if (fed && !ahead)
        late++;
    began = sys_hrtime();
    return ahead < lead ? (int)(lead - ahead) : 0;
}
void zp_sound_put(const short *s, int n)
{
    for (int i = 0; i < n; i++, fed++) {
        int l = *s++, r = *s++;
        ring.left[fed & (RING - 1)] = (signed char)(l >> 8);
        ring.right[fed & (RING - 1)] = (signed char)(r >> 8);
    }
    __asm__ volatile("" : : : "memory");
    ring.r.head = fed;
    unsigned now = sys_hrtime();
    mixing += (now - began) / 64, began = now;
}
void zp_sound_go(void)
{
    if (h >= 0 && ring.r.head != ring.r.from && !((volatile struct sndring *)&ring.r)->state && snd_ring(h, port, 0) < 0)
        snd_close(h), h = -1, quiet = sys_ticks();      /* it rested, and its server has ended */
}
static unsigned used(void)                  /* ms this program has run */
{
    struct uproc p;
    for (unsigned i = 0; sys_procinfo(i, &p) >= 0; i++)
        if ((int)p.pid == sys_getpid())
            return p.cpu * 10;
    return 0;
}
void zp_sound_close(void)
{
    if (rate && getenv("ZENIX_SCUMMVM_STATS"))
        printf("sound: %u ms, %u times late, at most %u ms between two looks; %u ms of mixing in %u ms; cpu %u ms\n",
               fed / (rate / 1000), late, longest * 10, mixing / (eclk / 64000), zp_ms(), used());
    if (h >= 0)
        snd_close(h);
    h = -1, rate = 0;
}
