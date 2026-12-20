/* SPDX-License-Identifier: GPL-2.0-only */
/* The small tools' shared frame (zx.h; DESIGN D71 3). */
#include "zx.h"
#include <stdarg.h>

int zx_win = -1, zx_W, zx_H, U = 4, zx_quit, zx_verbose, zx_active;
unsigned zx_dirty;
struct zx_app *zx_app;

/* ================================================================ the settings file */
static char *set_path(char *p, int n)
{
    const char *h = getenv("HOME");
    if (!h || !zx_app)
        return 0;
    snprintf(p, (u32)n, "%s/.config/%s/settings", h, zx_app->prog);
    return p;
}
static void settings_read(void)
{
    char p[ZPATH_MAX];
    if (!set_path(p, sizeof p))
        return;
    char *f = zslurp(p, 16384, 0);
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#')
            continue;
        char *v = l;
        while (*v && *v != ' ' && *v != '\t') v++;
        if (*v) *v++ = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (!strcmp(l, "window")) {
            int w = atoi(v);
            char *s = strchr(v, ' ');
            int h = s ? atoi(s + 1) : 0;
            if (w >= 100 && w <= 4096 && h >= 60 && h <= 4096) {
                zx_app->w = w;
                zx_app->h = h;
            }
        } else if (zx_app->setting)
            zx_app->setting(l, v);
    }
    free(f);
}
/* D112 10.4 A: a tool made of the kit's classes keeps its size the same way (no drawing here): its remembered inside
 * into *w, *h (left as they are when none) */
static struct zx_app kit_app;
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h)
{
    kit_app.prog = prog;
    kit_app.setting = setting;
    kit_app.w = kit_app.h = 0;
    zx_app = &kit_app;                  /* (zx_setting_set writes this program's file from now on) */
    settings_read();
    if (kit_app.w) *w = kit_app.w;
    if (kit_app.h) *h = kit_app.h;
}
void zx_size_load(const char *prog, int *w, int *h) { zx_kit_app(prog, 0, w, h); }
void zx_size_save(const char *prog, int w, int h)
{
    static struct zx_app a;
    a.prog = prog;
    zx_app = &a;
    char v[24];
    snprintf(v, sizeof v, "%d %d", w, h);
    zx_setting_set("window", v);
}
/* the file again with key's line (value 0: none) in place of the old one; mkdir of ~/.config/PROG on the way */
void zx_setting_set(const char *key, const char *value)
{
    char p[ZPATH_MAX];
    if (!set_path(p, sizeof p))
        return;
    char *old = zslurp(p, 16384, 0);
    u32 kl = strlen(key), cap = (old ? strlen(old) : 0) + kl + (value ? strlen(value) : 0) + 4;
    char *o = malloc(cap), *q = o;
    if (!o) { free(old); return; }
    for (char *l = old, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        e = e ? e + 1 : l + strlen(l);
        const char *s = l;
        while (*s == ' ' || *s == '\t') s++;
        if (!strncmp(s, key, kl) && (s[kl] == ' ' || s[kl] == '\t' || s[kl] == '\n' || !s[kl]))
            continue;
        memcpy(q, l, (u32)(e - l));
        q += e - l;
        if (e[-1] != '\n') *q++ = '\n';
    }
    if (value)
        q += snprintf(q, cap - (u32)(q - o), "%s %s\n", key, value);
    char d[ZPATH_MAX];
    snprintf(d, sizeof d, "%s", p);
    char *s = strrchr(d, '/');
    if (s) { *s = 0; char *t = strrchr(d, '/'); if (t) { *t = 0; sys_mkdir(d); *t = '/'; } sys_mkdir(d); }
    char tmp[ZPATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.new", p);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) {
        int ok = sys_write(fd, o, (u32)(q - o)) == (int)(q - o);
        sys_close(fd);
        if (ok) sys_rename(tmp, p); else sys_unlink(tmp);
    }
    free(o);
    free(old);
}

