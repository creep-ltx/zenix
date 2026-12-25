/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-shot: Zenith's screenshots (DESIGN D71 4.3 and 6, docs/d71-zenith-tools.md; docs/man/zenith-shot.txt). The
 * window chooses what (the screen, a window, a region dragged out) and a delay; after the shot it shows the picture
 * with its name, and saves it as PNG in ~/Pictures, copies it, opens it in zenith-view. From the desktop's keys:
 * -s the screen at once (saved, a small window says where for a few seconds), -w the focused window, -r a region.
 * The pixels come from the display server's remote path, which answers the desktop's own user (DESIGN D72 5, D74 2);
 * the PNG is pngw.c's. */
#include "zx.h"
#include "pngw.h"
#include "../keys.h"
#include <stdarg.h>

static const char USAGE[] = "usage: zenith-shot [-v] [-s | -w | -r] [-d SECONDS] [-o FILE] [-at X Y]\n"
                            "       zenith-shot -K\n";

/* ================================================================ the picture */
static u32 *px;                         /* the shot: rows of 0x00RRGGBB */
static int pw, ph;
static int scr_w, scr_h;
static char saved[ZPATH_MAX];           /* where it was saved ("" not yet) */
static char why[160];
static u32 toast_until;                 /* the note after a shot goes at this tick */

/* the screen and its windows, and the pixels: the display server's DPY_REMOTE, which displayd-zenith answers for the
 * desktop session's own user (DESIGN D72 5; before D74 a set-user-id helper asked it as root) */
struct win { int id, kind, state, x, y, w, h, pid; char title[40]; };
static struct win wins[32];
static int nwins, focus_id;
static int dport = -1;
static int rcall(u32 op, u32 a1, u32 a2)
{
    if (dport < 0 && (dport = sys_port_find(DPY_PORTNAME)) < 0)
        return -ENOENT;
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_REMOTE;
    m.a[0] = op; m.a[1] = a1; m.a[2] = a2;
    return sys_call(dport, &m);
}
static int helper_info(void)
{
    struct dpyrinfo in;
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    nwins = 0;
    int r = rcall(RM_INFO, (u32)&in, 0);
    if (r < 0) {
        snprintf(why, sizeof why, "%s", r == -EPERM || r == -EACCES ? "not your desktop: only its user (or root) takes "
                 "pictures of it" : r == -ENOTCONN || r == -ENOSYS || r == -EINVAL ? "the display server is too old (no "
                 "screen reads for the desktop's user)" : "the display server did not answer");
        return -1;
    }
    if (!(in.flags & RMI_SHOWN) || !in.wm) { snprintf(why, sizeof why, "the desktop is not shown"); return -1; }
    if (in.flags & RMI_SCREEN) { snprintf(why, sizeof why, "a program's own screen is in front"); return -1; }
    scr_w = in.w;
    scr_h = in.h;
    focus_id = (int)in.focus;
    static struct dpyrwin w[32];
    int n = rcall(RM_WINS, (u32)w, 32);
    for (int i = 0; i < n && i < 32; i++) {
        struct win *o = &wins[nwins++];
        o->id = (int)w[i].id; o->kind = w[i].kind; o->state = w[i].state; o->x = w[i].fx; o->y = w[i].fy;
        o->w = (int)w[i].fw; o->h = (int)w[i].fh; o->pid = w[i].pid;
        w[i].title[39] = 0;
        snprintf(o->title, sizeof o->title, "%s", w[i].title);
    }
    return scr_w > 0 ? 0 : -1;
}
/* the rectangle's rows from the server, each handed to row() as it comes (DPYR_PIXMAX bytes a request) -> 0, -1 (why) */
static int grab_rows(int x, int y, int w, int h, void (*row)(void *ctx, int y, const u32 *px), void *ctx)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > scr_w || y + h > scr_h) {
        snprintf(why, sizeof why, "the rectangle is not inside the screen");
        return -1;
    }
    int rows = DPYR_PIXMAX / 4 / w;
    if (rows < 1) { snprintf(why, sizeof why, "the rectangle is too wide"); return -1; }
    u32 *buf = malloc((u32)rows * (u32)w * 4);
    if (!buf) { snprintf(why, sizeof why, "out of memory"); return -1; }
    for (int yy = 0; yy < h; yy += rows) {
        int n = h - yy < rows ? h - yy : rows;
        struct dpyrpix p = { sizeof p, 0, (short)x, (short)(y + yy), (unsigned short)w, (unsigned short)n, (u32)buf,
                             (u32)rows * (u32)w * 4 };
        if (rcall(RM_PIXELS, (u32)&p, 0) < 0) {
            free(buf);
            snprintf(why, sizeof why, "the display server refused the pixels");
            return -1;
        }
        for (int k = 0; k < n; k++)
            row(ctx, yy + k, buf + (u32)k * (u32)w);
    }
    free(buf);
    return 0;
}
static void row_keep(void *ctx, int y, const u32 *r) { memcpy((u32 *)ctx + (u32)y * (u32)pw, r, (u32)pw * 4); }
static int helper_pixels(int x, int y, int w, int h)   /* the whole rectangle kept (px) */
{
    free(px);
    px = 0;
    u32 want = (u32)w * (u32)h * 4;
    u32 *b = malloc(want);              /* (once: 4 bytes a pixel, 1.9 MB at 800 x 600) */
    if (!b) {
        snprintf(why, sizeof why, "not enough memory for a picture of %d x %d (%u KB)", w, h, want >> 10);
        return -1;
    }
    pw = w;
    ph = h;
    if (grab_rows(x, y, w, h, row_keep, b) < 0) { free(b); return -1; }
    px = b;
    return 0;
}
/* ---- the PNG: to a file, or into memory (the clipboard) ---- */
static int fd_out(void *ctx, const void *p, unsigned n) { return sys_write(*(int *)ctx, p, n) == (int)n ? 0 : -1; }
struct mem { char *b; u32 n, cap; };
static int mem_out(void *ctx, const void *p, unsigned n)
{
    struct mem *m = ctx;
    if (m->n + n > m->cap) return -1;
    memcpy(m->b + m->n, p, n);
    m->n += n;
    return 0;
}
static int png_write(int (*out)(void *, const void *, unsigned), void *ctx)
{
    struct pngw w;
    int r = pngw_open(&w, pw, ph, out, ctx);
    for (int y = 0; !r && y < ph; y++)
        r = pngw_row(&w, px + (u32)y * (u32)pw);
    if (r) { pngw_free(&w); return r; }
    return pngw_close(&w);
}

