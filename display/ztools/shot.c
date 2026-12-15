/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-shot: Zenith's screenshots (DESIGN D71 4.3 and 6, docs/d71-zenith-tools.md; docs/man/zenith-shot.txt). The
 * window chooses what (the screen, a window, a region dragged out) and a delay; after the shot it shows the picture
 * with its name, and saves it as PNG in ~/Pictures, copies it, opens it in zenith-view. From the desktop's keys:
 * -s the screen at once (saved, a small window says where for a few seconds), -w the focused window, -r a region.
 * The pixels come from the display server's remote path through /lib/zenith/grab (section 6: it lets the desktop's
 * own user take them); the PNG is pngw.c's. */
#include "zx.h"
#include "zrun.h"
#include "pngw.h"

static const char USAGE[] = "usage: zenith-shot [-v] [-s | -w | -r] [-d SECONDS] [-o FILE] [-at X Y]\n"
                            "       zenith-shot -K\n";

/* ================================================================ the picture */
static u32 *px;                         /* the shot: rows of 0x00RRGGBB */
static int pw, ph;
static int scr_w, scr_h;
static char saved[ZPATH_MAX];           /* where it was saved ("" not yet) */
static char why[160];
static u32 toast_until;                 /* the note after a shot goes at this tick */

/* the helper's answer: the screen and its windows */
struct win { int id, kind, state, x, y, w, h, pid; char title[40]; };
static struct win wins[32];
static int nwins, focus_id;
static int helper_info(void)
{
    char *av[] = { "/lib/zenith/grab", "info", 0 };
    u32 len;
    int st;
    char *b = zrun_read(av, 16384, &len, &st);
    nwins = 0;
    if (!b || st != 0) {
        snprintf(why, sizeof why, "%s", b && len ? b : st < 0 ? "the helper /lib/zenith/grab is missing" : "refused");
        char *nl = strchr(why, '\n');
        if (nl) *nl = 0;
        if (!strncmp(why, "grab: ", 6)) memmove(why, why + 6, strlen(why + 6) + 1);
        free(b);
        return -1;
    }
    for (char *l = b, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (!strncmp(l, "screen ", 7)) {
            char *p = l + 7;
            scr_w = atoi(p); p = strchr(p, ' '); if (!p) break;
            scr_h = atoi(++p); p = strchr(p, ' '); if (!p) break;
            p = strchr(p + 1, ' '); if (!p) break;
            p = strchr(p + 1, ' '); if (!p) break;
            focus_id = atoi(p + 1);
        } else if (!strncmp(l, "win ", 4) && nwins < 32) {
            struct win *w = &wins[nwins];
            char *p = l + 4;
            int v[8];
            for (int i = 0; i < 8 && p; i++) { v[i] = atoi(p); p = strchr(p, ' '); if (p) p++; }
            if (!p) continue;
            w->id = v[0]; w->kind = v[1]; w->state = v[2]; w->x = v[3]; w->y = v[4]; w->w = v[5]; w->h = v[6]; w->pid = v[7];
            char *t = strchr(p, '\t');
            snprintf(w->title, sizeof w->title, "%s", t ? t + 1 : "");
            nwins++;
        }
    }
    free(b);
    return scr_w > 0 ? 0 : -1;
}
/* the rectangle's rows from the helper, each handed to row() as it comes (one row of memory) -> 0, -1 (why) */
static int grab_rows(int x, int y, int w, int h, void (*row)(void *ctx, int y, const u32 *px), void *ctx)
{
    char a[4][12];
    snprintf(a[0], 12, "%d", x); snprintf(a[1], 12, "%d", y); snprintf(a[2], 12, "%d", w); snprintf(a[3], 12, "%d", h);
    char *av[] = { "/lib/zenith/grab", a[0], a[1], a[2], a[3], 0 };
    u32 *r = malloc((u32)w * 4);
    if (!r) { snprintf(why, sizeof why, "out of memory"); return -1; }
    int fd, pid = zrun_open(av, &fd), got = 0;
    if (pid < 0) { free(r); snprintf(why, sizeof why, "the helper /lib/zenith/grab did not start"); return -1; }
    for (; got < h && zrun_full(fd, r, (u32)w * 4) == 0; got++)
        row(ctx, got, r);
    int st = zrun_close(pid, fd);
    if (got < h || st != 0) {
        if (got == 0 && st != 0) {      /* (its reason came instead of the rows: it is in r) */
            int n = 0;
            const char *t = (const char *)r;
            while (n < w * 4 && n < 150 && t[n] && t[n] != '\n') n++;
            snprintf(why, sizeof why, "%.*s", n, !strncmp(t, "grab: ", 6) ? t + 6 : t);
            if (!why[0] || strncmp(t, "grab: ", 6)) snprintf(why, sizeof why, "refused (the helper's status %d)", st);
            else snprintf(why, sizeof why, "%.*s", n - 6, t + 6);
        } else
            snprintf(why, sizeof why, "the pixels did not come (%d of %d rows)", got, h);
        free(r);
        return -1;
    }
    free(r);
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

/* ================================================================ the window */
enum { S_START, S_TAKEN, S_TOAST, S_REGION };
static int state, mode, delay_i;        /* mode 0 screen, 1 window, 2 region; the delay's choice */
static const int delays[4] = { 0, 2, 5, 10 };
static const char *const modes[] = { "Screen", "Window", "Region" };
static const char *const delayn[] = { "No delay", "2 s", "5 s", "10 s" };
static struct zx_seg mseg, dseg;
static struct zx_field name;
static struct zx_bar bar;
enum { D_ALL = 1 };
static int take_bx, take_by, take_bw, take_bh, hot = -1, down = -1;
static struct { const char *l; int x, w; } btns[4];
static int nbtn, by0, pvx, pvy, pvw, pvh;
static int prev_id;                     /* the preview's image in the server */
static int prev_iw, prev_ih;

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

static void layout(void)
{
    int ch = zt_th.control, x = 4 * U;
    if (state == S_START) {
        mseg.x = x; mseg.y = 4 * U + zx_fh(ZF_BOLD) + 2 * U; mseg.h = ch; mseg.n = 3; mseg.sel = mode; mseg.label = modes;
        dseg.x = x; dseg.y = mseg.y + ch + 4 * U + zx_fh(ZF_BOLD) + 2 * U; dseg.h = ch; dseg.n = 4; dseg.sel = delay_i;
        dseg.label = delayn;
        take_bw = zx_buttonw("Take screenshot");
        take_bh = ch;
        take_bx = zx_W - 4 * U - take_bw;
        take_by = zx_H - 4 * U - ch;
        return;
    }
    by0 = zx_H - ch - 4 * U;
    int bh = bar.kind ? zx_bar_h() : 0;
    pvx = 4 * U; pvy = bh + 4 * U; pvw = zx_W - 8 * U; pvh = by0 - 3 * U - pvy;
    if (state == S_TOAST) { pvx = 3 * U; pvy = 3 * U; pvw = 24 * U; pvh = zx_H - 6 * U; }
    static const char *const l4[4] = { "New", "Open", "Copy", "Save" };
    static const char *const t2[2] = { "Open", "Copy" };
    nbtn = state == S_TOAST ? 2 : 4;
    int bx = zx_W - 4 * U;
    for (int i = nbtn - 1; i >= 0; i--) {
        btns[i].l = state == S_TOAST ? t2[i] : l4[i];
        btns[i].w = zx_buttonw(btns[i].l);
        bx -= btns[i].w;
        btns[i].x = bx;
        bx -= 2 * U;
    }
    name.x = 4 * U; name.y = by0; name.h = ch; name.w = bx - 2 * U - name.x;
    if (state == S_TAKEN && (!prev_id || prev_iw > pvw || prev_ih > pvh || (prev_iw < pvw - 4 && prev_ih < pvh - 4)))
        preview_make();
}
static void draw(unsigned d)
{
    (void)d;
    unsigned bg = C(ZC_WINDOW);
    zt_fill(zx_win, 0, 0, zx_W, zx_H, bg);
    int ch = zt_th.control;
    if (state == S_START) {
        zt_text(zx_win, ZF_BOLD, 4 * U, 4 * U, C(ZC_TEXT), (int)bg, "Take a picture of", 17);
        mseg.hot = hot >= 10 && hot < 13 ? hot - 10 : -1;
        zx_seg_draw(&mseg, bg);
        zt_text(zx_win, ZF_BOLD, 4 * U, mseg.y + ch + 4 * U, C(ZC_TEXT), (int)bg, "After", 5);
        dseg.hot = hot >= 20 && hot < 24 ? hot - 20 : -1;
        zx_seg_draw(&dseg, bg);
        const char *tip = mode == 1 ? "The window with the keyboard when the delay ends." :
                          mode == 2 ? "Drag over the part you want; Esc cancels." : "Everything on the screen.";
        zx_text(ZF_SMALL, 4 * U, dseg.y + ch + 3 * U, zx_W - 8 * U, C(ZC_DIM), (int)bg, tip);
        zx_text(ZF_SMALL, 4 * U, take_by + (ch - zx_fh(ZF_SMALL)) / 2, take_bx - 6 * U, C(ZC_DIM), (int)bg,
                "Amiga+Help: the screen at once");
        zx_button(take_bx, take_by, take_bw, take_bh, "Take screenshot", ZXB_DEF | (hot == 1 ? ZXB_HOT : 0) |
                  (down == 1 ? ZXB_DOWN : 0), bg);
        return;
    }
    if (bar.kind && state == S_TAKEN) {
        bar.x = 0; bar.y = 0; bar.w = zx_W; bar.h = zx_bar_h();
        zx_bar_draw(&bar);
    }
    /* the preview on a checker of the field colour, framed */
    unsigned pb = zx_mix(bg, C(ZC_TEXT), 24);
    zt_fill(zx_win, pvx, pvy, pvw, pvh, pb);
    if (prev_id > 0) {
        int x = pvx + (pvw - prev_iw) / 2, y = pvy + (pvh - prev_ih) / 2;
        if (state == S_TOAST) { x = pvx; y = pvy + (pvh - prev_ih) / 2; }
        dpy_rimage(zx_win, prev_id, 0, 0, prev_iw, prev_ih, x, y, 255);
        zx_frame(x - 1, y - 1, prev_iw + 2, prev_ih + 2, C(ZC_BORDER));
    }
    if (state == S_TOAST) {
        int tx = pvx + pvw + 3 * U;
        zt_text(zx_win, ZF_BOLD, tx, 3 * U, C(ZC_TEXT), (int)bg, "Screenshot saved", 16);
        const char *b = strrchr(saved, '/');
        zx_text(ZF_SMALL, tx, 3 * U + zx_fh(ZF_BOLD), zx_W - tx - 3 * U, C(ZC_DIM), (int)bg, b ? b + 1 : saved);
    } else
        zx_field_draw(&name, bg);
    for (int i = 0; i < nbtn; i++) {
        int y = state == S_TOAST ? zx_H - 3 * U - ch : by0;
        zx_button(btns[i].x, y, btns[i].w, ch, btns[i].l, (i == nbtn - 1 && state == S_TAKEN ? ZXB_DEF : 0) |
                  (hot == 30 + i ? ZXB_HOT : 0) | (down == 30 + i ? ZXB_DOWN : 0), bg);
    }
}

/* ================================================================ taking it */
static char home_pics[ZPATH_MAX];
static void default_name(void)
{
    struct zdt t;
    zdate(sys_time(), &t);
    char n[64];
    snprintf(n, sizeof n, "Screenshot %04d-%02d-%02d %02d.%02d.%02d.png", t.year, t.mon, t.day, t.hour, t.min, t.sec);
    zx_field_init(&name, n, "File name");
    name.e.pos = (int)strlen(n) - 4;    /* (the cursor before ".png") */
}
static int region_pick(void);
static void wait_ticks(int t);
static void taken(void)
{
    saved[0] = 0;
    default_name();
    state = S_TAKEN;
    zx_bar_set(&bar, ZXI_NONE, 0);
    bar.kind = 0;
    preview_free();
    int w = pw * 2 / 3 + 8 * U, h = ph * 2 / 3 + zt_th.control + 12 * U;
    if (w < 150 * U) w = 150 * U;
    if (w > dpy_w * 3 / 4) w = dpy_w * 3 / 4;
    if (h > dpy_h * 3 / 4) h = dpy_h * 3 / 4;
    if (h < 70 * U) h = 70 * U;
    if (zx_show(w, h) < 0) { zx_quit = 1; return; }
    layout();
    zx_dirty = ZX_ALL;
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
    zx_hide();
    wait_ticks(delays[delay_i] * 100 + 60);  /* (and the screen without this window) */
    why[0] = 0;
    free(px);
    px = 0;
    if (shoot(mode) < 0 && mode == 0 && !strncmp(why, "not enough memory", 17)) {
        /* (too little memory to keep the picture: saved straight into its file instead, as Amiga+Help does) */
        default_name();
        char p[ZPATH_MAX];
        sys_mkdir(home_pics);
        snprintf(p, sizeof p, "%s/%s", home_pics, name.e.b);
        if (save_stream(p, 24 * U) == 0) {
            snprintf(saved, sizeof saved, "%s", p);
            zx_say_verbose("saved %s straight into the file (too little memory to keep it)", p);
            state = S_TOAST;
            toast_until = sys_ticks() + 400;
            if (zx_show(84 * U, 22 * U) < 0) { zx_quit = 1; return; }
            preview_make();
            zx_dirty = ZX_ALL;
            return;
        }
    } else if (!why[0] || px) {
        taken();
        return;
    }
    {
        if (zx_show(0, 0) < 0) { zx_quit = 1; return; }
        zx_bar_set(&bar, ZXI_ERR, "No screenshot: %s", why);
        state = S_START;
        zx_dirty = ZX_ALL;
        return;
    }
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
    const char *n = name.e.b;
    if (!*n) { zx_bar_set(&bar, ZXI_ERR, "The picture needs a name"); return -1; }
    if (strchr(n, '/')) { zx_bar_set(&bar, ZXI_ERR, "A name without a /"); return -1; }
    sys_mkdir(home_pics);
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/%s%s", home_pics, n, strlen(n) > 4 && !strcmp(n + strlen(n) - 4, ".png") ? "" : ".png");
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) { zx_bar_set(&bar, ZXI_ERR, "%s: %s", p, zstrerror(fd) ? zstrerror(fd) : "cannot be written"); return -1; }
    u32 t0 = sys_hrtime();
    int r = png_write(fd_out, &fd);
    struct ustat st;
    sys_fstat(fd, &st);
    if (sys_close(fd) < 0 && !r) r = -EIO;
    if (r) {
        sys_unlink(p);
        zx_bar_set(&bar, ZXI_ERR, "%s: %s", p, r == -ENOMEM ? "out of memory" : "cannot be written (is the disk full?)");
        return -1;
    }
    snprintf(saved, sizeof saved, "%s", p);
    zx_say_verbose("saved %s (%u bytes, %dx%d) in %u ms", p, st.size, pw, ph, (sys_hrtime() - t0) / 709u);
    zx_bar_set(&bar, ZXI_OK, "Saved in %s", home_pics);
    return 0;
}
static void copy(void)
{
    struct mem m = { malloc(DPY_CLIPMAX), 0, DPY_CLIPMAX };
    int r = m.b ? png_write(mem_out, &m) : -ENOMEM;
    if (!r) {
        r = dpy_clip_set("png", m.b, m.n);
        free(m.b);
        if (r >= 0) { zx_say_verbose("copied png %u bytes", m.n); zx_bar_set(&bar, ZXI_OK, "Copied the picture"); }
        else zx_bar_set(&bar, ZXI_ERR, "Not copied: %s", zstrerror(r) ? zstrerror(r) : "the clipboard refused");
        return;
    }
    free(m.b);
    if (!saved[0] && save() < 0) return;     /* too large for the clipboard's 64 KB: its file's path instead */
    r = zx_copy(saved);
    zx_say_verbose("copied the path %s", saved);
    if (r >= 0) zx_bar_set(&bar, ZXI_OK, "Copied the file's path: the picture is larger than the clipboard's 64 KB");
}
static void open_it(void)
{
    if (!saved[0] && save() < 0) return;
    char *av[] = { "/bin/zenith-view", saved, 0 };
    int pid = sys_spawn(av[0], av, 0);
    if (pid < 0) zx_bar_set(&bar, ZXI_ERR, "zenith-view: %s", zstrerror(pid) ? zstrerror(pid) : "did not start");
}
static void again(void)
{
    preview_free();
    free(px);
    px = 0;
    state = S_START;
    bar.kind = 0;
    zx_hide();
    if (zx_show(96 * U, 62 * U) < 0) zx_quit = 1;
    zx_dirty = ZX_ALL;
}

