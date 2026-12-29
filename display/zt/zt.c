/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt's widgets, windows and loop (DESIGN D70 8; zt.h). Layout: boxes stack their children along one axis with the
 * theme's gap, a child takes its wanted size, ZWF_GROW children share what is left, ZWF_FILL ones the box's whole
 * width (or height). Every size comes from the theme's grid (unit, control, pad, gap, row) at the scale, so a theme or
 * a scale change lays everything out again. Drawing: a widget fills its rectangle with its background and draws
 * itself (parts as nine-part pictures, smooth text); text on a plain background takes the server's fast path (an
 * opaque background), text on a picture is blended. */
#include "libz.h"
#include "ztint.h"
#include "../keys.h"

/* the theme in use. D112 (docs/d112-zenith-prefs.md 2.3, 5): programs built against __zl_abi_6 read margin, bar and
 * status right after the struct (zt_theme had grown, against D74's freeze); its storage keeps them there for those, the
 * struct itself is back at its frozen size and the values are zt_lk's */
static struct zt_th6 { struct zt_theme t; short margin, bar, status; } zt_th6;
extern struct zt_theme zt_th __attribute__((alias("zt_th6")));
struct zt_look zt_lk;
/* D108 step 2's heights from the step s (theme.c, after the kit's own theme was read): zt_lk's, and the old place's */
void zt__look_heights(int s)
{
    zt_lk.margin = zt_th6.margin = (short)((3 * s + 1) / 2);
    zt_lk.bar = zt_th6.bar = (short)(zt_th.control + s);
    zt_lk.status = zt_th6.status = (short)(zt_th.font[ZF_SMALL].size + s);
}
struct dpycaps zt_caps;
struct dpyfont zt_font[ZF_N];
int zt_rgb;
int (*zt_event_hook)(struct dpyev *e);
void (*zt_theme_hook)(void);
void (*zt_lost_hook)(void);
static struct zt_win *wins;
static int running;
static void reap(void);

int zt_px(int units) { return units * zt_th.unit; }

/* ---- icons (D70 stage 8): the theme's shared images "icon/16/NAME" and "icon/32/NAME", found once a theme ---- */
static int icid[ZI_N][2];               /* 0 not asked yet, -1 none, else the id */
int zt_iconpx(int size) { return zt_th.x2 ? 2 * size : size; }
int zt_icon(const char *name, int size)
{
    int k = size >= 32;
    if (!zt_rgb || !name)
        return 0;
    for (int i = 0; i < ZI_N; i++)
        if (!strcmp(zt_iconname[i], name)) {
            if (!icid[i][k]) {
                char nm[DPYIMG_NAME];
                snprintf(nm, sizeof nm, "icon/%d/%s", k ? 32 : 16, name);
                int id = dpy_image_find(nm);
                icid[i][k] = id > 0 ? id : -1;
            }
            return icid[i][k] > 0 ? icid[i][k] : 0;
        }
    return 0;
}
void zt_icon_draw(int win, int id, int size, int x, int y)
{
    int p = zt_iconpx(size);
    if (id > 0)
        dpy_rimage(win, id, 0, 0, p, p, x, y, 255);
}

/* ---- the pens, for a server without Zenith's drawing ---- */
static struct { unsigned rgb; int pen; } own[2] = { { 0, -1 }, { 0, -1 } };       /* a role's pen that is not the nearest: lines, what is chosen */
static struct { unsigned rgb; int pen; } known[16];     /* the last answers (48 products each on a 68020): pens_read forgets them */
static int pen_not(unsigned c, unsigned without, int far)        /* the nearest pen to c but those of the mask; far: the farthest */
{
    int best = 0;
    unsigned bd = ~0u;
    for (int i = 0; i < 16; i++) {
        if (without >> i & 1)
            continue;
        unsigned p = zt_th.classic[i];
        int dr = (int)(p >> 16 & 255) - (int)(c >> 16 & 255), dg = (int)(p >> 8 & 255) - (int)(c >> 8 & 255),
            db = (int)(p & 255) - (int)(c & 255);
        unsigned d = (unsigned)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
        if (far)
            d = 0xFFFFFFu - d;
        if (d < bd)
            bd = d, best = i;
    }
    return best;
}
static int pen_of(unsigned c)
{
    int h = (int)((c ^ c >> 7 ^ c >> 13) & 15);
    if (known[h].rgb == c && known[h].pen >= 0)
        return known[h].pen;
    int p = pen_not(c, 0, 0);
    for (int i = 0; i < 2; i++)
        if (own[i].pen >= 0 && own[i].rgb == c)
            p = own[i].pen;
    known[h].rgb = c;
    known[h].pen = p;
    return p;
}

/* the screen's own colours (the desktop's theme gives them), not the kit theme's: the nearest pen is chosen among those
 * that are there; a screen of 4 or 8 pens shows the first ones again for the rest */
static void pens_read(void)
{
    unsigned short p[16];
    if (zt_rgb)
        return;
    int d = dpy_palette(p, 16), m = d > 0 && d < 4 ? (1 << d) - 1 : 15;
    for (int i = 0; i < 16 && d > 0; i++) {
        unsigned c = p[i & m];
        zt_th.classic[i] = ((c >> 8 & 15) << 16 | (c >> 4 & 15) << 8 | (c & 15)) * 17;
    }
    /* few colours: a line, or what is chosen, must not become the ground it lies on */
    own[0].pen = own[1].pen = -1;
    memset(known, 0xFF, sizeof known);
    int f = pen_not(zt_th.col[ZC_FIELD], 0, 0), w = pen_not(zt_th.col[ZC_WINDOW], 0, 0);
    static const unsigned char role[2] = { ZC_BORDER, ZC_SELECT };
    for (int i = 0; i < 2; i++) {
        unsigned c = zt_th.col[role[i]];
        int q = pen_not(c, 0, 0);
        if (q != f && q != w)
            continue;
        own[i].rgb = c;
        own[i].pen = pen_not(i ? zt_th.col[ZC_SELECT_TEXT] : c, 1u << f | 1u << w | ~0u << (m + 1), i);     /* (chosen: what its text stands out from) */
    }
}
/* D127: a server of pens draws each text on a box: the pen lying under a text that asks for none (bg -1) is the last
 * fill's that holds its start. The fills last made are kept, lines aside; the largest stays when room is needed */
#define NUNDER 24
static struct { int win; short x0, y0, x1, y1; unsigned char pen; } under[NUNDER];
static int nunder;
static void under_add(int win, int x, int y, int w, int h, int pen)
{
    int n = 0, big = 0;
    long most = 0;
    if (w < 4 || h < 4)
        return;
    for (int i = 0; i < nunder; i++)    /* the ones it covers go */
        if (under[i].win != win || under[i].x0 < x || under[i].y0 < y || under[i].x1 > x + w || under[i].y1 > y + h)
            under[n++] = under[i];
    if (n == NUNDER) {
        for (int i = 0; i < n; i++) {
            long a = (long)(under[i].x1 - under[i].x0) * (under[i].y1 - under[i].y0);
            if (a > most) most = a, big = i;
        }
        int out = big ? 0 : 1;
        memmove(&under[out], &under[out + 1], sizeof under[0] * (unsigned)(--n - out));
    }
    under[n].win = win, under[n].pen = (unsigned char)pen;
    under[n].x0 = (short)x, under[n].y0 = (short)y, under[n].x1 = (short)(x + w), under[n].y1 = (short)(y + h);
    nunder = n + 1;
}
static int under_pen(int win, int x, int y, int h)      /* (its top line, else its middle: a text may stand half outside) */
{
    for (int k = 1; k <= h / 2; k += h / 2 - 1)
        for (int i = nunder - 1; i >= 0; i--)
            if (under[i].win == win && x >= under[i].x0 && x < under[i].x1 && y + k >= under[i].y0 && y + k < under[i].y1)
                return under[i].pen;
    return pen_of(zt_th.col[ZC_WINDOW]);
}
void zt_fill(int win, int x, int y, int w, int h, unsigned rgb)
{
    if (w <= 0 || h <= 0)
        return;
    if (zt_rgb)
        dpy_rfill(win, x, y, w, h, rgb | 0xFF000000u);
    else {
        int p = pen_of(rgb);
        under_add(win, x, y, w, h, p);
        dpy_fill(win, x, y, w, h, p);
    }
}
int zt_cpu_fast(void)
{
    u32 zi[8] = { 0 };
    if (sys_machine(zi, 8) < 0)
        return 0;
    return (zi[UZI_ATTN] & UZA_FASTCPU) || uzi_emu68(zi);
}
int zt_textw(int f, const char *s, int n)
{
    int w = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0x80)
            return zt_rgb ? dpy_rtextw(zt_font[f].id, s, n) : dpy_textw(&zt_font[f], s, n);
        w += zt_font[f].adv[c];
    }
    return w;
}
void zt_text(int win, int f, int x, int y, unsigned fg, int bg, const char *s, int n)
{
    if (n <= 0)
        return;
    if (zt_rgb)
        dpy_rtext(win, &zt_font[f], x, y, fg | 0xFF000000u, bg < 0 ? 0 : (unsigned)bg | 0xFF000000u, 0, s, n);
    else
        dpy_textf(win, &zt_font[f], x, y, pen_of(fg), bg < 0 ? under_pen(win, x + 1, y, zt_font[f].height < 6 ? 6 : zt_font[f].height) : pen_of((unsigned)bg), 0, s, n);
}
/* a part missing from the theme (or a server without pictures): its colours, a fill and a 1-pixel edge */
static const unsigned char flat0[ZP_N][2] = {
    [ZP_BUTTON] = { ZC_FIELD, ZC_BORDER }, [ZP_BUTTON_H] = { ZC_FIELD, ZC_DIM }, [ZP_BUTTON_P] = { ZC_SELECT, ZC_DIM },
    [ZP_BUTTON_D] = { ZC_WINDOW, ZC_BORDER }, [ZP_DEF] = { ZC_ACCENT, ZC_ACCENT }, [ZP_DEF_H] = { ZC_ACCENT, ZC_TEXT },
    [ZP_DEF_P] = { ZC_ACCENT, ZC_TEXT }, [ZP_FIELD] = { ZC_FIELD, ZC_BORDER }, [ZP_FIELD_D] = { ZC_WINDOW, ZC_BORDER },
    [ZP_FIELD_F] = { ZC_FIELD, ZC_ACCENT }, [ZP_LIST] = { ZC_FIELD, ZC_BORDER }, [ZP_GROUP] = { ZC_GROUP, ZC_BORDER },
    [ZP_MENU] = { ZC_FIELD, ZC_BORDER }, [ZP_CHECK0] = { ZC_FIELD, ZC_DIM }, [ZP_CHECK0_H] = { ZC_FIELD, ZC_TEXT },
    [ZP_CHECK1] = { ZC_ACCENT, ZC_ACCENT }, [ZP_CHECK1_H] = { ZC_ACCENT, ZC_TEXT }, [ZP_RADIO0] = { ZC_FIELD, ZC_DIM },
    [ZP_RADIO0_H] = { ZC_FIELD, ZC_TEXT }, [ZP_RADIO1] = { ZC_ACCENT, ZC_ACCENT }, [ZP_RADIO1_H] = { ZC_ACCENT, ZC_TEXT },
    [ZP_TRACK] = { ZC_WINDOW, ZC_WINDOW }, [ZP_THUMB] = { ZC_BORDER, ZC_BORDER }, [ZP_THUMB_H] = { ZC_DIM, ZC_DIM },
    [ZP_STRACK] = { ZC_BORDER, ZC_BORDER }, [ZP_SFILL] = { ZC_ACCENT, ZC_ACCENT }, [ZP_KNOB] = { ZC_FIELD, ZC_DIM },
    [ZP_KNOB_H] = { ZC_FIELD, ZC_ACCENT }, [ZP_PTRACK] = { ZC_BORDER, ZC_BORDER }, [ZP_PFILL] = { ZC_ACCENT, ZC_ACCENT },
    [ZP_TAB_A] = { ZC_FIELD, ZC_BORDER }, [ZP_ROWSEL] = { ZC_SELECT, ZC_SELECT }, [ZP_MENUSEL] = { ZC_SELECT, ZC_SELECT },
    [ZP_TOOLTIP] = { ZC_TEXT, ZC_TEXT },
};
/* D112 step 5 (docs/d112-zenith-prefs.md 4.3): the colours in use (flat0's, a style's at the theme's load) and the
 * parts whose pictures a style puts aside (drawn from these colours: the same path as a theme without them) */
static unsigned char flat[ZP_N][2];
static unsigned nopic[(ZP_N + 31) / 32];
void zt__styles(const unsigned char *st)
{
    static const unsigned char parts[ZT_NSTYLE][5] = {    /* (each kind's parts; 0 ends) */
        { ZP_BUTTON, ZP_BUTTON_H, ZP_BUTTON_P, ZP_BUTTON_D, 0 }, { ZP_FIELD, ZP_FIELD_D, ZP_FIELD_F, 0 }, { ZP_LIST, 0 },
        { ZP_GROUP, 0 }, { ZP_TRACK, ZP_THUMB, ZP_THUMB_H, 0 },
        { ZP_STRACK, ZP_SFILL, ZP_KNOB, ZP_KNOB_H, 0 }, { ZP_MENU, ZP_MENUSEL, 0 },      /* (D112 step 9) */
        { ZP_TABBAR, ZP_TAB, ZP_TAB_H, ZP_TAB_A, 0 } };
    memcpy(flat, flat0, sizeof flat);
    memset(nopic, 0, sizeof nopic);
    for (int k = 0; k < ZT_NSTYLE; k++) {
        zt_lk.style[k] = st[k];
        if (st[k] == ZTS_PICTURE)
            continue;
        for (int j = 0; j < 5 && parts[k][j]; j++) {
            int p = parts[k][j], hot = p == ZP_BUTTON_H || p == ZP_BUTTON_P || p == ZP_FIELD_F || p == ZP_THUMB_H ||
                                       p == ZP_SFILL || p == ZP_KNOB_H || p == ZP_MENUSEL || p == ZP_TAB_H || p == ZP_TAB_A;
            nopic[p >> 5] |= 1u << (p & 31);
            if (st[k] == ZTS_LINE && !hot)              /* only the edge, on the window's colour */
                flat[p][0] = k == 3 ? ZC_GROUP : ZC_WINDOW;
            else if (st[k] == ZTS_PLAIN && !hot)        /* nothing until the pointer is over it */
                flat[p][0] = flat[p][1] = 0;
            else if (st[k] == ZTS_NONE)                 /* a frame not drawn: its colour inside, no edge */
                flat[p][1] = flat[p][0];
            else if (st[k] == ZTS_THIN && p == ZP_TRACK)        /* the scroll bar's thumb alone */
                flat[p][0] = flat[p][1] = 0;
        }
    }
}
/* a part's shared image, found when first drawn (D70 stage 10: a program uses a few of the theme's parts; finding all
 * 52 at start was a request each, about 0.17 s of a program's start on a 14 MHz 68020) -> its id, 0 none */