/* ================================================================ the window and the loop */
void zx_say_verbose(const char *fmt, ...)
{
    if (!zx_verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", zx_app->prog, b);
}
/* the theme's mono font: fixed width always since DESIGN D72 3 (the kit puts Go Mono in place of a proportional one),
 * so no private copy is loaded any more (D74 2) */
const struct dpyfont *zx_mono(void) { return &zt_font[ZF_MONO]; }
int zx_ftextw(const struct dpyfont *f, const char *s, int n)
{
    int w = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0x80) return zt_rgb ? dpy_rtextw(f->id, s, n) : dpy_textw(f, s, n);
        w += f->adv[c];
    }
    return w;
}
void zx_ftext(int win, const struct dpyfont *f, int x, int y, unsigned fg, int bg, const char *s, int n)
{
    if (n <= 0) return;
    if (zt_rgb) dpy_rtext(win, f, x, y, fg | 0xFF000000u, bg < 0 ? 0 : (unsigned)bg | 0xFF000000u, 0, s, n);
    else zt_text(win, ZF_MONO, x, y, fg, bg, s, n);
}
static void relayout(void)
{
    U = zt_th.unit > 0 ? zt_th.unit : 4;
    if (zx_app->layout)
        zx_app->layout();
    zx_dirty = ZX_ALL;
}
static void drop(const struct dpyev *e)
{
    if (e->code != DROP_DROP || !zx_app->drop)
        return;
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    char *buf = malloc(DPY_DNDMAX + 1);
    if (!buf)
        return;
    q.data = (unsigned)buf;
    q.len = DPY_DNDMAX;
    int r = dpy_call(DPY_DND, DND_GET, e->arg, (unsigned)&q, 0);
    if (r >= 0 && r <= DPY_DNDMAX && !strcmp(q.type, DND_PATHS)) {
        buf[r] = 0;
        zx_app->drop(buf);
    }
    free(buf);
}
static int event(struct dpyev *e)
{
    if (e->win != (unsigned)zx_win || zx_win < 0)
        return 0;
    switch (e->type) {
    case EV_EXPOSE: zx_dirty = ZX_ALL; break;
    case EV_RESIZE: zx_W = e->w; zx_H = e->h; relayout(); break;
    case EV_FOCUS: zx_active = e->arg; break;
    case EV_KEY:
        if (!(e->code & 0x80) && zx_app->key)
            zx_app->key(e, keys_code(e));
        break;
    case EV_BUTTON: if (zx_app->button) zx_app->button(e); break;
    case EV_MOTION: if (zx_app->motion) zx_app->motion(e); break;
    case EV_DROP: drop(e); break;
    case EV_CLOSE: zx_quit = 1; break;
    case EV_MENU: if (zx_app->menu) zx_app->menu(e->code, e->arg & 0xFF); break;
    }
    return 1;
}
static void theme_changed(void) { relayout(); }
static void lost(void) { zx_dirty = ZX_ALL; }
static int connected;
int zx_connect(struct zx_app *a)
{
    zx_app = a;
    if (connected)
        return 0;
    int r = zt_open(a->prog);
    if (r < 0) {
        dprintf(2, "%s: the display server: %s\n", a->prog, zstrerror(r) ? zstrerror(r) : "not reachable");
        return r;
    }
    connected = 1;
    U = zt_th.unit > 0 ? zt_th.unit : 4;
    /* D108 step 5: the program's first and least sizes are written at the 4-pixel unit; they follow the kit's unit
     * (the text size), and a least size never more than the screen leaves (the remembered size, read next, wins) */
    a->w = a->w * U / 4, a->h = a->h * U / 4, a->minw = a->minw * U / 4, a->minh = a->minh * U / 4;
    if (a->minw > dpy_w - 16) a->minw = dpy_w - 16;
    if (a->minh > dpy_h - 48) a->minh = dpy_h - 48;
    settings_read();
    return 0;
}
int zx_open(struct zx_app *a, int ax, int ay, int ww, int wh)
{
    int r = zx_connect(a);
    if (r < 0)
        return r;
    int w = ww > 0 ? ww : a->w > 0 ? a->w : dpy_w * 2 / 3, h = wh > 0 ? wh : a->h > 0 ? a->h : dpy_h * 2 / 3;
    if (w > dpy_w - 16) w = dpy_w - 16;
    if (h > dpy_h - 48) h = dpy_h - 48;
    if (w < a->minw) w = a->minw;
    if (h < a->minh) h = a->minh;
    zx_win = dpy_window(WK_NORMAL, a->title, ax, ay, w, h, WF_MOTION | (a->drop ? WF_DROP : 0));
    if (zx_win < 0) {
        dprintf(2, "%s: the window: %s\n", a->prog, zstrerror(zx_win) ? zstrerror(zx_win) : "refused");
        return zx_win;
    }
    zx_W = w;
    zx_H = h;
    struct dpyinfo in;
    if (dpy_info(zx_win, &in) == 0) {
        zx_W = in.w;
        zx_H = in.h;
    }
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = lost;
    relayout();
    return 0;
}
int zx_step(const int *fds, int nfd, int ticks)
{
    if (nfd > 0) {
        struct pollfd pf[5];
        pf[0] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        for (int i = 0; i < nfd && i < 4; i++)
            pf[i + 1] = (struct pollfd){ fds[i], POLLIN, 0 };
        sys_evwait(pf, (u32)(nfd < 4 ? nfd : 4) + 1, ticks);
        if (zt_step(0) < 0)
            return 0;
    } else if (zt_step(ticks) < 0)
        return 0;
    if (zx_app->idle)
        zx_app->idle();
    if (zx_dirty && zx_win >= 0 && zx_app->draw) {
        unsigned d = zx_dirty;
        zx_dirty = 0;
        zx_app->draw(d);
    }
    dpy_flush();
    return !zx_quit;
}
void zx_run(const int *fds, int nfd, int ticks)
{
    while (zx_step(fds, nfd, ticks))
        ;
}
static int hid_x = -1, hid_y = -1;
void zx_hide(void)
{
    struct dpyinfo in;
    if (zx_win < 0)
        return;
    if (dpy_info(zx_win, &in) == 0) { hid_x = in.x; hid_y = in.y; }
    dpy_destroy(zx_win);
    dpy_flush();
    zx_win = -1;
}
int zx_show(int w, int h)
{
    if (zx_win >= 0)
        return 0;
    zx_win = dpy_window(WK_NORMAL, zx_app->title, hid_x, hid_y, w > 0 ? w : zx_W, h > 0 ? h : zx_H,
                        WF_MOTION | (zx_app->drop ? WF_DROP : 0));
    if (zx_win < 0)
        return zx_win;
    struct dpyinfo in;
    zx_W = w > 0 ? w : zx_W;
    zx_H = h > 0 ? h : zx_H;
    if (dpy_info(zx_win, &in) == 0) { zx_W = in.w; zx_H = in.h; }
    relayout();
    return 0;
}
void zx_end(void)
{
    if (zx_win >= 0) {
        char v[24];
        snprintf(v, sizeof v, "%d %d", zx_W, zx_H);
        zx_setting_set("window", v);
    }
    zt_end();
}

