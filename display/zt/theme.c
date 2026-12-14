/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's themes (DESIGN D70 7.2; docs/d70-zenith.md 21.3): the one reader of a theme folder, for the kit, the
 * session and settings; and the window manager's side, which decodes the parts and names them for every program. */
#include "libz.h"
#include "zt.h"
#include "png.h"
typedef unsigned char u8;
typedef unsigned short u16;

const char *const zt_partname[ZP_N] = {
    "frame-active", "frame-inactive", "shadow-active", "shadow-inactive",
    "gad-close-n", "gad-close-h", "gad-close-p", "gad-min-n", "gad-min-h", "gad-min-p", "gad-zoom-n", "gad-zoom-h",
    "gad-zoom-p",
    "button-normal", "button-hover", "button-pressed", "button-disabled", "default", "default-hover",
    "default-pressed", "field", "field-disabled", "field-focus", "list", "group", "menu", "focus",
    "check-off", "check-off-hover", "check-on", "check-on-hover", "radio-off", "radio-off-hover", "radio-on",
    "radio-on-hover", "scroll-track", "scroll-thumb", "scroll-thumb-hover", "slider-track", "slider-fill",
    "slider-knob", "slider-knob-hover", "progress-track", "progress-fill", "tab-bar", "tab", "tab-hover",
    "tab-active", "row-select", "row-hover", "menu-select", "tooltip",
};
static const char *const colname[ZC_N] = {
    "desktop", "window", "text", "text-dim", "accent", "accent-text", "select", "select-text", "field", "field-text",
    "border", "panel", "panel-text", "title-active", "title-inactive", "title-text", "title-text-inactive",
    "danger", "ok", "warn", "shadow", "group",
};
/* Daylight's colours: a theme that cannot be read still leaves a readable kit */
static const unsigned defcol[ZC_N] = {
    0x5B7A99, 0xF4F5F7, 0x1E2329, 0x6B7480, 0x2F6FDB, 0xFFFFFF, 0xD6E4FB, 0x1E2329, 0xFFFFFF, 0x1E2329,
    0xC9CED6, 0xF4F5F7, 0x1E2329, 0xE9ECF0, 0xF4F5F7, 0x1E2329, 0x8A929C, 0xD2453C, 0x2E9E5B, 0xD99A1E,
    0x0E1B2C, 0xFBFBFC,
};

static int hexcol(const char *s, unsigned *v)
{
    if (*s != '#' || (strlen(s) != 7 && strlen(s) != 9))
        return -1;
    char *e;
    unsigned long x = strtoul(s + 1, &e, 16);
    if (*e)
        return -1;
    *v = (unsigned)x & 0xFFFFFF;
    return 0;
}
/* tenths from "1.4" or "14" */
static int tenths(const char *s)
{
    int v = atoi(s) * 10;
    const char *d = strchr(s, '.');
    if (d && d[1] >= '0' && d[1] <= '9')
        v += d[1] - '0';
    else if (!d && atoi(s) >= 10)
        v = atoi(s);
    return v;
}
static int sc(const struct zt_theme *t, int px) { return (px * t->q + 1) / 2; }

