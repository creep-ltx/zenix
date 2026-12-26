/* SPDX-License-Identifier: GPL-2.0-only */
/* libdisplay (DESIGN D38 5): the program's side of the display protocol; display/display.h has the calls. */
#include "libz.h"
#include "../display.h"

#define RECS 64
#define QWORDS 1024                     /* the order queue: 2 KB, sent when full */
#define QMAX 32768                      /* (D70 29) at most as dpy_batch asked: 64 KB, DPY_DRAW's most */
static int sport = -1, myport = -1;
static struct { struct dpyring h; struct dpyev r[RECS]; } ring;
static unsigned short q0[QWORDS], *q = q0;
static unsigned nq, qcap = QWORDS, qmax = QWORDS;
static int bwin = -1;                   /* (D70 29) the base clip's window (-1 none), the rectangle */
static short bx0, by0, bx1, by1;
static int qwin, qerr, lost;
unsigned short dpy_w, dpy_h, dpy_depth, dpy_scale = 2;

int dpy_call(int type, unsigned a0, unsigned a1, unsigned a2, unsigned a3)
{
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = (u32)type;
    m.a[0] = a0; m.a[1] = a1; m.a[2] = a2; m.a[3] = a3;
    if (sport < 0)
        return -ENOTCONN;
    return sys_call(sport, &m);
}

int dpy_open(const char *name)
{
    if (sport >= 0)
        return -EBUSY;
    char pn[16] = "dpy.";
    int pid = sys_getpid(), n = 4;
    char d[10];
    int k = 0;
    do { d[k++] = (char)('0' + pid % 10); pid /= 10; } while (pid && k < 10);
    while (k && n < 15) pn[n++] = d[--k];
    pn[n] = 0;
    if (myport < 0)                     /* a second try after a failure keeps the port it made */
        myport = sys_port_create(pn);
    if (myport < 0)
        return myport;
    sport = sys_port_find(DPY_PORTNAME);
    if (sport < 0)
        return -ECONNREFUSED;           /* no "display" service (/etc/svctab) */
    memset(&ring, 0, sizeof ring);
    struct upostbuf b = { (u32)&ring, sizeof ring, sport };
    int r = sys_post(POST_BUF, myport, &b);
    if (r < 0)
        return r;
    struct dpyhello h;
    memset(&h, 0, sizeof h);
    h.size = sizeof h;
    h.version = DPY_VERSION;
    strncpy(h.name, name ? name : "", DPY_NAME - 1);
    h.ring = (u32)&ring;
    h.ringsize = sizeof ring;
    h.port = myport;
    r = dpy_call(DPY_HELLO, (u32)&h, 0, 0, 0);
    if (r < 0) {
        sport = -1;
        return r;
    }
    dpy_w = h.width;
    dpy_h = h.height;
    dpy_depth = h.depth;
    dpy_scale = h.scale ? h.scale : 2;  /* (D66; an older server: 1x) */
    return 0;
}

void dpy_close(void)
{
    dpy_flush();
    dpy_call(DPY_BYE, 0, 0, 0, 0);
    sport = -1;
}

int dpy_newwin(struct dpywin *d)
{
    dpy_flush();
    d->size = sizeof *d;
    return dpy_call(DPY_WIN_NEW, (u32)d, 0, 0, 0);
}
int dpy_window(int kind, const char *title, int x, int y, int w, int h, int flags)
{
    struct dpywin d;
    memset(&d, 0, sizeof d);
    d.kind = (unsigned short)kind;
    d.flags = (unsigned short)flags;
    d.x = (short)x; d.y = (short)y; d.w = (unsigned short)w; d.h = (unsigned short)h;
    strncpy(d.title, title ? title : "", DPY_TITLE - 1);
    return dpy_newwin(&d);
}
int dpy_title(int win, const char *t) { return dpy_call(DPY_WIN_SET, (u32)win, WS_TITLE, (u32)t, 0); }
int dpy_resize(int win, int w, int h) { return dpy_call(DPY_WIN_SET, (u32)win, WS_SIZE, (u32)w << 16 | (u32)h, 0); }
int dpy_menu(int win, const char *t, int n) { return dpy_call(DPY_MENU, (u32)win, (u32)t, (u32)n, 0); }
int dpy_destroy(int win)
{
    if (win == qwin)
        dpy_flush();
    return dpy_call(DPY_WIN_CLOSE, (u32)win, 0, 0, 0);
}
int dpy_info(int win, struct dpyinfo *i)
{
    i->size = sizeof *i;
    return dpy_call(DPY_WIN_INFO, (u32)win, (u32)i, 0, 0);
}

