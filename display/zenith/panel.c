// SPDX-License-Identifier: GPL-2.0-only
/* zenith's panel (DESIGN D70 section 10, 8.3): one bar at the top, drawn in the theme: left the Zenith menu and the
 * focused program's menus (DPY_MENU, one menu system for kit programs and Amiga guests alike), in the middle a button
 * for each window of the workspace (a click focuses it, or minimises the focused one; a minimised one dimmed), right
 * the workspaces in use and the clock. Menus open under their title by a click, or by holding the right button
 * anywhere (the Amiga's way: let go on an item to pick it), and from the keyboard (the keys file's "menu": the arrows,
 * Return, Esc). The menus' text follows display/proto.h's grammar (MNU_*): disabled items, check marks, separators,
 * shortcuts, sub-menus; the Zenith menu is written in the same grammar, so one parser draws every menu. */
#include "zenith.h"
#include "../menutext.h"

/* ---- the hit areas the last drawing left ---- */
enum { H_ZENITH = 1, H_MENU, H_WIN, H_WS, H_CLOCK };
#define NHIT 64
static struct { short x0, x1; u8 type; int arg; } hits[NHIT];
static int nhits;
static void hit(int x0, int x1, int type, int arg)
{
    if (nhits < NHIT)
        hits[nhits++] = (typeof(hits[0])){ (short)x0, (short)x1, (u8)type, arg };
}

/* ---- the menus' text: the focused program's, and the Zenith menu's own ---- */
static char amenu[DPY_MENUBIG + 1];
static int amenu_win = -1;
#define NTHEME 24                       /* (settings.c's too) */
static char zmenu[64 + NAPP * 33 + NTHEME * 26 + 32 + 48];   /* room for every program and theme name and the fixed items */
static char themes[NTHEME][24], tnames[NTHEME][24];    /* (the folders; D122: their "name" lines, shown) */
static int nthemes;
static const char *mtext(int m)          /* menu m's title (m -1: the Zenith menu), its items after it */
{
    return m < 0 ? zmenu : mnu_title(amenu, m);
}
static void themes_dir(const char *dir)  /* the folders of dir holding a theme file, added (not twice) */
{
    int fd = sys_open(dir, O_RDONLY);
    struct udirent d;
    for (int g = 0; fd >= 0 && g < 256 && sys_readdir(fd, &d) > 0; g++) {
        d.name[sizeof d.name - 1] = 0;
        char p[200];
        struct ustat st;
        if (d.name[0] == '.' || strlen(d.name) >= sizeof themes[0])
            continue;
        snprintf(p, sizeof p, "%s/%s/theme", dir, d.name);
        if (sys_stat(p, &st) < 0)
            continue;
        int seen = 0;
        for (int i = 0; i < nthemes; i++)
            seen |= !strcmp(themes[i], d.name);
        if (seen)
            continue;
        if (nthemes == NTHEME) {
            dprintf(2, "zenith: more than %d themes: %s and the rest are not in the Theme menu\n", NTHEME, d.name);
            break;
        }
        tnames[nthemes][0] = 0;         /* (D122: the menu shows its name line: "WB 1.3", not "Wb13") */
        int tf = sys_open(p, O_RDONLY);
        char b[1024];
        int n = tf >= 0 ? sys_read(tf, b, sizeof b - 1) : 0;
        if (tf >= 0) sys_close(tf);
        b[n > 0 ? n : 0] = 0;
        for (char *l = b; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : 0)
            if (!strncmp(l, "name ", 5)) {
                int k = 0;
                for (const char *c = l + 5; k < 23 && *c && *c != '\n' && *c != '\r' && *c != '\t'; c++)
                    tnames[nthemes][k++] = (u8)*c >= ' ' ? *c : '?';
                tnames[nthemes][k] = 0;
                break;
            }
        strcpy(themes[nthemes++], d.name);
    }
    if (fd >= 0)
        sys_close(fd);
}
static void themes_find(void)           /* the user's themes and the system's: the Theme menu */
{
    nthemes = 0;
    const char *h = getenv("HOME");
    if (h && strlen(h) < 120) {
        char p[160];
        snprintf(p, sizeof p, "%s/.local/share/zenith/themes", h);     /* (D112 step 8: the user's themes) */
        themes_dir(p);
        snprintf(p, sizeof p, "%s/.config/zenith/themes", h);
        themes_dir(p);
    }
    themes_dir("/usr/share/themes");
    for (int i = 1; i < nthemes; i++)   /* by name (readdir's order is the disk's) */
        for (int j = i; j > 0 && strcmp(themes[j - 1], themes[j]) > 0; j--) {
            char t[24];
            strcpy(t, themes[j]); strcpy(themes[j], themes[j - 1]); strcpy(themes[j - 1], t);
            strcpy(t, tnames[j]); strcpy(tnames[j], tnames[j - 1]); strcpy(tnames[j - 1], t);
        }
}
static void zcat(const char *s)
{
    if (strlen(zmenu) + strlen(s) < sizeof zmenu - 1)
        strcat(zmenu, s);
    else
        dprintf(2, "zenith: the Zenith menu is full: %s left out\n", s);   /* (cannot be: its room is counted) */
}
static int bm_menu, bm_amigaos;         /* /etc/bootmenu (zinstall writes it): the disk has a boot menu; AmigaOS in it */
static void zmenu_make(void)            /* Run..., Terminal, Programs >, Theme >, ---, Restart [>], Shut down, Log out */
{
    char *bm = zslurp("/etc/bootmenu", 256, 0);
    bm_menu = bm && strstr(bm, "menu") != 0;
    bm_amigaos = bm_menu && strstr(bm, "amigaos") != 0;
    free(bm);
    zmenu[0] = 0;
    zcat("Zenith\tRun...\tTerminal\t");    /* (no shortcut shown: the keys are the user's own) */
    if (!napps)
        zcat("\x01");
    zcat("Programs");
    for (int i = 0; i < napps; i++) {
        zcat("\x06");
        zcat(apps[i].name);
    }
    zcat("\tTheme");
    for (int i = 0; i < nthemes; i++) {
        zcat(!strcmp(themes[i], zt_th.name) ? "\x06\x03" : "\x06\x02");
        char t[24];
        snprintf(t, sizeof t, "%s", tnames[i][0] ? tnames[i] : themes[i]);
        t[0] = (char)toupper((unsigned char)t[0]);
        zcat(t);
    }
    zcat("\t\x04-\tRestart");
    if (bm_menu)                        /* which system, or the menu itself */
        zcat(bm_amigaos ? "\x06Zenix\x06" "AmigaOS\x06" "Boot menu" : "\x06Zenix\x06" "Boot menu");
    zcat("\tShut down\tLog out");       /* (Log out the last item, as it always was: Up and Return) */
}
static int mopen;                       /* (below) */
static void row_get(int open);
static void app_menus(void)
{
    if (menu_open() && mopen >= 0)
        menu_close();                   /* the program's menus change under an open one of them: it closes (Zenith's own stays: a
                                         * program that ended took it away, and the next keys went to another window) */
    amenu[0] = 0;
    amenu_win = focus_id;
    if (focus_id > 0 && !own_win(focus_id)) {
        int n = dpy_call(DPY_WM_MENUGET, (u32)focus_id, (u32)amenu, DPY_MENUBIG, 0);
        amenu[n > 0 ? n : 0] = 0;
    }
    if (mopen == -1)
        row_get(-1);                    /* (Left and Right go on in the new window's row) */
}
void panel_menus_changed(void)
{
    amenu_win = -1;
    panel_later();
}