int zt_settings(char *name)
{
    char path[160];
    const char *h = getenv("HOME");
    int q = 2;
    strcpy(name, "daylight");
    for (int k = 0; k < 2; k++) {
        if (k == 0 && !h)
            continue;
        if (k == 0)
            snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
        else
            strcpy(path, "/etc/zenith");
        u32 n;
        char *f = zslurp(path, 8192, &n);
        if (!f)
            continue;
        for (char *l = f; l && *l;) {
            char *nl = strchr(l, '\n'), *w[2] = { 0, 0 };
            if (nl)
                *nl = 0;
            int c = 0;
            for (char *p = l; *p && c < 2;) {
                while (*p == ' ' || *p == '\t') p++;
                if (!*p || (*p == '#' && (!c || p[1] == ' ' || p[1] == '\t' || !p[1]))) break;   /* (#RRGGBB is a value) */
                w[c++] = p;
                while (*p && *p != ' ' && *p != '\t') p++;
                if (*p) *p++ = 0;
            }
            if (c == 2 && !strcmp(w[0], "theme") && strlen(w[1]) < 24)
                strcpy(name, w[1]);
            else if (c == 2 && !strcmp(w[0], "scale"))
                q = !strcmp(w[1], "2") ? 4 : !strcmp(w[1], "1.5") ? 3 : 2;
            l = nl ? nl + 1 : 0;
        }
        free(f);
        return q;
    }
    return q;
}
int zt_settings_set(const char *theme)
{
    char path[160], name[24];
    const char *h = getenv("HOME");
    if (!h)
        return -ENOENT;
    int q = zt_settings(name);
    snprintf(path, sizeof path, "%s/.config", h);
    sys_mkdir(path);
    snprintf(path, sizeof path, "%s/.config/zenith", h);
    sys_mkdir(path);
    snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
    char b[200];
    int n = snprintf(b, sizeof b, "# Zenith's settings (docs/d70-zenith.md 21.3)\ntheme %s\nscale %s\n", theme,
                     q == 4 ? "2" : q == 3 ? "1.5" : "1");
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0)
        return fd;
    int r = sys_write(fd, b, (u32)n);
    sys_close(fd);
    return r < 0 ? r : 0;
}

/* a PNG's size from its header (no decoding) -> 0, -1 */
static int png_size(const char *path, unsigned short *w, unsigned short *h)
{
    u8 b[24];
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    int n = sys_read(fd, b, sizeof b);
    sys_close(fd);
    if (n != 24 || memcmp(b + 12, "IHDR", 4))
        return -1;
    u32 W = (u32)b[16] << 24 | (u32)b[17] << 16 | (u32)b[18] << 8 | b[19];
    u32 H = (u32)b[20] << 24 | (u32)b[21] << 16 | (u32)b[22] << 8 | b[23];
    if (!W || !H || W > 2048 || H > 2048)
        return -1;
    *w = (unsigned short)W;
    *h = (unsigned short)H;
    return 0;
}
static int part_of(const char *n)
{
    for (int i = 0; i < ZP_N; i++)
        if (!strcmp(zt_partname[i], n))
            return i;
    return -1;
}
static int isdir(const char *p)
{
    struct ustat st;
    return sys_stat(p, &st) == 0 && (st.mode & 0170000) == 0040000;
}