/* ================================================================ colours and text */
unsigned zx_mix(unsigned a, unsigned b, int t)
{
    unsigned o = 0;
    for (int s = 0; s < 24; s += 8) {
        int x = (int)(a >> s & 255), y = (int)(b >> s & 255);
        o |= (unsigned)(x + (y - x) * t / 256) << s;
    }
    return o;
}
int zx_ty(int font, int y, int h)
{
    int cap = (zt_font[font].baseline * 3 + 2) / 4;
    return y + (h + cap) / 2 - zt_font[font].baseline;
}
int zx_fh(int font) { return zt_font[font].height; }
int zx_tw(int font, const char *s) { return zt_textw(font, s, (int)strlen(s)); }
int zx_fit(int font, const char *s, int n, int room)
{
    if (zt_textw(font, s, n) <= room)
        return n;
    int lo = 0, hi = n;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        while (m > 0 && ((u8)s[m] & 0xC0) == 0x80) m--;
        if (m <= lo) break;
        if (zt_textw(font, s, m) <= room) lo = m; else hi = m - 1;
    }
    return lo;
}
void zx_text(int font, int x, int y, int room, unsigned fg, int bg, const char *s)
{
    int n = (int)strlen(s);
    if (room <= 0 || !n)
        return;
    if (zt_textw(font, s, n) <= room) {
        zt_text(zx_win, font, x, y, fg, bg, s, n);
        return;
    }
    int dw = zt_textw(font, "..", 2), k = zx_fit(font, s, n, room - dw);
    zt_text(zx_win, font, x, y, fg, bg, s, k);
    zt_text(zx_win, font, x + zt_textw(font, s, k), y, fg, bg, "..", 2);
}
void zx_textr(int font, int xr, int y, unsigned fg, int bg, const char *s)
{
    int n = (int)strlen(s);
    zt_text(zx_win, font, xr - zt_textw(font, s, n), y, fg, bg, s, n);
}
void zx_frame(int x, int y, int w, int h, unsigned c)
{
    zt_fill(zx_win, x, y, w, 1, c);
    zt_fill(zx_win, x, y + h - 1, w, 1, c);
    zt_fill(zx_win, x, y + 1, 1, h - 2, c);
    zt_fill(zx_win, x + w - 1, y + 1, 1, h - 2, c);
}
void zx_size(char *o, unsigned s)
{
    if (s < 1024) snprintf(o, 16, "%u B", s);
    else if (s < 1024 * 1024) snprintf(o, 16, "%u.%u KB", s / 1024, s % 1024 * 10 / 1024);
    else if (s < 1024u * 1024 * 1024) snprintf(o, 16, "%u.%u MB", s >> 20, (s & 0xFFFFF) * 10 >> 20);
    else snprintf(o, 16, "%u.%u GB", s >> 30, (s >> 20 & 1023) * 10 >> 10);
}