/* ---- the panel ---- */
struct zc_cfg clock_cfg;
static u32 shown_at = ~0u;              /* the minute (or second) the clock shows */
static u32 tick_seen;                   /* sys_ticks when the shown second came (the next one's due 100 after) */
static int clk_x, clk_w;                /* the clock's area: its left, its width (the widest since a whole drawing) */
static u32 clock_key(u32 t) { return clock_cfg.secs ? t : t / 60; }
/* D108 step 3 (docs/d108-ui-rework.md 8) with D112's settings (docs/d112-zenith-prefs.md 4.6): the panel's sizes
 * from the kit's step (4 pixels at 14 lines), its height and its menus' rows from the settings (auto: the kit's) */
#define PU (zt_th.unit)
static int pad(void) { return 2 * PU; }
static int oy(void) { return zt_lk.panel_pos ? 1 : 0; }     /* (at the bottom its line is on top) */
static int ty(int f) { int h = zt_font[f].height; return oy() + (panel_h - 1 - h) / 2; }
static int in_panel(int y) { return y >= panel_y && y < panel_y + panel_h; }   /* (y the screen's) */
static int menu_y(int h) { return zt_lk.panel_pos ? panel_y - h : panel_h; }  /* a menu of h lines opens here */
/* n bytes of s that fit in w pixels (whole UTF-8 characters) */
static int fit(int f, const char *s, int n, int w)
{
    while (n > 0 && zt_textw(f, s, n) > w) {
        n--;
        while (n > 0 && ((u8)s[n] & 0xC0) == 0x80)
            n--;
    }
    return n;
}
static int held, kbd, mopen_now(void);     /* (mopen_now: -2 no menu, -1 the Zenith menu) */
static int force_titles;                /* (D122: the keyboard's menu key: the titles drawn before a menu opens) */
/* D122 (docs/d122-workbench-themes.md 3.4): with "panel-menus held" the menus' titles show only while the right
 * button is held (or a menu is open), the panel's title meanwhile: the Amiga's screen title bar */
static int titles_shown(void) { return zt_lk.panel_menus != 1 || held || kbd || force_titles || mopen_now() != -2; }
static int titles_drawn;                /* (the last drawing showed them) */
/* "panel-menus window" (3.9): the focused window's menus are in its frame, a row the server draws (row.n 0: this window
 * has none, an Amiga program's with its own frame for one: its menus are in the panel as always) */
static struct dpymenurow row;
static int row_win;                     /* the window whose title is drawn as open, 0 none */
static void row_get(int open)           /* where it is now; the title open drawn as open (-1 none) */
{
    if (zt_lk.panel_menus != 2 || focus_id <= 0 || own_win(focus_id) ||
        dpy_call(DPY_WM_MENUROW, (u32)focus_id, (u32)&row, (u32)(open + 1), 0) < 0)
        row.n = 0;
    row_win = row.n && open >= 0 ? focus_id : 0;
}
int row_height(int id)                  /* what the row adds to the top of window id's frame */
{
    struct dpymenurow r;
    return zt_lk.panel_menus == 2 && dpy_call(DPY_WM_MENUROW, (u32)id, (u32)&r, 0, 0) == 0 ? r.h : 0;
}
/* The panel is drawn in two passes: the first only looks (a sum of what each of the three zones would show: the menus, the
 * windows' buttons, the right end), the second draws the zones that differ from what is there. (A window's coming or going
 * is three events, each of which drew all of the panel: on a wide screen more pixels than the window had.) */