static unsigned pfound[(ZP_N + 31) / 32];
static void parts_unknown(void) { memset(pfound, 0, sizeof pfound); }
static unsigned partid(int part)
{
    struct zt_part *p = &zt_th.part[part];
    if (!(pfound[part >> 5] >> (part & 31) & 1)) {
        pfound[part >> 5] |= 1u << (part & 31);
        char nm[DPYIMG_NAME];
        snprintf(nm, sizeof nm, "zt/%s", zt_partname[part]);
        int id = zt_rgb && p->w && !(nopic[part >> 5] >> (part & 31) & 1) ? dpy_image_find(nm) : -ENOENT;
        p->id = (unsigned short)(id > 0 ? id : 0);
        if (id <= 0)                    /* (not published, or a style's: drawn from the colours, its size line not
                                         * trusted) */
            p->w = p->h = 0;
    }
    return p->id;
}
void zt_part(int win, int part, int x, int y, int w, int h)
{
    const struct zt_part *p = &zt_th.part[part];
    partid(part);
    if (zt_rgb && p->id) {
        int o = p->out;
        if (part == ZP_FOCUS)
            dpy_nine(win, p->id, p->ins[0], p->ins[1], p->ins[2], p->ins[3], x - o, y - o, w + 2 * o, h + 2 * o,
                     255 | NINE_HOLLOW);
        else
            dpy_nine(win, p->id, p->ins[0], p->ins[1], p->ins[2], p->ins[3], x - o, y - o, w + 2 * o, h + 2 * o, 255);
        return;
    }
    if (part == ZP_FOCUS) {             /* a 1-pixel accent edge */
        unsigned c = zt_th.col[ZC_ACCENT];
        zt_fill(win, x - 2, y - 2, w + 4, 1, c);
        zt_fill(win, x - 2, y + h + 1, w + 4, 1, c);
        zt_fill(win, x - 2, y - 1, 1, h + 2, c);
        zt_fill(win, x + w + 1, y - 1, 1, h + 2, c);
        return;
    }
    if (!flat[part][0] && !flat[part][1])
        return;                         /* (a part with no flat look: nothing) */
    zt_fill(win, x, y, w, h, zt_th.col[flat[part][1]]);
    zt_fill(win, x + 1, y + 1, w - 2, h - 2, zt_th.col[flat[part][0]]);
}
static int pw(int part, int dflt) { return zt_th.part[part].w ? zt_th.part[part].w : dflt; }
static int ph(int part, int dflt) { return zt_th.part[part].h ? zt_th.part[part].h : dflt; }
/* an image part at its own size (check boxes, knobs) */
static void zt_img(int win, int part, int x, int y)
{
    const struct zt_part *p = &zt_th.part[part];
    if (zt_rgb && partid(part))
        dpy_rimage(win, p->id, 0, 0, p->w, p->h, x, y, 255);
    else
        zt_part(win, part, x, y, pw(part, 16), ph(part, 16));
}
/* the top line of text in font f centred in a box of height h at y: its capitals' middle on the box's middle */
static int text_y(int f, int y, int h)
{
    int cap = (zt_font[f].baseline * 3 + 2) / 4;
    return y + (h + cap) / 2 - zt_font[f].baseline;
}
int zt__text_y(int f, int y, int h) { return text_y(f, y, h); }
int zt__pw(int part, int dflt) { return pw(part, dflt); }
int zt__ph(int part, int dflt) { return ph(part, dflt); }
short zt__clip[4];

/* ---- fonts and the theme ---- */
int zt_font_held(int id)
{
    for (int i = 0; i < ZF_N; i++)
        if (zt_font[i].id == id)
            return 1;
    return 0;
}
/* the fonts of old not in the kit's set now given back (a font held once however often it was asked for) */
static void fonts_free_old(const struct dpyfont *old)
{
    for (int i = 0; i < ZF_N; i++) {
        int id = old[i].id, seen = 0;
        for (int k = 0; k < i; k++)
            seen |= old[k].id == id;
        for (int k = 0; k < ZF_N; k++)
            seen |= zt_font[k].id == id;
        if (id >= 2 && !seen && id != zt_wmfont[0] && id != zt_wmfont[1])
            dpy_fontfree(id);
    }
}
static void fonts_free(void)
{
    struct dpyfont old[ZF_N];
    memcpy(old, zt_font, sizeof old);
    memset(zt_font, 0, sizeof zt_font);
    fonts_free_old(old);
}
#ifdef ZT_PROFILE
static u32 kprof[8];                    /* the theme's load, the layouts, the windows drawn, the flushes; the load's
                                         * caps, theme file, shared images found, fonts */
void zt_prof(void)
{
    dprintf(1, "zt: kit prof load %u layout %u draw %u flush %u (caps %u read %u find %u fonts %u)\n", kprof[0],
            kprof[1], kprof[2], kprof[3], kprof[4], kprof[5], kprof[6], kprof[7]);
    memset(kprof, 0, sizeof kprof);
}
#define KP(k, x) do { u32 t0_ = sys_hrtime(); x; kprof[k] += sys_hrtime() - t0_; } while (0)
#else
#define KP(k, x) x
#endif
static void theme_load(void)
{
    /* the new theme's fonts are asked for before the old ones are given back: a font both use stays in the server's
     * table (given back first, it would be read from its cache file again: most of a theme switch's time) */
    struct dpyfont *old = malloc(sizeof zt_font);   /* (D72: not static: 2 KB less of every Zenith program's data) */
    if (!old) {
        dprintf(2, "zenith: theme: %s\n", zwhy("no memory"));
        return;
    }
    memcpy(old, zt_font, sizeof zt_font);
    memset(zt_font, 0, sizeof zt_font);
    KP(4, dpy_caps(&zt_caps));
    zt_rgb = (zt_caps.flags & (DPYCAP_RGB | DPYCAP_SHARED)) == (DPYCAP_RGB | DPYCAP_SHARED);
    int tr;
    static const unsigned char pictures[ZT_NSTYLE];   /* (D112: the theme's pictures, until its read says the styles; a
                                         * theme that cannot be read still draws from the colours) */
    zt__styles(pictures);
    KP(5, tr = zt_theme_read(&zt_th, 0, 0));
    memset(icid, 0, sizeof icid);       /* (the new theme's icons found when first drawn) */
    if (tr < 0)
        dprintf(2, "zenith: theme %s: %s\n", zt_th.name, zwhy("cannot be read"));
    KP(6, parts_unknown());             /* (each part found when first drawn) */
    for (int i = 0; i < ZF_N; i++) {    /* an old font the new theme does not name: given back now (room in the table) */
        char nm[40];
        int keep = 0;
        for (int k = 0; k < ZF_N && !keep; k++) {
            snprintf(nm, sizeof nm, "%s %d", zt_th.font[k].name, zt_th.font[k].size);
            keep = !strcmp(nm, old[i].name);
        }
        if (!keep) {
            struct dpyfont none[ZF_N];
            memset(none, 0, sizeof none);
            none[0] = old[i];
            for (int k = 0; k < ZF_N; k++)
                if (k != i && old[k].id == old[i].id)
                    old[k].id = 0;
            fonts_free_old(none);
            old[i].id = 0;
        }
    }
#ifdef ZT_PROFILE
    u32 tf = sys_hrtime();
#endif
    for (int i = 0; i < ZF_N; i++)
        if (!zt_rgb || dpy_fontload(zt_th.font[i].name, zt_th.font[i].size, DPYFN_SMOOTH, &zt_font[i]) < 0)
            zt_font[i] = i == ZF_ITALIC ? zt_font[ZF_UI] : (dpy_font(DPYF_UI, &zt_font[i]), zt_font[i]);
    /* D72 3: code lines up in every theme - a proportional mono font (a theme's or the user's) gives way to Go Mono */
    if (zt_rgb && (zt_font[ZF_MONO].flags & DPYFF_PROP)) {
        struct dpyfont m;
        if (dpy_fontload("go-mono", zt_th.font[ZF_MONO].size, DPYFN_SMOOTH, &m) >= 0) {
            struct dpyfont none[ZF_N];
            memset(none, 0, sizeof none);
            none[0] = zt_font[ZF_MONO];
            zt_font[ZF_MONO] = m;
            fonts_free_old(none);
        }
    }
    fonts_free_old(old);
    free(old);
    pens_read();
#ifdef ZT_PROFILE
    kprof[7] += sys_hrtime() - tf;
#endif
}
static char zt__own[24];               /* (zt_open's name: zt_look_as(0) goes back to it) */
int zt_open(const char *prog)
{
    int r = dpy_open(prog);
    if (r < 0) {
        zerrno = -r;                    /* (the server's reason is what zwhy says: it said a stale "no such file") */
        return r;
    }
    if (prog && strlen(prog) < sizeof zt__prog)  /* (D112: whose "@NAME" look lines count) */
        strcpy(zt__prog, prog), strcpy(zt__own, prog);
    dpy_batch(65536);                   /* (D70 29: a change is one batch, never seen half drawn) */
    KP(0, theme_load());
    return 0;
}
void zt_end(void)
{
    for (struct zt_win *z = wins; z; z = z->next)
        zt_close(z);
    reap();
    fonts_free();
    dpy_close();
}

/* ---- widgets ---- */
struct zt_w *zt_new(int kind, const char *text)
{
    struct zt_w *w = calloc(1, sizeof *w);
    if (!w)
        return 0;
    w->kind = (unsigned char)kind;
    w->text = text;
    return w;
}
struct zt_w *zt_add(struct zt_w *box, struct zt_w *w)
{
    if (!box || !w)
        return w;
    w->parent = box;
    struct zt_w **p = &box->child;
    while (*p)
        p = &(*p)->next;
    *p = w;
    return w;
}
struct zt_w *zt_vbox(void) { return zt_new(ZW_VBOX, 0); }
struct zt_w *zt_hbox(void) { return zt_new(ZW_HBOX, 0); }
struct zt_w *zt_group(void) { struct zt_w *w = zt_new(ZW_GROUP, 0); if (w) w->flags = ZWF_FILL; return w; }
struct zt_w *zt_label(const char *t) { return zt_new(ZW_LABEL, t); }
struct zt_w *zt_head(const char *t) { return zt_new(ZW_HEAD, t); }
struct zt_w *zt_button(const char *t, zt_cb fn) { struct zt_w *w = zt_new(ZW_BUTTON, t); if (w) w->fn = fn; return w; }
struct zt_w *zt_check(const char *t, int on, zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_CHECK, t);
    if (w) { w->value = on != 0; w->fn = fn; }
    return w;
}
struct zt_w *zt_radio(const char *t, int group, int on, zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_RADIO, t);
    if (w) { w->value = on != 0; w->group = (unsigned char)group; w->fn = fn; }
    return w;
}
struct zt_w *zt_field(char *buf, int cap, zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_FIELD, 0);
    if (w) {
        w->buf = buf;
        w->cap = (unsigned short)cap;
        w->len = w->cur = (unsigned short)strlen(buf);
        w->fn = fn;
        w->flags = ZWF_FILL;
    }
    return w;
}
struct zt_w *zt_list(int count, const char *(*item)(struct zt_w *, int), zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_LIST, 0);
    if (w) { w->count = count; w->item = item; w->fn = fn; w->flags = ZWF_FILL | ZWF_GROW; w->value = -1; }
    return w;
}
struct zt_w *zt_grid(int count, const char *(*item)(struct zt_w *, int), const char *(*icon)(struct zt_w *, int),
                     zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_GRID, 0);
    if (w) {
        w->count = count;
        w->item = item;
        w->icon = icon;
        w->fn = fn;
        w->value = -1;
        w->flags = ZWF_FILL | ZWF_GROW;
    }
    return w;
}
struct zt_w *zt_slider(int min, int max, int v, zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_SLIDER, 0);
    if (w) {
        w->min = min;
        w->max = max > min ? max : min + 1;
        w->value = v < min ? min : v > w->max ? w->max : v;
        w->fn = fn;
        w->flags = ZWF_FILL;
    }
    return w;
}
struct zt_w *zt_progress(int v, int max)
{
    struct zt_w *w = zt_new(ZW_PROGRESS, 0);
    if (w) { w->max = max > 0 ? max : 1; w->value = v < 0 ? 0 : v > w->max ? w->max : v; w->flags = ZWF_FILL; }
    return w;
}
struct zt_w *zt_tabs(zt_cb fn) { struct zt_w *w = zt_new(ZW_TABS, 0); if (w) { w->fn = fn; w->flags = ZWF_FILL | ZWF_GROW; } return w; }
struct zt_w *zt_tab(struct zt_w *tabs, const char *name, struct zt_w *page)
{
    if (!page)
        return 0;
    page->text = name;
    page->flags |= ZWF_FILL | ZWF_GROW;
    zt_add(tabs, page);
    int n = 0;
    for (struct zt_w *c = tabs->child; c; c = c->next)
        n++;
    if (n - 1 != tabs->value)
        page->flags |= ZWF_HIDE;
    return page;
}
struct zt_w *zt_sep(void) { struct zt_w *w = zt_new(ZW_SEP, 0); if (w) w->flags = ZWF_FILL; return w; }
struct zt_w *zt_space(void) { struct zt_w *w = zt_new(ZW_SPACE, 0); if (w) w->flags = ZWF_GROW; return w; }