/* ---- the whole screen straight into a PNG file, a thumbnail on the way (no picture kept: -s) ---- */
static u32 *thumb;
static int thw, thh, thy;
static struct pngw sw;
static int sw_err;
static u32 sw_ticks;                    /* (the time in the PNG writer: -v says it) */
static void row_save(void *ctx, int y, const u32 *r)
{
    (void)ctx;
    u32 t0 = sys_hrtime();
    if (!sw_err) sw_err = pngw_row(&sw, r);
    sw_ticks += sys_hrtime() - t0;
    if (thumb) {
        while (thy < thh && thy * scr_h / thh <= y) {   /* (the rows this one stands for: nearest) */
            for (int x = 0; x < thw; x++) thumb[(u32)thy * (u32)thw + (u32)x] = 0xFF000000u | r[(u32)x * (u32)scr_w / (u32)thw];
            thy++;
        }
    }
}
static int save_stream(const char *path, int tw)
{
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) { snprintf(why, sizeof why, "%s: %s", path, zstrerror(fd) ? zstrerror(fd) : "cannot be written"); return -1; }
    thw = tw;
    thh = tw * scr_h / scr_w;
    thy = 0;
    free(thumb);
    thumb = thw > 0 && thh > 0 ? malloc((u32)thw * (u32)thh * 4) : 0;
    sw_err = pngw_open(&sw, scr_w, scr_h, fd_out, &fd);
    int r = sw_err ? -1 : grab_rows(0, 0, scr_w, scr_h, row_save, 0);
    if (!sw_err && r == 0) sw_err = pngw_close(&sw);
    else pngw_free(&sw);
    sys_close(fd);
    if (r < 0 || sw_err) {
        if (r == 0) snprintf(why, sizeof why, "%s: cannot be written (is the disk full?)", path);
        sys_unlink(path);
        return -1;
    }
    pw = scr_w;
    ph = scr_h;
    return 0;
}

/* ================================================================ the window: the kit's classes, three of them
 * (D112 10.4 A): the start (what, the delay, Take screenshot), the shot (the bar, the picture, its name and the four
 * buttons) and the note after Amiga+Help (the picture small, where it went, Open and Copy). One is shown at a time, each
 * its own kit window at its own size, put where the last one was. */
enum { S_START, S_TAKEN, S_TOAST, S_REGION };
static int state, mode, delay_i, quit;  /* mode 0 screen, 1 window, 2 region; the delay's choice */
static const int delays[4] = { 0, 2, 5, 10 };
static const char *const modes[] = { "Screen", "Window", "Region" };
static const char *const delayn[] = { "No delay", "2 s", "5 s", "10 s" };
static struct zt_win *win;
static struct zt_w *r_start, *r_taken, *r_toast, *mode_seg, *delay_seg, *tip_l, *bar_s, *bar_t, *pv_t, *pv_n, *name_f,
                   *toast_l;