static int looking, zone, zedge[2], zwas[2];
static u32 zsum[3], zsumwas[3];
static int panel_all = 1, panel_owed;   /* all of it to be drawn; a change not drawn yet (panel_due) */
static void sum(u32 v) { zsum[zone] = (zsum[zone] << 5 | zsum[zone] >> 27) + v * 2u + 1u; }
static void sums(int a, int b, int c, int d) { sum((u32)a), sum((u32)b), sum((u32)c), sum((u32)d); }
static int p_bg(int cls, int ox, int oy_, int ow, int oh, int x, int y, int w, int h)
{
    static int was;                     /* (whether this theme has a picture: the look asks by drawing nothing) */
    if (!looking)
        was = zt_bg_draw(panel_id, cls, ox, oy_, ow, oh, x, y, w, h);
    return was;
}
static void p_fill(int x, int y, int w, int h, unsigned rgb)
{
    if (!looking)
        zt_fill(panel_id, x, y, w, h, rgb);
}
static void p_text(int f, int x, int y, unsigned fg, int bg, const char *s, int n)
{
    if (!looking) {
        zt_text(panel_id, f, x, y, fg, bg, s, n);
        return;
    }
    sums(f, x, (int)fg, n);
    while (n-- > 0)
        sum((u8)*s++);
}
static void p_part(int part, int x, int y, int w, int h)
{
    if (looking)
        sums(part, x, y, w);
    else
        zt_part(panel_id, part, x, y, w, h);
}
static void p_icon(int id, int size, int x, int y)
{
    if (looking)
        sums(id, size, x, y);
    else
        zt_icon_draw(panel_id, id, size, x, y);
}
static void panel_pass(void)
{
    nhits = 0;
    unsigned bg = zt_th.col[ZC_PANEL], fg = zt_th.col[ZC_PANEL_TEXT], dim = zt_th.col[ZC_DIM];
    int tbg = (int)bg;                  /* (D112 step 7: text on the panel's picture is blended) */
    if (p_bg(ZTBG_PANEL, 0, oy(), dpy_w, panel_h - 1, 0, oy(), dpy_w, panel_h - 1))
        tbg = -1;
    else
        p_fill(0, oy(), dpy_w, panel_h - 1, bg);
    p_fill(0, zt_lk.panel_pos ? 0 : panel_h - 1, dpy_w, 1, zt_th.col[ZC_BORDER]);
    int x = pad(), gap = 3 * PU, x0 = x;
    titles_drawn = titles_shown();
    static int said = -1;
    if (verbose && said != titles_drawn)    /* (the tests: D122's panel-menus held) */
        dprintf(1, "zenith: panel menus %s\n", (said = titles_drawn) ? "shown" : "hidden");
    if (!titles_drawn) {                /* (D122: the panel's title instead of the menus) */
        const char *pt = zt_lk.panel_title[0] ? zt_lk.panel_title : "Zenith";
        int n = fit(ZF_UI, pt, (int)strlen(pt), dpy_w / 2), w = zt_textw(ZF_UI, pt, n);
        p_text(ZF_UI, x, ty(ZF_UI), fg, tbg, pt, n);
        x += w + gap;
        goto right;
    }
    int logo = zt_icon("zenith", 16), lp = zt_iconpx(16);   /* (D70 stage 8: the theme's mark before the name) */
    if (logo) {
        p_icon(logo, 16, x, oy() + (panel_h - 1 - lp) / 2);
        x += lp + PU + PU / 2;
    }
    int w = zt_textw(ZF_UI, "Zenith", 6);
    p_text(ZF_UI, x, ty(ZF_UI), logo ? fg : zt_th.col[ZC_ACCENT], tbg, "Zenith", 6);  /* (the mark is
                                         * the accent; the accent as text is too faint on some themes' panels) */
    hit(x0 - pad(), x + w + pad(), H_ZENITH, 0);
    x += w + gap;
    if (looking && mopen_now() < 0)
        row_get(-1);
    for (int m = 0; !row.n && mtext(m); m++) {    /* the focused program's menus */
        const char *t = mtext(m);
        int off = *t == MNU_OFF, n = mnu_seglen(t) - off;
        w = zt_textw(ZF_UI, t + off, n);
        if (x + w > dpy_w / 2)
            break;
        p_text(ZF_UI, x, ty(ZF_UI), off ? dim : fg, tbg, t + off, n);
        hit(x - pad(), x + w + pad(), H_MENU, m);
        x += w + gap;
    }
    /* the right: the workspaces in use (the current one in the accent), the clock (D73: the date, the zone) */
right:;
    zone = 2;
    u32 now = sys_time();
    char clock[96];
    int cn = zc_text(&clock_cfg, now, clock, sizeof clock);
    shown_at = clock_key(now);
    int cw = zt_textw(ZF_UI, clock, cn), rx = dpy_w - pad() - cw;
    clk_x = rx;
    clk_w = cw;
    p_text(ZF_UI, rx, ty(ZF_UI), fg, tbg, clock, cn);
    hit(rx - pad() / 2, rx + cw + pad(), H_CLOCK, 0);
    static int said_x = -1, said_w;
    if (verbose && (said_x != rx || said_w != cw)) {   /* (the tests: where the clock's own area is) */
        dprintf(1, "zenith: clock \"%s\" at %d %d, zone %s\n", clock, rx, cw, clock_cfg.tzname);
        said_x = rx;
        said_w = cw;
    }
    for (int n = 9; n >= 1; n--) {
        int used = n == cur_ws;
        for (int j = 0; j < NZW && !used; j++)
            used = zws[j].id && !own_win(zws[j].id) && zws[j].ws == n;
        if (!used)
            continue;
        char c = (char)('0' + n);
        int dw = zt_textw(ZF_SMALL, &c, 1);
        rx -= dw + pad();
        p_text(ZF_SMALL, rx, ty(ZF_SMALL), n == cur_ws ? fg : dim, tbg, &c, 1);
        hit(rx - pad() / 2, rx + dw + pad() / 2, H_WS, n);
    }
    rx -= gap;
    /* the middle: a button for each window of this workspace */
    zone = 1;
    x += gap;
    zedge[0] = x - PU;
    zedge[1] = rx;
    int by = PU / 2 < 1 ? 1 : PU / 2, bh = panel_h - 1 - 2 * by;
    for (int j = 0; j < NZW; j++) {
        struct zw *z = &zws[j];
        if (!z->id || z->part || own_win(z->id) || z->ws != cur_ws)
            continue;
        const char *t = z->title[0] ? z->title : "?";
        /* (panel-buttons fixed: all the widest; fit: as wide as the title, 16-30 steps; D122: at most 30 steps or 12
         * of the font's characters, whichever is wider: a wide bitmap face at a small step keeps its words) */
        int cw = zt_textw(ZF_UI, "n", 1), most = 30 * PU > 12 * cw ? 30 * PU : 12 * cw;
        int bw = most;
        if (!zt_lk.panel_btn) {
            bw = zt_textw(ZF_UI, t, (int)strlen(t)) + 2 * pad();
            bw = bw < 16 * PU ? 16 * PU : bw > most ? most : bw;
        }
        if (x + bw > rx)
            break;
        int cur = z->id == focus_id, len = (int)strlen(t), room = bw - 2 * pad(), dots = zt_textw(ZF_UI, "..", 2);
        int n = fit(ZF_UI, t, len, room);
        if (n < len && room > dots)     /* (D122: cut with "..", never hard) */
            n = fit(ZF_UI, t, len, room - dots);
        if (cur)
            p_part(ZP_BUTTON_P, x, oy() + by, bw, bh);
        unsigned bc = cur ? zt_th.col[ZC_TEXT] : z->min ? dim : fg;
        p_text(ZF_UI, x + pad(), ty(ZF_UI), bc, cur ? -1 : tbg, t, n);
        if (n < len)
            p_text(ZF_UI, x + pad() + zt_textw(ZF_UI, t, n), ty(ZF_UI), bc, cur ? -1 : tbg, "..", 2);
        hit(x, x + bw, H_WIN, z->id);
        x += bw + PU;
    }
}
static void panel_paint(int clipped)    /* (clipped: the caller has set what is drawn, an expose's part) */
{
    panel_owed = 0;
    if (panel_id <= 0)
        return;
    if (amenu_win != focus_id)
        app_menus();
    zsum[0] = zsum[1] = zsum[2] = 0;
    zone = 0;
    looking = 1;
    panel_pass();
    looking = 0;
    int x0 = dpy_w, x1 = 0;
    for (int i = 0; i < 3; i++)
        if (panel_all || zsum[i] != zsumwas[i]) {
            int a = !i ? 0 : zedge[i - 1] < zwas[i - 1] ? zedge[i - 1] : zwas[i - 1];
            int b = i == 2 ? dpy_w : zedge[i] > zwas[i] ? zedge[i] : zwas[i];
            if (a < x0) x0 = a;
            if (b > x1) x1 = b;
        }
    if (!clipped) {                     /* (an expose's part alone says nothing of the rest) */
        memcpy(zsumwas, zsum, sizeof zsum);
        memcpy(zwas, zedge, sizeof zwas);
        if (panel_all)
            x0 = 0, x1 = dpy_w;
        panel_all = 0;
        if (x0 >= x1)
            return;
        dpy_clip_base(panel_id, x0, 0, x1 - x0, panel_h);
    }
    panel_pass();
    dpy_flush();
    if (!clipped)
        dpy_clip_base(panel_id, 0, 0, 0, 0);
}
void panel_draw(void) { panel_paint(0); }
void panel_later(void) { panel_owed = 1; }      /* drawn when the events at hand are done (panel_due) */
void panel_whole(void) { panel_all = panel_owed = 1; }
void panel_due(void)
{
    if (panel_owed)
        panel_paint(0);
}
/* D73 5: only the clock's area is drawn again (its background, the text at its right), in one batch; a text wider
 * than the area draws the whole panel once (the window buttons give way) */