static int box_kind(const struct zt_w *w) { return w->kind == ZW_VBOX || w->kind == ZW_HBOX || w->kind == ZW_GROUP; }
static int focusable(const struct zt_w *w)
{
    return !(w->flags & (ZWF_OFF | ZWF_HIDE)) && !(w->xflags & ZWX_OVER) && (w->kind == ZW_BUTTON || w->kind == ZW_CHECK ||
           w->kind == ZW_RADIO || w->kind == ZW_FIELD || w->kind == ZW_LIST || w->kind == ZW_GRID || w->kind == ZW_SLIDER ||
           w->kind == ZW_TABS || w->kind == ZW_TABLE || w->kind == ZW_SEGMENT || w->kind == ZW_SHEET || (w->kind == ZW_CANVAS && w->input) ||
           (w->kind == ZW_INFOBAR && w->nlab && w->text));
}
static int tab_h(void) { return zt_th.control + 2; }
/* a grid's cell: an icon of 32, a line of the small font under it */
static int cell_w(void) { return zt_iconpx(32) + 14 * zt_th.unit; }     /* (D108: the icon and room for its name) */
static int cell_h(void) { return 2 * zt_th.unit + zt_iconpx(32) + zt_th.unit + zt_font[ZF_SMALL].height + 2 * zt_th.unit; }
static int grid_cols(const struct zt_w *w) { int c = (w->w - 2) / cell_w(); return c < 1 ? 1 : c; }
static int grid_rows(const struct zt_w *w)      /* (at most 250 cells shown: a cell's hover is 2 + i in a byte) */
{
    int r = (w->h - 2) / cell_h(), c = grid_cols(w);
    if (r * c > 250) r = 250 / c;
    return r < 1 ? 1 : r;
}
static int tab_w(const struct zt_w *page) { return zt_textw(ZF_BOLD, page->text, (int)strlen(page->text)) + 4 * zt_th.unit; }

/* ---- measure and lay out ---- */
static void measure(struct zt_w *w)
{
    const struct zt_theme *t = &zt_th;
    int c = t->control, mw = 0, mh = c;
    switch (w->kind) {
    case ZW_VBOX: case ZW_HBOX: case ZW_GROUP: {
        int v = w->kind != ZW_HBOX, n = 0;
        mh = 0;
        for (struct zt_w *k = w->child; k; k = k->next) {
            if (k->flags & ZWF_HIDE)
                continue;
            measure(k);
            if (k->xflags & ZWX_KIT)        /* (D108 step 7: the More button takes room only when buttons overflow) */
                continue;
            if (v) { mh += k->mh + (n ? t->gap : 0); if (k->mw > mw) mw = k->mw; }
            else { mw += k->mw + (n ? t->gap : 0); if (k->mh > mh) mh = k->mh; }
            n++;
        }
        if (w->kind == ZW_GROUP) { mw += 2 * t->pad; mh += 2 * t->pad; }
        break;
    }
    case ZW_LABEL: case ZW_HEAD: {
        int f = w->kind == ZW_HEAD ? ZF_HEAD : w->flags & ZWF_SMALL ? ZF_SMALL : ZF_UI;
        mw = w->text ? zt_textw(f, w->text, (int)strlen(w->text)) : 0;
        if (w->kind == ZW_HEAD)
            mh = zt_font[ZF_HEAD].height + t->unit;
        break;
    }
    case ZW_BUTTON:
        mw = (w->text ? zt_textw(ZF_BOLD, w->text, (int)strlen(w->text)) : 0) + 4 * t->pad;
        if (mw < 12 * t->unit) mw = 12 * t->unit;     /* (D108: 48 at 14 lines) */
        break;
    case ZW_CHECK: case ZW_RADIO:
        mw = pw(ZP_CHECK0, 16) + 2 * t->unit + (w->text ? zt_textw(ZF_UI, w->text, (int)strlen(w->text)) : 0);
        break;
    case ZW_FIELD: mw = 40 * t->unit; break;
    case ZW_LIST: mw = 50 * t->unit; mh = (w->rows > 0 ? w->rows : 6) * t->row + 2; break;
    case ZW_GRID: mw = 4 * cell_w() + 2; mh = 2 * cell_h() + 2; break;
    case ZW_SCROLL: mw = t->scrollbar; mh = 3 * c; break;
    case ZW_SLIDER: case ZW_PROGRESS: mw = 40 * t->unit; break;
    case ZW_TABS: {
        int bw = 0;
        for (struct zt_w *k = w->child; k; k = k->next) {
            bw += tab_w(k);
            int hid = k->flags & ZWF_HIDE;
            k->flags &= (unsigned char)~ZWF_HIDE;
            measure(k);
            k->flags |= (unsigned char)hid;
            if (k->mw > mw) mw = k->mw;
            if (k->mh > mh) mh = k->mh;
        }
        if (bw > mw) mw = bw;
        mh += tab_h() + 2 * t->gap;
        break;
    }
    case ZW_SEP: mw = 0; mh = t->unit + 1; break;
    case ZW_SPACE: mw = mh = 0; break;
    default: ztw_measure(w, &mw, &mh); break;     /* D72: the table, segments, inline bar, canvas (ztw.c) */
    }
    w->mw = (short)(mw > w->sw ? mw : w->sw);
    w->mh = (short)(mh > w->sh ? mh : w->sh);
}
/* ---- D108 step 7: a row of buttons wider than its room ---- */
/* first every button of the row gives up its least width (its words and a little room), then the buttons at its end
 * go, last first, into a More button at the row's end; its menu shows them (more_open) */
static void more_open(struct zt_w *m);
static int margin(void);
static int btn_tight(const struct zt_w *k)
{
    return (k->text ? zt_textw(ZF_BOLD, k->text, (int)strlen(k->text)) : 0) + 2 * zt_th.pad;
}
static void hbox_fit(struct zt_w *w, int W)
{
    const struct zt_theme *t = &zt_th;
    struct zt_w *more = 0, *k;
    int total = 0, n = 0, nb = 0;
    for (k = w->child; k; k = k->next) {
        k->xflags &= (unsigned char)~ZWX_OVER;
        if (k->xflags & ZWX_KIT) { more = k; continue; }
        if (k->flags & ZWF_HIDE) continue;
        total += k->mw + (n++ ? t->gap : 0);
        nb += k->kind == ZW_BUTTON;
    }
    if (more) more->xflags |= ZWX_OVER;
    if (total <= W || nb < 2)
        return;
    total = 0, n = 0;                   /* the buttons at their words' width */
    for (k = w->child; k; k = k->next)
        if (!(k->flags & ZWF_HIDE) && !(k->xflags & ZWX_KIT)) {
            if (k->kind == ZW_BUTTON && k->mw > btn_tight(k) && !k->sw)
                k->mw = (short)btn_tight(k);
            total += k->mw + (n++ ? t->gap : 0);
        }
    if (total <= W)
        return;
    if (!more) {                        /* (made once, at the row's end; the program's widgets keep their order) */
        more = zt_new(ZW_BUTTON, "More");
        if (!more)
            return;
        more->xflags = ZWX_KIT;
        more->fn = more_open;
        more->parent = w;
        more->win = w->win;
        struct zt_w **e = &w->child;
        while (*e) e = &(*e)->next;
        *e = more;
        measure(more);
    }
    more->xflags &= (unsigned char)~ZWX_OVER;
    more->mw = (short)btn_tight(more);
    total += more->mw + t->gap;
    while (total > W) {                 /* the last button still shown goes into the menu */
        struct zt_w *last = 0;
        for (k = w->child; k; k = k->next)
            if (k->kind == ZW_BUTTON && !(k->flags & ZWF_HIDE) && !(k->xflags & (ZWX_OVER | ZWX_KIT)))
                last = k;
        if (!last)
            break;
        last->xflags |= ZWX_OVER;
        total -= last->mw + t->gap;
    }
}
/* the More menu: a window of its own (WK_OVERLAY: no frame, in front, given the keys) under the More button, a button
 * for each one its row had no room for; a pick, Esc, or a press in another of the program's windows closes it */
static struct zt_win *more_win;
static int next_kind;                   /* (zt_window_at's kind for the next window: WK_NORMAL when 0) */
static void more_close(void)
{
    if (more_win) {
        zt_close(more_win);
        more_win = 0;
    }
}
static void more_pick(struct zt_w *b)
{
    struct zt_w *o = b->user;
    more_close();
    if (o && o->fn && !(o->flags & ZWF_OFF))
        o->fn(o);
}
static void more_key(struct zt_win *z, int k) { (void)z; if (k == 27) more_close(); }
static void more_shut(struct zt_win *z) { (void)z; more_close(); }
static void more_open(struct zt_w *m)
{
    if (more_win) { more_close(); return; }
    struct zt_w *box = zt_group();     /* (a card: the theme's group picture draws its edge on the desktop) */
    if (!box) return;
    int n = 0;
    for (struct zt_w *k = m->parent->child; k; k = k->next)
        if ((k->xflags & ZWX_OVER) && !(k->xflags & ZWX_KIT) && !(k->flags & ZWF_HIDE)) {
            struct zt_w *b = zt_add(box, zt_button(k->text, more_pick));
            if (!b) break;
            b->flags |= ZWF_FILL;
            b->user = k;
            if (k->flags & ZWF_OFF) b->flags |= ZWF_OFF;
            n++;
        }
    if (!n) return;
    struct dpyinfo in;
    int sx = 0, sy = 0;
    if (dpy_info(m->win->id, &in) == 0)
        sx = in.ix, sy = in.iy;
    sx += m->x + m->w;                  /* (its right edge under the More button's) */
    sy += m->y + m->h + 2;
    measure(box);
    int bw = box->mw + 2 * margin(), bh = box->mh + 2 * margin();
    sx -= bw;
    if (sx + bw > dpy_w) sx = dpy_w - bw;
    if (sx < 0) sx = 0;
    if (sy + bh > dpy_h) sy = dpy_h - bh;
    if (sy < 0) sy = 0;
    next_kind = WK_OVERLAY;
    more_win = zt_window_at("More", box, sx, sy, 0, 0);
    next_kind = 0;
    if (more_win) {
        more_win->key = more_key;
        more_win->close = more_shut;
    }
}
static void place(struct zt_w *w, int x, int y, int W, int H)
{
    const struct zt_theme *t = &zt_th;
    w->x = (short)x, w->y = (short)y, w->w = (short)W, w->h = (short)H;
    if (w->kind == ZW_TABS) {
        int py = y + tab_h() + t->gap, phh = H - tab_h() - t->gap;
        for (struct zt_w *k = w->child; k; k = k->next)
            if (!(k->flags & ZWF_HIDE))
                place(k, x, py + t->gap, W, phh - t->gap);
        return;
    }
    if (!box_kind(w))
        return;
    int v = w->kind != ZW_HBOX, pad = w->kind == ZW_GROUP ? t->pad : 0, n = 0, grow = 0, used = 0;
    x += pad, y += pad, W -= 2 * pad, H -= 2 * pad;
    if (w->kind == ZW_HBOX)
        hbox_fit(w, W);
    for (struct zt_w *k = w->child; k; k = k->next)
        if (!(k->flags & ZWF_HIDE) && !(k->xflags & ZWX_OVER)) {
            used += (v ? k->mh : k->mw) + (n ? t->gap : 0);
            grow += (k->flags & ZWF_GROW) != 0;
            n++;
        }
    int spare = (v ? H : W) - used, each = grow ? spare / grow : 0, left = grow ? spare - each * grow : 0;
    if (!v && (w->xflags & ZWX_EVEN) && grow) {     /* the growing ones' own widths into the room they share */
        int room = spare, least = 0;
        for (struct zt_w *k = w->child; k; k = k->next)
            if ((k->flags & (ZWF_GROW | ZWF_HIDE)) == ZWF_GROW && !(k->xflags & ZWX_OVER)) {
                room += k->mw;
                if (btn_tight(k) > least) least = btn_tight(k);
            }
        if (room / grow >= least) {
            for (struct zt_w *k = w->child; k; k = k->next)
                if (k->flags & ZWF_GROW) k->mw = 0;
            spare = room, each = room / grow, left = room - each * grow;
        }
    }
    for (struct zt_w *k = w->child; k; k = k->next) {
        if (k->flags & ZWF_HIDE)
            continue;
        if (k->xflags & ZWX_OVER) {     /* (no room: nowhere on the window, its row's More menu has it) */
            k->x = (short)x, k->y = (short)y, k->w = k->h = 0;
            continue;
        }
        int g = (k->flags & ZWF_GROW) && spare > 0 ? each + (left-- > 0) : 0;
        if (v) {
            /* (a label has the whole line: a longer text set later goes past its first width, and a shorter one after it
             * must clear what that covered: the monitor's "100%" then "7%") */
            int line = (k->kind == ZW_LABEL || k->kind == ZW_HEAD) && !(k->flags & ZWF_RIGHT);
            int kw = k->flags & ZWF_FILL || line ? W : k->mw < W ? k->mw : W;
            place(k, x, y, kw, k->mh + g);
            y += k->mh + g + t->gap;
        } else {
            int kh = k->flags & ZWF_FILL ? H : k->mh < H ? k->mh : H;
            place(k, x, y + (H - kh) / 2, k->mw + g, kh);
            x += k->mw + g + t->gap;
        }
    }
}
static int margin(void) { return zt_lk.margin; }    /* (D108: from the font) */
static void layout(struct zt_win *z)
{
    measure(z->root);
    place(z->root, margin(), margin(), z->w - 2 * margin(), z->h - 2 * margin());
}