/* ================================================================ buttons */
int zx_buttonw(const char *label) { return zx_tw(ZF_BOLD, label) + 4 * U; }     /* (D108: the kit's padding) */
void zx_button(int x, int y, int w, int h, const char *label, int st, unsigned bg)
{
    int def = st & ZXB_DEF, part;
    if (st & ZXB_OFF) part = ZP_BUTTON_D;
    else if (def) part = st & ZXB_DOWN ? ZP_DEF_P : st & ZXB_HOT ? ZP_DEF_H : ZP_DEF;
    else part = st & ZXB_DOWN ? ZP_BUTTON_P : st & ZXB_HOT ? ZP_BUTTON_H : ZP_BUTTON;
    unsigned under = bg, fg = C(ZC_TEXT);
    if ((st & ZXB_FLAT) && !(st & (ZXB_HOT | ZXB_DOWN | ZXB_ON)))
        zt_fill(zx_win, x, y, w, h, bg);
    else if ((st & ZXB_ON) && !def) {
        zt_part(zx_win, ZP_ROWSEL, x, y, w, h);
        under = C(ZC_SELECT);
        fg = C(ZC_SELECT_TEXT);
    } else {
        zt_part(zx_win, part, x, y, w, h);
        under = def ? C(ZC_ACCENT) : C(ZC_FIELD);
        if (def) fg = C(ZC_ACCENT_TEXT);
    }
    if (st & ZXB_OFF)
        fg = C(ZC_DIM);
    if (label && *label) {
        int f = st & ZXB_SMALL ? ZF_SMALL : ZF_BOLD, tw = zx_tw(f, label);
        int tx = x + (w - tw) / 2;
        if (tx < x + U) tx = x + U;
        zx_text(f, tx, zx_ty(f, y, h), w - 2 * U, fg, zt_rgb ? -1 : (int)under, label);
    }
}
int zx_segw(const char *const *label, int n)
{
    int w = 0;
    for (int i = 0; i < n; i++)
        w += zx_tw(ZF_BOLD, label[i]) + 4 * U;
    return w;
}
void zx_seg_draw(struct zx_seg *s, unsigned bg)
{
    int x = s->x;
    zt_part(zx_win, ZP_FIELD_D, s->x, s->y, zx_segw(s->label, s->n), s->h);
    for (int i = 0; i < s->n && i < 8; i++) {
        int w = zx_tw(ZF_BOLD, s->label[i]) + 4 * U;
        s->xs[i] = (short)x;
        if (i == s->sel)
            zx_button(x, s->y, w, s->h, s->label[i], (s->hot == i ? ZXB_HOT : 0), bg);
        else {
            if (s->hot == i)
                zt_part(zx_win, ZP_ROWHOV, x + 1, s->y + 1, w - 2, s->h - 2);
            zx_text(ZF_BOLD, x + 2 * U, zx_ty(ZF_BOLD, s->y, s->h), w - 4 * U + 1, C(ZC_DIM), -1, s->label[i]);
        }
        x += w;
    }
    s->xs[s->n < 8 ? s->n : 8] = (short)x;
}
int zx_seg_at(const struct zx_seg *s, int x, int y)
{
    if (y < s->y || y >= s->y + s->h)
        return -1;
    for (int i = 0; i < s->n && i < 8; i++)
        if (x >= s->xs[i] && x < s->xs[i + 1])
            return i;
    return -1;
}