int dpy_flush(void)
{
    int r = 0;
    if (nq) {
        struct umsg m;
        memset(&m, 0, sizeof m);
        m.type = DPY_DRAW;
        m.a[0] = (u32)qwin; m.a[1] = (u32)q; m.a[2] = nq * 2;
        r = sport < 0 ? -ENOTCONN : sys_call(sport, &m);
        nq = 0;
    }
    if (!r && qerr)
        r = -EINVAL;
    qerr = 0;
    return r;
}
/* room for an order of n words in the queue for window win (sent first when it is another window's or full) */
static unsigned short *order(int win, int op, unsigned n)
{
    if (n > QWORDS || n > 255) {
        qerr = 1;
        return 0;
    }
    if (win != qwin && nq)
        dpy_flush();
    if (nq + n > qcap && qcap < qmax) { /* (D70 29: one change one batch: the queue grows, never past qmax) */
        unsigned nc = qcap * 2 > qmax ? qmax : qcap * 2;
        unsigned short *p = malloc(nc * 2);
        if (p) {
            memcpy(p, q, nq * 2);
            if (q != q0)
                free(q);
            q = p;
            qcap = nc;
        }
    }
    if (nq + n > qcap)
        dpy_flush();
    qwin = win;
    unsigned short *o = &q[nq];
    o[0] = (unsigned short)(op << 8 | n);
    nq += n;
    return o + 1;
}
/* D70 29: a change's batch may grow to bytes (2048-65536; the queue sent when full, as before, past it) */
void dpy_batch(unsigned bytes)
{
    unsigned w = bytes / 2;
    qmax = w < QWORDS ? QWORDS : w > QMAX ? QMAX : w;
}
/* D70 29: every clip of win's from now on within this rectangle (w <= 0: none): a part of a window drawn again with
 * the program's own drawing, its clips kept inside it */
