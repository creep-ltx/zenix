/* SPDX-License-Identifier: GPL-2.0-only */
/* The small tools' shared helpers (zx.h; DESIGN D71 3; D112 10.4 A: the drawn frame is gone, the tools are made of
 * the kit's classes). */
#include "zx.h"
#include <stdarg.h>

int zx_win = -1, U = 4, zx_verbose;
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

/* ================================================================ verbose lines, fonts, the connection */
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
void zx_size(char *o, unsigned s)
{
    if (s < 1024) snprintf(o, 16, "%u B", s);
    else if (s < 1024 * 1024) snprintf(o, 16, "%u.%u KB", s / 1024, s % 1024 * 10 / 1024);
    else if (s < 1024u * 1024 * 1024) snprintf(o, 16, "%u.%u MB", s >> 20, (s & 0xFFFFF) * 10 >> 20);
    else snprintf(o, 16, "%u.%u GB", s >> 30, (s >> 20 & 1023) * 10 >> 10);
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