/* ================================================================ a field */
void zx_field_init(struct zx_field *f, const char *text, const char *hint)
{
    zled_init(&f->e, f->buf, (int)sizeof f->buf, text ? text : "");
    f->hint = hint;
    f->scroll = 0;
}
void zx_field_set(struct zx_field *f, const char *t) { zled_set(&f->e, t); f->scroll = 0; }
static int fw_of(struct zx_field *f, const char *s, int n)
{
    if (!f->secret)
        return zt_textw(ZF_UI, s, n);
    int k = 0;
    for (int i = 0; i < n; i++) k += ((u8)s[i] & 0xC0) != 0x80;
    return k * zt_textw(ZF_UI, "*", 1);
}
void zx_field_draw(struct zx_field *f, unsigned bg)
{
    (void)bg;
    zt_part(zx_win, f->focus && zx_active ? ZP_FIELD_F : ZP_FIELD, f->x, f->y, f->w, f->h);
    int tx = f->x + 2 * U, room = f->w - 4 * U, ty = zx_ty(ZF_UI, f->y, f->h);
    unsigned fb = C(ZC_FIELD);
    if (!f->e.n && f->hint && !f->focus) {
        zx_text(ZF_UI, tx, ty, room, C(ZC_DIM), (int)fb, f->hint);
        return;
    }
    if (f->scroll > f->e.pos) f->scroll = f->e.pos;
    while (f->scroll < f->e.pos && fw_of(f, f->e.b + f->scroll, f->e.pos - f->scroll) > room - 2) {
        f->scroll++;
        while (f->scroll < f->e.n && ((u8)f->e.b[f->scroll] & 0xC0) == 0x80) f->scroll++;
    }
    dpy_clip(zx_win, tx, f->y, room, f->h);
    if (f->secret) {
        int k = 0;
        for (int i = f->scroll; i < f->e.n; i++) k += ((u8)f->e.b[i] & 0xC0) != 0x80;
        char st[64];
        if (k > 63) k = 63;
        memset(st, '*', (u32)k);
        zt_text(zx_win, ZF_UI, tx, ty, C(ZC_FIELD_TEXT), (int)fb, st, k);
    } else
        zt_text(zx_win, ZF_UI, tx, ty, C(ZC_FIELD_TEXT), (int)fb, f->e.b + f->scroll, f->e.n - f->scroll);
    if (f->focus && zx_active) {
        int cx = tx + fw_of(f, f->e.b + f->scroll, f->e.pos - f->scroll);
        zt_fill(zx_win, cx, f->y + U + 1, 1, f->h - 2 * U - 2, C(ZC_ACCENT));
    }
    dpy_clip(zx_win, 0, 0, 0, 0);
}
int zx_field_key(struct zx_field *f, int code)
{
    if (code == 22) {                   /* Ctrl+V */
        zx_field_paste(f);
        return ZLED_MORE;
    }
    int k = code;
    if (code >= 0xA0 && code < 0x100) { /* a Latin-1 letter: its UTF-8 bytes */
        char u[2] = { (char)(0xC0 | code >> 6), (char)(0x80 | (code & 0x3F)) };
        zled_insert(&f->e, u, 2);
        return ZLED_MORE;
    }
    if (code == KM_HELP || code >= KM_F1)
        return ZLED_OTHER;
    return zled_key(&f->e, k);
}
void zx_field_click(struct zx_field *f, int x)
{
    int i = f->scroll, px = f->x + 2 * U;
    while (i < f->e.n) {
        int j = i + 1;
        while (j < f->e.n && ((u8)f->e.b[j] & 0xC0) == 0x80) j++;
        int cw = fw_of(f, f->e.b + i, j - i);
        if (px + cw / 2 > x) break;
        px += cw;
        i = j;
    }
    f->e.pos = i;
}
void zx_field_paste(struct zx_field *f)
{
    char b[256];
    int n = zx_paste(b, sizeof b - 1);
    if (n <= 0)
        return;
    b[n] = 0;
    char *nl = strchr(b, '\n');
    if (nl) *nl = 0;
    zled_insert(&f->e, b, (int)strlen(b));
}