int zt_theme_read(struct zt_theme *t, const char *name, int q)
{
    char nm[24], path[160];
    if (!name) {
        int sq = zt_settings(nm);
        if (!q) q = sq;
        name = nm;
    }
    memset(t, 0, sizeof *t);
    t->q = (u8)(q == 3 || q == 4 ? q : 2);
    memcpy(t->col, defcol, sizeof defcol);
    for (int i = 0; i < 16; i++)
        t->classic[i] = defcol[i % ZC_N];
    t->unit = (short)sc(t, 4);
    t->control = (short)sc(t, 24);
    t->pad = t->gap = (short)sc(t, 8);
    t->row = (short)sc(t, 24);
    t->scrollbar = (short)sc(t, 12);
    t->gamma = 12;
    static const char *const fdef[ZF_N] = { "go", "go-medium", "go-medium", "go", "go", "go-medium" };
    static const u8 fsz[ZF_N] = { 14, 14, 14, 14, 12, 20 };
    for (int i = 0; i < ZF_N; i++) {
        strcpy(t->font[i].name, fdef[i]);
        t->font[i].size = (u8)sc(t, fsz[i]);
    }
    if (strlen(name) >= sizeof t->name || strchr(name, '/'))
        return -EINVAL;
    strcpy(t->name, name);
    strcpy(t->title, name);
    const char *h = getenv("HOME");
    snprintf(t->dir, sizeof t->dir, "%s/.config/zenith/themes/%s", h ? h : "/", name);
    if (!h || !isdir(t->dir))
        snprintf(t->dir, sizeof t->dir, "/usr/share/themes/%s", name);
    snprintf(path, sizeof path, "%s/theme", t->dir);
    u32 n;
    char *f = zslurp(path, 32768, &n);
    if (!f)
        return -zerrno;
    if (t->q == 4) {                    /* 2x: the 2x pictures when the theme has them */
        snprintf(path, sizeof path, "%s/2x", t->dir);
        t->x2 = (u8)isdir(path);
    }
    u8 ins[ZP_N][4], out[ZP_N];
    int group = 0;                      /* a group colour given (else the window's) */
    memset(ins, 0, sizeof ins);
    memset(out, 0, sizeof out);
    for (char *l = f; l && *l;) {
        char *nl = strchr(l, '\n'), *w[18];
        if (nl)
            *nl = 0;
        int c = 0;
        for (char *p = l; *p && c < 18;) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p || (*p == '#' && (!c || p[1] == ' ' || p[1] == '\t' || !p[1]))) break;   /* (#RRGGBB is a value) */
            w[c++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = 0;
        }
        l = nl ? nl + 1 : 0;
        if (c < 2)
            continue;
        int k = -1, v = atoi(w[1]);
        for (int i = 0; i < ZC_N && k < 0 && w[1][0] == '#'; i++)    /* ("shadow" is a colour and the shadow's extent) */
            if (!strcmp(w[0], colname[i]))
                k = i;
        if (k >= 0) {
            hexcol(w[1], &t->col[k]);
            group |= k == ZC_GROUP;
            continue;
        }
        if (!strcmp(w[0], "name") && strlen(w[1]) < sizeof t->title) strcpy(t->title, w[1]);
        else if (!strcmp(w[0], "dark")) t->dark = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "gamma")) { int g = tenths(w[1]); t->gamma = (u8)(g >= 10 && g <= 30 ? g : 12); }
        else if (!strcmp(w[0], "classic") && c == 17)
            for (int i = 0; i < 16; i++) hexcol(w[1 + i], &t->classic[i]);
        else if (!strcmp(w[0], "unit")) t->unit = (short)sc(t, v);
        else if (!strcmp(w[0], "control")) t->control = (short)sc(t, v * 4);
        else if (!strcmp(w[0], "pad")) t->pad = (short)sc(t, v * 4);
        else if (!strcmp(w[0], "gap")) t->gap = (short)sc(t, v * 4);
        else if (!strcmp(w[0], "row")) t->row = (short)sc(t, v * 4);
        else if (!strcmp(w[0], "radius")) t->radius = (short)sc(t, v);
        else if (!strcmp(w[0], "scrollbar")) t->scrollbar = (short)sc(t, v * 4);
        else if (!strcmp(w[0], "frame") && c == 5)
            for (int i = 0; i < 4; i++) t->frame[i] = (u8)atoi(w[1 + i]);
        else if (!strcmp(w[0], "title")) t->tbar = (u8)v;
        else if (!strcmp(w[0], "corners") && c == 3) { t->corners[0] = (u8)v; t->corners[1] = (u8)atoi(w[2]); }
        else if (!strcmp(w[0], "title-centre")) t->centre = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "title-pad")) t->tpad = (u8)v;
        else if (!strcmp(w[0], "gadget-y")) t->gady = (u8)v;
        else if (!strcmp(w[0], "shadow") && c == 5)
            for (int i = 0; i < 4; i++) t->shadow[i] = (u8)atoi(w[1 + i]);
        else if (!strcmp(w[0], "gadget") && c == 4) {
            int g = !strcmp(w[1], "close") ? 0 : !strcmp(w[1], "min") ? 1 : !strcmp(w[1], "zoom") ? 2 : -1, x = atoi(w[3]);
            if (g >= 0 && x > 0 && x < 128)
                t->gadx[g] = (u8)(!strcmp(w[2], "right") ? 128 + x : x);
        } else if (!strncmp(w[0], "font-", 5) && c == 3) {
            static const char *const fr[ZF_N] = { "ui", "bold", "title", "mono", "small", "head" };
            for (int i = 0; i < ZF_N; i++)
                if (!strcmp(w[0] + 5, fr[i]) && strlen(w[1]) < 24 && atoi(w[2]) > 0 && atoi(w[2]) < 100) {
                    strcpy(t->font[i].name, w[1]);
                    t->font[i].size = (u8)sc(t, atoi(w[2]));
                }
        } else if (!strcmp(w[0], "pointer-hot") && c == 3) { t->hotx = (u8)v; t->hoty = (u8)atoi(w[2]); }
        else if (!strcmp(w[0], "wallpaper") && c >= 3) {
            if (!strcmp(w[1], "gradient") && c == 4 && !hexcol(w[2], &t->wall[0]) && !hexcol(w[3], &t->wall[1]))
                t->wallkind = 1;
            else if (!strcmp(w[1], "tile") && strlen(w[2]) < sizeof t->walltile && !strchr(w[2], '/')) {
                strcpy(t->walltile, w[2]);
                t->wallkind = 2;
            }
        } else if (!strcmp(w[0], "inset") && c == 6 && (k = part_of(w[1])) >= 0)
            for (int i = 0; i < 4; i++) ins[k][i] = (u8)atoi(w[2 + i]);
        else if (!strcmp(w[0], "outset") && c == 3 && (k = part_of(w[1])) >= 0)
            out[k] = (u8)atoi(w[2]);
    }
    free(f);
    /* a hostile theme's numbers kept sane: the kit divides by some of them */
    if (t->unit < 1 || t->unit > 32) t->unit = (short)sc(t, 4);
    if (t->control < 8 || t->control > 128) t->control = (short)sc(t, 24);
    if (t->row < 8 || t->row > 128) t->row = (short)sc(t, 24);
    if (t->scrollbar < 4 || t->scrollbar > 64) t->scrollbar = (short)sc(t, 12);
    if (t->pad < 0 || t->pad > 64) t->pad = (short)sc(t, 8);
    if (t->gap < 0 || t->gap > 64) t->gap = (short)sc(t, 8);
    if (t->radius < 0 || t->radius > 64) t->radius = 0;
    if (!group)
        t->col[ZC_GROUP] = t->col[ZC_WINDOW];
    for (int i = 0; i < ZP_N; i++) {    /* the parts' sizes from their files; insets doubled with the 2x ones */
        struct zt_part *p = &t->part[i];
        int x2 = t->x2 && i >= ZP_BUTTON;   /* (the frames, shadows and gadgets: 1x at every scale, as the frame's
                                         * numbers are: dpystyle2's gadget places reach 127 pixels) */
        snprintf(path, sizeof path, "%s/%s%s.png", t->dir, x2 ? "2x/" : "", zt_partname[i]);
        if (png_size(path, &p->w, &p->h) < 0)
            continue;
        int m = x2 ? 2 : 1;
        for (int k = 0; k < 4; k++)
            p->ins[k] = (u8)(ins[i][k] * m);
        p->out = (u8)(out[i] * m);
    }
    return 0;
}