static char namebuf[64], toastname[80];
static int hid_x = -1, hid_y = -1;
static int prev_id;                     /* the preview's image in the server */
static int prev_iw, prev_ih, pvw, pvh;

static void info(int kind, const char *fmt, ...)
{
    static char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(state == S_START ? bar_s : bar_t, kind, msg, 0, 0, 0);
    zx_say_verbose("bar %s", msg);
}
static void preview_free(void)
{
    if (prev_id > 0) dpy_image_free(prev_id);
    prev_id = 0;
}
static void preview_make(void)          /* the shot reduced (a box filter) to fit the area, uploaded once */
{
    preview_free();
    if (!px && thumb) {                 /* (-s: the thumbnail made while saving) */
        int id = dpy_image_argb(thw, thh, thumb);
        if (id > 0) { prev_id = id; prev_iw = thw; prev_ih = thh; }
        return;
    }
    if (!px || pvw < 8 || pvh < 8) return;
    int w = pvw, h = (int)((long long)ph * w / pw);
    if (h > pvh) { h = pvh; w = (int)((long long)pw * h / ph); }
    if (w > pw) { w = pw; h = ph; }
    if (w < 1 || h < 1) return;
    u32 *o = malloc((u32)w * (u32)h * 4);
    if (!o) return;
    for (int y = 0; y < h; y++) {
        int y0 = (int)((long long)y * ph / h), y1 = (int)((long long)(y + 1) * ph / h);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < w; x++) {
            int x0 = (int)((long long)x * pw / w), x1 = (int)((long long)(x + 1) * pw / w);
            if (x1 <= x0) x1 = x0 + 1;
            u32 r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; yy += (y1 - y0 > 4 ? (y1 - y0) / 4 : 1))
                for (int xx = x0; xx < x1; xx += (x1 - x0 > 4 ? (x1 - x0) / 4 : 1)) {
                    u32 v = px[(u32)yy * (u32)pw + (u32)xx];
                    r += v >> 16 & 255; g += v >> 8 & 255; b += v & 255; n++;
                }
            o[(u32)y * (u32)w + (u32)x] = 0xFF000000u | (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
    int id = dpy_image_argb(w, h, o);
    free(o);
    if (id > 0) { prev_id = id; prev_iw = w; prev_ih = h; }
}
/* ---- the picture: inside its canvas (made again when the canvas outgrows it or it no longer fits) ---- */
static void paint_preview(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    int id = w->win->id;
    unsigned pb = zx_mix(C(ZC_WINDOW), C(ZC_TEXT), 24);
    zt_fill(id, x0, y0, ww, hh, pb);
    if (state == S_TAKEN && px && (!prev_id || prev_iw > w->w || prev_ih > w->h ||
                                   (prev_iw < w->w - 4 && prev_ih < w->h - 4))) {
        pvw = w->w;
        pvh = w->h;
        preview_make();
    }
    if (prev_id <= 0) return;
    int x = w->x + (w->w - prev_iw) / 2, y = w->y + (w->h - prev_ih) / 2;
    if (state == S_TOAST) x = w->x;
    dpy_rimage(id, prev_id, 0, 0, prev_iw, prev_ih, x, y, 255);
    unsigned c = C(ZC_BORDER);
    zt_fill(id, x - 1, y - 1, prev_iw + 2, 1, c);
    zt_fill(id, x - 1, y + prev_ih, prev_iw + 2, 1, c);
    zt_fill(id, x - 1, y, 1, prev_ih, c);
    zt_fill(id, x + prev_iw, y, 1, prev_ih, c);
}
static void on_menu(struct zt_win *w, int m, int item);
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void hide(void)                  /* the window gone (its place kept for the next) */
{
    if (!win) return;
    struct dpyinfo in;
    if (dpy_info(win->id, &in) == 0) { hid_x = in.x; hid_y = in.y; }
    zt_close(win);
    win = 0;
    dpy_flush();
}
static int show(int st, int w, int h)   /* the state's window -> 0, -1 */
{
    hide();
    state = st;
    struct zt_w *root = st == S_START ? r_start : st == S_TAKEN ? r_taken : r_toast;
    win = zt_window_at("Screenshot", root, hid_x, hid_y, w, h);
    if (!win) { quit = 1; return -1; }
    win->close = on_close;
    win->menu = on_menu;
    win->focus = st == S_TAKEN ? name_f : 0;
    if (st == S_TAKEN) zt_menu(win, "Screenshot\tSave\tCopy\tOpen\tNew\tQuit\n");
    return 0;
}
static void set_tip(void)
{
    zt_settext(tip_l, mode == 1 ? "The window with the keyboard when the delay ends." :
                      mode == 2 ? "Drag over the part you want; Esc cancels." : "Everything on the screen.");
}

/* ================================================================ taking it */
static char home_pics[ZPATH_MAX];
static void default_name(void)
{
    struct zdt t;
    zldate(sys_time(), &t);
    snprintf(namebuf, sizeof namebuf, "Screenshot %04d-%02d-%02d %02d.%02d.%02d.png", t.year, t.mon, t.day, t.hour,
             t.min, t.sec);
    name_f->len = (unsigned short)strlen(namebuf);
    name_f->cur = (unsigned short)(name_f->len - 4);   /* (the cursor before ".png") */
    name_f->top = 0;
}
static int region_pick(void);
static void wait_ticks(int t);
static void taken_size(int *w, int *h)
{
    *w = pw * 2 / 3 + 8 * U; *h = ph * 2 / 3 + zt_th.control + 12 * U;
    if (*w < 150 * U) *w = 150 * U;
    if (*w > dpy_w * 3 / 4) *w = dpy_w * 3 / 4;
    if (*h > dpy_h * 3 / 4) *h = dpy_h * 3 / 4;
    if (*h < 70 * U) *h = 70 * U;
}
static void taken(void)
{
    saved[0] = 0;
    default_name();
    zt_info(bar_t, 0, 0, 0, 0, 0);
    preview_free();
    int w, h;
    taken_size(&w, &h);
    show(S_TAKEN, w, h);
}
static void toast(void)
{
    const char *b = strrchr(saved, '/');
    snprintf(toastname, sizeof toastname, "%s", b ? b + 1 : saved);
    zt_settext(toast_l, toastname);
    toast_until = sys_ticks() + 400;
    preview_make();
}
static int shoot(int how)               /* 0 the screen, 1 the focused window, 2 a region -> 0, -1 (why) */
{
    u32 t0 = sys_hrtime();
    if (helper_info() < 0) return -1;
    if (how == 1) {
        struct win *f = 0;
        for (int i = 0; i < nwins; i++)
            if (wins[i].id == focus_id && wins[i].kind != WK_BAR && wins[i].kind != WK_DESKTOP) f = &wins[i];
        if (!f) { snprintf(why, sizeof why, "No window has the keyboard"); return -1; }
        int x = f->x, y = f->y, w = f->w, h = f->h;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > scr_w) w = scr_w - x;
        if (y + h > scr_h) h = scr_h - y;
        if (w <= 0 || h <= 0) { snprintf(why, sizeof why, "The window is off the screen"); return -1; }
        if (helper_pixels(x, y, w, h) < 0) return -1;
        zx_say_verbose("took the window \"%s\" %dx%d at %d,%d in %u ms", f->title, w, h, x, y, (sys_hrtime() - t0) / 709u);
        return 0;
    }
    if (how == 2) return region_pick();
    if (helper_pixels(0, 0, scr_w, scr_h) < 0) return -1;
    zx_say_verbose("took the screen %dx%d in %u ms", scr_w, scr_h, (sys_hrtime() - t0) / 709u);
    return 0;
}
static void wait_ticks(int t)           /* the display's events served while waiting (the desktop draws again) */
{
    u32 end = sys_ticks() + (u32)t;
    while ((int)(sys_ticks() - end) < 0)
        zt_step(5);
}
static void take(void)
{
    zx_setting_set("mode", mode == 1 ? "window" : mode == 2 ? "region" : "screen");
    char d[8];
    snprintf(d, sizeof d, "%d", delays[delay_i]);
    zx_setting_set("delay", d);
    hide();
    wait_ticks(delays[delay_i] * 100 + 60);  /* (and the screen without this window) */
    why[0] = 0;
    free(px);
    px = 0;
    if (shoot(mode) < 0 && mode == 0 && !strncmp(why, "not enough memory", 17)) {
        /* (too little memory to keep the picture: saved straight into its file instead, as Amiga+Help does) */
        default_name();
        char p[ZPATH_MAX];
        sys_mkdir(home_pics);
        snprintf(p, sizeof p, "%s/%s", home_pics, namebuf);
        if (save_stream(p, 24 * U) == 0) {
            snprintf(saved, sizeof saved, "%s", p);
            zx_say_verbose("saved %s straight into the file (too little memory to keep it)", p);
            toast();
            show(S_TOAST, 84 * U, 22 * U);
            return;
        }
    } else if (!why[0] || px) {
        taken();
        return;
    }
    show(S_START, 0, 0);
    info(ZTI_ERROR, "No screenshot: %s", why);
}