/* ---- drawing ---- */
/* D112 step 7: the background pictures (zt_lk.bg, the window manager's "zt/bg-CLASS"), found when first drawn */
static unsigned short bgid[ZTBG_N];
static unsigned char bgfound;
void zt__bg_unknown(void) { bgfound = 0; }
static int bg_id(int c)
{
    if (!zt_lk.bg[c] || !zt_rgb)
        return 0;
    if (!(bgfound >> c & 1)) {
        static const char *const n[ZTBG_N] = { "window", "group", "button", "list", "field", "panel", "menu" };
        char nm[DPYIMG_NAME];
        snprintf(nm, sizeof nm, "zt/bg-%s", n[c]);
        int id = dpy_image_find(nm);
        bgid[c] = (unsigned short)(id > 0 ? id : 0);
        bgfound |= (unsigned char)(1u << c);
    }
    return bgid[c];
}
int zt_bg_draw(int win, int c, int ox, int oy, int ow, int oh, int x, int y, int w, int h)
{
    if (c < 0 || c >= ZTBG_N || w <= 0 || h <= 0)
        return 0;
    int id = bg_id(c), tw = zt_lk.bgsz[c][0], th = zt_lk.bgsz[c][1];
    if (!id || !tw || !th)
        return 0;
    if (zt_lk.bg[c] == ZTB_STRETCH) {   /* (the server stretches it: O_NINE without corners, clipped to the part) */
        dpy_clip(win, x, y, w, h);
        dpy_nine(win, id, 0, 0, 0, 0, ox, oy, ow, oh, 255);
        dpy_clip(win, 0, 0, 0, 0);
        return 1;
    }
    if (zt_lk.bg[c] == ZTB_CENTRE) {    /* (the class's colour around it: the caller fills first) */
        int px = ox + (ow - tw) / 2, py = oy + (oh - th) / 2;
        int x0 = x > px ? x : px, y0 = y > py ? y : py, x1 = x + w < px + tw ? x + w : px + tw,
            y1 = y + h < py + th ? y + h : py + th;
        if (x1 > x0 && y1 > y0)
            dpy_image(win, id, x0 - px, y0 - py, x1 - x0, y1 - y0, x0, y0);
        return 0;
    }
    int ty0 = oy + (y - oy) / th * th, tx0 = ox + (x - ox) / tw * tw;      /* (tiles from the area's corner) */
    if (y < oy) ty0 = oy - ((oy - y + th - 1) / th) * th;
    if (x < ox) tx0 = ox - ((ox - x + tw - 1) / tw) * tw;
    for (int ty = ty0; ty < y + h; ty += th)
        for (int tx = tx0; tx < x + w; tx += tw) {
            int x0 = x > tx ? x : tx, y0 = y > ty ? y : ty, x1 = x + w < tx + tw ? x + w : tx + tw,
                y1 = y + h < ty + th ? y + h : ty + th;
            if (x1 > x0 && y1 > y0)
                dpy_image(win, id, x0 - tx, y0 - ty, x1 - x0, y1 - y0, x0, y0);
        }
    return 1;
}
static unsigned bg_of(const struct zt_w *w)
{
    for (const struct zt_w *p = w->parent; p; p = p->parent)
        if (p->kind == ZW_GROUP)
            return zt_th.col[ZC_GROUP];
    return zt_th.col[ZC_WINDOW];
}
unsigned zt__bg(const struct zt_w *w) { return bg_of(w); }
static void draw_one(struct zt_w *w);
static void draw_tree(struct zt_w *w)
{
    if (w->flags & ZWF_HIDE)
        return;
    draw_one(w);
    if (box_kind(w) || w->kind == ZW_TABS)
        for (struct zt_w *k = w->child; k; k = k->next)
            draw_tree(k);
}
/* D122: the scroll bars' arrow buttons (scroll-arrows): each a bar's width square, at the bar's end */
int zt__arw(void) { return zt_lk.sarrows ? zt_th.scrollbar : 0; }
int zt__arrow_at(int y, int y1)
{
    int a = zt__arw();
    return !a || y < y1 - 2 * a || y >= y1 ? 0 : y < y1 - a ? -1 : 1;
}
void zt__arrows(int id, int bx, int y1)
{
    int a = zt__arw();
    if (!a)
        return;
    for (int k = 0; k < 2; k++) {
        int by = y1 - (2 - k) * a, h = (a + 1) / 3 < 2 ? 2 : (a + 1) / 3, cx = bx + a / 2, cy = by + (a - h) / 2;
        zt_part(id, ZP_BUTTON, bx, by, a, a);
        for (int r = 0; r < h; r++) {   /* (a triangle of fills, the point up or down, in the text colour) */
            int half = k ? h - 1 - r : r;
            zt_fill(id, cx - half - (a & 1 ? 0 : 1), cy + r, 2 * half + 1 + (a & 1 ? 0 : 1), 1, zt_th.col[ZC_TEXT]);
        }
    }
}
/* a list's scroll bar: its rectangle, the thumb's place and size (0: none needed) */
static int list_bar(const struct zt_w *w, int *bx, int *ty, int *th)
{
    int rows = (w->h - 2) / zt_th.row, sb = zt_th.scrollbar;
    if (w->count <= rows || rows <= 0)
        return 0;
    *bx = w->x + w->w - sb - 1;
    int track = w->h - 2 - 2 * zt__arw(), len = track * rows / w->count;
    if (len < 2 * zt_th.unit + 4) len = 2 * zt_th.unit + 4;
    int range = w->count - rows;
    *th = len;
    *ty = w->y + 1 + (track - len) * (w->top > range ? range : w->top) / range;
    return 1;
}
static int slider_x(const struct zt_w *w)
{
    int kw = pw(ZP_KNOB, 16), span = w->w - kw;
    return w->x + (int)((long)span * (w->value - w->min) / (w->max - w->min));
}
/* a field's text as shown: a secret one's as stars, one a byte (D72) */
static const char *shown_text(const struct zt_w *w)
{
    static char stars[256];
    if (!(w->xflags & ZWX_SECRET))
        return w->buf;
    int n = w->len < 255 ? w->len : 255;
    memset(stars, '*', (unsigned)n);
    stars[n] = 0;
    return stars;
}
static void draw_one(struct zt_w *w)
{
    const struct zt_theme *t = &zt_th;
    struct zt_win *z = w->win;
    if (!z || w->flags & ZWF_HIDE)
        return;
    int id = z->id, x = w->x, y = w->y, W = w->w, H = w->h, off = (w->flags & ZWF_OFF) != 0;
    unsigned bg = bg_of(w), tc = off ? t->col[ZC_DIM] : t->col[ZC_TEXT];
    int ring = focusable(w) ? (zt_th.part[ZP_FIELD_F].out > zt_th.part[ZP_FOCUS].out ? zt_th.part[ZP_FIELD_F].out :
                               zt_th.part[ZP_FOCUS].out) : 0;
    int foc = z->focus == w && z->active;
    if (w->kind == ZW_GROUP) {
        zt_part(id, ZP_GROUP, x, y, W, H);
        zt_bg_draw(id, ZTBG_GROUP, x + 1, y + 1, W - 2, H - 2, x + 1, y + 1, W - 2, H - 2);
        return;
    }
    if (box_kind(w))
        return;
    const struct zt_w *gp = w->parent;  /* (D112 step 7: the window's or its group's picture behind it) */
    while (gp && gp->kind != ZW_GROUP)
        gp = gp->parent;
    int cls = gp ? ZTBG_GROUP : ZTBG_WINDOW, pic = bg_id(cls) != 0, tb = pic ? -1 : (int)bg;
    int ax = gp ? gp->x + 1 : 0, ay = gp ? gp->y + 1 : 0, aw = gp ? gp->w - 2 : z->w, ah = gp ? gp->h - 2 : z->h;
    if (w->kind != ZW_TABS && w->kind != ZW_SHEET && !(pic && zt_bg_draw(id, cls, ax, ay, aw, ah, x - ring, y - ring, W + 2 * ring, H + 2 * ring)))
        zt_fill(id, x - ring, y - ring, W + 2 * ring, H + 2 * ring, bg);
    switch (w->kind) {
    case ZW_LABEL: case ZW_HEAD: {
        int f = w->kind == ZW_HEAD ? ZF_HEAD : w->flags & ZWF_SMALL ? ZF_SMALL : ZF_UI, n = w->text ? (int)strlen(w->text) : 0;
        int tw = zt_textw(f, w->text, n), tx = w->flags & ZWF_RIGHT ? x + W - tw : x;
        zt_text(id, f, tx, text_y(f, y, w->kind == ZW_HEAD ? H - t->unit : H), w->flags & ZWF_DIM ? t->col[ZC_DIM] : tc,
                tb, w->text, n);
        break;
    }
    case ZW_BUTTON: {
        int def = (w->flags & ZWF_DEFAULT) != 0;
        int part = off ? ZP_BUTTON_D : def ? (w->down && w->hot ? ZP_DEF_P : w->hot ? ZP_DEF_H : ZP_DEF) :
                   (w->down && w->hot ? ZP_BUTTON_P : w->hot ? ZP_BUTTON_H : ZP_BUTTON);
        zt_part(id, part, x, y, W, H);
        if (zt_lk.bg[ZTBG_BUTTON] && !def && !off) {   /* (D112 step 8: the buttons' picture inside their frame) */
            const struct zt_part *pp = &zt_th.part[part];
            int l = pp->w ? pp->ins[0] : 1, tp = pp->w ? pp->ins[1] : 1, r = pp->w ? pp->ins[2] : 1,
                b = pp->w ? pp->ins[3] : 1;
            int q = H / 4;              /* (round corners: the picture may reach into them a little) */
            l = l > q ? q : l, tp = tp > q ? q : tp, r = r > q ? q : r, b = b > q ? q : b;
            zt_bg_draw(id, ZTBG_BUTTON, x + l, y + tp, W - l - r, H - tp - b, x + l, y + tp, W - l - r, H - tp - b);
        }
        int n = w->text ? (int)strlen(w->text) : 0, tw = zt_textw(ZF_BOLD, w->text, n);
        zt_text(id, ZF_BOLD, x + (W - tw) / 2, text_y(ZF_BOLD, y, H), def && !off ? zt_deftext(part) : tc, -1,
                w->text, n);
        if (foc)
            zt_part(id, ZP_FOCUS, x, y, W, H);
        break;
    }
    case ZW_CHECK: case ZW_RADIO: {
        int r = w->kind == ZW_RADIO, part = (r ? ZP_RADIO0 : ZP_CHECK0) + 2 * w->value + (w->hot && !off);
        int bw = pw(part, 16), bh = ph(part, 16), by = y + (H - bh) / 2;
        zt_img(id, part, x, by);
        int n = w->text ? (int)strlen(w->text) : 0;
        zt_text(id, ZF_UI, x + bw + 2 * t->unit, text_y(ZF_UI, y, H), tc, tb, w->text, n);
        if (foc)
            zt_part(id, ZP_FOCUS, x, by, bw, bh);
        break;
    }
    case ZW_FIELD: {
        zt_part(id, off ? ZP_FIELD_D : foc ? ZP_FIELD_F : ZP_FIELD, x, y, W, H);
        if (zt_lk.bg[ZTBG_FIELD] && !off)   /* (D112 step 8: the fields' picture inside their frame) */
            zt_bg_draw(id, ZTBG_FIELD, x + 1, y + 1, W - 2, H - 2, x + 1, y + 1, W - 2, H - 2);
        int pad = 2 * t->unit, room = W - 2 * pad, cx;
        const char *b = shown_text(w);
        if (w->top > w->cur) w->top = w->cur;
        while ((cx = zt_textw(ZF_UI, b + w->top, w->cur - w->top)) > room && w->top < w->cur) {
            do w->top++; while (w->top < w->cur && ((unsigned char)b[w->top] & 0xC0) == 0x80);
        }
        dpy_clip(id, x + pad, y, room + 1, H);
        if (!foc)                       /* (a choice ends with the focus) */
            w->xflags &= (unsigned char)~ZWX_ALL;
        int all = (w->xflags & ZWX_ALL) && w->len;
        if (all)
            zt_fill(id, x + pad, y + (H - zt_font[ZF_UI].height) / 2, cx, zt_font[ZF_UI].height, t->col[ZC_SELECT]);
        zt_text(id, ZF_UI, x + pad, text_y(ZF_UI, y, H), off ? t->col[ZC_DIM] : all ? t->col[ZC_SELECT_TEXT] :
                t->col[ZC_FIELD_TEXT], -1, b + w->top, w->len - w->top);
        if (foc)
            zt_fill(id, x + pad + cx, y + (H - zt_font[ZF_UI].height) / 2, (t->q + 1) / 2, zt_font[ZF_UI].height,
                    t->col[ZC_ACCENT]);
        dpy_clip(id, 0, 0, 0, 0);
        break;
    }
    case ZW_LIST: {
        zt_part(id, ZP_LIST, x, y, W, H);
        if (zt_lk.bg[ZTBG_LIST])        /* (D112 step 8: the lists' picture inside their frame) */
            zt_bg_draw(id, ZTBG_LIST, x + 1, y + 1, W - 2, H - 2, x + 1, y + 1, W - 2, H - 2);
        int bx = 0, ty = 0, th = 0, bar = list_bar(w, &bx, &ty, &th), rows = (H - 2) / t->row;
        int right = bar ? bx - 1 : x + W - 1, ix = x + 1 + t->unit / 2;
        dpy_clip(id, x + 1, y + 1, W - 2, H - 2);
        for (int i = 0; i <= rows && w->top + i < w->count; i++) {
            int k = w->top + i, ry = y + 1 + i * t->row, sel = k == w->value, hov = w->hot && w->down == 2 + i;
            if (!zt__seen(ry, t->row))
                continue;               /* (D72 6: outside the part being drawn: not sent at all) */
            const char *s = w->item ? w->item(w, k) : 0;
            if (zt_lk.stripes && (k & 1) && !sel && !hov)   /* (D112 step 9: list-stripes) */
                zt_fill(id, ix, ry, right - ix - t->unit / 2, t->row, zt__stripe());
            if (sel || hov)
                zt_part(id, sel ? ZP_ROWSEL : ZP_ROWHOV, ix, ry, right - ix - t->unit / 2, t->row);
            int tx = ix + 2 * t->unit;
            if (w->icon) {              /* (D70 stage 8: an icon of 16 before the text) */
                int ip = zt_iconpx(16);
                zt_icon_draw(id, zt_icon(w->icon(w, k), 16), 16, tx, ry + (t->row - ip) / 2);
                tx += ip + 2 * t->unit;
            }
            if (s)
                zt_text(id, ZF_UI, tx, text_y(ZF_UI, ry, t->row),
                        sel ? t->col[ZC_SELECT_TEXT] : t->col[ZC_FIELD_TEXT], -1, s, (int)strlen(s));
        }
        dpy_clip(id, 0, 0, 0, 0);
        if (bar) {
            zt_part(id, ZP_TRACK, bx, y + 1, t->scrollbar, H - 2 - 2 * zt__arw());
            zt_part(id, w->hot && w->down == 1 ? ZP_THUMB_H : ZP_THUMB, bx, ty, t->scrollbar, th);
            zt__arrows(id, bx, y + H - 1);
        }
        if (foc)
            zt_part(id, ZP_FOCUS, x, y, W, H);
        break;
    }
    case ZW_GRID: {                     /* D70 stage 8: icons with their names below */
        zt_part(id, ZP_LIST, x, y, W, H);
        if (zt_lk.bg[ZTBG_LIST])        /* (D112 step 8: the lists' picture inside their frame) */
            zt_bg_draw(id, ZTBG_LIST, x + 1, y + 1, W - 2, H - 2, x + 1, y + 1, W - 2, H - 2);
        int cols = grid_cols(w), rows = grid_rows(w), cw = cell_w(), ch = cell_h(), ip = zt_iconpx(32);
        int x0 = x + 1 + (W - 2 - cols * cw) / 2;
        dpy_clip(id, x + 1, y + 1, W - 2, H - 2);
        for (int i = 0; i < rows * cols && w->top * cols + i < w->count; i++) {
            int k = w->top * cols + i, cx = x0 + i % cols * cw, cy = y + 1 + i / cols * ch;
            int sel = k == w->value, hov = w->hot && w->down == 2 + i;
            if (!zt__seen(cy, ch))
                continue;
            if (sel || hov)
                zt_part(id, sel ? ZP_ROWSEL : ZP_ROWHOV, cx + t->unit, cy + t->unit, cw - 2 * t->unit, ch - 2 * t->unit);
            zt_icon_draw(id, zt_icon(w->icon ? w->icon(w, k) : 0, 32), 32, cx + (cw - ip) / 2, cy + 2 * t->unit);
            const char *s = w->item ? w->item(w, k) : 0;
            if (s) {
                int n = (int)strlen(s), room = cw - 2 * t->unit;
                while (n > 0 && zt_textw(ZF_SMALL, s, n) > room) {
                    n--;
                    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
                        n--;
                }
                zt_text(id, ZF_SMALL, cx + (cw - zt_textw(ZF_SMALL, s, n)) / 2, cy + 3 * t->unit + ip, sel ?
                        t->col[ZC_SELECT_TEXT] : t->col[ZC_FIELD_TEXT], -1, s, n);
            }
        }
        dpy_clip(id, 0, 0, 0, 0);
        if (foc)
            zt_part(id, ZP_FOCUS, x, y, W, H);
        break;
    }
    case ZW_SCROLL: {
        zt_part(id, ZP_TRACK, x, y, W, H);
        int len = w->max > 0 ? H * w->min / (w->max + w->min) : H;
        if (len < 2 * t->unit) len = 2 * t->unit;
        int ty = y + (w->max > 0 ? (H - len) * w->value / w->max : 0);
        zt_part(id, w->hot ? ZP_THUMB_H : ZP_THUMB, x, ty, W, len);
        break;
    }
    case ZW_SLIDER: case ZW_PROGRESS: {
        int sl = w->kind == ZW_SLIDER, tk = sl ? ZP_STRACK : ZP_PTRACK, th = ph(tk, sl ? 4 : 8), ty = y + (H - th) / 2;
        int kw = sl ? pw(ZP_KNOB, 16) : 0, kx = sl ? slider_x(w) : x + (int)((long)W * w->value / w->max);
        zt_part(id, tk, x, ty, W, th);
        if (kx + kw / 2 > x)
            zt_part(id, sl ? ZP_SFILL : ZP_PFILL, x, ty, kx - x + kw / 2, th);
        if (sl) {
            int kp = w->hot || w->down ? ZP_KNOB_H : ZP_KNOB, kh = ph(kp, 16);
            zt_img(id, kp, kx, y + (H - kh) / 2);
            if (foc)
                zt_part(id, ZP_FOCUS, kx, y + (H - kh) / 2, kw, kh);
        }
        break;
    }
    case ZW_TABS: {
        int bh = tab_h(), tx = x, n = 0, ih = t->control, iy = t->radius ? y + (bh - ih) / 2 : y + bh - ih;
        if (!(pic && zt_bg_draw(id, cls, ax, ay, aw, ah, x - ring, y - ring, W + 2 * ring, bh + ring)))
            zt_fill(id, x - ring, y - ring, W + 2 * ring, bh + ring, bg);
        zt_part(id, ZP_TABBAR, x, y, W, bh);
        for (struct zt_w *k = w->child; k; k = k->next, n++) {
            int tw = tab_w(k), act = n == w->value, hov = w->hot && w->down == 1 + n && !act;
            if (act || hov || partid(ZP_TAB))
                zt_part(id, act ? ZP_TAB_A : hov ? ZP_TAB_H : ZP_TAB, tx, iy, tw, ih);
            int ln = (int)strlen(k->text);
            zt_text(id, ZF_BOLD, tx + (tw - zt_textw(ZF_BOLD, k->text, ln)) / 2, text_y(ZF_BOLD, iy, ih),
                    act ? t->col[ZC_TEXT] : t->col[ZC_DIM], -1, k->text, ln);
            if (act && foc)
                zt_part(id, ZP_FOCUS, tx, iy, tw, ih);
            tx += tw;
        }
        if (!(pic && zt_bg_draw(id, cls, ax, ay, aw, ah, x, y + bh, W, t->gap)))
            zt_fill(id, x, y + bh, W, t->gap, bg);
        break;
    }
    case ZW_SEP:
        zt_fill(id, x, y + H / 2, W, 1, t->col[ZC_BORDER]);
        break;
    default:
        ztw_draw(w, foc, bg);
        break;
    }
}
/* D70 29: how far any part draws outside its control (a focus ring, a field's glow): a widget's damage includes it */
int zt__outset(void);
static int outset(void) { return zt__outset(); }
int zt__outset(void)
{
    int o = 0;
    for (int i = 0; i < ZP_N; i++)
        if (zt_th.part[i].out > o)
            o = zt_th.part[i].out;
    return o;
}
static int shown(const struct zt_w *w)
{
    for (const struct zt_w *p = w; p; p = p->parent)
        if (p->flags & ZWF_HIDE)
            return 0;                   /* (on a tab page not shown: never placed, drawn when shown) */
    return 1;
}
void zt_draw(struct zt_w *w)
{
    if (!w || !w->win || w->win->gone || !shown(w))
        return;
    if (w->win->dirty) {                /* (the window's damage drawn this pass: this widget's part of it too) */
        int o = outset();
        zt_damage(w->win, w->x - o, w->y - o, w->w + 2 * o, w->h + 2 * o);
        return;
    }
    draw_tree(w);
}
/* ---- damage (D70 29) ---- */
void zt_dmg_add(struct zt_dmg *d, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    short r[4] = { (short)x, (short)y, (short)(x + w), (short)(y + h) };
    for (;;) {                          /* joined with one it meets or touches when the box is not much more */
        int best = -1;
        long grow = 0;
        for (int i = 0; i < d->n; i++) {
            short *q = d->r[i];
            int x0 = q[0] < r[0] ? q[0] : r[0], y0 = q[1] < r[1] ? q[1] : r[1];
            int x1 = q[2] > r[2] ? q[2] : r[2], y1 = q[3] > r[3] ? q[3] : r[3];
            long u = (long)(x1 - x0) * (y1 - y0), a = (long)(q[2] - q[0]) * (q[3] - q[1]),
                 b = (long)(r[2] - r[0]) * (r[3] - r[1]), g = u - a - b;
            if (g <= 0 || (d->n == ZT_NDMG && (best < 0 || g < grow)))
                best = i, grow = g;
            if (g <= 0)
                break;
        }
        if (best < 0) {
            if (d->n < ZT_NDMG)
                memcpy(d->r[d->n++], r, sizeof r);
            return;
        }
        short *q = d->r[best];
        if (q[0] < r[0]) r[0] = q[0];
        if (q[1] < r[1]) r[1] = q[1];
        if (q[2] > r[2]) r[2] = q[2];
        if (q[3] > r[3]) r[3] = q[3];
        memmove(d->r[best], d->r[best + 1], sizeof d->r[0] * (unsigned)(d->n - best - 1));
        d->n--;                         /* (the joined box added again: it may meet another now) */
    }
}
void zt_dmg_draw(int win, struct zt_dmg *d, void (*fn)(int x, int y, int w, int h))
{
    struct zt_dmg c = *d;
    d->n = 0;
    for (int i = 0; i < c.n; i++) {
        short *q = c.r[i];
        dpy_clip_base(win, q[0], q[1], q[2] - q[0], q[3] - q[1]);
        fn(q[0], q[1], q[2] - q[0], q[3] - q[1]);
    }
    if (c.n)
        dpy_clip_base(win, 0, 0, 0, 0);
}
/* the widgets that meet a damaged rectangle, its background first (each widget drawn whole, clipped to it) */
static struct zt_win *dz;
static short dr0[4];
static void draw_part(struct zt_w *w, int o)
{
    if (w->flags & ZWF_HIDE || w->xflags & ZWX_OVER || w->x - o >= dr0[2] || w->y - o >= dr0[3] || w->x + w->w + o <= dr0[0] ||
        w->y + w->h + o <= dr0[1])
        return;
    draw_one(w);
    if (box_kind(w) || w->kind == ZW_TABS)
        for (struct zt_w *k = w->child; k; k = k->next)
            draw_part(k, o);
}
/* (D124) the window's canvas that draws all of itself (ZWX_OWN), shown: its rectangle -> 1 */
static int own_canvas(const struct zt_w *w, short r[4])
{
    for (; w; w = w->next) {
        if (w->flags & ZWF_HIDE)
            continue;
        if ((w->kind == ZW_CANVAS && (w->xflags & ZWX_OWN)) || w->kind == ZW_SHEET) {     /* (D127: so does a sheet) */
            r[0] = w->x, r[1] = w->y, r[2] = (short)(w->x + w->w), r[3] = (short)(w->y + w->h);
            return 1;
        }
        if ((box_kind(w) || w->kind == ZW_TABS) && own_canvas(w->child, r))
            return 1;
    }
    return 0;
}
static void bg_fill(int x, int y, int w, int h)
{
    if (w > 0 && h > 0 && !zt_bg_draw(dz->id, ZTBG_WINDOW, 0, 0, dz->w, dz->h, x, y, w, h))
        zt_fill(dz->id, x, y, w, h, zt_th.col[ZC_WINDOW]);
}
static void rect_draw(int x, int y, int w, int h)
{
    dr0[0] = (short)x, dr0[1] = (short)y, dr0[2] = (short)(x + w), dr0[3] = (short)(y + h);
    memcpy(zt__clip, dr0, sizeof dr0);  /* (D72 6: rows outside it are skipped) */
    short c[4];
    if (own_canvas(dz->root, c) && c[0] < x + w && c[2] > x && c[1] < y + h && c[3] > y) {
        int cx0 = c[0] > x ? c[0] : x, cy0 = c[1] > y ? c[1] : y;         /* (D124: around the canvas only) */
        int cx1 = c[2] < x + w ? c[2] : x + w, cy1 = c[3] < y + h ? c[3] : y + h;
        bg_fill(x, y, w, cy0 - y);
        bg_fill(x, cy1, w, y + h - cy1);
        bg_fill(x, cy0, cx0 - x, cy1 - cy0);
        bg_fill(cx1, cy0, x + w - cx1, cy1 - cy0);
    } else
        bg_fill(x, y, w, h);
    draw_part(dz->root, outset());
    zt__clip[2] = 0;
}
void zt_damage(struct zt_win *z, int x, int y, int w, int h)
{
    if (!z)
        return;
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > z->w) w = z->w - x;
    if (y + h > z->h) h = z->h - y;
    zt_dmg_add(&z->dmg, x, y, w, h);
    z->dirty = z->dmg.n != 0;
}
static void damage(struct zt_win *z, int x, int y, int w, int h) { zt_damage(z, x, y, w, h); }
static void win_draw(struct zt_win *z)
{
    z->dirty = 0;
    dz = z;
    zt_dmg_draw(z->id, &z->dmg, rect_draw);
}
/* only a part of w drawn again (a list's row, a grid's cell), clipped to it: the rest stays on the screen untouched */
void zt_draw_part(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (!w || !w->win || w->win->gone || !shown(w) || ww <= 0 || hh <= 0)
        return;
    if (w->win->dirty) {
        zt_damage(w->win, x, y, ww, hh);
        return;
    }
    dpy_clip_base(w->win->id, x, y, ww, hh);
    zt__clip[0] = (short)x, zt__clip[1] = (short)y, zt__clip[2] = (short)(x + ww), zt__clip[3] = (short)(y + hh);
    draw_tree(w);
    zt__clip[2] = 0;
    dpy_clip_base(w->win->id, 0, 0, 0, 0);
}
/* D72 6 (ztint.h): a view of rows moved by fewer rows than it shows: the rows that stay copied on the screen (the
 * server's copy, one order), the rows that came in drawn, and the hovered row drawn again where it is now */