/* ================================================================ keys and the mouse */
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
        else if (a >= A_SCREEN && a <= A_REGION) { mode = a - A_SCREEN; zx_dirty = ZX_ALL; layout(); }
        else if (a == A_QUIT || a == A_CANCEL) zx_quit = 1;
        return;
    }
    switch (a) {
    case A_TAKE: case A_SAVE: if (state == S_TAKEN) save(); break;
    case A_COPY: copy(); break;
    case A_OPEN: open_it(); break;
    case A_NEW: again(); break;
    case A_QUIT: case A_CANCEL: zx_quit = 1; break;
    }
    if (state == S_TAKEN) layout();
    zx_dirty = ZX_ALL;
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (state == S_TAKEN) {
        name.focus = 1;
        zx_field_key(&name, code);
        zx_dirty = ZX_ALL;
    }
}
static int hit(int x, int y)
{
    int ch = zt_th.control, b;
    if (state == S_START) {
        if ((b = zx_seg_at(&mseg, x, y)) >= 0) return 10 + b;
        if ((b = zx_seg_at(&dseg, x, y)) >= 0) return 20 + b;
        if (x >= take_bx && x < take_bx + take_bw && y >= take_by && y < take_by + take_bh) return 1;
        return -1;
    }
    int by = state == S_TOAST ? zx_H - 3 * U - ch : by0;
    if (y >= by && y < by + ch)
        for (int i = 0; i < nbtn; i++)
            if (x >= btns[i].x && x < btns[i].x + btns[i].w) return 30 + i;
    if (state == S_TAKEN && x >= name.x && x < name.x + name.w && y >= name.y && y < name.y + name.h) return 2;
    return -1;
}
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int h = hit(e->x, e->y);
    if (!(e->code & 0x80)) {
        down = h;
        if (h == 2) { name.focus = 1; zx_field_click(&name, e->x); }
        else if (h >= 10 && h < 13) { mode = h - 10; mseg.sel = mode; }
        else if (h >= 20 && h < 24) { delay_i = h - 20; dseg.sel = delay_i; }
        zx_dirty = ZX_ALL;
        return;
    }
    int was = down;
    down = -1;
    zx_dirty = ZX_ALL;
    if (h != was) return;
    if (h == 1) act(A_TAKE);
    else if (h >= 30) {
        const char *l = btns[h - 30].l;
        toast_until = 0;
        if (!strcmp(l, "Save")) act(A_SAVE);
        else if (!strcmp(l, "Copy")) act(A_COPY);
        else if (!strcmp(l, "Open")) { act(A_OPEN); if (state == S_TOAST) zx_quit = 1; }
        else if (!strcmp(l, "New")) act(A_NEW);
    }
}
static void motion(const struct dpyev *e)
{
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty = ZX_ALL; }
    if (state == S_TOAST && toast_until) toast_until = sys_ticks() + 400;   /* (the pointer on it keeps it) */
}
static void idle(void)
{
    if (state == S_TOAST && toast_until && (int)(sys_ticks() - toast_until) >= 0) zx_quit = 1;
    if (zx_bar_tick(&bar)) { layout(); zx_dirty = ZX_ALL; }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "png-level")) { int l = atoi(v); pngw_level = l < 0 ? 0 : l > 2 ? 2 : l; }   /* D71 12.1 */
    if (!strcmp(k, "mode")) mode = !strcmp(v, "window") ? 1 : !strcmp(v, "region") ? 2 : 0;
    else if (!strcmp(k, "delay")) { int d = atoi(v); delay_i = d >= 10 ? 3 : d >= 5 ? 2 : d >= 2 ? 1 : 0; }
}
static struct zx_app app = { "zenith-shot", "Screenshot", 0, 0, 0, 0, layout, draw, key, button, motion, 0, 0, idle,
                             setting };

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
    app.w = 96 * 4;
    app.h = 62 * 4;
    int ww = 0, wh = 0;
    if (now >= 0) {                     /* from the desktop's key: the shot first, the window after it */
        if (zx_connect(&app) < 0)
            return 1;
        if (dsec > 0) wait_ticks(dsec * 100);
        if (now == 0) {                 /* the screen: straight into the file (no picture kept), a note for 4 s */
            if (helper_info() < 0) { dprintf(2, "zenith-shot: %s\n", why); zt_end(); return 1; }
            default_name();
            char p[ZPATH_MAX];
            if (outp) snprintf(p, sizeof p, "%s", outp);
            else { sys_mkdir(home_pics); snprintf(p, sizeof p, "%s/%s", home_pics, name.e.b); }
            u32 t1 = sys_hrtime();
            if (save_stream(p, outp ? 0 : 24 * U) < 0) { dprintf(2, "zenith-shot: %s\n", why); zt_end(); return 1; }
            struct ustat st;
            sys_stat(p, &st);
            zx_say_verbose("took the screen %dx%d", scr_w, scr_h);
            zx_say_verbose("saved %s (%u bytes, %dx%d) in %u ms, %u ms of it making the PNG", p, st.size, scr_w, scr_h,
                           (sys_hrtime() - t1) / 709u, sw_ticks / 709u);
            if (outp) { zt_end(); return 0; }
            snprintf(saved, sizeof saved, "%s", p);
            state = S_TOAST;
            ww = 84 * U; wh = 22 * U;
            ax = dpy_w - ww - 6 * U;
            ay = 10 * U;
            toast_until = sys_ticks() + 400;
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
            state = S_TAKEN;
            ww = pw * 2 / 3 + 8 * U; wh = ph * 2 / 3 + zt_th.control + 12 * U;
            if (ww < 150 * U) ww = 150 * U;
            if (wh < 70 * U) wh = 70 * U;
            if (ww > dpy_w * 3 / 4) ww = dpy_w * 3 / 4;
            if (wh > dpy_h * 3 / 4) wh = dpy_h * 3 / 4;
        }
    }
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    if (state == S_TOAST) preview_make();
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    zx_run(0, 0, 20);
    preview_free();
    free(thumb);
    if (zx_win >= 0) { dpy_destroy(zx_win); zx_win = -1; }    /* (no size kept: each kind of window has its own) */
    zx_end();
    free(px);
    return 0;
}