void dpy_clip_base(int win, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        if (bwin == win || win < 0) {
            int b = bwin;
            bwin = -1;
            if (b >= 0)
                dpy_clip(b, 0, 0, 0, 0);
        }
        return;
    }
    bwin = win;
    bx0 = (short)x, by0 = (short)y, bx1 = (short)(x + w), by1 = (short)(y + h);
    dpy_clip(win, 0, 0, 0, 0);
}
void dpy_clip(int win, int x, int y, int w, int h)
{
    if (win == bwin) {                  /* (within the base: none is the base, an empty one clips everything) */
        int x0 = w <= 0 || h <= 0 || x < bx0 ? bx0 : x, y0 = w <= 0 || h <= 0 || y < by0 ? by0 : y;
        int x1 = w <= 0 || h <= 0 || x + w > bx1 ? bx1 : x + w, y1 = w <= 0 || h <= 0 || y + h > by1 ? by1 : y + h;
        if (x1 <= x0 || y1 <= y0)
            x0 = y0 = -2, x1 = y1 = -1;
        x = x0, y = y0, w = x1 - x0, h = y1 - y0;
    }
    unsigned short *o = order(win, O_CLIP, 5);
    if (o) { o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)w; o[3] = (unsigned short)h; }
}
void dpy_fill(int win, int x, int y, int w, int h, int pen)
{
    unsigned short *o = order(win, O_FILL, 6);
    if (o) { o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)w; o[3] = (unsigned short)h;
             o[4] = (unsigned short)pen; }
}
void dpy_xor(int win, int x, int y, int w, int h)
{
    unsigned short *o = order(win, O_XLINE, 5);
    if (o) { o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)w; o[3] = (unsigned short)h; }
}
/* the next code point of n bytes of UTF-8 (displayd's rule: a broken sequence is its first byte, as Latin-1) */
static unsigned next_cp(const unsigned char *s, int n, int *i)
{
    unsigned cp = s[*i];
    int k = cp < 0x80 ? 1 : cp >= 0xC2 && cp <= 0xDF ? 2 : cp >= 0xE0 && cp <= 0xEF ? 3 : cp >= 0xF0 && cp <= 0xF4 ? 4 : 1;
    if (k > 1 && *i + k <= n) {
        for (int j = 1; j < k; j++)
            if ((s[*i + j] & 0xC0) != 0x80)
                k = 1;
        if (k > 1) {
            cp &= 0x7Fu >> k;
            for (int j = 1; j < k; j++)
                cp = cp << 6 | (s[*i + j] & 0x3F);
        }
    } else
        k = 1;
    *i += k;
    return cp;
}
int dpy_textw(const struct dpyfont *f, const char *s, int n)
{
    int w = 0;
    for (int i = 0; i < n;) {
        unsigned cp = next_cp((const unsigned char *)s, n, &i);
        w += !f ? 8 : cp < 256 ? f->adv[cp] : f->other;
    }
    return w;
}
int dpy_font(int font, struct dpyfont *f)
{
    memset(f, 0, sizeof *f);
    f->size = sizeof *f;
    int r = dpy_call(DPY_FONT_INFO, (u32)font, (u32)f, 0, 0);
    if (r < 0) {                        /* an older server: the 8 x 8 */
        f->id = 0; f->height = 8; f->baseline = 6; f->xsize = 8; f->flags = DPYFF_BUILTIN; f->other = 8;
        memset(f->adv, 8, sizeof f->adv);
    }
    return r;
}
/* the server's range for an order's place (win.c s16ok): a text's pieces outside it are not sent (a long line of an
 * editor scrolled sideways, or running far past the window's right: found on the PiStorm 2026-12-22, where one such
 * piece made the server refuse the rest of the batch and most of a window stayed undrawn) */
#define TEXT_XMIN (-2048)
#define TEXT_XMAX 4095
void dpy_textf(int win, const struct dpyfont *f, int x, int y, int fg, int bg, int attr, const char *s, int n)
{
    while (n > 0) {
        if (x > TEXT_XMAX)              /* (the server refuses a place past its range, and every order after it) */
            return;
        int k = n > (x < TEXT_XMIN ? 16 : 200) ? (x < TEXT_XMIN ? 16 : 200) : n;  /* an order: at most 255 words */
        if (k < n)                      /* never inside a UTF-8 character */
            while (k > 1 && ((unsigned char)s[k] & 0xC0) == 0x80)
                k--;
        if (x >= TEXT_XMIN) {           /* (far left of any window: only its width counted, in short steps) */
            unsigned short *o = order(win, O_TEXT, (unsigned)(7 + (k + 1) / 2));
            if (!o)
                return;
            o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)(f ? f->id : 0);
            o[3] = (unsigned short)(fg | bg << 8); o[4] = (unsigned short)attr; o[5] = (unsigned short)k;
            memcpy(&o[6], s, (u32)k);
        }
        x += dpy_textw(f, s, k);
        s += k;
        n -= k;
    }
}
void dpy_text(int win, int x, int y, int fg, int bg, int attr, const char *s, int n)
{
    dpy_textf(win, 0, x, y, fg, bg, attr, s, n);
}
void dpy_copy(int win, int sx, int sy, int w, int h, int dx, int dy)
{
    unsigned short *o = order(win, O_COPY, 7);
    if (o) { o[0] = (unsigned short)sx; o[1] = (unsigned short)sy; o[2] = (unsigned short)w; o[3] = (unsigned short)h;
             o[4] = (unsigned short)dx; o[5] = (unsigned short)dy; }
}
void dpy_image(int win, int id, int sx, int sy, int w, int h, int dx, int dy)
{
    unsigned short *o = order(win, O_IMAGE, 8);
    if (o) { o[0] = (unsigned short)id; o[1] = (unsigned short)sx; o[2] = (unsigned short)sy; o[3] = (unsigned short)w;
             o[4] = (unsigned short)h; o[5] = (unsigned short)dx; o[6] = (unsigned short)dy; }
}