int zt__scroll(struct zt_w *w, int x, int ww, int y0, int rh, int rows, int oldtop)
{
    int d = w->top - oldtop, n = d < 0 ? -d : d;
    if (!w->win || w->win->gone || w->win->dirty || !shown(w) || !n || n >= rows || ww <= 0 || rows < 2)
        return 0;
    int id = w->win->id, keep = (rows - n) * rh;
    if (d > 0) {
        dpy_copy(id, x, y0 + n * rh, ww, keep, x, y0);
        zt_draw_part(w, x, y0 + keep, ww, w->y + w->h - 1 - (y0 + keep));
    } else {
        dpy_copy(id, x, y0, ww, keep, x, y0 + n * rh);
        zt_draw_part(w, x, y0, ww, n * rh);
    }
    if (w->hot && w->down >= 2) {       /* the hover went with the copy: its old place and its row now */
        int hr = w->down - 2 - d;
        if (hr >= 0 && hr < rows)
            zt_draw_part(w, x, y0 + hr * rh, ww, rh);
        zt_draw_part(w, x, y0 + (w->down - 2) * rh, ww, rh);
    }
    return 1;
}
/* a list's row or a grid's cell (subpart 2 + i) drawn again; 0/1 (none, the scroll bar's thumb): the widget whole */
static void draw_sub(struct zt_w *w, int sub)
{
    if (sub >= 2 && w->kind == ZW_LIST) {
        int i = sub - 2;
        zt_draw_part(w, w->x + 1, w->y + 1 + i * zt_th.row, w->w - 2, zt_th.row);
    } else if (sub >= 2 && w->kind == ZW_GRID) {
        int cols = grid_cols(w), i = sub - 2, x0 = w->x + 1 + (w->w - 2 - cols * cell_w()) / 2;
        zt_draw_part(w, x0 + i % cols * cell_w(), w->y + 1 + i / cols * cell_h(), cell_w(), cell_h());
    } else if (w->kind >= ZW_TABLE)
        ztw_drawsub(w, sub);
    else
        zt_draw(w);
}
/* a list's or a grid's choice moved from old to its value: the two rows, or the whole widget when it scrolled */
static void draw_choice(struct zt_w *w, int old, int oldtop)
{
    if (w->top != oldtop) {             /* D72 6: a list's rows that stay are copied, the rest drawn */
        int bx, ty, th, bar = w->kind == ZW_LIST && list_bar(w, &bx, &ty, &th);
        if (w->kind != ZW_LIST || !zt__scroll(w, w->x + 1, (bar ? bx : w->x + w->w - 1) - w->x - 1, w->y + 1,
                                              zt_th.row, (w->h - 2) / zt_th.row, oldtop)) {
            zt_draw(w);
            return;
        }
        if (bar)
            zt_draw_part(w, bx, w->y + 1, zt_th.scrollbar, w->h - 2);
    }
    if (w->kind == ZW_GRID) {
        int cols = grid_cols(w);
        if (old >= 0) draw_sub(w, 2 + old - w->top * cols);
        if (w->value >= 0) draw_sub(w, 2 + w->value - w->top * cols);
    } else {
        if (old >= w->top) draw_sub(w, 2 + old - w->top);
        if (w->value >= w->top) draw_sub(w, 2 + w->value - w->top);
    }
}