void panel_tick(void)
{
    u32 now = sys_time();
    if (clock_key(now) == shown_at || panel_id <= 0)
        return;
    static u32 zone;                    /* (D128: a zone changed without a word to the session: /etc/clock) */
    if (ztz_gen() != zone) {
        zone = ztz_gen();
        zc_cfg_read(&clock_cfg);
    }
    int day_changed = clock_key(now) / (clock_cfg.secs ? 86400u : 1440u) != shown_at / (clock_cfg.secs ? 86400u : 1440u);
    tick_seen = sys_ticks();
    char clock[96];
    int cn = zc_text(&clock_cfg, now, clock, sizeof clock), cw = zt_textw(ZF_UI, clock, cn);
    if (cw > clk_w) {
        panel_draw();
    } else {
        shown_at = clock_key(now);
        unsigned bg = zt_th.col[ZC_PANEL];
        int tbg = (int)bg;
        if (zt_bg_draw(panel_id, ZTBG_PANEL, 0, oy(), dpy_w, panel_h - 1, clk_x - 2, oy(), clk_w + 4, panel_h - 1))
            tbg = -1;
        else
            zt_fill(panel_id, clk_x - 2, oy(), clk_w + 4, panel_h - 1, bg);  /* (a glyph's ink may pass its advance) */
        zt_text(panel_id, ZF_UI, clk_x + clk_w - cw, ty(ZF_UI), zt_th.col[ZC_PANEL_TEXT], tbg, clock, cn);
        dpy_flush();
    }
    if (verbose > 1 || (verbose && !clock_cfg.secs))
        dprintf(1, "zenith: clock %s\n", clock);
    if (day_changed)
        cal_tick();
}
int panel_wait(void)
{
    if (!clock_cfg.secs)
        return 50;
    int d = (int)(tick_seen + 97 - sys_ticks());   /* (just before the next second; then a tick at a time: the
                                         * wait settles on the second's edge) */
    return d < 1 ? 1 : d > 50 ? 50 : d;
}
void clock_changed(void)
{
    shown_at = ~0u;
    panel_draw();
    if (verbose) {
        char clock[96];
        zc_text(&clock_cfg, sys_time(), clock, sizeof clock);
        dprintf(1, "zenith: clock %s (zone %s)\n", clock, clock_cfg.tzname);
    }
}
void cal_keyboard(void) { cal_toggle(clk_x + clk_w + pad()); }
static void panel_hcalc(void)
{
    panel_h = zt_lk.panel_h ? zt_lk.panel_h : zt_th.control + 1;  /* (auto: 21 at 14 lines, 17 at 11) */
    if (panel_h < zt_font[ZF_UI].height + 3)
        panel_h = zt_font[ZF_UI].height + 3;
    panel_y = zt_lk.panel_pos ? dpy_h - panel_h : 0;                /* (D112 step 6: panel-position) */
    area_y0 = zt_lk.panel_pos ? 0 : panel_h;
    area_y1 = zt_lk.panel_pos ? dpy_h - panel_h : dpy_h;
}
static void panel_said(void)
{
    if (verbose)                        /* (the tests' model: the panel's own rectangle) */
        dprintf(1, "zenith: panel %d high at %d\n", panel_h, panel_y);
}
void panel_place(void)
{
    panel_hcalc();
    panel_said();
    if (panel_id > 0)
        dpy_call(DPY_WM_PLACE, (u32)panel_id, (u32)panel_y, (u32)dpy_w << 16 | (u32)panel_h, 0);
}
void panel_open(void)
{
    themes_find();
    zmenu_make();
    panel_hcalc();
    panel_said();
    panel_id = dpy_window(WK_BAR, "Zenith panel", 0, panel_y, dpy_w, panel_h, WF_UI);
    if (panel_id < 0) {
        dprintf(2, "zenith: the panel's window: %s\n", zstrerror(panel_id) ? zstrerror(panel_id) : "refused");
        panel_id = 0;
    } else
        dpy_menu(panel_id, zmenu, (int)strlen(zmenu));  /* (D24 parity: the Zenith menu by name, for wasabid) */
}
/* D24 parity: the panel's parts for wasabid (EV_UI): the Zenith menu's title, the program's menus' titles, a button for
 * each window and workspace, as display/proto.h's WS_UI lines; the Zenith menu's items again (DPY_MENU) */