/* ================================================================ the inline bar */
int zx_bar_h(void) { return zt_lk.bar > 0 ? zt_lk.bar : zt_th.control + 2 * U; }    /* (D108: the kit's bar) */
int zx_head_h(void) { return zt_lk.bar > 0 ? zt_lk.bar : zt_th.control + 3 * U; }   /* a tool's header (D108) */
void zx_bar_set(struct zx_bar *b, int kind, const char *fmt, ...)
{
    b->kind = kind;
    b->nbtn = 0;
    b->btn[0] = b->btn[1] = b->btn[2] = 0;
    b->field = 0;
    b->check = 0;
    b->hot = b->down = -1;
    b->until = kind == ZXI_INFO || kind == ZXI_OK ? sys_ticks() + 600 : 0;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(b->msg, sizeof b->msg, fmt, ap);
        va_end(ap);
    } else
        b->msg[0] = 0;
    if (zx_app && b->msg[0])
        zx_say_verbose("bar %s", b->msg);
}
int zx_bar_tick(struct zx_bar *b)
{
    if (b->kind && b->until && (int)(sys_ticks() - b->until) >= 0) {
        b->kind = ZXI_NONE;
        return 1;
    }
    return 0;
}
void zx_bar_draw(struct zx_bar *b)
{
    if (!b->kind || b->h <= 0)
        return;
    unsigned ac = b->kind == ZXI_ERR ? C(ZC_DANGER) : b->kind == ZXI_OK ? C(ZC_OK) : C(ZC_ACCENT);
    unsigned bg = zx_mix(C(ZC_WINDOW), ac, zt_th.dark ? 56 : 36);
    zt_fill(zx_win, b->x, b->y, b->w, b->h, bg);
    zt_fill(zx_win, b->x, b->y, U, b->h, ac);
    zt_fill(zx_win, b->x, b->y + b->h - 1, b->w, 1, C(ZC_BORDER));
    int x = b->x + b->w - 2 * U, ch = zt_th.control, by = b->y + (b->h - ch) / 2;
    for (int i = b->nbtn - 1; i >= 0; i--) {
        int w = zx_buttonw(b->btn[i]);
        x -= w;
        b->bx[i] = (short)x;
        b->bw[i] = (short)w;
        zx_button(x, by, w, ch, b->btn[i], (i == b->nbtn - 1 ? ZXB_DEF : 0) | (b->hot == i ? ZXB_HOT : 0) |
                  (b->down == i ? ZXB_DOWN : 0), bg);
        x -= 2 * U;
    }
    if (b->field) {
        b->field->w = 40 * U;
        b->field->h = ch;
        b->field->x = x - b->field->w;
        b->field->y = by;
        zx_field_draw(b->field, bg);
        x = b->field->x - 2 * U;
    }
    if (b->check) {                     /* (D75) the tick box and its label, left of the field */
        int part = b->checked ? ZP_CHECK1 : ZP_CHECK0;
        int pw = zt_th.part[part].w ? zt_th.part[part].w : 16, ph = zt_th.part[part].h ? zt_th.part[part].h : 16;
        int tw = zx_tw(ZF_UI, b->check);
        b->cw = (short)(pw + U + tw);
        b->cx = (short)(x - b->cw);
        zt_part(zx_win, part, b->cx, b->y + (b->h - ph) / 2, pw, ph);
        zx_text(ZF_UI, b->cx + pw + U, zx_ty(ZF_UI, b->y, b->h), tw + 1, C(ZC_TEXT), (int)bg, b->check);
        x = b->cx - 3 * U;
    }
    zx_text(ZF_UI, b->x + 4 * U, zx_ty(ZF_UI, b->y, b->h), x - b->x - 5 * U, C(ZC_TEXT), (int)bg, b->msg);
}
int zx_bar_at(struct zx_bar *b, int x, int y)
{
    if (!b->kind || y < b->y || y >= b->y + b->h)
        return -1;
    for (int i = 0; i < b->nbtn; i++)
        if (x >= b->bx[i] && x < b->bx[i] + b->bw[i])
            return i;
    if (b->check && x >= b->cx && x < b->cx + b->cw)
        return ZX_BAR_CHECK;
    return -1;
}

/* ================================================================ progress, scroll */
void zx_progress(int x, int y, int w, int done, int total)
{
    int h = zt_th.part[ZP_PTRACK].h ? zt_th.part[ZP_PTRACK].h : U + 2;
    zt_part(zx_win, ZP_PTRACK, x, y, w, h);
    if (total > 0 && done > 0) {
        int f = (int)((long long)w * (done < total ? done : total) / total);
        if (f > 0) zt_part(zx_win, ZP_PFILL, x, y, f, h);
    }
}
void zx_scroll_clamp(struct zx_scroll *s)
{
    if (s->pos > s->total - s->view) s->pos = s->total - s->view;
    if (s->pos < 0) s->pos = 0;
}
static int thumb(const struct zx_scroll *s, int *ty, int *th)
{
    if (s->total <= s->view || s->h < 8)
        return 0;
    int h = (int)((long long)s->h * s->view / s->total);
    if (h < 3 * U) h = 3 * U;
    if (h > s->h) h = s->h;
    *th = h;
    *ty = s->y + (int)((long long)(s->h - h) * s->pos / (s->total - s->view));
    return 1;
}
void zx_scroll_draw(struct zx_scroll *s, unsigned bg)
{
    zt_fill(zx_win, s->x, s->y, s->w, s->h, bg);
    int ty, th;
    if (!thumb(s, &ty, &th))
        return;
    zt_part(zx_win, ZP_TRACK, s->x, s->y, s->w, s->h);
    zt_part(zx_win, s->drag ? ZP_THUMB_H : ZP_THUMB, s->x + 1, ty, s->w - 2, th);
}
int zx_scroll_press(struct zx_scroll *s, int x, int y)
{
    int ty, th;
    if (x < s->x || x >= s->x + s->w || y < s->y || y >= s->y + s->h || !thumb(s, &ty, &th))
        return 0;
    if (y >= ty && y < ty + th) {
        s->drag = 1;
        s->dy = y - ty;
    } else {
        s->pos += y < ty ? -s->view : s->view;
        zx_scroll_clamp(s);
    }
    return 1;
}
int zx_scroll_motion(struct zx_scroll *s, int y)
{
    int ty, th;
    if (!s->drag || !thumb(s, &ty, &th))
        return 0;
    int track = s->h - th, old = s->pos;
    s->pos = track > 0 ? (int)((long long)(y - s->dy - s->y) * (s->total - s->view) / track) : 0;
    zx_scroll_clamp(s);
    return s->pos != old;
}