/* ---- setting values ---- */
static void radio_set(struct zt_w *w)
{
    for (struct zt_w *k = w->parent ? w->parent->child : 0; k; k = k->next)
        if (k != w && k->kind == ZW_RADIO && k->group == w->group && k->value) {
            k->value = 0;
            zt_draw(k);
        }
    w->value = 1;
}
static void grid_show(struct zt_w *w)
{
    int cols = grid_cols(w), rows = grid_rows(w), r = w->value / cols;
    if (w->value >= 0 && r < w->top) w->top = r;
    if (w->value >= 0 && r >= w->top + rows) w->top = r - rows + 1;
    if (w->top < 0) w->top = 0;
}
static void list_show(struct zt_w *w)
{
    if (w->kind == ZW_GRID) {
        grid_show(w);
        return;
    }
    int rows = (w->h - 2) / zt_th.row;
    if (rows < 1) rows = 1;
    if (w->value >= 0 && w->value < w->top) w->top = w->value;
    if (w->value >= w->top + rows) w->top = w->value - rows + 1;
    if (w->top > w->count - rows) w->top = w->count - rows;
    if (w->top < 0) w->top = 0;
}
static void tabs_set(struct zt_w *w, int v)
{
    int n = 0;
    for (struct zt_w *k = w->child; k; k = k->next, n++)
        k->flags = (unsigned char)(n == v ? k->flags & ~ZWF_HIDE : k->flags | ZWF_HIDE);
    w->value = v;
    if (w->win && w->win->focus) {      /* the focus on a page now hidden: to the tabs */
        for (struct zt_w *p = w->win->focus->parent; p && p != w; p = p->parent)
            if (p->flags & ZWF_HIDE) {
                w->win->focus = w;
                break;
            }
    }
    if (w->win) {
        place(w, w->x, w->y, w->w, w->h);
        int o = outset();
        zt_damage(w->win, w->x - o, w->y - o, w->w + 2 * o, w->h + 2 * o);
    }
}
void zt_set(struct zt_w *w, int v)
{
    if (!w)
        return;
    if (w->kind == ZW_TABS) {
        tabs_set(w, v);
        return;
    }
    if (w->kind == ZW_RADIO && v)
        radio_set(w);
    if (w->kind == ZW_SLIDER || w->kind == ZW_SCROLL || w->kind == ZW_PROGRESS)
        v = v < w->min ? w->min : v > w->max ? w->max : v;
    int old = w->value, otop = w->top;
    w->value = v;
    if (w->kind == ZW_LIST || w->kind == ZW_GRID) {
        list_show(w);
        draw_choice(w, old, otop);      /* (D70 29: the two rows, unless it scrolled) */
        return;
    }
    zt_draw(w);
}
void zt_settext(struct zt_w *w, const char *text) { if (w) { w->text = text; zt_draw(w); } }
void zt_setcount(struct zt_w *w, int n) { if (w) { w->count = n; if (w->value >= n) w->value = n - 1; list_show(w); zt_draw(w); } }
void zt_enable(struct zt_w *w, int on)
{
    if (!w) return;
    w->flags = (unsigned char)(on ? w->flags & ~ZWF_OFF : w->flags | ZWF_OFF);
    zt_draw(w);
}

/* ---- windows ---- */
static void attach(struct zt_w *w, struct zt_win *z)
{
    for (; w; w = w->next) {
        w->win = z;
        attach(w->child, z);
    }
}
struct zt_win *zt_window(const char *title, struct zt_w *root, int w, int h)
{
    return zt_window_at(title, root, -1, -1, w, h);
}
struct zt_win *zt_window_at(const char *title, struct zt_w *root, int x, int y, int w, int h)
{
    struct zt_win *z = calloc(1, sizeof *z);
    if (!z || !root)
        return free(z), (struct zt_win *)0;
    z->root = root;
    z->title = title;
    attach(root, z);
    measure(root);
    int W = root->mw + 2 * margin(), H = root->mh + 2 * margin();
    z->w = (short)(w > W ? w : W);
    z->h = (short)(h > H ? h : H);
    z->id = dpy_window(next_kind ? next_kind : WK_NORMAL, title, x, y, z->w, z->h, WF_MOTION | WF_UI);
    if (z->id < 0) {
        free(z);
        return 0;
    }
    struct dpyinfo in;
    int there = 1;
    if (dpy_info(z->id, &in) == 0) {
        z->w = (short)in.w;
        z->h = (short)in.h;
        there = in.state & WST_SHOWN;
    }
    layout(z);
    /* (audit 2026-12-24, desktop-18) under a window manager a new window is not on the screen yet: the manager
     * places and shows it, and the server then asks for all of it (EV_EXPOSE). Drawing it now as well went nowhere
     * and cost every program a whole pass of drawing at its start. */
    z->seen = there != 0;
    if (there)
        damage(z, 0, 0, z->w, z->h);
    z->next = wins;
    wins = z;
    return z;
}
/* the window goes from the screen now; its memory after this pass's events (a callback may close its own window) */
void zt_close(struct zt_win *z)
{
    if (!z || z->gone)
        return;
    dpy_destroy(z->id);
    z->gone = 1;
    z->press = z->hot = z->focus = 0;
}
static void reap(void)
{
    for (struct zt_win **p = &wins; *p;) {
        struct zt_win *z = *p;
        if (!z->gone) {
            p = &z->next;
            continue;
        }
        *p = z->next;
        attach(z->root, 0);             /* (its widgets know no window: zt_set on them draws nothing) */
        free(z);
    }
}
int zt_menu(struct zt_win *z, const char *menus) { return dpy_menu(z->id, menus, (int)strlen(menus)); }