/* ---- the region: the screen as it was, dimmed, a rectangle dragged over it ---- */
static int region_win = -1, rx0, ry0, rx1, ry1, rdrag, rdone, rox, roy, rw, rh;
static int tiles[64], ntiles, tile_h = 32;
static void region_tile_area(int x, int y, int w, int h)   /* the dimmed screen again (window coordinates) */
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w <= 0 || h <= 0) return;
    int X = x + rox, Y = y + roy;       /* (the screen's) */
    for (int t = 0; t < ntiles; t++) {
        int ty = t * tile_h, th = ty + tile_h > scr_h ? scr_h - ty : tile_h;
        int y0 = Y > ty ? Y : ty, y1 = Y + h < ty + th ? Y + h : ty + th;
        if (y1 <= y0) continue;
        if (tiles[t] > 0) dpy_rimage(region_win, tiles[t], X, y0 - ty, w, y1 - y0, x, y0 - roy, 255);
        else zt_fill(region_win, x, y0 - roy, w, y1 - y0, 0x202020);
    }
}
static void region_outline(int on)
{
    int x = rx0 < rx1 ? rx0 : rx1, y = ry0 < ry1 ? ry0 : ry1, w = rx0 < rx1 ? rx1 - rx0 : rx0 - rx1,
        h = ry0 < ry1 ? ry1 - ry0 : ry0 - ry1;
    if (w < 1 || h < 1) return;
    if (!on) {
        region_tile_area(x - 1, y - 1, w + 2, 3);
        region_tile_area(x - 1, y + h - 2, w + 2, 3);
        region_tile_area(x - 1, y - 1, 3, h + 2);
        region_tile_area(x + w - 2, y - 1, 3, h + 2);
        region_tile_area(x, y + h + 2, 30 * U, zx_fh(ZF_SMALL) + 2 * U);
        return;
    }
    unsigned c = C(ZC_ACCENT);
    zt_fill(region_win, x, y, w, 2, c);
    zt_fill(region_win, x, y + h - 2, w, 2, c);
    zt_fill(region_win, x, y, 2, h, c);
    zt_fill(region_win, x + w - 2, y, 2, h, c);
    char s[24];
    snprintf(s, sizeof s, "%d x %d", w, h);
    int tw = zx_tw(ZF_SMALL, s) + 2 * U;
    zt_fill(region_win, x, y + h + 2, tw, zx_fh(ZF_SMALL) + U, c);
    zt_text(region_win, ZF_SMALL, x + U, y + h + 2, C(ZC_ACCENT_TEXT), (int)c, s, (int)strlen(s));
}
static int region_event(struct dpyev *e)
{
    if (e->win != (unsigned)region_win) return 0;
    switch (e->type) {
    case EV_EXPOSE: region_tile_area(e->x, e->y, e->w, e->h); region_outline(1); break;
    case EV_KEY: if (!(e->code & 0x80) && keys_code(e) == 27) rdone = -1; break;
    case EV_CLOSE: rdone = -1; break;
    case EV_BUTTON:
        if ((e->code & 0x7F) != 1) break;
        if (!(e->code & 0x80)) { rdrag = 1; region_outline(0); rx0 = rx1 = e->x; ry0 = ry1 = e->y; }
        else if (rdrag) { rdrag = 0; rx1 = e->x; ry1 = e->y; rdone = 1; }
        break;
    case EV_MOTION:
        if (rdrag) { region_outline(0); rx1 = e->x; ry1 = e->y; region_outline(1); }
        break;
    }
    return 1;
}
static u32 *strip;
static int strip_n;
static void row_tile(void *ctx, int y, const u32 *r)       /* a row of the screen, dimmed, into the strip */
{
    (void)ctx;
    for (int x = 0; x < scr_w; x++) strip[(u32)strip_n * (u32)scr_w + (u32)x] = 0xFF000000u | ((r[x] >> 1) & 0x7F7F7F);
    if (++strip_n == tile_h || y == scr_h - 1) {
        int id = ntiles < 64 ? dpy_image_argb(scr_w, strip_n, strip) : -1;
        if (ntiles < 64) tiles[ntiles++] = id > 0 ? id : 0;
        strip_n = 0;
    }
}
static int region_pick(void)
{
    /* the screen as it is, dimmed, as tiles in the server (the rows streamed: no picture kept here) */
    ntiles = strip_n = 0;
    strip = malloc((u32)scr_w * (u32)tile_h * 4);
    if (!strip) { snprintf(why, sizeof why, "out of memory"); return -1; }
    int r = grab_rows(0, 0, scr_w, scr_h, row_tile, 0);
    free(strip);
    strip = 0;
    if (r < 0) {
        for (int t = 0; t < ntiles; t++) if (tiles[t] > 0) dpy_image_free(tiles[t]);
        return -1;
    }
    /* the window over the screen below the panel; where the session puts it is read back (its inside's place) */
    region_win = dpy_window(WK_GUEST, "Screenshot region", 0, 0, scr_w, scr_h, WF_MOTION);
    if (region_win < 0) { snprintf(why, sizeof why, "the region's window was refused"); return -1; }
    struct dpyinfo in;
    dpy_info(region_win, &in);
    rox = in.ix; roy = in.iy; rw = in.w; rh = in.h;
    region_tile_area(0, 0, rw, rh);
    dpy_flush();
    int (*was)(struct dpyev *) = zt_event_hook;
    zt_event_hook = region_event;
    rdone = 0;
    rx0 = rx1 = ry0 = ry1 = 0;
    zx_say_verbose("region: drag over the screen (%dx%d at %d,%d)", rw, rh, rox, roy);
    while (!rdone && zt_step(5) >= 0) dpy_flush();
    zt_event_hook = was;
    for (int t = 0; t < ntiles; t++) if (tiles[t] > 0) dpy_image_free(tiles[t]);
    ntiles = 0;
    dpy_destroy(region_win);
    region_win = -1;
    dpy_flush();
    if (rdone < 0) { snprintf(why, sizeof why, "cancelled"); return -1; }
    int x = rx0 < rx1 ? rx0 : rx1, y = ry0 < ry1 ? ry0 : ry1, w = rx0 < rx1 ? rx1 - rx0 : rx0 - rx1,
        h = ry0 < ry1 ? ry1 - ry0 : ry0 - ry1;
    if (w < 2 || h < 2) { snprintf(why, sizeof why, "the region was empty"); return -1; }
    x += rox; y += roy;
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    wait_ticks(60);                     /* (the desktop drawn again where the window was, then the region taken) */
    if (helper_pixels(x, y, w, h) < 0) return -1;
    zx_say_verbose("region %dx%d at %d,%d", w, h, x, y);
    return 0;
}