/* ================================================================ a table */
int zx_table_rows(const struct zx_table *t)
{
    int r = (t->h - zt_th.row) / zt_th.row;
    return r < 1 ? 1 : r;
}
static void place_cols(struct zx_table *t, int cw)
{
    int fixed = 0, rest = -1;
    for (int c = 0; c < t->ncol; c++) {
        if (t->col[c].w) fixed += t->col[c].w * U;
        else rest = c;
    }
    int x = t->x;
    for (int c = 0; c < t->ncol && c < 11; c++) {
        t->cx[c] = (short)x;
        int w = t->col[c].w ? t->col[c].w * U : cw - fixed;
        if (c == rest && w < 12 * U) w = 12 * U;
        x += w;
    }
    t->cx[t->ncol < 11 ? t->ncol : 11] = (short)(t->x + cw);
}
static void draw_rowi(struct zx_table *t, int r, int cw)
{
    int rh = zt_th.row, y = t->y + rh + (r - t->top) * rh;
    int sel = r == t->sel, hot = r == t->hot && !sel;
    unsigned bg = sel ? C(ZC_SELECT) : C(ZC_FIELD);
    zt_fill(zx_win, t->x, y, cw, rh, C(ZC_FIELD));
    if (r >= t->count)
        return;
    if (sel || hot)
        zt_part(zx_win, sel ? ZP_ROWSEL : ZP_ROWHOV, t->x + 1, y, cw - 2, rh);
    if (hot) bg = zx_mix(C(ZC_FIELD), C(ZC_SELECT), 96);
    for (int c = 0; c < t->ncol && c < 11; c++) {
        const char *s = t->cell(r, c);
        if (!s) continue;
        int x0 = t->cx[c] + 2 * U, room = t->cx[c + 1] - t->cx[c] - 3 * U;
        unsigned fg = sel ? C(ZC_SELECT_TEXT) : t->colour && t->colour(r, c) ? t->colour(r, c) : C(ZC_TEXT);
        if (c == 0 && t->icon) {
            int id = t->icon(r), ip = zt_iconpx(16);
            if (id) zt_icon_draw(zx_win, id, 16, x0, y + (rh - ip) / 2);
            x0 += ip + 2 * U;
            room -= ip + 2 * U;
        }
        int ty = zx_ty(ZF_UI, y, rh);
        if (t->col[c].flags & ZXT_RIGHT) {
            int w = zx_tw(ZF_UI, s);
            zx_text(ZF_UI, w < room ? x0 + room - w : x0, ty, room, fg, (int)bg, s);
        } else
            zx_text(ZF_UI, x0, ty, room, fg, (int)bg, s);
    }
}
void zx_table_draw(struct zx_table *t)
{
    int sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : 3 * U, rows = zx_table_rows(t), rh = zt_th.row;
    int need = t->count > rows, cw = t->w - (need ? sbw : 0);
    place_cols(t, cw);
    if (t->top > t->count - rows) t->top = t->count - rows;
    if (t->top < 0) t->top = 0;
    /* the header */
    zt_fill(zx_win, t->x, t->y, t->w, rh, C(ZC_WINDOW));
    zt_fill(zx_win, t->x, t->y + rh - 1, t->w, 1, C(ZC_BORDER));
    for (int c = 0; c < t->ncol && c < 11; c++) {
        int x0 = t->cx[c] + 2 * U, room = t->cx[c + 1] - t->cx[c] - 3 * U, ty = zx_ty(ZF_SMALL, t->y, rh);
        unsigned fg = c == t->sortcol ? C(ZC_TEXT) : C(ZC_DIM);
        const char *n = t->col[c].name;
        int w = zx_tw(ZF_SMALL, n), ax;
        if (t->col[c].flags & ZXT_RIGHT) { ax = x0 + room - w; zx_text(ZF_SMALL, ax > x0 ? ax : x0, ty, room, fg, (int)C(ZC_WINDOW), n); ax = (ax > x0 ? ax : x0) - 2 * U; }
        else { zx_text(ZF_SMALL, x0, ty, room, fg, (int)C(ZC_WINDOW), n); ax = x0 + w + U; }
        if (c == t->sortcol) {          /* a small triangle: up ascending, down descending */
            int cy = t->y + rh / 2, k = U / 2 + 1;
            for (int i = 0; i <= k; i++) {
                int yy = t->desc ? cy - k / 2 + i : cy + k / 2 - i;
                zt_fill(zx_win, ax + k - i, yy, 2 * i + 1, 1, C(ZC_ACCENT));
            }
        }
        if (c) zt_fill(zx_win, t->cx[c], t->y + U, 1, rh - 2 * U, C(ZC_BORDER));
    }
    for (int r = t->top; r < t->top + rows; r++)
        draw_rowi(t, r, cw);
    int y = t->y + rh + rows * rh;
    if (y < t->y + t->h)
        zt_fill(zx_win, t->x, y, cw, t->y + t->h - y, C(ZC_FIELD));
    t->sb = (struct zx_scroll){ t->x + cw, t->y + rh, sbw, t->h - rh, t->count, rows, t->top, t->sb.drag, t->sb.dy };
    if (need)
        zx_scroll_draw(&t->sb, C(ZC_FIELD));
}
void zx_table_row(struct zx_table *t, int r)
{
    int rows = zx_table_rows(t);
    if (r < t->top || r >= t->top + rows)
        return;
    int sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : 3 * U;
    draw_rowi(t, r, t->w - (t->count > rows ? sbw : 0));
}
int zx_table_head_at(struct zx_table *t, int x, int y)
{
    if (y < t->y || y >= t->y + zt_th.row || x < t->x || x >= t->x + t->w)
        return -1;
    for (int c = 0; c < t->ncol && c < 11; c++)
        if (x >= t->cx[c] && x < t->cx[c + 1])
            return c;
    return -1;
}
int zx_table_at(struct zx_table *t, int x, int y)
{
    int rh = zt_th.row;
    if (x < t->x || x >= t->sb.x || y < t->y + rh || y >= t->y + t->h)
        return -1;
    int r = t->top + (y - t->y - rh) / rh;
    return r < t->count ? r : -1;
}
void zx_table_show(struct zx_table *t)
{
    int rows = zx_table_rows(t);
    if (t->sel >= 0 && t->sel < t->top) t->top = t->sel;
    if (t->sel >= t->top + rows) t->top = t->sel - rows + 1;
}
int zx_table_key(struct zx_table *t, int code)
{
    int rows = zx_table_rows(t), s = t->sel;
    switch (code) {
    case KM_UP: s--; break;
    case KM_DOWN: s++; break;
    case KM_SUP: s -= rows; break;
    case KM_SDOWN: s += rows; break;
    case KM_CUP: s = 0; break;
    case KM_CDOWN: s = t->count - 1; break;
    default: return 0;
    }
    if (s >= t->count) s = t->count - 1;
    if (s < 0) s = t->count ? 0 : -1;
    t->sel = s;
    zx_table_show(t);
    return 1;
}

/* ================================================================ the clipboard, keys */
int zx_copy(const char *text) { return dpy_clip_set(CLIP_TEXT, text, (unsigned)strlen(text)); }
int zx_paste(char *buf, unsigned room)
{
    char type[16];
    unsigned len = 0;
    int r = dpy_clip_get(type, buf, room, &len);
    if (r < 0)
        return r;
    if (strcmp(type, CLIP_TEXT))
        return -ENOENT;
    return r;
}
void zx_keys(struct keyset *ks, const char *defaults, unsigned len)
{
    if (keys_load(ks, defaults, len, zx_app->prog) && zx_verbose)
        dprintf(1, "%s: wrote ~/.config/%s/keys\n", zx_app->prog, zx_app->prog);
    if (ks->bad[0])
        dprintf(2, "%s: %s\n", zx_app->prog, ks->bad);
}
static int prefix;
int zx_action(struct keyset *ks, int k)
{
    const struct kbind *b;
    if (prefix) {
        b = keys_find(ks, prefix, k);
        prefix = 0;
    } else if (keys_prefix(ks, k)) {
        prefix = k;
        return 0;
    } else
        b = keys_find(ks, k, 0);
    return b ? b->act : 0;
}