/* ---- events ---- */
static struct zt_w *hit(struct zt_w *w, int x, int y)
{
    if (w->flags & ZWF_HIDE || x < w->x || y < w->y || x >= w->x + w->w || y >= w->y + w->h)
        return 0;
    if (w->kind == ZW_TABS && y >= w->y + tab_h()) {
        for (struct zt_w *k = w->child; k; k = k->next) {
            struct zt_w *h = hit(k, x, y);
            if (h)
                return h;
        }
        return 0;
    }
    if (box_kind(w)) {
        for (struct zt_w *k = w->child; k; k = k->next) {
            struct zt_w *h = hit(k, x, y);
            if (h)
                return h;
        }
        return 0;
    }
    return w->kind == ZW_LABEL || w->kind == ZW_HEAD || w->kind == ZW_SEP || w->kind == ZW_SPACE ||
           (w->kind == ZW_CANVAS && !w->input) ? 0 : w;
}
static struct zt_win *win_of(int id)
{
    for (struct zt_win *z = wins; z; z = z->next)
        if (z->id == id && !z->gone)
            return z;
    return 0;
}
/* the sub-part of w under (x, y) that shows hover: a list's row (2 + i) or thumb (1), a tab (1 + n) */
static int subpart(struct zt_w *w, int x, int y)
{
    if (w->kind == ZW_LIST) {
        int bx, ty, th;
        if (list_bar(w, &bx, &ty, &th) && x >= bx)
            return y >= ty && y < ty + th && !zt__arrow_at(y, w->y + w->h - 1) ? 1 : 0;
        int i = (y - w->y - 1) / zt_th.row;
        return w->top + i < w->count ? 2 + i : 0;
    }
    if (w->kind == ZW_GRID) {
        int cols = grid_cols(w), x0 = w->x + 1 + (w->w - 2 - cols * cell_w()) / 2, c = (x - x0) / cell_w();
        int i = (y - w->y - 1) / cell_h() * cols + c;
        return x >= x0 && c < cols && i < grid_rows(w) * cols && w->top * cols + i < w->count ? 2 + i : 0;
    }
    if (w->kind >= ZW_TABLE)
        return ztw_sub(w, x, y);
    if (w->kind == ZW_TABS && y < w->y + tab_h()) {
        int tx = w->x, n = 0;
        for (struct zt_w *k = w->child; k; k = k->next, n++) {
            int tw = tab_w(k);
            if (x >= tx && x < tx + tw)
                return 1 + n;
            tx += tw;
        }
    }
    return 0;
}
static void set_hot(struct zt_win *z, struct zt_w *w, int x, int y)
{
    int sub = w && !z->press ? subpart(w, x, y) : -1;
    if (w == z->hot && (sub < 0 || !w || sub == w->down))
        return;
    struct zt_w *o = z->hot;
    z->hot = w;
    int rows = w && (w->kind == ZW_LIST || w->kind == ZW_GRID || w->kind == ZW_TABLE || w->kind == ZW_SEGMENT ||
                     w->kind == ZW_INFOBAR || w->kind == ZW_SHEET);     /* (D70 29: a row's hover is that row drawn again) */
    if (o && o != w) {
        int od = o->down;
        o->hot = 0;
        if (!z->press) o->down = 0;
        if (o->kind == ZW_LIST || o->kind == ZW_GRID || o->kind >= ZW_TABLE)
            draw_sub(o, od);
        else
            zt_draw(o);
    }
    if (w) {
        int od = o == w ? w->down : -1;
        w->hot = 1;
        if (sub >= 0 && (rows || w->kind == ZW_TABS))
            w->down = (unsigned char)sub;
        if (rows) {
            if (od >= 0 && od != w->down)
                draw_sub(w, od);
            draw_sub(w, w->down);
        } else
            zt_draw(w);
    }
}
static void mark(struct zt_w *w)        /* the focus came or went: drawn so (a sheet's cursor is its mark already) */
{
    if (w->kind == ZW_SHEET) ZTS(w)->focus(w);
    else zt_draw(w);
}
static void set_focus(struct zt_win *z, struct zt_w *w)
{
    if (z->focus == w)
        return;
    struct zt_w *o = z->focus;
    z->focus = w;
    if (o) mark(o);
    if (w) mark(w);
}
static struct zt_w *walk(struct zt_w *w, struct zt_w *after, int *seen, struct zt_w **first, struct zt_w **prev)
{
    for (; w; w = w->next) {
        if (w->flags & ZWF_HIDE)
            continue;
        if (focusable(w)) {
            if (!*first) *first = w;
            if (*seen) return w;
            if (w == after) *seen = 1;
            else if (!*seen) *prev = w;
        }
        if (box_kind(w) || w->kind == ZW_TABS) {
            struct zt_w *r = walk(w->child, after, seen, first, prev);
            if (r) return r;
        }
    }
    return 0;
}
static void focus_next(struct zt_win *z, int back)
{
    int seen = 0;
    struct zt_w *first = 0, *prev = 0, *next = walk(z->root, z->focus, &seen, &first, &prev);
    if (back) {
        if (!prev) {                    /* the last one */
            struct zt_w *f2 = 0, *p2 = 0;
            int s2 = 0;
            walk(z->root, (struct zt_w *)1, &s2, &f2, &p2);
            prev = p2;
        }
        set_focus(z, prev ? prev : first);
    } else
        set_focus(z, next ? next : first);
}
static void activate(struct zt_w *w)
{
    if (w->flags & ZWF_OFF)
        return;
    if (w->kind == ZW_CHECK)
        w->value = !w->value;
    else if (w->kind == ZW_RADIO)
        radio_set(w);
    zt_draw(w);
    if (w->fn)
        w->fn(w);
}
static struct zt_w *find_default(struct zt_w *w)
{
    for (; w; w = w->next) {
        if (w->flags & ZWF_HIDE) continue;
        if (w->kind == ZW_BUTTON && (w->flags & ZWF_DEFAULT)) return w;
        struct zt_w *r = find_default(w->child);
        if (r) return r;
    }
    return 0;
}
static void slider_to(struct zt_w *w, int x)
{
    int kw = pw(ZP_KNOB, 16), span = w->w - kw;
    int v = span > 0 ? w->min + (int)((long)(x - w->x - kw / 2) * (w->max - w->min) / span) : w->min;
    v = v < w->min ? w->min : v > w->max ? w->max : v;
    if (v != w->value) {
        w->value = v;
        zt_draw(w);
        if (w->fn) w->fn(w);
    }
}
static int drag_dy;                     /* a list's thumb: the press's place in the thumb */
static void list_thumb_to(struct zt_w *w, int y)
{
    int bx, ty, th, rows = (w->h - 2) / zt_th.row;
    if (!list_bar(w, &bx, &ty, &th))
        return;
    int track = w->h - 2 - 2 * zt__arw() - th, range = w->count - rows;
    int top = track > 0 ? (int)((long)(y - drag_dy - w->y - 1) * range / track) : 0;
    top = top < 0 ? 0 : top > range ? range : top;
    if (top != w->top) {
        w->top = top;
        zt_draw(w);
    }
}
static int field_at(struct zt_w *w, int x)
{
    int px = w->x + 2 * zt_th.unit, i = w->top;
    const char *b = shown_text(w);
    while (i < w->len) {
        int j = i + 1;
        while (j < w->len && ((unsigned char)b[j] & 0xC0) == 0x80) j++;
        int cw = zt_textw(ZF_UI, b + i, j - i);
        if (px + cw / 2 > x) break;
        px += cw;
        i = j;
    }
    return i;
}
static void press(struct zt_win *z, struct zt_w *w, int x, int y, int dbl)
{
    z->press = w;
    if (!w)
        return;
    if (focusable(w))
        set_focus(z, w);
    if (w->flags & ZWF_OFF)
        return;
    switch (w->kind) {
    case ZW_BUTTON: case ZW_CHECK: case ZW_RADIO:
        w->down = 1;
        zt_draw(w);
        break;
    case ZW_SLIDER:
        w->down = 1;
        slider_to(w, x);
        break;
    case ZW_LIST: {
        int bx, ty, th, rows = (w->h - 2) / zt_th.row;
        if (list_bar(w, &bx, &ty, &th) && x >= bx) {
            int ar = zt__arrow_at(y, w->y + w->h - 1);
            if (ar) {                   /* (D122: an arrow: a row up or down) */
                int top = w->top + ar, range = w->count - rows;
                top = top < 0 ? 0 : top > range ? range : top;
                if (top != w->top) {
                    w->top = top;
                    zt_draw(w);
                }
                z->press = 0;
            } else if (y >= ty && y < ty + th) {
                w->down = 1;
                drag_dy = y - ty;
                zt_draw(w);
            } else {                    /* a page up or down (the choice stays where it is: list_show would pull the view back) */
                int range = w->count - rows;
                w->top += y < ty ? -rows : rows;
                w->top = w->top < 0 ? 0 : w->top > range ? range : w->top;
                zt_draw(w);
                z->press = 0;
            }
            break;
        }
        int i = w->top + (y - w->y - 1) / zt_th.row;
        if (i >= 0 && i < w->count && (i != w->value || dbl)) {
            int old = w->value, otop = w->top;
            w->value = i;
            list_show(w);
            draw_choice(w, old, otop);
            if (w->fn) w->fn(w);
        }
        if (!z->gone)
            z->press = 0;
        break;
    }
    case ZW_GRID: {
        int sp = subpart(w, x, y), i = sp >= 2 ? w->top * grid_cols(w) + sp - 2 : -1;
        if (i >= 0 && i != w->value) {
            int old = w->value;
            w->value = i;
            draw_choice(w, old, w->top);
        }
        if (i >= 0 && dbl && w->fn)
            w->fn(w);
        if (!z->gone)
            z->press = 0;
        break;
    }
    case ZW_FIELD:
        w->xflags &= (unsigned char)~ZWX_ALL;
        w->cur = (unsigned short)field_at(w, x);
        zt_draw(w);
        z->press = 0;
        break;
    case ZW_TABS: {
        int s = subpart(w, x, y);
        if (s >= 1 && s - 1 != w->value) {
            tabs_set(w, s - 1);
            if (w->fn) w->fn(w);
        }
        z->press = 0;
        break;
    }
    default:
        ztw_press(z, w, x, y, dbl);
        break;
    }
}
static void release(struct zt_win *z, int x, int y)
{
    struct zt_w *w = z->press;
    z->press = 0;
    if (!w)
        return;
    if (w->kind >= ZW_TABLE) {          /* D72 (ztw.c) */
        struct dpyev e;
        memset(&e, 0, sizeof e);
        e.type = EV_BUTTON;
        e.code = 0x81;
        e.win = z->id;
        e.x = (short)x;
        e.y = (short)y;
        ztw_release(z, w, &e);
        if (!z->gone)
            set_hot(z, hit(z->root, x, y), x, y);
        return;
    }
    int was = w->down;
    w->down = 0;
    struct zt_w *under = hit(z->root, x, y);
    if (was && under == w && (w->kind == ZW_BUTTON || w->kind == ZW_CHECK || w->kind == ZW_RADIO))
        activate(w);
    else
        zt_draw(w);
    if (!z->gone)                       /* (the callback may have closed the window) */
        set_hot(z, under, x, y);
}
static void edited(struct zt_w *w) { if (w->kind == ZW_SHEET) ZTS(w)->edited(w); else zt_draw(w); }     /* (D127: a sheet's cell) */
/* a key in a text field -> 1 taken, 0 not (Up, Down, Esc and other keys a field has no use for: the window's) */
int zt__field_key(struct zt_w *w, int k, const struct dpyev *e)
{
    int c = w->cur;
    if (e->qual & (GQ_LAMIGA | GQ_RAMIGA)) {    /* (an Amiga key's shortcut is the menus', never text; Amiga+X empties
                                                 * the field, as an AmigaOS string gadget: wasabi's `ui set` uses it;
                                                 * Amiga+C and Amiga+V copy and paste as Ctrl does, below) */
        int ch = e->ch[0] | 32;
        k = ch == 'x' ? 24 : ch == 'c' ? 3 : ch == 'v' ? 22 : 0;
        if (!k)
            return 0;
    }
    /* (audit 2026-12-24, desktop-08) the clipboard in every field: Ctrl-C copies the field's text, Ctrl-X cuts it
     * (never a password's stars: those only empty), Ctrl-V puts the clipboard's text in at the cursor, to its first
     * line's end and as far as it fits (over a text chosen with Ctrl-A) */
    if (k == 3 || k == 24) {
        if (!(w->xflags & ZWX_SECRET) && w->len)
            dpy_clip_set(CLIP_TEXT, w->buf, w->len);
        w->xflags &= (unsigned char)~ZWX_ALL;
        if (k == 24) {
            w->len = w->cur = 0;
            w->top = 0;
            w->buf[0] = 0;
        }
        edited(w);
        return 1;
    }
    if (k == 22) {
        if (w->xflags & ZWX_ALL)
            w->len = 0, c = 0, w->top = 0;
        w->xflags &= (unsigned char)~ZWX_ALL;
        char type[16];
        int room = w->cap - 1 - w->len, n;
        memmove(w->buf + c + room, w->buf + c, (unsigned)(w->len - c));   /* (the clipboard read into the gap) */
        n = room > 0 ? dpy_clip_get(type, w->buf + c, (unsigned)room, 0) : -1;
        if (n < 0 || strcmp(type, CLIP_TEXT))
            n = 0;
        for (int i = 0; i < n; i++)
            if ((unsigned char)w->buf[c + i] < 0x20) { n = i; break; }
        while (n > 0 && n == room && ((unsigned char)w->buf[c + n - 1] & 0x80)) {    /* (filled to the end: no half
                                         * character; a whole last one that happens to end there goes too) */
            int lead = ((unsigned char)w->buf[c + n - 1] & 0xC0) == 0xC0;
            n--;
            if (lead) break;
        }
        memmove(w->buf + c + n, w->buf + c + room, (unsigned)(w->len - c));
        w->len = (unsigned short)(w->len + n);
        w->buf[w->len] = 0;
        w->cur = (unsigned short)(c + n);
        edited(w);
        return 1;
    }
    if (k == 1) {                       /* Ctrl-A: the whole text chosen, as a modern field (Shift-Left: the start) */
        w->xflags |= ZWX_ALL;
        w->cur = w->len;
        edited(w);
        return 1;
    }
    if (e->code >= 0x60 && e->code <= 0x67)
        return 0;                       /* (Shift or another qualifier by itself: the choice stays for the letter) */
    if (w->xflags & ZWX_ALL) {          /* chosen: typing, Backspace or Del replaces it; any other key ends the choice */
        w->xflags &= (unsigned char)~ZWX_ALL;
        int ch0 = (unsigned char)e->ch[0];
        if (k == 8 || k == 127 || (ch0 >= 0x20 && ch0 != 0x7F && k != 13)) {
            w->len = w->cur = 0;
            w->top = 0;
            w->buf[0] = 0;
            c = 0;
            if (k == 8 || k == 127) {
                edited(w);
                return 1;
            }
        }
    }
    if (k == ZK_LEFT || k == 2) { while (c > 0 && ((unsigned char)w->buf[--c] & 0xC0) == 0x80) ; }
    else if (k == ZK_RIGHT || k == 6) { if (c < w->len) do c++; while (c < w->len && ((unsigned char)w->buf[c] & 0xC0) == 0x80); }
    else if (k == ZK_SLEFT) c = 0;
    else if (k == 5 || k == ZK_SRIGHT) c = w->len;
    else if (k == 11) w->len = (unsigned short)c;
    else if (k == 21) { memmove(w->buf, w->buf + c, (unsigned)(w->len - c)); w->len = (unsigned short)(w->len - c); c = 0; }
    else if (k == 8 || k == 127) {
        int a = c, b = c;
        if (k == 8) { if (!c) return 1; while (a > 0 && ((unsigned char)w->buf[--a] & 0xC0) == 0x80) ; }
        else { if (c >= w->len) return 1; do b++; while (b < w->len && ((unsigned char)w->buf[b] & 0xC0) == 0x80); }
        memmove(w->buf + a, w->buf + b, (unsigned)(w->len - b));
        w->len = (unsigned short)(w->len - (b - a));
        c = a;
    } else if (k == 13) {
        if (w->fn) w->fn(w);
        return 1;
    } else {
        int n = 0;
        while (n < 4 && e->ch[n]) n++;
        if (!n || (unsigned char)e->ch[0] < 0x20 || e->ch[0] == 0x7F)
            return 0;
        if (w->len + n >= w->cap)
            return 1;
        memmove(w->buf + c + n, w->buf + c, (unsigned)(w->len - c));
        memcpy(w->buf + c, e->ch, (unsigned)n);
        w->len = (unsigned short)(w->len + n);
        c += n;
    }
    w->buf[w->len] = 0;
    w->cur = (unsigned short)(c > w->len ? w->len : c);
    edited(w);
    return 1;
}
/* (D135) the mouse's wheel over the window: what is under the pointer scrolls, the choice and the keys stay */
static void wheel(struct zt_win *z, const struct dpyev *e, int d)
{
    struct zt_w *w = z->press ? 0 : hit(z->root, e->x, e->y);
    if (!w || w->flags & ZWF_OFF) return;
    if (w->kind >= ZW_TABLE) { ztw_wheel(w, e, d); return; }
    if (w->kind != ZW_LIST && w->kind != ZW_GRID) return;
    int rows, range, top;
    if (w->kind == ZW_GRID) {           /* (its rows are tall: one a step) */
        int cols = grid_cols(w);
        rows = grid_rows(w);
        range = (w->count + cols - 1) / cols - rows;
        d = d < 0 ? -1 : 1;
    } else {
        rows = (w->h - 2) / zt_th.row;
        range = w->count - rows;
    }
    top = w->top + d;
    top = top > range ? range : top;
    top = top < 0 ? 0 : top;
    if (top == w->top) return;
    w->top = top;
    if (w->hot) w->down = 0;
    zt_draw(w);
}
static void key(struct zt_win *z, const struct dpyev *e)
{
    if (e->code & 0x80)
        return;                         /* (a key let go) */
    int k = keys_code(e);
    struct zt_w *f = z->focus;
    if ((k == 9 || k == KM_STAB) && f && f->kind == ZW_SHEET && z->key) {          /* (D127: Tab moves in a sheet: the program's) */
        z->key(z, k);
        return;
    }
    if (k == 9 || k == KM_STAB) {       /* (Shift+Tab: keys_code gives it a code of its own) */
        focus_next(z, k == KM_STAB);
        return;
    }
    if (f && !(f->flags & ZWF_OFF) && f->kind >= ZW_TABLE && ztw_key(z, f, k, e))
        return;
    if (f && !(f->flags & ZWF_OFF)) {
        switch (f->kind) {
        case ZW_FIELD:
            if (zt__field_key(f, k, e))
                return;
            break;
        case ZW_LIST:
            if (k == ZK_UP || k == ZK_DOWN || k == ZK_SUP || k == ZK_SDOWN) {
                int rows = (f->h - 2) / zt_th.row, d = k == ZK_UP ? -1 : k == ZK_DOWN ? 1 : k == ZK_SUP ? -rows : rows;
                int v = f->value + d;
                v = v < 0 ? 0 : v >= f->count ? f->count - 1 : v;
                if (v != f->value) {
                    f->value = v;
                    list_show(f);
                    zt_draw(f);
                    if (f->fn) f->fn(f);
                }
                return;
            }
            break;
        case ZW_GRID:
            if (k == ZK_UP || k == ZK_DOWN || k == ZK_LEFT || k == ZK_RIGHT) {
                int c = grid_cols(f), d = k == ZK_UP ? -c : k == ZK_DOWN ? c : k == ZK_LEFT ? -1 : 1;
                int v = f->value < 0 ? 0 : f->value + d;
                if (v >= 0 && v < f->count && v != f->value) {
                    f->value = v;
                    grid_show(f);
                    zt_draw(f);
                }
                return;
            }
            if (k == 13 && f->value >= 0) {
                if (f->fn) f->fn(f);
                return;
            }
            break;
        case ZW_SLIDER:
            if (k == ZK_LEFT || k == ZK_RIGHT) {
                int st = (f->max - f->min) / 20;
                zt_set(f, f->value + (k == ZK_LEFT ? -(st ? st : 1) : st ? st : 1));
                if (f->fn) f->fn(f);
                return;
            }
            break;
        case ZW_TABS:
            if (k == ZK_LEFT || k == ZK_RIGHT) {
                int n = 0;
                for (struct zt_w *c = f->child; c; c = c->next) n++;
                int v = f->value + (k == ZK_LEFT ? -1 : 1);
                if (v >= 0 && v < n) {
                    tabs_set(f, v);
                    if (f->fn) f->fn(f);
                }
                return;
            }
            break;
        case ZW_BUTTON: case ZW_CHECK: case ZW_RADIO:
            if (k == ' ') {
                activate(f);
                return;
            }
            break;
        }
    }
    if (k == 13) {
        struct zt_w *d = find_default(z->root);
        if (d && !(d->flags & ZWF_OFF)) {
            activate(d);
            return;
        }
    }
    if (z->key)
        z->key(z, k);
}
static void relayout(struct zt_win *z)
{
    layout(z);
    damage(z, 0, 0, z->w, z->h);
}
void zt__relayout(struct zt_win *z) { relayout(z); }
void zt_relayout(struct zt_win *z) { if (z && !z->gone) relayout(z); }
void zt_redraw_all(void)
{
    for (struct zt_win *z = wins; z; z = z->next)
        damage(z, 0, 0, z->w, z->h);
}
int zt_look_as(const char *prog)
{
    snprintf(zt__prog, sizeof zt__prog, "%s", prog && *prog ? prog : zt__own);
    return zt_reload();
}
int zt_reload(void)
{
    KP(0, theme_load());
#ifdef ZT_PROFILE
    u32 t0 = sys_hrtime();
#endif
    for (struct zt_win *z = wins; z; z = z->next) {
        if (z->gone)
            continue;
        measure(z->root);
        int W = z->root->mw + 2 * margin(), H = z->root->mh + 2 * margin();
        if (W > z->w || H > z->h)
            dpy_resize(z->id, W > z->w ? W : z->w, H > z->h ? H : z->h);
        relayout(z);
    }
#ifdef ZT_PROFILE
    kprof[1] += sys_hrtime() - t0;
#endif
    if (zt_theme_hook)
        zt_theme_hook();
    return 0;
}