int zt_theme_find(struct zt_theme *t)
{
    char nm[DPYIMG_NAME];
    int n = 0;
    for (int i = 0; i < ZP_N; i++) {
        snprintf(nm, sizeof nm, "zt/%s", zt_partname[i]);
        int id = t->part[i].w ? dpy_image_find(nm) : -ENOENT;
        t->part[i].id = (unsigned short)(id > 0 ? id : 0);
        n += id > 0;
    }
    return n;
}

/* ---- the window manager's side ---- */
static void *al(unsigned n) { return malloc(n); }
static unsigned mul8(unsigned a, unsigned b) { unsigned v = a * b + 128; return (v + (v >> 8)) >> 8; }
/* a PNG decoded and uploaded as IMG_ARGB (premultiplied) -> its id, -errno; its size in *w, *h */
int zt_png_upload(const char *path, int *w, int *h)
{
    u32 n;
    u8 *f = (u8 *)zslurp(path, 1u << 20, &n);
    if (!f)
        return -zerrno;
    struct png pg;
    const char *why = png_decode(f, n, &pg, al, free);
    free(f);
    if (why) {
        dprintf(2, "zenith: %s: %s\n", path, why);
        return -EINVAL;
    }
    unsigned *px = (unsigned *)pg.rgba;
    for (int k = 0; k < pg.w * pg.h; k++) {
        const u8 *s = pg.rgba + 4 * k;
        unsigned a = s[3];
        px[k] = a << 24 | mul8(s[0], a) << 16 | mul8(s[1], a) << 8 | mul8(s[2], a);
    }
    int id = dpy_image_argb(pg.w, pg.h, px);
    *w = pg.w;
    *h = pg.h;
    free(pg.rgba);
    return id;
}
static u16 pub[ZP_N + 1];
int zt_wmfont;                          /* the title font this program holds as the window manager */               /* the images this program named last (freed after the next theme's) */
static unsigned short rgb12(unsigned v) { return (unsigned short)((v >> 12 & 0xF00) | (v >> 8 & 0xF0) | (v >> 4 & 0xF)); }