int dpy_image_new(int w, int h, int depth, int flags, const void *planes)
{
    struct dpyimage d = { sizeof d, (unsigned short)w, (unsigned short)h, (unsigned short)depth,
                          (unsigned short)flags, (u32)planes };
    return dpy_call(DPY_IMAGE, (u32)&d, 0, 0, 0);
}
/* what is drawn with a picture or a font may still wait in the buffer: sent first, else its number may be another's by
 * the time the server draws it (2026-12-26: a title in zenith-write drawn in the italic font loaded after it) */
int dpy_image_free(int id) { if (nq) dpy_flush(); return dpy_call(DPY_IMAGE_FREE, (u32)id, 0, 0, 0); }

/* ---- D70 (docs/d70-zenith.md 4.5): Zenith's server; on an older server or the base one the requests answer an error
 * and the orders are skipped (ask dpy_caps first) ---- */
int dpy_caps(struct dpycaps *c)
{
    memset(c, 0, sizeof *c);
    c->size = sizeof *c;
    int r = dpy_call(DPY_CAPS, (u32)c, 0, 0, 0);
    if (r < 0)
        memset(c, 0, sizeof *c);        /* no RGB, no fonts: the classic look */
    return r;
}
int dpy_fontload(const char *name, int size, int flags, struct dpyfont *f)
{
    int r = dpy_call(DPY_FONT, (u32)name, (u32)size, (u32)(flags | DPYFN_LOAD), 0);
    if (r < 0 || (r >> 16) < 2)
        return r < 0 ? r : -ENOSYS;     /* (an older server answers the 8 x 8: no table) */
    if (f && dpy_font(r >> 16, f) < 0) {
        dpy_call(DPY_FONT_FREE, (u32)(r >> 16), 0, 0, 0);     /* (not kept held without its metrics) */
        return -EINVAL;
    }
    return r >> 16;
}
int dpy_fontfree(int id) { if (nq) dpy_flush(); return dpy_call(DPY_FONT_FREE, (u32)id, 0, 0, 0); }
int dpy_rtextw(int font, const char *s, int n) { return dpy_call(DPY_TEXTW, (u32)font, (u32)s, (u32)n, 0); }
void dpy_rfill(int win, int x, int y, int w, int h, unsigned argb)
{
    unsigned short *o = order(win, O_RFILL, 7);
    if (o) { o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)w; o[3] = (unsigned short)h;
             o[4] = (unsigned short)(argb >> 16); o[5] = (unsigned short)argb; }
}
void dpy_rtext(int win, const struct dpyfont *f, int x, int y, unsigned fg, unsigned bg, int attr, const char *s, int n)
{
    while (n > 0) {
        if (x > TEXT_XMAX)              /* (as dpy_textf: past the server's range nothing more is sent) */
            return;
        int k = n > (x < TEXT_XMIN ? 16 : 200) ? (x < TEXT_XMIN ? 16 : 200) : n;  /* an order: at most 255 words */
        if (k < n)
            while (k > 1 && ((unsigned char)s[k] & 0xC0) == 0x80)
                k--;
        if (x >= TEXT_XMIN) {
            unsigned short *o = order(win, O_RTEXT, (unsigned)(10 + (k + 1) / 2));
            if (!o)
                return;
            o[0] = (unsigned short)x; o[1] = (unsigned short)y; o[2] = (unsigned short)(f ? f->id : 0);
            o[3] = (unsigned short)(fg >> 16); o[4] = (unsigned short)fg; o[5] = (unsigned short)(bg >> 16);
            o[6] = (unsigned short)bg; o[7] = (unsigned short)attr; o[8] = (unsigned short)k;
            memcpy(&o[9], s, (u32)k);
        }
        if (k < n)                      /* the next piece's place: a smooth font's widths past 255 are the server's */
            x += f && (f->flags & DPYFF_SMOOTH) ? dpy_rtextw(f->id, s, k) : dpy_textw(f, s, k);
        s += k;
        n -= k;
    }
}
void dpy_rimage(int win, int id, int sx, int sy, int w, int h, int dx, int dy, int alpha)
{
    unsigned short *o = order(win, O_RIMAGE, 9);
    if (o) { o[0] = (unsigned short)id; o[1] = (unsigned short)sx; o[2] = (unsigned short)sy; o[3] = (unsigned short)w;
             o[4] = (unsigned short)h; o[5] = (unsigned short)dx; o[6] = (unsigned short)dy; o[7] = (unsigned short)alpha; }
}
int dpy_image_argb(int w, int h, const unsigned *argb)
{
    return dpy_image_new(w, h, 32, IMG_ARGB, argb);
}
/* D70 stages 4-5 (DPYCAP_SHARED): nine-part pictures, shared images, the manager's frames and pointer */
void dpy_nine(int win, int id, int l, int t, int r, int b, int x, int y, int w, int h, int alpha)
{
    unsigned short *o = order(win, O_NINE, 11);
    if (o) { o[0] = (unsigned short)id; o[1] = (unsigned short)l; o[2] = (unsigned short)t; o[3] = (unsigned short)r;
             o[4] = (unsigned short)b; o[5] = (unsigned short)x; o[6] = (unsigned short)y; o[7] = (unsigned short)w;
             o[8] = (unsigned short)h; o[9] = (unsigned short)alpha; }
}
static int namecall(int type, int id, const char *name)
{
    char nm[DPYIMG_NAME];               /* (the server reads the name's room whole) */
    memset(nm, 0, sizeof nm);
    for (int i = 0; i < DPYIMG_NAME - 1 && name[i]; i++)
        nm[i] = name[i];
    if (strlen(name) >= DPYIMG_NAME)
        return -EINVAL;
    return dpy_call(type, type == DPY_IMAGE_NAME ? (u32)id : (u32)nm, type == DPY_IMAGE_NAME ? (u32)nm : 0, 0, 0);
}
int dpy_image_name(int id, const char *name) { return namecall(DPY_IMAGE_NAME, id, name); }
int dpy_image_find(const char *name) { return namecall(DPY_IMAGE_FIND, 0, name); }
int dpy_clip_set(const char *type, const void *data, unsigned n)
{
    struct dpyclip c;
    if (strlen(type) >= sizeof c.type)
        return -EINVAL;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    strcpy(c.type, type);
    c.data = (unsigned)data;
    c.len = n;
    return dpy_call(DPY_CLIP, CLIP_SET, (unsigned)&c, 0, 0);
}
int dpy_clip_get(char *type16, void *buf, unsigned room, unsigned *len)
{
    struct dpyclip c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    c.data = (unsigned)buf;
    c.len = room;
    int r = dpy_call(DPY_CLIP, CLIP_GET, (unsigned)&c, 0, 0);
    if (r >= 0) {
        if (type16)
            memcpy(type16, c.type, 16);
        if (len)
            *len = c.len;
    }
    return r;
}
int dpy_style2(const struct dpystyle2 *s) { return dpy_call(DPY_WM_STYLE2, (u32)s, 0, 0, 0); }
int dpy_pixels(int win, const unsigned char *px, int bpr, int w, int h, const unsigned *pal, int x, int y, int scale)
{
    struct dpypixels q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.format = PIXF_PAL8;
    q.scale = (unsigned char)scale;
    q.data = (u32)px;
    q.pal = (u32)pal;
    q.bpr = (unsigned short)bpr;
    q.w = (unsigned short)w;
    q.h = (unsigned short)h;
    q.dx = (short)x;
    q.dy = (short)y;
    dpy_flush();                        /* (the orders before it drawn first: a frame's bars, the window's parts) */
    return dpy_call(DPY_PIXELS, (u32)win, (u32)&q, 0, 0);
}
int dpy_pointer2(int id, int hx, int hy) { return dpy_call(DPY_POINTER2, (u32)id, (u32)(hx << 8 | hy), 0, 0); }
int dpy_palette(unsigned short *pal, int n) { return dpy_call(DPY_PALETTE, (u32)pal, (u32)n, 0, 0); }