static void panel_ui(void)
{
    zmenu_make();
    dpy_menu(panel_id, zmenu, (int)strlen(zmenu));
    char *b = malloc(DPY_UIMAX);
    int n = 0;
    if (!b)
        return;
    for (int i = 0; i < nhits && n < DPY_UIMAX - 200; i++) {
        char lab[48];
        const char *t = "";
        if (hits[i].type == H_ZENITH)
            t = "Zenith";
        else if (hits[i].type == H_MENU && mtext(hits[i].arg)) {
            const char *m = mtext(hits[i].arg);
            int off = *m == MNU_OFF, k = mnu_seglen(m) - off;
            snprintf(lab, sizeof lab, "%.*s", k < 47 ? k : 47, m + off);
            t = lab;
        } else if (hits[i].type == H_WIN) {
            struct zw *w = zw_get(hits[i].arg);
            snprintf(lab, sizeof lab, "%s", w && w->title[0] ? w->title : "?");
            t = lab;
        } else if (hits[i].type == H_WS) {
            snprintf(lab, sizeof lab, "Workspace %d", hits[i].arg);
            t = lab;
        } else if (hits[i].type == H_CLOCK)
            t = "Clock";
        char kind[8];
        strcpy(kind, hits[i].type == H_WS ? "tab" : "button");
        int k = snprintf(b + n, (size_t)(DPY_UIMAX - n), "%s\t%d\t0\t%d\t%d\t%s\t%d\t", kind, hits[i].x0, hits[i].x1 - hits[i].x0,
                         panel_h - 1, hits[i].type == H_WS && hits[i].arg == cur_ws ? "s" : "-", i + 1);
        n += k;
        for (int j = 0; t[j] && n < DPY_UIMAX - 4; j++)
            b[n++] = t[j] == '\t' || t[j] == '\n' ? ' ' : t[j];
        b[n++] = '\t';
        b[n++] = '\n';
    }
    dpy_call(DPY_WIN_SET, (u32)panel_id, WS_UI, (u32)b, (u32)n);
    free(b);
}