/* ================================================================ the actions */
static int save(void)
{
    const char *n = namebuf;
    if (!*n) { info(ZTI_ERROR, "The picture needs a name"); return -1; }
    if (strchr(n, '/')) { info(ZTI_ERROR, "A name without a /"); return -1; }
    sys_mkdir(home_pics);
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/%s%s", home_pics, n, strlen(n) > 4 && !strcmp(n + strlen(n) - 4, ".png") ? "" : ".png");
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) { info(ZTI_ERROR, "%s: %s", p, zstrerror(fd) ? zstrerror(fd) : "cannot be written"); return -1; }
    u32 t0 = sys_hrtime();
    int r = png_write(fd_out, &fd);
    struct ustat st;
    sys_fstat(fd, &st);
    if (sys_close(fd) < 0 && !r) r = -EIO;
    if (r) {
        sys_unlink(p);
        info(ZTI_ERROR, "%s: %s", p, r == -ENOMEM ? "out of memory" : "cannot be written (is the disk full?)");
        return -1;
    }
    snprintf(saved, sizeof saved, "%s", p);
    zx_say_verbose("saved %s (%u bytes, %dx%d) in %u ms", p, st.size, pw, ph, (sys_hrtime() - t0) / 709u);
    info(ZTI_OK, "Saved in %s", home_pics);
    return 0;
}
static void copy(void)
{
    struct mem m = { malloc(DPY_CLIPMAX), 0, DPY_CLIPMAX };
    int r = m.b && px ? png_write(mem_out, &m) : -ENOMEM;
    if (!r) {
        r = dpy_clip_set("png", m.b, m.n);
        free(m.b);
        if (r >= 0) { zx_say_verbose("copied png %u bytes", m.n); info(ZTI_OK, "Copied the picture"); }
        else info(ZTI_ERROR, "Not copied: %s", zstrerror(r) ? zstrerror(r) : "the clipboard refused");
        return;
    }
    free(m.b);
    if (!saved[0] && save() < 0) return;     /* too large for the clipboard's 64 KB: its file's path instead */
    r = zx_copy(saved);
    zx_say_verbose("copied the path %s", saved);
    if (r >= 0 && state == S_TAKEN) info(ZTI_OK, "Copied the file's path: the picture is larger than the clipboard's 64 KB");
}
static void open_it(void)
{
    if (!saved[0] && save() < 0) return;
    char *av[] = { "/bin/zenith-view", saved, 0 };
    int pid = sys_spawn(av[0], av, 0);
    if (pid < 0) info(ZTI_ERROR, "zenith-view: %s", zstrerror(pid) ? zstrerror(pid) : "did not start");
}
static void again(void)
{
    preview_free();
    free(px);
    px = 0;
    zt_info(bar_s, 0, 0, 0, 0, 0);
    show(S_START, 96 * U, 62 * U);
}