int dpy_port(void) { return myport; }
int dpy_lost(void)
{
    int l = lost || (ring.h.flags & DPYR_LOST);
    lost = 0;
    ring.h.flags &= ~(unsigned)DPYR_LOST;
    return l;
}
int dpy_next(struct dpyev *e, int ticks)
{
    dpy_flush();
    for (;;) {
        volatile struct dpyring *h = &ring.h;
        if (h->tail != h->head) {
            unsigned n = h->nrec ? h->nrec : RECS;
            *e = ring.r[h->tail % n];
            h->tail++;
            if (e->type == EV_SCREEN) {         /* a new mode (DPY_MODE): dpy_w, dpy_h follow it */
                dpy_w = e->w;
                dpy_h = e->h;
                if (e->x > 0)               /* D62: the depth (an older server: 0) */
                    dpy_depth = (unsigned short)e->x;
                if (e->y > 0)               /* D66: the scale (an older server: 0) */
                    dpy_scale = (unsigned short)e->y;
            }
            if (h->flags & DPYR_LOST)
                lost = 1;
            return 1;
        }
        if (!ticks)
            return 0;
        struct pollfd p = { myport, POLLPORT | POLLRDBAND, 0 };
        int r = sys_evwait(&p, 1, ticks);
        if (r < 0)
            return r;
        if (r == 0 && ticks > 0)
            return 0;
    }
}