/* ---- menus ---- */
static int mopen = -2;                  /* -2 none, -1 the Zenith menu, else the focused program's menu m */
static int mopen_now(void) { return mopen; }
static int mfor;                        /* the window whose menu is open (a pick goes to it, not to a newer focus) */
static int mwin, mx, my, mw, mh, sel = -1, nitems, sticky, mcheck;
static int swin, sx, sy, sw, sh, ssel = -1, nsub, sfor = -1, scheck;
#define NMI 63                          /* Intuition's most items a menu */
static int item_get(int i, struct mitem *it) { return mnu_item(mtext(mopen), i, it); }  /* the open menu's item i */
static int sub_get(const struct mitem *it, int j, struct mitem *o) { return mnu_sub(it, j, o); }
static int pickable(const struct mitem *it) { return !it->off && !it->bar; }
static int ih(void)                     /* a menu's row: the settings' menu-row, else the kit's row */
{
    int r = zt_lk.menu_row ? zt_lk.menu_row : zt_th.row;
    return r > zt_font[ZF_UI].height + 2 ? r : zt_font[ZF_UI].height + 2;
}
static int mpad(void) { return pad(); }
static int item_n(const char *s, int n)  /* a label cut at 60 bytes on a whole UTF-8 character */
{
    if (n <= 60)
        return n;
    n = 60;
    while (n > 0 && ((u8)s[n] & 0xC0) == 0x80)
        n--;
    return n;
}
static int item_w(const struct mitem *it, int chk)
{
    int w = (chk ? 18 : 0) + zt_textw(ZF_UI, it->lab, item_n(it->lab, it->llen));
    if (it->klen) w += 4 * PU + zt_textw(ZF_SMALL, it->key, it->klen);
    if (it->sub) w += 4 * PU;
    return w;
}
static void tick(int win, int x, int y, unsigned c)     /* a check mark from fills */
{
    static const u8 t[7][2] = { { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 5 }, { 4, 4 }, { 5, 3 }, { 6, 2 } };
    for (int k = 0; k < 7; k++)
        zt_fill(win, x + t[k][0], y + t[k][1], 2, 2, c);
}
static void draw_item(int win, int w, const struct mitem *it, int i, int on, int chk)
{
    int y = PU + ih() * i, x = mpad() + (chk ? 18 : 0);
    unsigned mbg = zt_th.col[ZC_FIELD];
    int pic = zt_bg_draw(win, ZTBG_MENU, 0, 0, w, win == swin ? sh : mh, PU, y, w - 2 * PU, ih());  /* (D112 step 8) */
    if (!pic)
        zt_fill(win, PU, y, w - 2 * PU, ih(), mbg);
    if (it->bar) {
        zt_fill(win, mpad(), y + ih() / 2, w - 2 * mpad(), 1, zt_th.col[ZC_BORDER]);
        return;
    }
    if (on)
        zt_part(win, ZP_MENUSEL, PU, y, w - 2 * PU, ih());
    /* (part's id: its picture is what zt_part drew just now, not the select colour) */
    unsigned fg = it->off ? zt_th.col[ZC_DIM] : !on ? zt_th.col[ZC_TEXT] :
                  zt_th.col[zt_lk.menuacc && zt_th.part[ZP_MENUSEL].id ? ZC_ACCENT_TEXT : ZC_SELECT_TEXT];
    int bg = on || pic ? -1 : (int)mbg, tyy = y + (ih() - zt_font[ZF_UI].height) / 2;
    if (it->ckd)
        tick(win, mpad(), y + (ih() - 9) / 2, fg);
    int n = item_n(it->lab, it->llen), right = w - mpad() - (it->sub ? 16 : 0);
    n = fit(ZF_UI, it->lab, n, right - x);
    zt_text(win, ZF_UI, x, tyy, fg, bg, it->lab, n);
    if (it->klen) {
        int kw = zt_textw(ZF_SMALL, it->key, it->klen);
        zt_text(win, ZF_SMALL, right - kw, y + (ih() - zt_font[ZF_SMALL].height) / 2,
                it->off || on ? fg : zt_th.col[ZC_DIM], bg, it->key, it->klen);
    }
    if (it->sub)
        zt_text(win, ZF_UI, w - mpad() - 8, tyy, fg, bg, "\xC2\xBB", 2);   /* >> */
}
static void menu_item(int i)
{
    struct mitem it;
    if (mwin && item_get(i, &it))
        draw_item(mwin, mw, &it, i, i == sel, mcheck);
}
static void sub_item(int j)
{
    struct mitem it, o;
    if (swin && item_get(sfor, &it) && sub_get(&it, j, &o))
        draw_item(swin, sw, &o, j, j == ssel, scheck);
}
static void box(int win, int w, int h)  /* the menu's picture behind its items */
{
    if (!zt_bg_draw(win, ZTBG_MENU, 0, 0, w, h, 0, 0, w, h))     /* (D112 step 8: the menus' picture) */
        zt_fill(win, 0, 0, w, h, zt_th.col[ZC_FIELD]);
    zt_part(win, ZP_MENU, 0, 0, w, h);
}
static void menu_paint(void)
{
    if (!mwin)
        return;
    u32 t0 = sys_hrtime();
    box(mwin, mw, mh);
    for (int i = 0; i < nitems; i++)
        menu_item(i);
    dpy_flush();
    if (verbose)                        /* the E-clock (709,379 Hz on PAL): the server's drawing included */
        dprintf(1, "zenith: menu drawn in %u us\n", (u32)(sys_hrtime() - t0) * 1000u / 709u);
}
static void sub_paint(void)
{
    if (!swin)
        return;
    box(swin, sw, sh);
    for (int j = 0; j < nsub; j++)
        sub_item(j);
    dpy_flush();
}
static void sub_close(void)
{
    if (swin)
        dpy_destroy(swin);
    swin = 0;
    sfor = -1;
    ssel = -1;
    nsub = 0;
}
static void sub_open(int i)
{
    struct mitem it, o;
    if (i == sfor)
        return;
    sub_close();
    if (i < 0 || !item_get(i, &it) || !it.sub || it.off)
        return;
    int maxw = 64, most = (dpy_h - 2 * PU) / ih();
    scheck = 0;
    for (nsub = 0; nsub < 31 && nsub < most && sub_get(&it, nsub, &o); nsub++)
        scheck |= o.chk;
    if (!nsub)
        return;
    for (int j = 0; j < nsub; j++) {
        sub_get(&it, j, &o);
        int w = item_w(&o, scheck);
        if (w > maxw) maxw = w;
    }
    if (maxw > dpy_w - 64)
        maxw = dpy_w - 64;
    sw = maxw + 2 * mpad();
    sh = ih() * nsub + 2 * PU;
    sx = (mx + mw - PU + sw > dpy_w ? mx - sw + PU : mx + mw - PU) & ~7;
    if (sx < 0) sx = 0;
    sy = my + ih() * i;                 /* (beside its item) */
    if (sy + sh > dpy_h) sy = dpy_h - sh;
    if (sy < 0) sy = 0;
    sfor = i;
    swin = dpy_window(WK_BAR, "", sx, sy, sw, sh, WF_MOTION);
    if (swin < 0)
        swin = 0;                       /* drawn at its EV_EXPOSE */
    if (verbose)
        dprintf(1, "zenith: menu sub at %d %d %d %d\n", sx, sy, sw, sh);
}
static void menu_select(int s)
{
    if (s == sel)
        return;
    int old = sel;
    sel = s;
    if (!mwin)
        return;
    if (old >= 0)
        menu_item(old);
    if (s >= 0)
        menu_item(s);
    dpy_flush();
    if (s >= 0)
        sub_open(s);
}
static void sub_select(int j)
{
    if (j == ssel)
        return;
    int old = ssel;
    ssel = j;
    if (old >= 0) sub_item(old);
    if (j >= 0) sub_item(j);
    dpy_flush();
}
int menu_open(void) { return mopen != -2; }
int panel_win(int id) { return id > 0 && (id == panel_id || id == mwin || id == swin); }
static int picked, verified;  /* verified: the window told MENUPICK_VERIFY (D57 15.9), 0 none */
void menu_close(void)
{
    if (verified > 0 && !picked)        /* the program's menus closed without a pick (D57 15.9: guests only) */
        dpy_call(DPY_WM_MENUPICK, (u32)verified, 255, MENUPICK_NULL, 0);
    verified = 0;
    picked = 0;
    sub_close();
    if (mwin) {
        dpy_destroy(mwin);
        if (verbose)
            dprintf(1, "zenith: menu closed\n");
    }
    mwin = 0;
    mopen = -2;
    if (row_win)                        /* its title as the others again */
        dpy_call(DPY_WM_MENUROW, (u32)row_win, 0, 0, 0);
    row_win = 0;
    sel = -1;
    held = sticky = 0;
    if (kbd) {
        kbd = 0;
        grabs_set(0);
    }
    if (titles_drawn && !titles_shown())    /* (D122: panel-menus held: the title again) */
        panel_draw();
}
static void menu_show(int which, int x)
{
    if (which == mopen)
        return;
    cal_close();                        /* (D73: a menu and the calendar are never open together) */
    if (which == -1)
        zmenu_make();                   /* (the theme's check mark, programs installed meanwhile) */
    if (which >= 0 && verified != focus_id && focus_id > 0) {  /* a program's menus about to show (D57 15.9) */
        if (verified > 0)
            dpy_call(DPY_WM_MENUPICK, (u32)verified, 255, MENUPICK_NULL, 0);
        dpy_call(DPY_WM_MENUPICK, (u32)focus_id, 255, MENUPICK_VERIFY, 0);
        verified = focus_id;
    } else if (which < 0 && verified > 0) {     /* to the session's own menu: the program's verify ends (NULL) */
        dpy_call(DPY_WM_MENUPICK, (u32)verified, 255, MENUPICK_NULL, 0);
        verified = 0;
    }
    sub_close();
    if (mwin)
        dpy_destroy(mwin);
    mwin = 0;
    mopen = which;
    sel = -1;
    nitems = 0;
    mcheck = 0;
    int maxw = 96, most = (dpy_h - panel_h - 2 * PU) / ih();
    struct mitem it;
    mfor = focus_id;
    while (nitems < NMI && nitems < most && item_get(nitems, &it)) {
        mcheck |= it.chk;
        nitems++;
    }
    for (int i = 0; i < nitems; i++) {
        item_get(i, &it);
        int w = item_w(&it, mcheck);
        if (w > maxw) maxw = w;
    }
    if (maxw > dpy_w - 64)
        maxw = dpy_w - 64;
    mw = maxw + 2 * mpad();
    mh = ih() * nitems + 2 * PU;
    int inrow = which >= 0 && row.n;
    if (inrow || row_win)
        row_get(which);                 /* (its place now, the title marked) */
    mx = (x + mw > dpy_w ? dpy_w - mw : x) & (inrow ? ~0 : ~7);   /* (the server puts a window's inside on an 8-pixel column) */
    if (mx < 0) mx = 0;
    my = menu_y(mh);
    if (inrow) {                        /* under its title, above it without room */
        my = row.y + row.h;
        if (my + mh > dpy_h)
            my = row.y - mh >= 0 ? row.y - mh : dpy_h - mh;
    }
    mwin = dpy_window(WK_BAR, "", mx, my, mw, mh, WF_MOTION);
    if (mwin < 0)
        mwin = 0;                       /* drawn once, at its EV_EXPOSE */
    if (verbose)
        dprintf(1, "zenith: menu %d at %d %d %d %d\n", which, mx, my, mw, mh);
}
static void zenith_pick(int i, int j)   /* the Zenith menu: Run..., Terminal, Programs, Theme, ---, Log out */
{
    if (verbose)
        dprintf(1, "zenith: pick zenith %d %d\n", i, j);
    switch (i) {
    case 0: launch_open(); break;
    case 1: run("zenith-term"); break;
    case 2: if (j >= 0 && j < napps) run(apps[j].exec); break;
    case 3: if (j >= 0 && j < nthemes) theme_switch(themes[j]); break;
    case 5: leave(!bm_menu ? LV_MENU : j <= 0 ? LV_ZENIX : j == 1 && bm_amigaos ? LV_AMIGAOS : LV_MENU); break;
    case 6: leave(LV_HALT); break;
    case 7: logout(); break;
    }
}
/* the item chosen only opens a sub-menu and none of that is chosen: a click on it keeps the menu, its sub-menu open */
static int on_parent(void)
{
    struct mitem it;
    return sel >= 0 && ssel < 0 && item_get(sel, &it) && it.sub && !it.off;
}
static void pick(void)
{
    int m = mopen, i = sel, j = ssel;
    struct mitem it, o;
    int ok = i >= 0 && item_get(i, &it) && pickable(&it);
    if (ok && it.sub)                   /* an item with sub-items is picked by one of them */
        ok = j >= 0 && sub_get(&it, j, &o) && pickable(&o);
    else
        j = -1;
    picked = ok;
    int to = mfor;
    menu_close();
    if (!ok)
        return;
    if (m == -1)
        zenith_pick(i, j);
    else if (to > 0) {
        if (verbose)
            dprintf(1, "zenith: pick %d: menu %d item %d sub %d\n", to, m, i, j);
        dpy_call(DPY_WM_MENUPICK, (u32)to, (u32)m, (u32)i | (u32)(j + 1) << 8, 0);
    }
}
static int title_at(int x, int y, int *which, int *tx)
{
    for (int i = 0; i < row.n && y >= row.y && y < row.y + row.h && x < row.x + row.w; i++)
        if (x >= row.t[i][0] && x < row.t[i][1]) {
            *which = i;
            *tx = row.t[i][0];
            return 1;
        }
    for (int i = 0; i < nhits; i++)
        if (in_panel(y) && x >= hits[i].x0 && x < hits[i].x1 && (hits[i].type == H_ZENITH || hits[i].type == H_MENU)) {
            *which = hits[i].type == H_ZENITH ? -1 : hits[i].arg;
            *tx = hits[i].x0;
            return 1;
        }
    return 0;
}
static void track(int x, int y)         /* the pointer at x, y (the screen's) while a menu is held or shown */
{
    int w, tx;
    if (title_at(x, y, &w, &tx))
        menu_show(w, tx);
    if (swin && x >= sx && x < sx + sw && y >= sy + PU && y < sy + PU + ih() * nsub) {
        struct mitem it, o;
        int j = (y - sy - PU) / ih();
        sub_select(item_get(sfor, &it) && sub_get(&it, j, &o) && pickable(&o) ? j : -1);
        return;
    }
    if (swin)
        sub_select(-1);
    int s = -1;
    if (mwin && x >= mx && x < mx + mw && y >= my + PU && y < my + PU + ih() * nitems) {
        struct mitem it;
        s = (y - my - PU) / ih();
        if (!item_get(s, &it) || !pickable(&it))
            s = -1;
    } else if (swin)
        return;                         /* between the menu and its sub-menu: both stay */
    menu_select(s);
    if (s < 0)
        sub_close();
}
void menu_hold(int button)
{
    cal_close();
    if (panel_id <= 0 || dpy_call(DPY_WM_PGRAB, (u32)panel_id, 0, 0, 0) < 0)
        return;
    held = button;
    sticky = 0;
    if (!titles_drawn)                  /* (D122: panel-menus held: the titles now) */
        panel_draw();
    if (mopen < 0)
        row_get(-1);                    /* (the window may have moved since the panel was drawn) */
}
/* a click on a window's own row of menu titles, or the pointer over another title of it while one is open */
void menu_row(int id, int button, int x, int y)
{
    static int lx = -1, ly = -1;        /* (where the pointer last was: standing still over a title, it takes no menu
                                         * from the keys: the server says it again when a menu's window comes or goes) */
    int w, tx, at, still = x == lx && y == ly;
    lx = x;
    ly = y;
    if (!button) {
        if (id == row_win && mopen != -2 && !held && !still)
            track(x, y);
        return;
    }
    if (id != focus_id) {
        menu_close();
        focus_win(id);
    }
    if (button == 2) {
        menu_close();
        menu_hold(2);
        if (held)
            track(x, y);
        return;
    }
    if (mopen < 0)
        row_get(-1);
    at = title_at(x, y, &w, &tx);
    int again = at && sticky && w == mopen;
    menu_close();
    if (button != 1 || !at || again)    /* (a click on the open one's title closes it) */
        return;
    menu_show(w, tx);
    menu_hold(1);
    if (!held) {                        /* (let go already: it stays, a click picks, the keys work) */
        sticky = kbd = 1;
        grabs_set(1);
    }
}
void menu_keyboard(void)
{
    panel_due();
    if (menu_open()) {
        int k = kbd;
        menu_close();
        if (!k)
            grabs_set(0);           /* (the answer the server holds the keys for: DPYK_HOLD) */
        return;
    }
    int w, tx = pad();
    if (!titles_drawn) {                /* (D122: the titles first, so the menu has its place) */
        force_titles = 1;
        panel_draw();
        force_titles = 0;
    }
    title_at(pad() + 4, panel_y + 1, &w, &tx);
    row_get(-1);
    menu_show(-1, tx);
    sel = nitems ? 0 : -1;
    kbd = 1;
    grabs_set(1);
}
static void key_step(int d)             /* Up/Down: the next item that can be picked */
{
    struct mitem it, o;
    if (swin && ssel >= 0) {
        item_get(sfor, &it);
        for (int k = 1; k <= nsub; k++) {
            int j = (ssel + (d > 0 ? k : nsub - k)) % nsub;
            if (sub_get(&it, j, &o) && pickable(&o)) { sub_select(j); return; }
        }
        return;
    }
    for (int k = 1; k <= nitems; k++) {
        int i = ((sel < 0 ? (d > 0 ? -1 : 0) : sel) + (d > 0 ? k : nitems - k) + nitems) % (nitems ? nitems : 1);
        if (item_get(i, &it) && pickable(&it)) { menu_select(i); return; }
    }
}
void menu_key(int code)
{
    int w, tx;
    struct mitem it, o;
    if (code == 0x45) { menu_close(); return; }                 /* Esc */
    if (code == 0x44 || code == 0x43) { pick(); return; }       /* Return, Enter */
    if (code == 0x4C || code == 0x4D) { key_step(code == 0x4D ? 1 : -1); return; }
    if (code == 0x4E && swin && ssel < 0 && item_get(sfor, &it)) {      /* Right: into the sub-menu */
        for (int j = 0; j < nsub; j++)
            if (sub_get(&it, j, &o) && pickable(&o)) { sub_select(j); return; }
    }
    if (code == 0x4F && swin && ssel >= 0) { sub_select(-1); return; }  /* Left: out of it */
    if (code == 0x4E || code == 0x4F) {                         /* the next or previous menu */
        int k = -1, cur = -1;
        if (row.n) {                    /* the Zenith menu, then the window's row */
            w = (mopen + 1 + (code == 0x4E ? 1 : row.n)) % (row.n + 1) - 1;
            if (w < 0)
                title_at(pad() + 4, panel_y + 1, &w, &tx);
            menu_show(w, w < 0 ? tx : row.t[w][0]);
            sel = -1;
            key_step(1);
            return;
        }
        for (int i = 0; i < nhits; i++)
            if ((hits[i].type == H_ZENITH && mopen == -1) || (hits[i].type == H_MENU && hits[i].arg == mopen))
                cur = i;
        for (int d = 1; d < nhits && cur >= 0; d++) {
            int i = (cur + (code == 0x4E ? d : nhits - d)) % nhits;
            if (hits[i].type == H_ZENITH || hits[i].type == H_MENU) { k = i; break; }
        }
        if (k >= 0 && title_at(hits[k].x0 + 4, panel_y + 1, &w, &tx)) {
            menu_show(w, tx);
            sel = -1;
            key_step(1);
        }
    }
}