/* ================================================================ keys, buttons, the menu */
enum { A_NONE, A_TAKE, A_SAVE, A_COPY, A_OPEN, A_NEW, A_SCREEN, A_WINDOW, A_REGION, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "take", "save", "copy", "open", "new", "screen", "window", "region",
                                          "quit", "cancel" };
static const char defaults[] =
    "# zenith-shot's keys (docs/man/zenith-shot.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# The desktop's keys that start it are the session's (~/.config/zenith/keys: <A-Help> run zenith-shot -s).\n[main]\n"
    "<Return> take\n<C-s> save\n<C-c> copy\n<C-o> open\n<C-n> new\n<F2> screen\n<F3> window\n<F4> region\n"
    "<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[32];
static struct keyset K = { actname, A_N, binds, 0, 32, "" };
static void act(int a)
{
    if (state == S_START) {
        if (a == A_TAKE) take();
        else if (a >= A_SCREEN && a <= A_REGION) { mode = a - A_SCREEN; zt_set(mode_seg, mode); set_tip(); }
        else if (a == A_QUIT || a == A_CANCEL) quit = 1;
        return;
    }
    switch (a) {
    case A_TAKE: case A_SAVE: if (state == S_TAKEN) save(); break;
    case A_COPY: copy(); break;
    case A_OPEN: open_it(); break;
    case A_NEW: again(); break;
    case A_QUIT: case A_CANCEL: quit = 1; break;
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    if (win->focus == bar_s || win->focus == bar_t) return 0;
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (state == S_TAKEN && win->focus != name_f) { win->focus = name_f; zt_draw(name_f); }   /* (typing: the name) */
    return 0;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[5] = { A_SAVE, A_COPY, A_OPEN, A_NEW, A_QUIT };
    if (m == 0 && item >= 0 && item < 5) act(map[item]);
}
static void mode_changed(struct zt_w *w) { mode = w->value; set_tip(); }
static void delay_changed(struct zt_w *w) { delay_i = w->value; }
static void b_take(struct zt_w *w) { (void)w; act(A_TAKE); }
static void b_new(struct zt_w *w) { (void)w; act(A_NEW); }
static void b_open(struct zt_w *w) { (void)w; toast_until = 0; act(A_OPEN); if (state == S_TOAST) quit = 1; }
static void b_copy(struct zt_w *w) { (void)w; toast_until = 0; act(A_COPY); }
static void b_save(struct zt_w *w) { (void)w; act(A_SAVE); }
static int toast_hook(struct dpyev *e)  /* (the pointer on the note keeps it) */
{
    if (state == S_TOAST && toast_until && win && e->type == EV_MOTION && e->win == (unsigned)win->id)
        toast_until = sys_ticks() + 400;
    return keyhook(e);
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "png-level")) { int l = atoi(v); pngw_level = l < 0 ? 0 : l > 2 ? 2 : l; }   /* D71 12.1 */
    if (!strcmp(k, "mode")) mode = !strcmp(v, "window") ? 1 : !strcmp(v, "region") ? 2 : 0;
    else if (!strcmp(k, "delay")) { int d = atoi(v); delay_i = d >= 10 ? 3 : d >= 5 ? 2 : d >= 2 ? 1 : 0; }
}
static void build(void)
{
    struct zt_w *b, *r;
    r_start = zt_vbox();
    bar_s = zt_add(r_start, zt_infobar());
    zt_add(r_start, zt_head("Take a picture of"));
    mode_seg = zt_add(r_start, zt_segment(modes, 3, mode, mode_changed));
    zt_add(r_start, zt_head("After"));
    delay_seg = zt_add(r_start, zt_segment(delayn, 4, delay_i, delay_changed));
    tip_l = zt_add(r_start, zt_label(""));
    tip_l->flags |= ZWF_SMALL | ZWF_DIM;
    set_tip();
    zt_add(r_start, zt_space());
    r = zt_add(r_start, zt_hbox());
    r->flags |= ZWF_FILL;
    b = zt_add(r, zt_label("Amiga+Help: the screen at once"));
    b->flags |= ZWF_SMALL | ZWF_DIM | ZWF_GROW;
    b = zt_add(r, zt_button("Take screenshot", b_take));
    b->flags |= ZWF_DEFAULT;

    r_taken = zt_vbox();
    bar_t = zt_add(r_taken, zt_infobar());
    pv_t = zt_add(r_taken, zt_canvas(0, 0, paint_preview, 0));
    pv_t->flags = ZWF_GROW | ZWF_FILL;
    r = zt_add(r_taken, zt_hbox());
    r->flags |= ZWF_FILL;
    name_f = zt_add(r, zt_field(namebuf, sizeof namebuf, 0));
    name_f->flags |= ZWF_GROW;
    zt_add(r, zt_button("New", b_new));
    zt_add(r, zt_button("Open", b_open));
    zt_add(r, zt_button("Copy", b_copy));
    b = zt_add(r, zt_button("Save", b_save));
    b->flags |= ZWF_DEFAULT;

    r_toast = zt_hbox();
    pv_n = zt_add(r_toast, zt_canvas(24 * U, 0, paint_preview, 0));
    pv_n->flags = ZWF_FILL;
    struct zt_w *v = zt_add(r_toast, zt_vbox());
    v->flags |= ZWF_GROW | ZWF_FILL;
    zt_add(v, zt_head("Screenshot saved"));
    toast_l = zt_add(v, zt_label(""));
    toast_l->flags |= ZWF_SMALL | ZWF_DIM;
    zt_add(v, zt_space());
    r = zt_add(v, zt_hbox());
    zt_add(r, zt_space());
    zt_add(r, zt_button("Open", b_open));
    zt_add(r, zt_button("Copy", b_copy));
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, now = -1, dsec = -1;
    const char *outp = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-s")) now = 0;
        else if (!strcmp(argv[a], "-w")) now = 1;
        else if (!strcmp(argv[a], "-r")) now = 2;
        else if (!strcmp(argv[a], "-d") && a + 1 < argc) dsec = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-o") && a + 1 < argc) outp = argv[++a];
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc || dsec > 3600)
        zusage(USAGE);
    const char *h = getenv("HOME");
    snprintf(home_pics, sizeof home_pics, "%s/Pictures", h && strcmp(h, "/") ? h : "");
    u32 t0 = sys_hrtime();
    if (zt_open("zenith-shot") < 0) { dprintf(2, "zenith-shot: %s\n", zwhy("no desktop")); return 1; }
    U = zt_th.unit > 0 ? zt_th.unit : 4;
    int ww = 96 * U, wh = 62 * U, st = S_START;
    zx_kit_app("zenith-shot", setting, &ww, &wh);   /* (no size kept: each kind of window has its own) */
    ww = 96 * U; wh = 62 * U;
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-shot") && zx_verbose)
        dprintf(1, "zenith-shot: wrote ~/.config/zenith-shot/keys\n");
    if (K.bad[0]) dprintf(2, "zenith-shot: %s\n", K.bad);
    build();
    if (now >= 0) {                     /* from the desktop's key: the shot first, the window after it */
        if (dsec > 0) wait_ticks(dsec * 100);
        if (now == 0) {                 /* the screen: straight into the file (no picture kept), a note for 4 s */
            if (helper_info() < 0) { dprintf(2, "zenith-shot: %s\n", why); zt_end(); return 1; }
            default_name();
            char p[ZPATH_MAX];
            if (outp) snprintf(p, sizeof p, "%s", outp);
            else { sys_mkdir(home_pics); snprintf(p, sizeof p, "%s/%s", home_pics, namebuf); }
            u32 t1 = sys_hrtime();
            if (save_stream(p, outp ? 0 : 24 * U) < 0) { dprintf(2, "zenith-shot: %s\n", why); zt_end(); return 1; }
            struct ustat sst;
            sys_stat(p, &sst);
            zx_say_verbose("took the screen %dx%d", scr_w, scr_h);
            zx_say_verbose("saved %s (%u bytes, %dx%d) in %u ms, %u ms of it making the PNG", p, sst.size, scr_w, scr_h,
                           (sys_hrtime() - t1) / 709u, sw_ticks / 709u);
            if (outp) { zt_end(); return 0; }
            snprintf(saved, sizeof saved, "%s", p);
            st = S_TOAST;
            ww = 84 * U; wh = 22 * U;
            hid_x = dpy_w - ww - 6 * U;
            hid_y = 10 * U;
            toast();
        } else {
            if (shoot(now) < 0) { dprintf(2, "zenith-shot: %s\n", why); zt_end(); return 1; }
            if (outp) {                 /* -o FILE: saved there, no window */
                int fd = sys_open(outp, O_WRONLY | O_CREAT | O_TRUNC);
                int e = fd < 0 ? fd : png_write(fd_out, &fd);
                if (fd >= 0) sys_close(fd);
                if (e) { dprintf(2, "zenith-shot: %s: %s\n", outp, zstrerror(e) ? zstrerror(e) : "cannot be written"); zt_end(); return 1; }
                zx_say_verbose("saved %s", outp);
                zt_end();
                return 0;
            }
            default_name();
            st = S_TAKEN;
            taken_size(&ww, &wh);
        }
    }
    if (st != S_TOAST) { hid_x = ax; hid_y = ay; }
    if (show(st, ww, wh) < 0) { dprintf(2, "zenith-shot: %s\n", zwhy("no window")); zt_end(); return 1; }
    zt_event_hook = toast_hook;
    zt_step(0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    while (!quit && zt_step(state == S_TOAST && toast_until ? 20 : -1) > 0)
        if (state == S_TOAST && toast_until && (int)(sys_ticks() - toast_until) >= 0) quit = 1;
    preview_free();
    free(thumb);
    hide();
    zt_end();
    free(px);
    return 0;
}