int dpy_mode(int mode) { return dpy_call(DPY_MODE, (unsigned)mode, 0, 0, 0); }
int dpy_mode2(int mode, int depth) { return dpy_call(DPY_MODE, (unsigned)mode, (unsigned)depth, 0, 0); }
int dpy_card(struct dpycard *c, int set) { return dpy_call(DPY_CARD, (unsigned)c, set ? DPYC_SET : DPYC_GET, 0, 0); }
int dpy_scaleset(int q) { return dpy_call(DPY_SCALE, (unsigned)q, 0, 0, 0); }
int dpy_fontset(const char *name, int size)    /* name: DPY_FONTNAME bytes of the caller's (the server reads them all) */
{
    return dpy_call(DPY_FONT_SET, name && *name ? (unsigned)name : 0, (unsigned)size, 0, 0);
}

/* DESIGN D55: a screen of its own */
int dpy_screen(struct dpyscr *s)
{
    s->size = DPYSCR_FIRST;
    return dpy_call(DPY_SCREEN, (unsigned)s, 0, 0, 0);
}
int dpy_scr_set(int what, unsigned a1, unsigned a2, int *bad)
{
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_SCR_SET;
    m.a[0] = (unsigned)what; m.a[1] = a1; m.a[2] = a2; m.a[3] = ~0u;
    if (sport < 0)
        return -ENOTCONN;
    int r = sys_call(sport, &m);
    if (bad)
        *bad = r == -EINVAL ? (int)m.a[3] : -1;
    return r;
}
int dpy_scr_close(void) { return dpy_call(DPY_SCR_CLOSE, 0, 0, 0, 0); }
int dpy_vwait(unsigned n) { return sys_vblank(n & 0x7FFFFFFFu); }
int dpy_vcount(void) { return sys_vblank(CONV_ASK); }