void panel_event(const struct dpyev *e)
{
    if (e->type != EV_EXPOSE)
        panel_due();                    /* (the places clicked on are those shown) */
    if ((int)e->win == panel_id && e->type == EV_UI) {
        panel_ui();
        return;
    }
    if ((int)e->win == panel_id && e->type == EV_MENU) {   /* (D24 parity: a pick of the Zenith menu by wasabid) */
        if (e->code == 0)
            zenith_pick(e->arg & 0xFF, (e->arg >> 8) - 1);
        return;
    }
    if (e->type == EV_EXPOSE) {
        if (swin && (int)e->win == swin)
            sub_paint();
        else if ((int)e->win == mwin)
            menu_paint();
        else if ((int)e->win == panel_id) {     /* (D70 29: only the exposed part touched) */
            dpy_clip_base(panel_id, e->x, e->y, e->w, e->h);
            panel_paint(1);
            dpy_clip_base(panel_id, 0, 0, 0, 0);
        }
        return;
    }
    int x = e->x, y = e->y;
    if (mwin && (int)e->win == mwin) {  /* the menu's own window: window-relative */
        x += mx;
        y += my;
    } else if (swin && (int)e->win == swin) {
        x += sx;
        y += sy;
    } else if ((int)e->win == panel_id)
        y += panel_y;
    if (held || (mopen != -2 && e->type == EV_MOTION)) {
        if (e->type == EV_MOTION)
            track(x, y);
        if (e->type == EV_BUTTON && (e->code & 0x80) && held && (e->code & 0x7F) == held) {
            int w, tx, b1 = held == 1;  /* (the right button let go closes the menu, the Amiga's way) */
            held = 0;
            if (sel >= 0 && !(b1 && on_parent()))
                pick();
            else if (mopen != -2 && (sel >= 0 || title_at(x, y, &w, &tx))) {
                sticky = 1;             /* let go on its title: the menu stays, a click picks */
                if (!kbd) {             /* and the keys work as in a menu opened by the keyboard (Esc closes) */
                    kbd = 1;
                    grabs_set(1);
                }
            } else
                menu_close();
        }
        return;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80))
        return;
    int b = e->code & 0x7F;
    if (b == 2) {
        menu_close();
        menu_hold(2);
        if (held)
            track(x, y);
        return;
    }
    if (b != 1)
        return;
    if ((mwin && (int)e->win == mwin) || (swin && (int)e->win == swin)) {   /* a click in a menu that stayed */
        track(x, y);
        if (!on_parent())
            pick();
        return;
    }
    for (int i = 0; i < nhits; i++) {
        if (x < hits[i].x0 || x >= hits[i].x1)
            continue;
        if (hits[i].type == H_ZENITH || hits[i].type == H_MENU) {
            if (sticky && ((hits[i].type == H_ZENITH && mopen == -1) ||
                           (hits[i].type == H_MENU && hits[i].arg == mopen))) {
                menu_close();
                return;
            }
            menu_close();
            menu_show(hits[i].type == H_ZENITH ? -1 : hits[i].arg, hits[i].x0);
            menu_hold(1);
            return;
        }
        menu_close();
        if (hits[i].type == H_CLOCK) {
            cal_toggle(hits[i].x1);
            return;
        }
        cal_close();
        if (hits[i].type == H_WIN) {
            struct zw *w = zw_get(hits[i].arg);
            if (w && w->id == focus_id && !w->min)
                minimise(w->id);        /* the focused window's button: it goes down (a taskbar's way) */
            else
                unminimise(hits[i].arg);
        } else if (hits[i].type == H_WS)
            workspace(hits[i].arg);
        return;
    }
    menu_close();
    cal_close();
}