int zt_theme_publish(struct zt_theme *t)
{
    char path[180], nm[DPYIMG_NAME];
    u16 now[ZP_N + 1];
    memset(now, 0, sizeof now);
    /* the frame's numbers within DPY_WM_STYLE2's ranges first: a theme the server would refuse changes nothing */
    if (t->frame[0] > 64 || t->frame[1] > 64 || t->frame[2] > 64 || t->frame[3] > 64 || t->tbar > t->frame[1] ||
        t->corners[0] > 32 || t->corners[1] > 32 || t->corners[0] > t->frame[1] || t->corners[1] > t->frame[3] ||
        t->shadow[0] > 64 || t->shadow[1] > 64 || t->shadow[2] > 64 || t->shadow[3] > 64) {
        dprintf(2, "zenith: theme %s: its frame's numbers are out of range\n", t->name);
        return -EINVAL;
    }
    for (int i = 0; i < ZP_N; i++) {
        int w, h;
        snprintf(path, sizeof path, "%s/%s%s.png", t->dir, t->x2 && i >= ZP_BUTTON ? "2x/" : "", zt_partname[i]);
        if (!t->part[i].w)
            continue;
        int id = zt_png_upload(path, &w, &h);
        if (id <= 0)
            continue;
        snprintf(nm, sizeof nm, "zt/%s", zt_partname[i]);
        if (dpy_image_name(id, nm) < 0) {
            dpy_image_free(id);
            continue;
        }
        now[i] = (u16)id;
        t->part[i].id = (unsigned short)id;
    }
    for (int i = 0; i < ZP_N; i++)      /* a part the new theme lacks: its old name goes */
        if (!now[i] && pub[i]) {
            snprintf(nm, sizeof nm, "zt/%s", zt_partname[i]);
            dpy_image_name(0, nm);
            t->part[i].id = 0;
        }
    /* the classic palette (classic programs, ZINE's guests) and the drag, then the frames */
    struct dpystyle st;
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    for (int i = 0; i < 16; i++)
        st.palette[i] = rgb12(t->classic[i]);
    st.left = st.right = st.bottom = 1;
    st.top = 12;
    st.title = 11;
    st.border[0] = st.border[1] = 15;
    st.bar[0] = 5; st.bar[1] = 4;
    st.text[0] = 6; st.text[1] = 7;
    st.gadx[0] = 128 + 10;
    dpy_call(DPY_WM_STYLE, (unsigned)&st, 0, 0, 0);
    struct dpystyle2 s2;
    memset(&s2, 0, sizeof s2);
    s2.size = sizeof s2;
    int m = 1;                          /* (frames at 1x on every scale for now: see zt_theme_read) */
    s2.left = (u8)(t->frame[0] * m);
    s2.top = (u8)(t->frame[1] * m);
    s2.right = (u8)(t->frame[2] * m);
    s2.bottom = (u8)(t->frame[3] * m);
    s2.title = (u8)(t->tbar * m);
    s2.rtop = (u8)(t->corners[0] * m);
    s2.rbot = (u8)(t->corners[1] * m);
    s2.gamma = t->gamma;
    s2.flags = t->centre ? DS2_CENTRE : 0;
    s2.gady = (u8)(t->gady * m);
    s2.tpad = (u8)(t->tpad * m);
    s2.title_rgb[0] = t->col[ZC_TTEXT_I];
    s2.title_rgb[1] = t->col[ZC_TTEXT_A];
    s2.frame_rgb[0] = t->col[ZC_TITLE_I];
    s2.frame_rgb[1] = t->col[ZC_TITLE_A];
    const struct zt_part *fa = &t->part[ZP_FRAME_A];
    int fok = fa->w > fa->ins[0] + fa->ins[2] && fa->h > fa->ins[1] + fa->ins[3];  /* (a frame without a middle
                                         * row or column would leave the frame's sides undrawn: the flat colour) */
    s2.frame[0] = fok ? t->part[ZP_FRAME_I].id : 0;
    s2.frame[1] = fok ? t->part[ZP_FRAME_A].id : 0;
    memcpy(s2.fins, t->part[ZP_FRAME_A].ins, 4);
    s2.shadow[0] = t->part[ZP_SHADOW_I].id;
    s2.shadow[1] = t->part[ZP_SHADOW_A].id;
    memcpy(s2.sins, t->part[ZP_SHADOW_A].ins, 4);
    for (int i = 0; i < 4; i++)
        s2.sext[i] = (u8)(t->shadow[i] * m);
    for (int i = 0; i < 9; i++)
        s2.gad[i] = t->part[ZP_GAD + i].id;
    for (int i = 0; i < 3; i++)
        s2.gadx[i] = (u8)(t->gadx[i] >= 128 ? 128 + (t->gadx[i] - 128) * m : t->gadx[i] * m);
    /* the title's font: the table's, held by this program for as long as it is the manager */
    static int tfont;
    struct dpyfont fi;
    int f = dpy_fontload(t->font[ZF_TITLE].name, (t->font[ZF_TITLE].size * 2 + t->q / 2) / t->q, DPYFN_SMOOTH, &fi);
    s2.font = (unsigned short)(f > 0 ? f : DPYF_UI);
    s2.drag = 0;                        /* (the whole window: a card and the deep screen) */
    int r = dpy_style2(&s2);
    if (r < 0) {                        /* refused: the new pictures go, the last theme's keep their names */
        for (int i = 0; i < ZP_N; i++) {
            snprintf(nm, sizeof nm, "zt/%s", zt_partname[i]);
            if (now[i])
                dpy_image_free(now[i]);
            if (pub[i])
                dpy_image_name(pub[i], nm);
        }
        if (f > 0 && f != tfont && !zt_font_held(f))
            dpy_fontfree(f);
        return r;
    }
    if (tfont > 0 && tfont != f && !zt_font_held(tfont))
        dpy_fontfree(tfont);            /* (a client holds a font once: not one the kit uses too) */
    tfont = f > 0 ? f : 0;
    zt_wmfont = tfont;
    /* the pointer */
    int w, h;
    snprintf(path, sizeof path, "%s/%spointer.png", t->dir, t->x2 ? "2x/" : "");
    int pid = zt_png_upload(path, &w, &h);
    if (pid > 0) {
        int hx = t->hotx * m, hy = t->hoty * m;
        dpy_pointer2(pid, hx < w ? hx : 0, hy < h ? hy : 0);
        dpy_image_free(pid);            /* (copied by the server) */
    }
    for (int i = 0; i < ZP_N; i++)      /* the last theme's images: no longer named, freed */
        if (pub[i] && pub[i] != now[i])
            dpy_image_free(pub[i]);
    memcpy(pub, now, sizeof pub);
    return r;
}