/* ---- D24 parity: the window's widgets for wasabid (EV_UI -> DPY_WIN_SET WS_UI, display/proto.h's line format) ---- */
struct ui_out { char *p; int n, cap, id; };
static void ui_s(struct ui_out *o, const char *t, int max)
{
    for (int i = 0; t && t[i] && i < max && o->n < o->cap; i++)
        o->p[o->n++] = t[i] == '\t' || t[i] == '\n' || t[i] == '\r' ? ' ' : t[i];
}
static void ui_line(struct ui_out *o, const char *kind, int x, int y, int w, int h, const char *fl, const char *label,
                    const char *value)
{
    char b[96];
    int n = snprintf(b, sizeof b, "%s\t%d\t%d\t%d\t%d\t%s\t%d\t", kind, x, y, w, h, *fl ? fl : "-", o->id);
    if (o->n + n + 2 >= o->cap)
        return;                         /* (full: the rest left out; the server's limit is the text's) */
    memcpy(o->p + o->n, b, (size_t)n);
    o->n += n;
    ui_s(o, label, 120);
    if (o->n < o->cap) o->p[o->n++] = '\t';
    ui_s(o, value, 120);
    if (o->n < o->cap) o->p[o->n++] = '\n';
}
static const char *ui_lab;              /* the label just before a widget in its box: a field's or a slider's name */
static void ui_tree(struct ui_out *o, struct zt_w *w)
{
    if (!w || (w->flags & ZWF_HIDE))
        return;
    const char *named = w->text && *w->text ? w->text : ui_lab;
    ui_lab = w->kind == ZW_LABEL ? w->text : 0;
    char fl[4], v[16];
    int k = 0;
    if (w->flags & ZWF_OFF) fl[k++] = 'd';
    if ((w->kind == ZW_CHECK || w->kind == ZW_RADIO) && w->value) fl[k++] = 's';
    if (w->win && w->win->focus == w) fl[k++] = 'f';
    fl[k] = 0;
    o->id++;
    snprintf(v, sizeof v, "%d", w->value);
    switch (w->kind) {
    case ZW_LABEL: case ZW_HEAD: ui_line(o, "label", w->x, w->y, w->w, w->h, fl, w->text, ""); break;
    case ZW_BUTTON: ui_line(o, "button", w->x, w->y, w->w, w->h, fl, w->text, ""); break;
    case ZW_CHECK: ui_line(o, "toggle", w->x, w->y, w->w, w->h, fl, w->text, v); break;
    case ZW_RADIO: ui_line(o, "radio", w->x, w->y, w->w, w->h, fl, w->text, v); break;
    case ZW_FIELD: {
        char t[128];
        int n = w->len < sizeof t - 1 ? w->len : (int)sizeof t - 1;
        memcpy(t, w->buf ? w->buf : "", (size_t)(w->buf ? n : 0));
        t[w->buf ? n : 0] = 0;
        ui_line(o, "string", w->x, w->y, w->w, w->h, fl, named, t);
        break;
    }
    case ZW_SLIDER: ui_line(o, "prop", w->x, w->y, w->w, w->h, fl, named, v); break;
    case ZW_PROGRESS: ui_line(o, "progress", w->x, w->y, w->w, w->h, fl, w->text, v); break;
    case ZW_LIST: case ZW_GRID: {
        ui_line(o, "list", w->x, w->y, w->w, w->h, fl, named, v);
        int list = w->kind == ZW_LIST, cols = list ? 1 : grid_cols(w), cw = list ? w->w - 2 : cell_w();
        int ch = list ? zt_th.row : cell_h(), x0 = list ? w->x + 1 : w->x + 1 + (w->w - 2 - cols * cw) / 2;
        int shown = list ? (w->h - 2) / ch : grid_rows(w) * cols, first = list ? w->top : w->top * cols;
        for (int i = 0; i < w->count && i < 100 && w->item; i++) {
            int on = i >= first && i < first + shown, r = (i - first) / cols, c = (i - first) % cols;
            char ix[12];
            snprintf(ix, sizeof ix, "%d", i);
            ui_line(o, "row", on ? x0 + c * cw : 0, on ? w->y + 1 + r * ch : 0, on ? cw : 0, on ? ch : 0,
                    i == w->value ? "s" : "", w->item(w, i), ix);
        }
        break;
    }
    case ZW_SHEET: {                    /* (D127) the cursor's cell */
        ZTS(w)->state(w, v, sizeof v);
        ui_line(o, "sheet", w->x, w->y, w->w, w->h, fl, named, v);
        break;
    }
    case ZW_TABS: {
        int tx = w->x, n = 0;
        for (struct zt_w *p = w->child; p; p = p->next, n++) {
            int tw = tab_w(p);
            ui_line(o, "tab", tx, w->y, tw, tab_h(), n == w->value ? "s" : "", p->text, "");
            tx += tw;
        }
        break;
    }
    }
    if (box_kind(w) || w->kind == ZW_TABS) {
        ui_lab = 0;
        for (struct zt_w *c = w->child; c; c = c->next)
            ui_tree(o, c);
        ui_lab = 0;
    }
}
static void ui_answer(struct zt_win *z)
{
    struct ui_out o = { malloc(DPY_UIMAX), 0, DPY_UIMAX, 0 };
    if (!o.p)
        return;
    ui_tree(&o, z->root);
    dpy_call(DPY_WIN_SET, (u32)z->id, WS_UI, (u32)o.p, (u32)o.n);
    free(o.p);
}
/* D112 10.4 A: paths dropped on a kit window (the small tools took them through zx.c) */
static struct { int id; void (*fn)(struct zt_win *, const char *); } dropto[4];
void zt_accept_drops(struct zt_win *w, void (*fn)(struct zt_win *, const char *paths))
{
    if (!w)
        return;
    for (int i = 0; i < 4; i++)
        if (!dropto[i].id || dropto[i].id == w->id) {
            dropto[i].id = w->id;
            dropto[i].fn = fn;
            dpy_call(DPY_WIN_SET, (u32)w->id, WS_FLAGS, WF_MOTION | WF_UI | (fn ? WF_DROP : 0), 0);
            return;
        }
}
static void dropped(struct zt_win *z, const struct dpyev *e)
{
    for (int i = 0; i < 4; i++) {
        if (dropto[i].id != z->id || !dropto[i].fn || e->code != DROP_DROP)
            continue;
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
            dropto[i].fn(z, buf);
        }
        free(buf);
        return;
    }
}
unsigned short zt__qual;
static void event(struct dpyev *e)
{
    zt__qual = e->qual;
    if (zt_event_hook && zt_event_hook(e))
        return;
    if (e->type == EV_SCREEN) {
        if (e->code == DPYS_THEME || e->code == DPYS_FONT)
            zt_reload();
        else
            pens_read();                /* (a new depth: other pens) */
        return;
    }
    struct zt_win *z = win_of(e->win);
    if (!z)
        return;
    if (e->type == EV_DROP) {
        dropped(z, e);
        return;
    }
    if (more_win && z != more_win && ((e->type == EV_BUTTON && !(e->code & 0x80)) || (e->type == EV_FOCUS && e->arg)))
        more_close();                   /* (D108 step 7: the More menu goes when the program's other windows are used) */
    else if (more_win && z == more_win && e->type == EV_FOCUS && !e->arg) {
        more_close();                   /* (... or when it loses the keys: another program's window chosen) */
        return;
    }
    switch (e->type) {
    case EV_EXPOSE:
        pens_read();                    /* (the desktop's theme may have changed them) */
        z->seen = 1;
        damage(z, e->x, e->y, e->w, e->h);
        break;
    case EV_RESIZE:
        z->w = (short)e->w;
        z->h = (short)e->h;
        relayout(z);
        break;
    case EV_FOCUS:
        if (z->active == (e->arg != 0))
            break;
        z->active = e->arg != 0;
        if (z->focus && z->seen)        /* (a new window has the focus before it is shown: EV_EXPOSE draws it all) */
            mark(z->focus);
        break;
    case EV_ENTER:
        if (!e->arg && !z->press)
            set_hot(z, 0, 0, 0);
        break;
    case EV_MOTION:
        if (z->press && z->press->kind >= ZW_TABLE)
            ztw_motion(z, z->press, e);
        else if (z->press && z->press->down) {
            struct zt_w *p = z->press;
            if (p->kind == ZW_SLIDER)
                slider_to(p, e->x);
            else if (p->kind == ZW_LIST)
                list_thumb_to(p, e->y);
            else {                      /* a button held: pressed only while the pointer is on it */
                int on = hit(z->root, e->x, e->y) == p;
                if (on != p->hot) {
                    p->hot = (unsigned char)on;
                    zt_draw(p);
                }
            }
        } else {
            struct zt_w *h = hit(z->root, e->x, e->y);
            set_hot(z, h, e->x, e->y);
            if (!z->press && h && h->kind == ZW_CANVAS && (h->xflags & ZWX_DOC) && h->input)
                h->input(h, e);         /* (D112: a document view sees the pointer pass: a link under it) */
        }
        break;
    case EV_BUTTON:
        if ((e->code & 0x7F) != 1)
            break;
        if (!(e->code & 0x80)) {
            struct zt_w *h = hit(z->root, e->x, e->y);
            press(z, h, e->x, e->y, e->arg == 2);
            if (h && h->kind == ZW_CANVAS && h->input && z->press == h && !(h->flags & ZWF_OFF) && !h->down)
                h->input(h, e);         /* (D72: a canvas gets its press; motion and the release follow) */
        }
        else
            release(z, e->x, e->y);
        break;
    case EV_KEY: {
        int d = keys_wheel(e);
        if (d) wheel(z, e, d);
        else key(z, e);
        break;
    }
    case EV_CLOSE:
        if (z->close) z->close(z);
        else zt_quit();
        break;
    case EV_MENU:
        if (z->menu)
            z->menu(z, e->code, e->arg);
        break;
    case EV_UI:
        dpy_flush();
        ui_answer(z);
        break;
    }
}
int zt_step(int ticks)
{
    struct dpyev e;
    if (!running)
        running = 1;
    /* (audit 2026-12-24, desktop-16) a program with nothing due waits for ever (ticks -1) and is not run at all while
     * nothing happens; the kit's own clock is a bar that goes by itself: at most a fifth of a second while one is up */
    if (zt__ntimed > 0 && (ticks < 0 || ticks > 20))
        ticks = 20;
    int r = dpy_next(&e, ticks);
    while (r > 0) {
        event(&e);
        r = dpy_next(&e, 0);
    }
    if (dpy_lost()) {                   /* (the ring was full: exposes may be lost) */
        for (struct zt_win *z = wins; z; z = z->next)
            damage(z, 0, 0, z->w, z->h);
        if (zt_lost_hook)
            zt_lost_hook();
    }
    reap();
    for (struct zt_win *z = wins; z; z = z->next)
        if (!z->gone)
            ztw_tick(z->root);          /* (D72: inline bars whose time is up) */
    for (struct zt_win *z = wins; z; z = z->next)
        if (z->dirty)
            KP(2, win_draw(z));
    int f;
    KP(3, f = dpy_flush());
#ifdef ZT_PROFILE                       /* (a profile build: where a program's start went, said once it has drawn) */
    static int said;
    if (!said && kprof[2]) { said = 1; dprintf(1, "zt: %s's start:\n", zt__own); zt_prof(); }
#endif
    if (f < 0)
        dprintf(2, "zt: the server refused a drawing order: %s\n", zstrerror(f) ? zstrerror(f) : "?");
    if (r == -EINTR)                    /* (a signal woke the wait: the program's own business, the server is there) */
        r = 0;
    return r < 0 ? r : running > 1 ? 0 : 1;
}
void zt_quit(void) { running = 2; }
void zt_run(void)
{
    running = 1;
    while (zt_step(-1) > 0)
        ;
}
