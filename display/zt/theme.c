/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's themes (DESIGN D70 7.2; docs/d70-zenith.md 21.3): the one reader of a theme folder, for the kit, the
 * session and settings; and the window manager's side, which decodes the parts and names them for every program. */
#include "libz.h"
#include "ztint.h"
#include "png.h"
#include "zpk.h"
#include "tscope.h"
typedef unsigned char u8;
typedef unsigned short u16;

#ifdef ZT_PROFILE                       /* (make UDIAG=-DZT_PROFILE: where a theme's publishing goes, E-clock ticks) */
static u32 tprof[6];
#define TP(k, x) do { u32 t0_ = sys_hrtime(); x; tprof[k] += sys_hrtime() - t0_; } while (0)
#else
#define TP(k, x) x
#endif

const char *const zt_synname[ZS_N] = { "keyword", "type", "comment", "string", "number", "preproc", "special", "add",
                                       "delete", "line", "gutter" };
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
const char *const zt_iconname[ZI_N] = {
    "home", "folder", "folder-open", "disk", "floppy", "cd", "ram", "network", "trash",
    "file", "text", "picture", "sound", "module", "archive", "program", "script", "font", "package", "config",
    "document",
    "terminal", "files", "settings", "screen", "mouse", "editor", "viewer", "player", "search", "zenith", "info",
    "calculator", "monitor", "camera", "software", "help", "markdown", "archiver", "pdf", "calendar",      /* D73 */
    "mail",                                                                                               /* D77 */
    "chat",                                                                                     /* D77 (zenith-irc) */
};
const char *const zt_colname[ZC_N] = {        /* (D112: exported, zenith-look lists them) */
    "desktop", "window", "text", "text-dim", "accent", "accent-text", "select", "select-text", "field", "field-text",
    "border", "panel", "panel-text", "title-active", "title-inactive", "title-text", "title-text-inactive",
    "danger", "ok", "warn", "shadow", "group",
};
#define colname zt_colname
/* Daylight's colours: a theme that cannot be read still leaves a readable kit */
static const unsigned defcol[ZC_N] = {
    0x5B7A99, 0xF4F5F7, 0x1E2329, 0x636C78, 0x2F6FDB, 0xFFFFFF, 0xD6E4FB, 0x1E2329, 0xFFFFFF, 0x1E2329,
    0xC9CED6, 0xF4F5F7, 0x1E2329, 0xE9ECF0, 0xF4F5F7, 0x1E2329, 0x7E8690, 0xD2453C, 0x2E9E5B, 0xD99A1E,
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

/* the user's settings, else the system's (docs/man/zenith.txt): every line this kit and the session read */
static int wordsplit(char *l, char **w, int max)   /* a line's words up to a comment (#RRGGBB is a value) */
{
    int c = 0;
    for (char *p = l; *p && c < max;) {
        while (*p == ' ' || *p == '\t' || *p == '\r') p++;
        if (!*p || (*p == '#' && (!c || p[1] == ' ' || p[1] == '\t' || !p[1]))) break;
        w[c++] = p;
        if (c == max) {                 /* (the last word takes the rest of the line: a command line) */
            char *e = p + strlen(p);
            while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
            *e = 0;
            break;
        }
        while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
        if (*p) *p++ = 0;
    }
    return c;
}
/* D112 (docs/d112-zenith-prefs.md 4.1-4.3): the look's lines, read with the settings in the same pass and applied once
 * by zt_theme_read: global ones ([0]) and the program's own "@NAME" ones ([1]). Kept only while the theme is read */
#define LK_NONE 127
struct lookset {
    signed char spacing, rowsp;         /* LK_NONE: not set */
    signed char panel_h, menu_row, panel_pos, panel_btn;     /* (step 2, global only) LK_NONE: not set; 0 auto */
    unsigned char fset, sset;           /* bit i: font[i]'s face, its size given */
    unsigned cset;                      /* (step 4) bit i: col[i] given ("colour-ROLE #RRGGBB") */
    signed char style[ZT_NSTYLE];       /* (step 5) button, field, list, group, scroll bar: ZTS_*, LK_NONE not set */
    signed char sbar, wmargin, ggap;    /* (step 5) scroll bars' width, a window's margin, a box's gap: LK_NONE */
    signed char title_h;                /* (step 5, global) the title bars' height in lines at 1x, 0 auto */
    signed char stripes;                /* (step 9) list-stripes: 1 yes, 0 no, LK_NONE not set */
    signed char talign, gside;          /* (step 5, global) title-align: 1 centre 0 left; gadgets: 1 left 0 right; LK_NONE */
    struct lookbg {                     /* (step 7) background-CLASS: 0 the theme's, 1 a colour, 2 a gradient down, 3
                                         * across, 4 dither (two colours), 5 a pattern file, 6 a picture */
        unsigned char kind, fit;        /* (a picture: ZTB_STRETCH fill, ZTB_CENTRE, ZTB_TILE) */
        unsigned a, b;
        char file[48];
    } bg[ZTBG_N];
    unsigned col[ZC_N];
    struct { char name[24]; unsigned char size; } font[ZF_N];
    /* D122 (docs/d122-workbench-themes.md 3.3-3.5): window-gadgets (global): ngad gadgets (LK_NONE: the theme's
     * places), each XG_* | XG_RIGHT; panel-menus (global: 1 held, 2 window, 0 always), panel-title (global, ptitle[0] 0: not
     * set); scroll-arrows (1 yes, 0 no) */
    signed char ngad, pmenus, sarrows;
    unsigned char gad[7];
    char ptitle[32];
};
enum { XG_CLOSE, XG_MIN, XG_ZOOM, XG_ICONIFY, XG_DEPTH, XG_FRONT, XG_BACK, XG_N };
#define XG_RIGHT 0x10
static const char *const xgname[XG_N] = { "close", "min", "zoom", "iconify", "depth", "front", "back" };
char zt__prog[24];                      /* the program's name (zt_open; zt_look_as): whose "@NAME" lines count */
static const char *const frole[ZF_N] = { "ui", "bold", "title", "mono", "small", "head", "italic" };
static int look_line(struct lookset *ls, char **w, int c)  /* -> 1 a look line (taken when ls), 0 not one */
{
    if (!strncmp(w[0], "font-", 5)) {
        int i = -1;
        for (int k = 0; k < ZF_N; k++)
            if (!strcmp(w[0] + 5, frole[k]))
                i = k;
        if (i < 0 || strlen(w[1]) >= 24)
            return i >= 0;
        if (ls) {
            strcpy(ls->font[i].name, w[1]);
            ls->fset |= (u8)(1u << i);
            int sz = c >= 3 ? atoi(w[2]) : 0;
            if (sz > 0 && sz <= 32) {   /* (at 2x still within the server's 64 lines; "auto" or none: the rule's) */
                ls->font[i].size = (u8)sz;
                ls->sset |= (u8)(1u << i);
            } else
                ls->sset &= (u8)~(1u << i);
        }
        return 1;
    }
    if (!strncmp(w[0], "colour-", 7)) {   /* (step 4) one of the 22 colours by its role's name */
        for (int i = 0; i < ZC_N; i++) {
            unsigned c;
            if (strcmp(w[0] + 7, colname[i]))
                continue;
            if (ls && !hexcol(w[1], &c)) {
                ls->col[i] = c;
                ls->cset |= 1u << i;
            } else if (ls && !strcmp(w[1], "theme"))
                ls->cset &= ~(1u << i);
            return 1;
        }
        return 0;
    }
    static const char *const bgname[ZTBG_N] = { "window", "group", "button", "list", "field", "panel", "menu" };
    if (!strncmp(w[0], "background-", 11)) {       /* (step 7) theme | #RRGGBB | gradient A B [down|across] | dither
                                         * A B | pattern FILE | picture FILE [fill|centre|tile] */
        for (int k = 0; k < ZTBG_N; k++) {
            if (strcmp(w[0] + 11, bgname[k]))
                continue;
            if (!ls)
                return 1;
            struct lookbg g;
            memset(&g, 0, sizeof g);
            if (!hexcol(w[1], &g.a))
                g.kind = 1;
            else if ((!strcmp(w[1], "gradient") || !strcmp(w[1], "dither")) && c >= 4 && !hexcol(w[2], &g.a) &&
                     !hexcol(w[3], &g.b))
                g.kind = (u8)(w[1][0] == 'd' ? 4 : c >= 5 && !strcmp(w[4], "across") ? 3 : 2);
            else if ((!strcmp(w[1], "pattern") || !strcmp(w[1], "picture")) && c >= 3 && w[2][0] == '/' &&
                     strlen(w[2]) < sizeof g.file && !strstr(w[2], "..")) {
                g.kind = (u8)(w[1][1] == 'a' ? 5 : 6);
                strcpy(g.file, w[2]);
                g.fit = (u8)(g.kind == 5 || (c >= 4 && !strcmp(w[3], "tile")) ? ZTB_TILE :
                             c >= 4 && !strcmp(w[3], "centre") ? ZTB_CENTRE : ZTB_STRETCH);
            }
            ls->bg[k] = g;
            return 1;
        }
        return 0;
    }
    static const char *const skey[ZT_NSTYLE] = { "button-style", "frame-field", "frame-list", "frame-group",
                                                 "scrollbar-style", "slider-style", "menu-style", "tab-style" };
    for (int k = 0; k < ZT_NSTYLE; k++)  /* (step 5) picture | flat | line | plain (buttons) | none (frames) | thin */
        if (!strcmp(w[0], skey[k])) {
            int st = !strcmp(w[1], "flat") ? ZTS_FLAT : !strcmp(w[1], "line") ? ZTS_LINE :
                     !strcmp(w[1], "plain") && k == 0 ? ZTS_PLAIN : !strcmp(w[1], "none") && k >= 1 && k <= 3 ? ZTS_NONE :
                     !strcmp(w[1], "thin") && k == 4 ? ZTS_THIN : ZTS_PICTURE;
            if (ls) ls->style[k] = (signed char)st;
            return 1;
        }
    int v = atoi(w[1]);
    if (!strcmp(w[0], "scrollbar") || !strcmp(w[0], "window-margin") || !strcmp(w[0], "group-gap")) {
        int lo = w[0][0] == 's' ? 6 : 0, hi = w[0][0] == 's' ? 32 : 16;   /* (pixels at 1x; auto: the rule's) */
        signed char x = (signed char)(!strcmp(w[1], "auto") ? LK_NONE : v < lo ? lo : v > hi ? hi : v);
        if (ls) *(w[0][0] == 's' ? &ls->sbar : w[0][0] == 'w' ? &ls->wmargin : &ls->ggap) = x;
        return 1;
    }
    if (!strcmp(w[0], "spacing")) {
        if (ls) ls->spacing = (signed char)(v < -2 ? -2 : v > 4 ? 4 : v);
        return 1;
    }
    if (!strcmp(w[0], "row-spacing")) {
        if (ls) ls->rowsp = (signed char)(v < 0 ? 0 : v > 8 ? 8 : v);
        return 1;
    }
    if (!strcmp(w[0], "panel-height") || !strcmp(w[0], "menu-row") || !strcmp(w[0], "title-height")) {
        signed char h = (signed char)(!strcmp(w[1], "auto") || v < 10 ? 0 : v > 64 ? 64 : v);   /* (auto, 10-64) */
        if (ls) *(w[0][0] == 'p' ? &ls->panel_h : w[0][0] == 'm' ? &ls->menu_row : &ls->title_h) = h;
        return 1;
    }
    if (!strcmp(w[0], "title-align")) {
        if (ls) ls->talign = (signed char)(!strcmp(w[1], "theme") ? LK_NONE : !strcmp(w[1], "centre"));
        return 1;
    }
    if (!strcmp(w[0], "gadgets")) {
        if (ls) ls->gside = (signed char)(!strcmp(w[1], "theme") ? LK_NONE : !strcmp(w[1], "left"));
        return 1;
    }
    if (!strcmp(w[0], "window-gadgets")) {  /* (D122) "close|iconify,zoom,depth": the left ones | the right ones */
        if (!ls)
            return 1;
        ls->ngad = LK_NONE;
        if (!strcmp(w[1], "theme"))
            return 1;
        int n = 0, side = 0, ok = 1;
        u8 seen = 0;
        for (const char *q = w[1]; *q && ok;) {
            if (*q == '|') { ok = !side; side = XG_RIGHT; q++; continue; }
            if (*q == ',') { q++; continue; }
            int g = -1;
            for (int k = 0; k < XG_N && g < 0; k++) {
                u32 l = (u32)strlen(xgname[k]);
                if (!strncmp(q, xgname[k], l) && (q[l] == ',' || q[l] == '|' || !q[l])) {
                    g = k;
                    q += l;
                }
            }
            ok = g >= 0 && !(seen >> g & 1) && n < XG_N;
            if (ok) {
                seen |= (u8)(1 << g);
                ls->gad[n++] = (u8)(g | side);
            }
        }
        if (ok)
            ls->ngad = (signed char)n;
        return 1;
    }
    if (!strcmp(w[0], "panel-menus")) {     /* (D122) always | held (the Amiga's way) | window (in each window) */
        if (ls) ls->pmenus = (signed char)(!strcmp(w[1], "held") ? 1 : !strcmp(w[1], "window") ? 2 : 0);
        return 1;
    }
    if (!strcmp(w[0], "panel-title")) {     /* (D122) the panel's title while the menus are hidden */
        if (ls) {
            int k = 0, cap = (int)sizeof ls->ptitle - 1, cut = 0;  /* (the words joined by one space: a theme
                                         * file's line is split; printable ASCII and UTF-8, at most 31 bytes) */
            for (int i = 1; i < c; i++) {
                if (i > 1 && k < cap) ls->ptitle[k++] = ' ';
                for (const char *q = w[i]; *q; q++)
                    if (k >= cap) cut = 1;
                    else if ((u8)*q >= ' ') ls->ptitle[k++] = *q;
            }
            if (cut) {                  /* (no cut UTF-8 character at the end) */
                while (k > 0 && ((u8)ls->ptitle[k - 1] & 0xC0) == 0x80) k--;
                if (k > 0 && ((u8)ls->ptitle[k - 1] & 0x80)) k--;
            }
            ls->ptitle[k] = 0;
        }
        return 1;
    }
    if (!strcmp(w[0], "scroll-arrows")) {   /* (D122) yes | no */
        if (ls) ls->sarrows = (signed char)!strcmp(w[1], "yes");
        return 1;
    }
    if (!strcmp(w[0], "list-stripes")) {
        if (ls) ls->stripes = (signed char)!strcmp(w[1], "yes");
        return 1;
    }
    if (!strcmp(w[0], "panel-position")) {
        if (ls) ls->panel_pos = (signed char)!strcmp(w[1], "bottom");
        return 1;
    }
    if (!strcmp(w[0], "panel-buttons")) {
        if (ls) ls->panel_btn = (signed char)!strcmp(w[1], "fixed");
        return 1;
    }
    return 0;
}
static u32 look_sum(u32 h, const char *const *w, int c)   /* (the look lines' check, zt_lk.sum: the session's test) */
{
    for (int i = 0; i < c; i++) {
        for (const char *q = w[i]; *q; q++)
            h = h * 31 + (u8)*q;
        h = h * 31 + ' ';
    }
    return h * 31 + '\n';
}
static void look_clear(struct lookset *l)
{
    memset(l, 0, sizeof *l);
    l->spacing = l->rowsp = l->sbar = l->wmargin = l->ggap = l->stripes = l->talign = l->gside = LK_NONE;
    l->ngad = l->pmenus = l->sarrows = LK_NONE;
    for (int i = 0; i < ZT_NSTYLE; i++)
        l->style[i] = LK_NONE;
}
static void look_under(struct lookset *d, const struct lookset *u)  /* u's lines where d has none */
{
#define LK_TAKE(f) if (d->f == LK_NONE) d->f = u->f
    LK_TAKE(spacing); LK_TAKE(rowsp); LK_TAKE(sbar); LK_TAKE(wmargin); LK_TAKE(ggap); LK_TAKE(stripes); LK_TAKE(talign); LK_TAKE(gside);
    LK_TAKE(pmenus); LK_TAKE(sarrows);
    if (d->ngad == LK_NONE) {
        d->ngad = u->ngad;
        memcpy(d->gad, u->gad, sizeof d->gad);
    }
    if (!d->ptitle[0]) memcpy(d->ptitle, u->ptitle, sizeof d->ptitle);
    for (int i = 0; i < ZT_NSTYLE; i++)
        LK_TAKE(style[i]);
#undef LK_TAKE
    for (int i = 0; i < ZC_N; i++)
        if (!(d->cset >> i & 1) && (u->cset >> i & 1)) {
            d->col[i] = u->col[i];
            d->cset |= 1u << i;
        }
    if (!d->panel_h) d->panel_h = u->panel_h;
    if (!d->menu_row) d->menu_row = u->menu_row;
    if (!d->panel_pos) d->panel_pos = u->panel_pos;
    if (!d->panel_btn) d->panel_btn = u->panel_btn;
    if (!d->title_h) d->title_h = u->title_h;
    for (int i = 0; i < ZTBG_N; i++)
        if (!d->bg[i].kind) d->bg[i] = u->bg[i];
}
/* one line of the settings (not a program's "@NAME" line), its words w[0..c) (c >= 2); k 0 the user's file, 1 the
 * system's */
static void pref_line(struct zt_prefs *p, struct lookset *ls, char **w, int c, int k, int *ustart, u32 *sum, u32 *psum)
{
    unsigned v;
    if (strcmp(w[0], "font-ui") && strcmp(w[0], "font-mono") && look_line(0, w, c)) {
        *sum = look_sum(*sum, (const char *const *)w, c);
        if (!strcmp(w[0], "title-height") || !strcmp(w[0], "font-title") || !strncmp(w[0], "colour-", 7) ||
            !strncmp(w[0], "background-", 11) || !strcmp(w[0], "title-align") || !strcmp(w[0], "gadgets") ||
            !strcmp(w[0], "window-gadgets") || (!strcmp(w[0], "panel-menus") && !strcmp(w[1], "window")))
            *psum = look_sum(*psum, (const char *const *)w, c);   /* (step 11: the manager's pictures follow) */
        if (ls)
            look_line(&ls[0], w, c);
    } else if (!strcmp(w[0], "theme") && strlen(w[1]) < sizeof p->theme && !strchr(w[1], '/'))
        strcpy(p->theme, w[1]);
    else if (!strcmp(w[0], "scale"))
        p->q = !strcmp(w[1], "2") ? 4 : !strcmp(w[1], "1.5") ? 3 : !strcmp(w[1], "1") ? 2 : 0;
    else if (!strcmp(w[0], "drag"))
        p->drag = !strcmp(w[1], "outline") ? 1 : !strcmp(w[1], "whole") ? 0 : 2;
    else if (!strcmp(w[0], "accent"))
        p->accent = !hexcol(w[1], &v) ? v & 0xFFFFFFu : ZT_THEMES;
    else if (!strcmp(w[0], "shadows"))
        p->shadows = strcmp(w[1], "no") != 0;
    else if (!strcmp(w[0], "wallpaper")) {
        p->wallkind = 0;
        if (!strcmp(w[1], "colour") && c >= 3 && !hexcol(w[2], &v)) {
            p->wallkind = 1;
            p->wallcol = v & 0xFFFFFFu;
        } else if (!strcmp(w[1], "picture") && c >= 3 && w[2][0] == '/' && strlen(w[2]) < sizeof p->wallpath) {
            p->wallkind = 2;
            strcpy(p->wallpath, w[2]);
            p->wallfit = c < 4 || !strcmp(w[3], "fill") ? 0 : !strcmp(w[3], "fit") ? 1 :
                         !strcmp(w[3], "centre") ? 2 : !strcmp(w[3], "tile") ? 3 : 0;
        }
    } else if ((!strcmp(w[0], "font-ui") || !strcmp(w[0], "font-mono")) && c >= 3 && strlen(w[1]) < 24 &&
               atoi(w[2]) > 0 && atoi(w[2]) <= 32) {   /* (at 2x still within the server's 64 lines) */
        int i = w[0][5] == 'm';
        strcpy(p->font[i].name, w[1]);
        p->font[i].size = (unsigned char)atoi(w[2]);
    } else if (!strcmp(w[0], "start") && strlen(w[1]) < sizeof p->start[0]) {
        if (k == 0 && !(*ustart)++)
            p->nstart = 0;      /* (the user's start lines instead of the system's) */
        if (p->nstart < ZT_NSTART)
            strcpy(p->start[p->nstart++], w[1]);
    }
}
/* the settings: /etc/zenith, then the user's file, line by line (a line of the user's wins over the system's; the
 * user's "start" lines replace the system's). D123: a line "[NAME] KEY ..." of a theme's (tscope.h) counts only for
 * the theme NAME (as: the theme being read, 0 the settings' own), after that file's lines without a theme, so it
 * wins over them -> 0 the user's file read, 1 only the system's, -ENOENT none */
static int prefs_load(struct zt_prefs *p, struct lookset *ls, const char *as)
{
    char path[160], *fb[2] = { 0, 0 }, th[24];
    const char *h = getenv("HOME");
    memset(p, 0, sizeof *p);
    strcpy(p->theme, "daylight");
    p->q = 0;                           /* (automatic: zt_settings chooses by the screen's width) */
    p->accent = ZT_THEMES;
    p->shadows = 1;
    p->drag = 2;
    if (ls)
        for (int k = 0; k < 2; k++) {
            look_clear(&ls[k]);
        }
    int r = -ENOENT;
    u32 sum = 0, psum = 0;
    for (int k = 1; k >= 0; k--) {      /* (both read first: the theme in use decides which "[NAME]" lines count) */
        if (k == 0 && (!h || strlen(h) > 120))
            continue;
        if (k == 0)
            snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
        else
            strcpy(path, "/etc/zenith");
        u32 n;
        if ((fb[k] = zslurp(path, 16384, &n)))
            r = k;
    }
    strcpy(th, "daylight");
    for (int k = 1; k >= 0; k--)
        if (fb[k]) ts_theme_of(fb[k], th);
    if (as && *as && strlen(as) < sizeof th)
        strcpy(th, as);
    for (int k = 1; k >= 0; k--) {      /* (the system's first: the user's lines come after and win) */
        char *f = fb[k], *def[48];
        if (!f)
            continue;
        int ustart = 0, ndef = 0;
        for (char *l = f; l && *l;) {
            char *nl = strchr(l, '\n'), *w[5] = { 0, 0, 0, 0, 0 };
            if (nl)
                *nl = 0;
            while (*l == ' ' || *l == '\t')
                l++;
            const char *sn, *sr;
            if (*l == '[') {            /* (D123: a theme's line; kept for after this file's others) */
                int sl = ts_scope(l, &sn, &sr);
                if (sl && (u32)sl == strlen(th) && !strncmp(sn, th, (u32)sl) && ts_themed(sr) && ndef < 48)
                    def[ndef++] = (char *)sr;
                l = nl ? nl + 1 : 0;
                continue;
            }
            int own = -1;               /* (an "@NAME" line: 1 this program's, 0 another's) */
            if (*l == '@') {
                char *e = l + 1;
                while (*e && *e != ' ' && *e != '\t') e++;
                u32 len = (u32)(e - l - 1);
                own = zt__prog[0] && len == strlen(zt__prog) && !strncmp(l + 1, zt__prog, len);
                char *nm = l;
                while (*e == ' ' || *e == '\t') *e++ = 0;
                int c = wordsplit(e, w, 4);
                l = nl ? nl + 1 : 0;
                if (c >= 2) {
                    char *sw[5] = { nm, w[0], w[1], w[2], w[3] };
                    sum = look_sum(sum, (const char *const *)sw, c + 1);
                    if (own == 1 && ls)
                        look_line(&ls[1], w, c);
                }
                continue;
            }
            int c = wordsplit(l, w, !strncmp(l, "start", 5) || !strncmp(l, "panel-title", 11) ? 2 : 4);
            l = nl ? nl + 1 : 0;
            if (c >= 2)
                pref_line(p, ls, w, c, k, &ustart, &sum, &psum);
        }
        for (int i = 0; i < ndef; i++) {
            char *w[5] = { 0, 0, 0, 0, 0 };
            int c = wordsplit(def[i], w, 4);
            if (c >= 2)
                pref_line(p, ls, w, c, k, &ustart, &sum, &psum);
        }
        free(f);
    }
    zt_lk.sum = sum;
    zt_lk.psum = psum;
    return r;
}
int zt_prefs_read(struct zt_prefs *p) { return prefs_load(p, 0, 0); }
/* D70 stage 12: the scale when the settings leave it to the screen: 1x up to 1440 pixels across, 1.5x up to 2048
 * (1920 x 1080 looks as 1280 x 720 does), 2x above */
int zt_autoscale(int w) { return w <= 1440 ? 2 : w <= 2048 ? 3 : 4; }
int zt_settings(char *name)
{
    struct zt_prefs p;
    zt_prefs_read(&p);
    strcpy(name, p.theme);
    return p.q ? p.q : zt_autoscale(dpy_w);
}
/* the user's settings file with every line whose first word is one of key[0..nk) replaced by lines[0..nl) (in their
 * place: where the first such line was, else at the end); the other lines (comments, other settings) kept. D123: a
 * key or a line of a theme's (tscope.h: fonts, colours, backgrounds, the accent, the wallpaper, ...) is filed under
 * the theme in use ("[NAME] KEY"), and an older file's such lines without a theme under the theme it was using */
int zt_settings_lines(const char *const *key, int nk, const char *const *lines, int nl)
{
    char path[160], told[24] = "daylight";
    const char *h = getenv("HOME");
    if (!h || strlen(h) > 120)
        return -ENOENT;
    snprintf(path, sizeof path, "%s/.config", h);
    sys_mkdir(path);
    snprintf(path, sizeof path, "%s/.config/zenith", h);
    sys_mkdir(path);
    snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
    u32 n0 = 0, n = 0;
    char *old = zslurp(path, 16384, &n0), *b;
    if (!old && zerrno != ENOENT)
        return -zerrno;                 /* (unreadable or too long: left as it is, never rewritten without its lines) */
    if (!old || !ts_theme_of(old, told)) {
        char *sys = zslurp("/etc/zenith", 16384, 0);    /* (the theme in use: the user's line, else the system's) */
        if (sys) ts_theme_of(sys, told);
        free(sys);
    }
    char *t = ts_rewrite(old, told, key, nk, lines, nl, &n);
    if (!t || !(b = malloc(n + 64))) {
        free(old);
        free(t);
        return -ENOMEM;
    }
    u32 hd = old ? 0 : (u32)snprintf(b, 64, "# Zenith's settings (docs/man/zenith.txt)\n");
    memcpy(b + hd, t, n);
    n += hd;
    free(t);
    free(old);
    char tmp[170];                      /* written beside it and renamed over it: never half a settings file */
    snprintf(tmp, sizeof tmp, "%s.new", path);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    int r = fd < 0 ? fd : sys_write(fd, b, n);
    if (fd >= 0)
        sys_close(fd);
    free(b);
    if (r >= 0 && r != (int)n)
        r = -ENOSPC;
    if (r >= 0)
        r = sys_rename(tmp, path);
    if (r < 0)
        sys_unlink(tmp);
    return r < 0 ? r : 0;
}
int zt_settings_set(const char *theme)
{
    char line[40];
    if (!*theme || strlen(theme) >= 24 || strchr(theme, '/') || strchr(theme, '\n') || strchr(theme, ' '))
        return -EINVAL;                 /* (the reader's own limit: a name of 1-23 bytes) */
    const char *k = "theme", *l = line;
    snprintf(line, sizeof line, "theme %s", theme);
    return zt_settings_lines(&k, 1, &l, 1);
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

struct tprefs { struct zt_prefs p; struct lookset ls[2], th; };   /* (th: the theme file's look lines) */
/* D108 step 4, D112 step 5 (docs/d112-zenith-prefs.md 4.6): the title bar's height from the font (or the setting
 * title-height): the theme's frame pictures' rows band_y0..band_y1 (its "title-band" line: plain rows of the bar)
 * repeated or dropped by band_dh rows when the window manager uploads them. The last theme read's (the publisher reads
 * the theme just before it publishes it) */
static int band_y0, band_y1, band_dh;
/* D122 (docs/d122-workbench-themes.md 3.3): the theme's iconify and depth gadgets' places (as gadx, 0 none), the room
 * between gadgets laid out by window-gadgets, and that line's gadgets (xg_n LK_NONE: none), as last read, for the
 * publisher (its pictures are read there only: no struct zt_theme part, D74) */
static u8 xg_x[4], xg_gap, xg_ord[XG_N], xg_textbg, xg_tab;    /* (xg_textbg: "title-textbg yes", DS2_TEXTBG; xg_tab: "title-tab yes", DS2_TAB) */
static signed char xg_n = LK_NONE, xg_side = LK_NONE;   /* (xg_side: the line "gadgets", 1 left, 0 right) */
static signed char pmspec;               /* (and its panel-menus line: zt_lk's is only read again at DPYS_THEME) */
static struct lookbg bgspec[ZTBG_N];    /* (D112 step 7) the global background lines as last read, for the publisher */
static u16 bgpub[ZTBG_N];               /* the pictures this publisher named */
static const char *const bgname_[ZTBG_N] = { "window", "group", "button", "list", "field", "panel", "menu" };
static void bg_publish(void)            /* D112 step 7: each class's background picture made once and named */
{
    for (int i = 0; i < ZTBG_N; i++) {
        const struct lookbg *g = &bgspec[i];
        char nm[DPYIMG_NAME];
        int id = 0, w, h;
        unsigned *px = 0;
        snprintf(nm, sizeof nm, "zt/bg-%s", bgname_[i]);
        int pic = g->kind >= 2 || (g->kind == 1 && (i == ZTBG_BUTTON || i == ZTBG_MENU));  /* (the theme just read's) */
        if (pic && (g->kind == 1 || g->kind == 2 || g->kind == 3)) {     /* a gradient (one colour: A to A) */
            int W = g->kind == 3 ? 256 : 16, H = g->kind == 3 ? 16 : 256;
            unsigned b = g->kind == 1 ? g->a : g->b;
            if ((px = malloc((u32)W * (u32)H * 4))) {
                for (int y = 0; y < H; y++)
                    for (int x = 0; x < W; x++) {
                        int k = g->kind == 3 ? x : y, n = (g->kind == 3 ? W : H) - 1;
                        unsigned c = 0xFF000000u;
                        for (int s = 0; s < 24; s += 8)
                            c |= (((g->a >> s & 255) * (u32)(n - k) + (b >> s & 255) * (u32)k + (u32)n / 2) / (u32)n) << s;
                        px[y * W + x] = c;
                    }
                TP(2, id = dpy_image_argb(W, H, px));
            }
        } else if (pic && g->kind == 4) {                          /* two colours, a checker of pixels */
            unsigned d[4] = { 0xFF000000u | g->a, 0xFF000000u | g->b, 0xFF000000u | g->b, 0xFF000000u | g->a };
            id = zt_tile_px(d, 2, 2, &w, &h);
        } else if (pic && (g->kind == 5 || g->kind == 6) && zt_png_argb(g->file, &px, &w, &h) == 0)
            id = g->kind == 5 ? zt_tile_px(px, w, h, &w, &h) : dpy_image_argb(w, h, px);
        free(px);
        if (id > 0 && dpy_image_name(id, nm) < 0) {
            dpy_image_free(id);
            id = 0;
        }
        if (id <= 0 && bgpub[i])
            dpy_image_name(0, nm);
        if (bgpub[i])
            dpy_image_free(bgpub[i]);
        bgpub[i] = (u16)(id > 0 ? id : 0);
    }
}
static int theme_read(struct zt_theme *t, const char *name, int q, struct tprefs *tp);
/* D112 step 8 (docs/d112-zenith-prefs.md 4.8.1): a theme is a folder: the user's (~/.local/share/zenith/themes, then
 * ~/.config/zenith/themes) before the system's (/usr/share/themes); "base OTHER" in its theme file takes what it does
 * not say, pictures included, from another theme (at most 3 deep, never in a loop) */
#define NBASE 3
static char basedir[NBASE][112];        /* the last theme read's bases' folders, nearest first */
static int nbase;
static int theme_dir(const char *name, char *out, int cap)  /* -> 1 found */
{
    const char *h = getenv("HOME");
    static const char *const fmt[3] = { "%s/.local/share/zenith/themes/%s", "%s/.config/zenith/themes/%s",
                                        "/usr/share/themes/%s" };
    if (!*name || strlen(name) >= 24 || strchr(name, '/'))
        return 0;
    for (int k = 0; k < 3; k++) {
        if (k < 2 && (!h || strlen(h) > 80))
            continue;
        if (k < 2)
            snprintf(out, (u32)cap, fmt[k], h, name);
        else
            snprintf(out, (u32)cap, fmt[k], name);
        if (isdir(out))
            return 1;
    }
    return 0;
}
static int base_of(const char *f, char *name)   /* the theme file's "base NAME" line -> 1 */
{
    for (const char *l = f; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : 0) {
        while (*l == ' ' || *l == '\t') l++;
        if (!strncmp(l, "base", 4) && (l[4] == ' ' || l[4] == '\t')) {
            const char *v = l + 5;
            while (*v == ' ' || *v == '\t') v++;
            int n = 0;
            while (v[n] && v[n] != '\n' && v[n] != ' ' && v[n] != '\t' && v[n] != '\r' && n < 23) n++;
            memcpy(name, v, (u32)n);
            name[n] = 0;
            return n > 0;
        }
    }
    return 0;
}
/* a picture of the theme (REL under its folder): its own, else its bases' -> path filled, 1 found */
static int theme_file(const struct zt_theme *t, const char *rel, char *path, int cap)
{
    snprintf(path, (u32)cap, "%s/%s", t->dir, rel);
    if (!nbase)
        return 1;                       /* (no base: as before, no look for the file) */
    struct ustat st;
    if (sys_stat(path, &st) == 0)
        return 1;
    for (int k = 0; k < nbase; k++) {
        snprintf(path, (u32)cap, "%s/%s", basedir[k], rel);
        if (sys_stat(path, &st) == 0)
            return 1;
    }
    snprintf(path, (u32)cap, "%s/%s", t->dir, rel);
    return 0;
}
int zt_theme_read(struct zt_theme *t, const char *name, int q)
{
    /* D112: the settings read once here (they were read twice: for the theme's name, then for the user's fonts) */
    struct tprefs *tp = malloc(sizeof *tp);     /* (about 2 KB: off the 16 KB stack) */
    if (tp) {
        prefs_load(&tp->p, tp->ls, name);
        look_clear(&tp->th);
    }
    int r = theme_read(t, name, q, tp);
    free(tp);
    return r;
}
static int theme_read(struct zt_theme *t, const char *name, int q, struct tprefs *tp)
{
    char path[160];
    if (!name) {
        name = tp ? tp->p.theme : "daylight";
        if (!q) q = tp && tp->p.q ? tp->p.q : zt_autoscale(dpy_w);
    }
    memset(t, 0, sizeof *t);
    memset(xg_x, 0, sizeof xg_x);       /* (D122) */
    xg_textbg = xg_tab = 0;
    xg_gap = 2;
    xg_n = xg_side = LK_NONE;
    t->q = (u8)(q == 3 || q == 4 ? q : 2);
    memcpy(t->col, defcol, sizeof defcol);
    for (int i = 0; i < 16; i++)
        t->classic[i] = defcol[i % ZC_N];
    /* (D108 step 2: the spacing comes from the UI font below; a theme's metric lines are least sizes, 0 none) */
    t->gamma = 12;
    static const char *const fdef[ZF_N] = { "go", "go-medium", "go-medium", "go-mono", "go", "go-medium", "go-italic" };
    static const u8 fsz[ZF_N] = { 14, 14, 14, 14, 12, 20, 14 };
    for (int i = 0; i < ZF_N; i++) {
        strcpy(t->font[i].name, fdef[i]);
        t->font[i].size = (u8)sc(t, fsz[i]);
    }
    if (strlen(name) >= sizeof t->name || strchr(name, '/'))
        return -EINVAL;
    strcpy(t->name, name);
    strcpy(t->title, name);
    if (!theme_dir(name, t->dir, sizeof t->dir))
        snprintf(t->dir, sizeof t->dir, "/usr/share/themes/%s", name);
    snprintf(path, sizeof path, "%s/theme", t->dir);
    u32 n;
    char *f = zslurp(path, 32768, &n);
    if (!f)
        return -zerrno;
    nbase = 0;                          /* D112 step 8: its bases' lines first, its own after them (they win) */
    {
        char bn[24], seen[NBASE + 1][24];
        strcpy(seen[0], name);
        const char *cur = f;
        char *chain[NBASE];
        u32 cn[NBASE];
        while (nbase < NBASE && base_of(cur, bn)) {
            int loop = 0;
            for (int k = 0; k <= nbase; k++)
                loop |= !strcmp(seen[k], bn);
            if (loop || !theme_dir(bn, basedir[nbase], sizeof basedir[0]))
                break;                  /* (a loop, or no such theme: the lines this one has) */
            snprintf(path, sizeof path, "%s/theme", basedir[nbase]);
            if (!(chain[nbase] = zslurp(path, 32768, &cn[nbase])))
                break;
            strcpy(seen[nbase + 1], bn);
            cur = chain[nbase++];
        }
        int got = nbase;
        if (got) {
            u32 tot = n + 1;
            for (int k = 0; k < got; k++)
                tot += cn[k] + 1;
            char *all = malloc(tot + 1);
            if (all) {
                u32 o = 0;
                for (int k = got - 1; k >= 0; k--) {       /* (the farthest base first) */
                    memcpy(all + o, chain[k], cn[k]);
                    o += cn[k];
                    all[o++] = '\n';
                }
                memcpy(all + o, f, n);
                o += n;
                all[o] = 0;
                free(f);
                f = all;
                n = o;
            } else
                nbase = 0;              /* (no memory: the theme's own lines) */
        }
        for (int k = 0; k < got; k++)
            free(chain[k]);
    }
    if (t->q == 4) {                    /* 2x: the 2x pictures when the theme has them */
        snprintf(path, sizeof path, "%s/2x", t->dir);
        t->x2 = (u8)isdir(path);
    }
    char icons[24] = "";                /* "icons NAME": another theme's icons */
    int by0 = 0, by1 = -1, step = 4;    /* (D112 step 5: the title band; the kit's step, from the font below) */
    u8 ins[ZP_N][4], out[ZP_N];
    u16 sz[ZP_N][4];                    /* "size NAME W H [W2 H2]": the parts' sizes without opening each picture */
    int group = 0;                      /* a group colour given (else the window's) */
    int menuacc = 0;                    /* "menu-text accent": the menu-select picture is in the accent colour */
    int deftext = 0;                    /* "default-text text": the default button's words in the text colour */
    int sizefix = 0;                    /* (D122) "size-fixed yes": the theme's UI size kept on a small screen */
    int tpal = 0;                       /* a term-palette given (else the VGA's) */
    unsigned synset = 0;                /* (stage 13) the editor's colours given */
    t->tfont.name[0] = 0;
    t->tcursor = t->tselect = 0xFFFFFFFFu;
    memset(ins, 0, sizeof ins);
    memset(out, 0, sizeof out);
    memset(sz, 0, sizeof sz);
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
        if (tp && strncmp(w[0], "font-", 5) && strcmp(w[0], "scrollbar") && look_line(0, w, c)) {
            look_line(&tp->th, w, c);   /* (D112 4.5: a theme's look lines, its defaults under the user's; its font
                                         * and scrollbar lines keep their theme meaning) */
            continue;
        }
        int k = -1, v = atoi(w[1]);
        for (int i = 0; i < ZC_N && k < 0 && w[1][0] == '#'; i++)    /* ("shadow" is a colour and the shadow's extent) */
            if (!strcmp(w[0], colname[i]))
                k = i;
        if (k >= 0) {
            hexcol(w[1], &t->col[k]);
            group |= k == ZC_GROUP;
            continue;
        }
        if (!strcmp(w[0], "name") && strlen(w[1]) < sizeof t->title) {   /* (D122: a name of several words) */
            strcpy(t->title, w[1]);
            for (int i = 2; i < c && strlen(t->title) + 1 + strlen(w[i]) < sizeof t->title; i++) {
                strcat(t->title, " ");
                strcat(t->title, w[i]);
            }
        }
        else if (!strcmp(w[0], "menu-text")) menuacc = !strcmp(w[1], "accent");
        else if (!strcmp(w[0], "default-text")) deftext = !strcmp(w[1], "text");
        else if (!strcmp(w[0], "dark")) t->dark = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "gamma")) { int g = tenths(w[1]); t->gamma = (u8)(g >= 10 && g <= 30 ? g : 12); }
        else if (!strcmp(w[0], "classic") && c == 17)
            for (int i = 0; i < 16; i++) hexcol(w[1 + i], &t->classic[i]);
        else if (!strcmp(w[0], "term-palette") && c == 17) {
            for (int i = 0; i < 16; i++) hexcol(w[1 + i], &t->term[i]);
            tpal = 1;
        } else if (!strncmp(w[0], "syntax-", 7) || !strncmp(w[0], "editor-", 7)) {
            for (int i = 0; i < ZS_N; i++)
                if (!strcmp(w[0] + 7, zt_synname[i]) && hexcol(w[1], &t->syn[i]) == 0)
                    synset |= 1u << i;
        } else if (!strcmp(w[0], "term-cursor")) hexcol(w[1], &t->tcursor);
        else if (!strcmp(w[0], "term-select")) hexcol(w[1], &t->tselect);
        else if (!strcmp(w[0], "term-font") && c == 3 && strlen(w[1]) < sizeof t->tfont.name && atoi(w[2]) > 0 &&
                 atoi(w[2]) < 100) {
            strcpy(t->tfont.name, w[1]);
            t->tfont.size = (u8)sc(t, atoi(w[2]));
        }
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
        else if (!strcmp(w[0], "title-band") && c == 3) { by0 = v; by1 = atoi(w[2]); }
        else if (!strcmp(w[0], "shadow") && c == 5)
            for (int i = 0; i < 4; i++) t->shadow[i] = (u8)atoi(w[1 + i]);
        else if (!strcmp(w[0], "gadget") && c == 4) {
            int g = -1, x = atoi(w[3]);
            for (int k = 0; k < XG_N && g < 0; k++)
                if (!strcmp(w[1], xgname[k]))
                    g = k;
            u8 *px = g < 0 ? 0 : g < 3 ? &t->gadx[g] : &xg_x[g - 3];     /* (D122: iconify, depth) */
            if (px && x > 0 && x < 128)
                *px = (u8)(!strcmp(w[2], "right") ? 128 + x : x);
        } else if (!strcmp(w[0], "size-fixed")) sizefix = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "title-textbg")) xg_textbg = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "title-tab")) xg_tab = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "gadget-gap")) xg_gap = (u8)(v >= 0 && v <= 16 ? v : 2); else if (!strncmp(w[0], "font-", 5) && c == 3) {
            static const char *const fr[ZF_N] = { "ui", "bold", "title", "mono", "small", "head", "italic" };
            for (int i = 0; i < ZF_N; i++)
                if (!strcmp(w[0] + 5, fr[i]) && strlen(w[1]) < 24 && atoi(w[2]) > 0 && atoi(w[2]) < 100) {
                    strcpy(t->font[i].name, w[1]);
                    t->font[i].size = (u8)sc(t, atoi(w[2]));
                }
        } else if (!strcmp(w[0], "pointer-hot") && c == 3) { t->hotx = (u8)v; t->hoty = (u8)atoi(w[2]); }
        else if (!strcmp(w[0], "wallpaper") && c >= 3) {
            if (!strcmp(w[1], "gradient") && c >= 4 && c <= 6) {      /* 2-4 colours, evenly from top to bottom */
                int ok = 1;
                for (int i = 0; i < c - 2 && ok; i++)
                    ok = !hexcol(w[2 + i], &t->wall[i]);
                if (ok) {
                    t->wallkind = 1;
                    t->nwall = (u8)(c - 2);
                }
            } else if (!strcmp(w[1], "tile") && strlen(w[2]) < sizeof t->walltile && !strchr(w[2], '/')) {
                strcpy(t->walltile, w[2]);
                t->wallkind = 2;
            }
        } else if (!strcmp(w[0], "wallpaper-art") && strlen(w[1]) < sizeof t->wallart && !strchr(w[1], '/'))
            strcpy(t->wallart, w[1]);
        else if (!strcmp(w[0], "icons") && strlen(w[1]) < sizeof icons && !strchr(w[1], '/'))
            strcpy(icons, w[1]);
        else if (!strcmp(w[0], "inset") && c == 6 && (k = part_of(w[1])) >= 0)
            for (int i = 0; i < 4; i++) ins[k][i] = (u8)atoi(w[2 + i]);
        else if (!strcmp(w[0], "outset") && c == 3 && (k = part_of(w[1])) >= 0)
            out[k] = (u8)atoi(w[2]);
        else if (!strcmp(w[0], "size") && (c == 4 || c == 6) && (k = part_of(w[1])) >= 0)
            for (int i = 0; i < c - 2; i++) {
                int v = atoi(w[2 + i]);
                sz[k][i] = (u16)(v >= 1 && v <= 2048 ? v : 0);
            }
    }
    free(f);
    if (tp)                             /* (D112 4.5: the theme's look lines under the global ones) */
        look_under(&tp->ls[0], &tp->th);
    /* a hostile theme's numbers kept sane (least sizes: out of range, none) */
    if (t->unit < 0 || t->unit > 32) t->unit = 0;
    if (t->control < 0 || t->control > 128) t->control = 0;
    if (t->row < 0 || t->row > 128) t->row = 0;
    if (t->scrollbar < 0 || t->scrollbar > 64) t->scrollbar = 0;
    if (t->pad < 0 || t->pad > 64) t->pad = 0;
    if (t->gap < 0 || t->gap > 64) t->gap = 0;
    if (t->radius < 0 || t->radius > 64) t->radius = 0;
    if (!group)
        t->col[ZC_GROUP] = t->col[ZC_WINDOW];
    if (!tpal) {                        /* (the VGA's 16 colours: an older theme file names none) */
        static const unsigned vga[16] = { 0x000000, 0xAA0000, 0x00AA00, 0xAA5500, 0x0000AA, 0xAA00AA, 0x00AAAA, 0xAAAAAA,
                                          0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF };
        memcpy(t->term, vga, sizeof vga);
    }
    for (int i = 0; i < ZS_N; i++)      /* (stage 13: a theme without the editor's colours: from its own) */
        if (!(synset >> i & 1)) {
            static const unsigned char from[ZS_N] = { ZC_ACCENT, ZC_ACCENT, ZC_DIM, ZC_OK, ZC_WARN, ZC_DANGER,
                                                       ZC_ACCENT, ZC_OK, ZC_DANGER, ZC_SELECT, ZC_DIM };
            t->syn[i] = t->col[from[i]];
        }
    t->acc0 = t->col[ZC_ACCENT];        /* D70 stage 12: the user's accent and fonts over the theme's */
    int uiset = 0, monoset = 0;         /* (D108: the user named a UI, a mono size) */
    unsigned sizeset = 0;               /* (D112: a role's size named by a look line) */
    if (tp) {
        const struct zt_prefs *pp = &tp->p;
        if (pp->accent != ZT_THEMES && pp->accent != t->acc0) {
            unsigned a = pp->accent, lum = ((a >> 16 & 255) * 299 + (a >> 8 & 255) * 587 + (a & 255) * 114) / 1000;
            t->col[ZC_ACCENT] = a;
            t->col[ZC_ACCENT_TEXT] = lum > 150 ? 0x101418 : 0xFFFFFF;
        }
        if (pp->font[0].name[0]) {
            strcpy(t->font[ZF_UI].name, pp->font[0].name);
            if (pp->font[0].size > 0)
                t->font[ZF_UI].size = (u8)sc(t, pp->font[0].size), uiset = 1;
        }
        if (pp->font[1].name[0]) {
            strcpy(t->font[ZF_MONO].name, pp->font[1].name);
            if (pp->font[1].size > 0)
                t->font[ZF_MONO].size = (u8)sc(t, pp->font[1].size), monoset = 1;
            strcpy(t->tfont.name, pp->font[1].name);
            t->tfont.size = t->font[ZF_MONO].size;
        }
        t->noshadow = !pp->shadows;
        static const signed char role[ZTBG_N] = { ZC_WINDOW, ZC_GROUP, -1, ZC_FIELD, ZC_FIELD, ZC_PANEL, -1 };
        for (int k = 0; k < 2; k++)     /* D112 step 7: a background's colour is its class's colour */
            for (int i = 0; i < ZTBG_N; i++)
                if (tp->ls[k].bg[i].kind == 1 && role[i] >= 0)
                    t->col[(int)role[i]] = tp->ls[k].bg[i].a;
        for (int k = 0; k < 2; k++)     /* D112 step 4: the look's colours, the global ones, then the program's own */
            for (int i = 0; i < ZC_N; i++)
                if (tp->ls[k].cset >> i & 1) {
                    t->col[i] = tp->ls[k].col[i];
                    if (i == ZC_ACCENT && !((tp->ls[0].cset | tp->ls[1].cset) >> ZC_ACCENT_TEXT & 1)) {
                        unsigned a = t->col[i], lum = ((a >> 16 & 255) * 299 + (a >> 8 & 255) * 587 + (a & 255) * 114) / 1000;
                        t->col[ZC_ACCENT_TEXT] = lum > 150 ? 0x101418 : 0xFFFFFF;
                    }
                }
        for (int k = 0; k < 2; k++) {   /* D112: the look's font lines, the global ones, then the program's own */
            const struct lookset *ls = &tp->ls[k];
            for (int i = 0; i < ZF_N; i++) {
                if (!(ls->fset >> i & 1))
                    continue;
                strcpy(t->font[i].name, ls->font[i].name);
                if (ls->sset >> i & 1) {
                    t->font[i].size = (u8)sc(t, ls->font[i].size);
                    sizeset |= 1u << i;
                }
                if (i == ZF_UI && (ls->sset & 1))
                    uiset = 1;
                if (i == ZF_MONO) {
                    if (ls->sset >> ZF_MONO & 1)
                        monoset = 1;
                    strcpy(t->tfont.name, t->font[ZF_MONO].name);
                    t->tfont.size = t->font[ZF_MONO].size;
                }
            }
        }
    }
    /* D108 step 1 (docs/d108-ui-rework.md 4): every font role from one size, F, the UI font's lines at the scale (the
     * user's font-ui size, else the theme's); the theme's font lines name the faces. While the user named no size, a
     * screen under 400 lines (640 x 256) takes 11 lines instead (decided 2026-12-19, delegated) */
    {
        int F = t->font[ZF_UI].size;
        if (!uiset && !sizefix && dpy_h > 0 && dpy_h < 400)
            F = sc(t, 11);              /* (D122: not for a theme drawn for its bitmap face's size, size-fixed) */
        if (F < 6) F = 6;
        if (F > 64) F = 64;
        u8 keep[ZF_N];                  /* (D112: a role's size named by a look line wins over the rule) */
        for (int i = 0; i < ZF_N; i++)
            keep[i] = t->font[i].size;
        t->font[ZF_UI].size = t->font[ZF_BOLD].size = t->font[ZF_TITLE].size = t->font[ZF_ITALIC].size = (u8)F;
        t->font[ZF_SMALL].size = (u8)(F - (F + 3) / 7 < 6 ? 6 : F - (F + 3) / 7);   /* 14 -> 12, 11 -> 9, 21 -> 18 */
        t->font[ZF_HEAD].size = (u8)((9 * F + 3) / 7);                              /* 14 -> 18, 11 -> 14, 21 -> 27 */
        if (!monoset)
            t->font[ZF_MONO].size = (u8)F;
        for (int i = 0; i < ZF_N; i++)
            if (i != ZF_UI && i != ZF_MONO && (sizeset >> i & 1))
                t->font[i].size = (u8)(keep[i] < 6 ? 6 : keep[i] > 64 ? 64 : keep[i]);
        /* D108 step 2 (docs/d108-ui-rework.md 4): the spacing from F and one step s; the theme's lines as least
         * sizes. 14 lines: s 4, controls 20, rows 18, gaps and pads 4, margins 6, bars 24, status lines 16 */
        int s = (F + 2) / 4 < 2 ? 2 : (F + 2) / 4, icon = t->x2 ? 32 : 16, rowsp = 0;
        for (int k = 0; tp && k < 2; k++) {     /* D112: spacing N moves the step, row-spacing N adds to a row */
            if (tp->ls[k].spacing != LK_NONE)
                s = ((F + 2) / 4 < 2 ? 2 : (F + 2) / 4) + tp->ls[k].spacing * t->q / 2;
            if (tp->ls[k].rowsp != LK_NONE)
                rowsp = tp->ls[k].rowsp * t->q / 2;
        }
        if (s < 1)
            s = 1;
        step = s;
#define ZT_LEAST(f, v) (t->f = (short)(t->f > (v) ? t->f : (v)))
        ZT_LEAST(unit, s);
        ZT_LEAST(control, F + s + 2);
        ZT_LEAST(row, (F + s > icon + 2 ? F + s : icon + 2) + rowsp);
        ZT_LEAST(pad, s);
        ZT_LEAST(gap, s);
        ZT_LEAST(scrollbar, F - 2 > 10 ? F - 2 : 10);
#undef ZT_LEAST
        for (int k = 0; tp && k < 2; k++) {     /* (step 5) the scroll bars' width and a box's gap as set */
            if (tp->ls[k].sbar != LK_NONE) t->scrollbar = (short)sc(t, tp->ls[k].sbar);
            if (tp->ls[k].ggap != LK_NONE) t->gap = (short)sc(t, tp->ls[k].ggap);
        }
        for (int i = 0; i < ZTBG_N; i++)        /* (step 7: the global background lines, for the publisher of this theme) */
            if (tp) bgspec[i] = tp->ls[0].bg[i];
            else memset(&bgspec[i], 0, sizeof bgspec[i]);
        pmspec = tp ? tp->ls[0].pmenus : 0;
        if (t == &zt_th) {              /* (D112: the kit's own theme only; a program's copy is never written past) */
            zt__look_heights(s);
            unsigned char st[ZT_NSTYLE];
            for (int i = 0; i < ZT_NSTYLE; i++) {
                st[i] = ZTS_PICTURE;
                for (int k = 0; tp && k < 2; k++)
                    if (tp->ls[k].style[i] != LK_NONE)
                        st[i] = (unsigned char)tp->ls[k].style[i];
            }
            zt__styles(st);
            zt_lk.menuacc = (u8)menuacc;
            zt_lk.deftext = (u8)deftext;
            zt_lk.stripes = 0;
            for (int k = 0; tp && k < 2; k++)
                if (tp->ls[k].stripes != LK_NONE)
                    zt_lk.stripes = (u8)tp->ls[k].stripes;
            for (int i = 0; i < ZTBG_N; i++) {  /* (step 7: the global lines' pictures; the publisher makes them) */
                const struct lookbg *g = tp ? &tp->ls[0].bg[i] : 0;
                int pic = g && (g->kind >= 2 || (g->kind == 1 && (i == ZTBG_BUTTON || i == ZTBG_MENU)));
                zt_lk.bg[i] = (u8)(!pic ? ZTB_NONE : g->kind == 4 || g->kind == 5 ? ZTB_TILE : g->kind == 6 ? g->fit :
                                   ZTB_STRETCH);
                int k = pic ? g->kind : 0, w = 0, h = 0;          /* (the picture's size, as the publisher makes it) */
                unsigned short pw = 0, ph = 0;
                if (k == 1 || k == 2) w = 16, h = 256;
                else if (k == 3) w = 256, h = 16;
                else if (k == 4) w = h = 128;
                else if ((k == 5 || k == 6) && png_size(g->file, &pw, &ph) == 0) {
                    w = pw, h = ph;
                    while (k == 5 && w < 128 && w * 2 <= 256) w *= 2;
                    while (k == 5 && h < 128 && h * 2 <= 256) h *= 2;
                }
                if (!w)
                    zt_lk.bg[i] = ZTB_NONE;
                zt_lk.bgsz[i][0] = (unsigned short)w;
                zt_lk.bgsz[i][1] = (unsigned short)h;
            }
            zt__bg_unknown();
            for (int k = 0; tp && k < 2; k++)
                if (tp->ls[k].wmargin != LK_NONE)
                    zt_lk.margin = (short)sc(t, tp->ls[k].wmargin);
            const struct lookset *g = tp ? &tp->ls[0] : 0;     /* (the panel's: the global lines) */
            zt_lk.panel_h = (short)(g ? sc(t, g->panel_h) : 0);
            zt_lk.menu_row = (short)(g ? sc(t, g->menu_row) : 0);
            zt_lk.panel_pos = (u8)(g && g->panel_pos);
            zt_lk.panel_btn = (u8)(g && g->panel_btn);
            zt_lk.panel_menus = (u8)(g && g->pmenus > 0 ? g->pmenus : 0);      /* (D122) */
            memset(zt_lk.panel_title, 0, sizeof zt_lk.panel_title);
            if (g)
                memcpy(zt_lk.panel_title, g->ptitle, sizeof zt_lk.panel_title);
            zt_lk.sarrows = 0;
            for (int k = 0; tp && k < 2; k++)
                if (tp->ls[k].sarrows != LK_NONE)
                    zt_lk.sarrows = (u8)tp->ls[k].sarrows;
        }
    }
    if (t->tcursor == 0xFFFFFFFFu) t->tcursor = t->col[ZC_ACCENT];
    if (t->tselect == 0xFFFFFFFFu) t->tselect = t->col[ZC_SELECT];
    if (!t->tfont.name[0]) {
        strcpy(t->tfont.name, t->font[ZF_MONO].name);
        t->tfont.size = t->font[ZF_MONO].size;
    }
    /* the icons: the folder icons/ of the theme named by "icons" (the user's first), else the theme's own */
    if (icons[0] && theme_dir(icons, t->idir, (int)sizeof t->idir - 8))
        strcat(t->idir, "/icons");
    else if (icons[0])
        snprintf(t->idir, sizeof t->idir, "/usr/share/themes/%s/icons", icons);
    else
        snprintf(t->idir, sizeof t->idir, "%s/icons", t->dir);
    for (int k = 0; k < nbase && !isdir(t->idir); k++)     /* (D112 step 8: a base's icons) */
        snprintf(t->idir, sizeof t->idir, "%s/icons", basedir[k]);
    if (!isdir(t->idir))
        t->idir[0] = 0;
    for (int i = 0; i < ZP_N; i++) {    /* the parts' sizes from their files; insets doubled with the 2x ones */
        struct zt_part *p = &t->part[i];
        int x2 = t->x2 && i >= ZP_BUTTON;   /* (the frames, shadows and gadgets: 1x at every scale, as the frame's
                                         * numbers are: dpystyle2's gadget places reach 127 pixels) */
        char rel[48];
        snprintf(rel, sizeof rel, "%s%s.png", x2 ? "2x/" : "", zt_partname[i]);
        theme_file(t, rel, path, sizeof path);  /* (D112 step 8: its own, else a base's) */
        int ps = 0;
        if (sz[i][x2 ? 2 : 0] && sz[i][x2 ? 3 : 1]) {     /* (the server checks every drawing against the picture) */
            p->w = sz[i][x2 ? 2 : 0];
            p->h = sz[i][x2 ? 3 : 1];
        } else
            TP(4, ps = png_size(path, &p->w, &p->h));
        if (ps < 0)
            continue;
        int m = x2 ? 2 : 1;
        for (int k = 0; k < 4; k++)
            p->ins[k] = (u8)(ins[i][k] * m);
        p->out = (u8)(out[i] * m);
    }
    /* D108 step 4 / D112 step 5: the title bar as tall as its font + a step + 4 (22 at 14 lines), or the setting's,
     * never lower than the gadgets' pictures + 2; the frame pictures' band stretched to it at upload */
    band_dh = 0;
    struct zt_part *fa = &t->part[ZP_FRAME_A], *fi = &t->part[ZP_FRAME_I];
    if (by1 >= by0 && by0 >= 0 && t->tbar && fa->h > by1 && fi->h > by1) {
        int want = tp && tp->ls[0].title_h ? sc(t, tp->ls[0].title_h) : t->font[ZF_TITLE].size + step + 4;
        int least = t->part[ZP_GAD].h + 2, bl = by1 - by0 + 1;
        if (want < least) want = least;
        int dh = want - t->tbar;
        if (bl + dh < 1) dh = 1 - bl;
        if (t->frame[1] + dh > 64) dh = 64 - t->frame[1];
        if (t->tbar + dh > 64) dh = 64 - t->tbar;
        if (dh) {
            t->frame[1] = (u8)(t->frame[1] + dh);
            t->tbar = (u8)(t->tbar + dh);
            t->gady = (u8)(t->gady + dh / 2 < 0 ? 0 : t->gady + dh / 2);
            for (int k = 0; k < 2; k++) {
                struct zt_part *f = k ? fi : fa;
                if (f->ins[1] > by1)
                    f->ins[1] = (u8)(f->ins[1] + dh);
                f->h = (unsigned short)(f->h + dh);
            }
            band_y0 = by0;
            band_y1 = by1;
            band_dh = dh;
        }
    }
    if (tp) {                           /* D112 step 5: the title's place and the gadgets' side (global lines) */
        const struct lookset *g = &tp->ls[0];
        if (g->talign != LK_NONE)
            t->centre = (u8)g->talign;
        xg_side = g->gside;             /* (the gadgets' side: moved by the publisher, which knows their widths) */
        xg_n = g->ngad;                 /* (D122: the user's gadgets, laid out by the publisher) */
        memcpy(xg_ord, g->gad, sizeof xg_ord);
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
        if (id <= 0)                    /* (not published: drawn from the colours, its size line not trusted) */
            t->part[i].w = t->part[i].h = 0;
        n += id > 0;
    }
    return n;
}

/* ---- the window manager's side ---- */
static void *al(unsigned n) { void *r; TP(5, r = malloc(n)); return r; }
static void rel(void *p) { TP(5, free(p)); }
static unsigned mul8(unsigned a, unsigned b) { unsigned v = a * b + 128; return (v + (v >> 8)) >> 8; }
/* a PNG decoded into premultiplied ARGB (malloc's: the caller frees it) -> 0, -errno; its size in *w, *h */
int zt_png_argb(const char *path, unsigned **out, int *w, int *h)
{
    u32 n;
    u8 *f;
    TP(0, f = (u8 *)zslurp(path, 1u << 20, &n));
    if (!f)
        return -zerrno;
    struct png pg;
    const char *why;
    TP(1, why = png_decode(f, n, &pg, al, rel));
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
    *out = px;
    *w = pg.w;
    *h = pg.h;
    return 0;
}
/* a tile's pixels (premultiplied) repeated to at least 128 x 128 and uploaded -> its id, -errno; its size in *w, *h.
 * The caller keeps px */
int zt_tile_px(const unsigned *px, int tw, int th, int *w, int *h)
{
    int W = tw, H = th, r;
    *w = tw;
    *h = th;
    while (W < 128 && W * 2 <= 256)
        W *= 2;
    while (H < 128 && H * 2 <= 256)
        H *= 2;
    unsigned *big = W == tw && H == th ? 0 : malloc((u32)W * (u32)H * 4);
    if (big) {                          /* (no memory: the tile as it is) */
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                big[y * W + x] = px[(y % th) * tw + x % tw];
        TP(2, r = dpy_image_argb(W, H, big));
        free(big);
        if (r > 0) {
            *w = W;
            *h = H;
            return r;
        }                               /* (refused, e.g. over the client's image budget: the tile as it is) */
    }
    TP(2, r = dpy_image_argb(tw, th, px));
    return r;
}
int zt_tile_upload(const char *path, int *w, int *h)
{
    unsigned *px;
    int r = zt_png_argb(path, &px, w, h);
    if (r < 0)
        return r;
    r = zt_tile_px(px, *w, *h, w, h);
    free(px);
    return r;
}
/* a PNG decoded and uploaded as IMG_ARGB (premultiplied) -> its id, -errno; its size in *w, *h */
int zt_png_upload(const char *path, int *w, int *h)
{
    unsigned *px;
    int r = zt_png_argb(path, &px, w, h);
    if (r < 0)
        return r;
    TP(2, r = dpy_image_argb(*w, *h, px));
    free(px);
    return r;
}

/* ---- the decoded parts kept between sessions (docs/d70-zenith.md 22): ~/.cache/zenith/NAME.1x (or .2x), the
 * parts' premultiplied pixels as the publisher uploads them, so a theme's 52 pictures are one file read instead of
 * 52 decodes (most of a theme switch on a 68020). Made again when the theme's file or folders changed (their inode,
 * time, size: a package's update replaces them); a damaged or foreign file is made again. Not a format anything
 * else reads ---- */
#define ZTC_MAGIC 0x5A544333u           /* "ZTC3" (D112 step 8: the stamp covers the bases; "ZTC2": stage 8, the icons
                                         * and the wallpaper's pictures too) */
#define ZTC_PTR 255                     /* the pointer's record */
#define ZTC_WALL 252                    /* the wallpaper's tile (252) and art (253) */
#define ZTC_ICON 64                     /* icon i at 16: 64 + 2 i, at 32: 65 + 2 i */
#define ZTC_ST 13
struct ztc_head { u32 magic, stamp[ZTC_ST], n; };
struct ztc_rec { u8 part, pad; u16 w, h, pad2; };      /* then w * h pixels */
static char *ztc_buf;                   /* the cache file read (0: none valid) */
static u32 ztc_len;
static char *ztc_new;                   /* the one being made */
static u32 ztc_newlen, ztc_newcap, ztc_newn;
static int ztc_path(const struct zt_theme *t, char *path)
{
    const char *h = getenv("HOME");
    if (!h || strlen(h) > 100)
        return -1;
    snprintf(path, 180, "%s/.cache/zenith/%s.%s", h, t->name, t->x2 ? "2x" : "1x");
    return 0;
}
/* the theme's stamp: its theme file's and folders' inode, time and size (a package's update replaces them). A picture
 * changed in place in a user's own theme is not seen: touch its theme file (docs/man/zenith.txt) */
static void ztc_stamp(const struct zt_theme *t, u32 *st)
{
    char p[180];
    struct ustat u;
    memset(st, 0, ZTC_ST * 4);
    snprintf(p, sizeof p, "%s/theme", t->dir);
    if (sys_stat(p, &u) == 0) st[0] = u.ino, st[1] = u.mtime, st[2] = u.size;
    if (sys_stat(t->dir, &u) == 0) st[3] = u.ino, st[4] = u.mtime;
    snprintf(p, sizeof p, "%s/2x", t->dir);
    if (t->x2 && sys_stat(p, &u) == 0) st[5] = u.ino, st[6] = u.mtime;
    for (int k = 0; k < 2 && t->idir[0]; k++) {     /* the icons' two folders (16 and 32, or 32 and 64 at 2x) */
        snprintf(p, sizeof p, "%s/%d", t->idir, (16 << k) * (t->x2 ? 2 : 1));
        if (sys_stat(p, &u) == 0) st[7 + 2 * k] = u.ino, st[8 + 2 * k] = u.mtime;
    }
    for (int k = 0; k < nbase; k++) {   /* (D112 step 8: the bases' theme files and folders, folded in) */
        snprintf(p, sizeof p, "%s/theme", basedir[k]);
        if (sys_stat(p, &u) == 0) st[11] = st[11] * 31 + u.ino + u.mtime * 7 + u.size;
        if (sys_stat(basedir[k], &u) == 0) st[12] = st[12] * 31 + u.ino + u.mtime * 7;
    }
}
static u32 ztc_st[ZTC_ST];                   /* the theme's stamp when this publish began (a cache made now carries it) */
static void ztc_open(const struct zt_theme *t)
{
    char path[180];
    free(ztc_buf);
    ztc_buf = 0;
    ztc_stamp(t, ztc_st);
    if (ztc_path(t, path) < 0 || !(ztc_buf = zslurp(path, 4u << 20, &ztc_len)))
        return;
    const struct ztc_head *hd = (const struct ztc_head *)ztc_buf;
    int ok = ztc_len >= sizeof *hd && hd->magic == ZTC_MAGIC && !memcmp(hd->stamp, ztc_st, sizeof ztc_st) &&
             hd->n <= ZP_N + 3 + 2 * ZI_N;
    u32 o = sizeof *hd;                 /* every record whole, and nothing after the last: a cut file is made again */
    for (u32 i = 0; ok && i < hd->n; i++) {
        const struct ztc_rec *r = (const struct ztc_rec *)(ztc_buf + o);
        ok = ztc_len - o >= sizeof *r && r->w && r->h && r->w <= 2048 && r->h <= 2048 &&
             (u32)r->w * r->h * 4 <= ztc_len - o - sizeof *r;
        if (ok)
            o += sizeof *r + (u32)r->w * r->h * 4;
    }
    if (!ok || o != ztc_len) {
        free(ztc_buf);                  /* stale, cut, or not ours: made again at this publish */
        ztc_buf = 0;
    }
}
/* part k's pixels in the cache -> them, its size in *w, *h; 0 none */
static const unsigned *ztc_find(int k, int *w, int *h)
{
    if (!ztc_buf)
        return 0;
    const struct ztc_head *hd = (const struct ztc_head *)ztc_buf;
    u32 o = sizeof *hd;
    for (u32 i = 0; i < hd->n; i++) {
        if (ztc_len - o < sizeof(struct ztc_rec))
            return 0;
        const struct ztc_rec *r = (const struct ztc_rec *)(ztc_buf + o);
        u32 bytes = (u32)r->w * r->h * 4;
        if (!r->w || !r->h || r->w > 2048 || r->h > 2048 || bytes > ztc_len - o - sizeof *r)
            return 0;                   /* (damaged: the pictures decoded instead) */
        if (r->part == k) {
            *w = r->w;
            *h = r->h;
            return (const unsigned *)(ztc_buf + o + sizeof *r);
        }
        o += sizeof *r + bytes;
    }
    return 0;
}
static void ztc_add(int k, const unsigned *px, int w, int h)
{
    u32 need = sizeof(struct ztc_rec) + (u32)w * (u32)h * 4;
    if (!ztc_new || w > 2048 || h > 2048)
        return;                         /* (a record the reader would refuse: not kept) */
    if (ztc_newlen + need > ztc_newcap) {
        u32 cap = ztc_newlen + need + (ztc_newlen + need) / 2;
        char *b = realloc(ztc_new, cap);
        if (!b) {
            free(ztc_new);
            ztc_new = 0;
            return;
        }
        ztc_new = b;
        ztc_newcap = cap;
    }
    struct ztc_rec r = { (u8)k, 0, (u16)w, (u16)h, 0 };
    memcpy(ztc_new + ztc_newlen, &r, sizeof r);
    memcpy(ztc_new + ztc_newlen + sizeof r, px, (u32)w * (u32)h * 4);
    ztc_newlen += need;
    ztc_newn++;
}
static void ztc_write(const struct zt_theme *t)
{
    char path[180];
    if (!ztc_new || ztc_path(t, path) < 0) {
        free(ztc_new);
        ztc_new = 0;
        return;
    }
    struct ztc_head *hd = (struct ztc_head *)ztc_new;
    hd->magic = ZTC_MAGIC;
    memcpy(hd->stamp, ztc_st, sizeof ztc_st);  /* (the stamp from before the decodes: a change during them is seen) */
    hd->n = ztc_newn;
    char d[180];
    snprintf(d, sizeof d, "%s/.cache", getenv("HOME"));
    sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.cache/zenith", getenv("HOME"));
    sys_mkdir(d);
    char tmp[190];                      /* written beside it and renamed over it: never half a cache */
    snprintf(tmp, sizeof tmp, "%s.new", path);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    int r = fd < 0 ? fd : sys_write(fd, ztc_new, ztc_newlen);
    if (fd >= 0)
        sys_close(fd);
    if (r != (int)ztc_newlen || sys_rename(tmp, path) < 0)
        sys_unlink(tmp);                /* (a full disk: no cache; the next start decodes again) */
    free(ztc_new);
    ztc_new = 0;
}
/* ---- the theme's pack (display/img/zpk.h, docs/d70-zenith.md 25.1): its 1x pictures decoded ahead by
 * tools/mkthemes.py, used when its hash is the theme file's; then no PNG is decoded and no cache file is made ---- */
#define PKMAX 256
static u8 *pk_buf;                      /* the pack read (0: none valid) */
static struct zpk_ent *pk_ent;
static int pk_n;
static void pk_close(void)
{
    free(pk_buf);
    free(pk_ent);
    pk_buf = 0;
    pk_ent = 0;
    pk_n = 0;
}
static void pk_open(const struct zt_theme *t)
{
    char path[180];
    u32 n, tn;
    pk_close();
    if (t->x2)
        return;                         /* (1x only: a 2x scale decodes its PNGs, then keeps the cache) */
    snprintf(path, sizeof path, "%s/pack.1x", t->dir);
    if (!(pk_buf = (u8 *)zslurp(path, 1u << 20, &n)))
        return;
    snprintf(path, sizeof path, "%s/theme", t->dir);
    u8 *tf = (u8 *)zslurp(path, 32768, &tn);
    unsigned hash = 0;
    pk_ent = malloc(PKMAX * sizeof *pk_ent);
    pk_n = tf && pk_ent ? zpk_index(pk_buf, n, pk_ent, PKMAX, &hash) : -1;
    if (pk_n < 0 || hash != zpk_hash(tf, tn)) {
        if (pk_n >= 0)
            dprintf(2, "zenith: theme %s: its pack.1x is for another theme file: the pictures are decoded\n", t->name);
        pk_close();
    }
    free(tf);
}
/* the pack's picture NAME decoded (malloc's) -> its pixels, 0 none (not in the pack, damaged, no memory) */
static unsigned *pk_px(const char *name, int *w, int *h)
{
    int lo = 0, hi = pk_n - 1;
    while (lo <= hi) {                  /* (the entries are sorted by name) */
        int m = (lo + hi) / 2, c = strcmp(pk_ent[m].name, name);
        if (c < 0)
            lo = m + 1;
        else if (c > 0)
            hi = m - 1;
        else {
            unsigned *px = malloc(pk_ent[m].w * pk_ent[m].h * 4);
            int r;
            if (!px)
                return 0;
            TP(1, r = zpk_decode(pk_buf, &pk_ent[m], px));
            if (r < 0) {
                dprintf(2, "zenith: the theme's pack: %s is damaged\n", name);
                free(px);
                return 0;
            }
            *w = (int)pk_ent[m].w;
            *h = (int)pk_ent[m].h;
            return px;
        }
    }
    return 0;
}
/* D70 stage 12: the user's accent in the theme's pictures. A pixel whose colour (its alpha taken out) is within 64 a
 * gun of the theme's accent keeps its offset from it, moved to the user's accent: the accent's shades (hover, the
 * pressed one, a highlight) follow, every other colour stays. Only the parts (never the icons or the wallpaper) */
static unsigned rc_from, rc_to;         /* (rc_from == rc_to: none) */
static void recolour(unsigned *px, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned v = px[i], a = v >> 24, c[3], o = 0;
        if (!a)
            continue;
        int ok = 1;
        for (int g = 0; g < 3 && ok; g++) {
            unsigned q = v >> (16 - 8 * g) & 255;
            c[g] = (q * 255 + a / 2) / a;   /* (premultiplied: a gun is at most its alpha) */
            int d = (int)c[g] - (int)(rc_from >> (16 - 8 * g) & 255);
            ok = d >= -64 && d <= 64;
            int nv = (int)(rc_to >> (16 - 8 * g) & 255) + d;
            c[g] = (unsigned)(nv < 0 ? 0 : nv > 255 ? 255 : nv);
        }
        if (!ok)
            continue;
        for (int g = 0; g < 3; g++)
            o |= mul8(c[g], a) << (16 - 8 * g);
        px[i] = a << 24 | o;
    }
}
static int upload_px(int k, int w, int h, const unsigned *px)
{
    int r;
    if (k < ZP_N && rc_from != rc_to) {
        unsigned *cp = malloc((u32)w * (u32)h * 4);
        if (cp) {
            memcpy(cp, px, (u32)w * (u32)h * 4);
            recolour(cp, w * h);
            TP(2, r = dpy_image_argb(w, h, cp));
            free(cp);
            return r;
        }
    }
    TP(2, r = dpy_image_argb(w, h, px));
    return r;
}
/* part k of the theme (its file at path, NAME in its pack) uploaded: from the pack, the cache, or decoded (and added
 * to the cache being made) */
static unsigned *band_px(int k, const unsigned *px, int w, int *h)    /* a frame picture with its band stretched */
{
    if ((k != ZP_FRAME_A && k != ZP_FRAME_I) || !band_dh || band_y1 >= *h)
        return 0;
    int bl = band_y1 - band_y0 + 1, H = *h + band_dh, nb = bl + band_dh;
    unsigned *o = H > 0 ? malloc((u32)w * (u32)H * 4) : 0;
    if (!o)
        return 0;
    for (int y = 0; y < H; y++) {
        int sy = y < band_y0 ? y : y < band_y0 + nb ? band_y0 + (y - band_y0) % bl : y - band_dh;
        memcpy(o + y * w, px + sy * w, (u32)w * 4);
    }
    *h = H;
    return o;
}
/* D112 step 8: a theme's window decorations, laid into its frame pictures before upload (docs/zenith-themes.md):
 * title-active.png / title-inactive.png over the picture's top rows (above its top inset: the title bar, the corners
 * too), scaled to them; border-active.png / border-inactive.png tiled over the sides and the bottom. Drawn inside the
 * frame's own shape: its alpha kept (round corners stay round). Two stats a frame picture when a theme has none; the
 * picture's file is the theme's own or its bases' (theme_file). */
static const struct zt_theme *pub_t;    /* (the theme being published) */
static void over(unsigned *d, unsigned s)       /* premultiplied: s over d, inside d's own alpha */
{
    unsigned da = *d >> 24;
    if (da != 255) {                    /* (s scaled by d's coverage: the frame's shape kept) */
        unsigned o = 0;
        for (int sh = 0; sh < 32; sh += 8)
            o |= mul8(s >> sh & 255, da) << sh;
        s = o;
    }
    unsigned a = s >> 24;
    if (a == 255) { *d = s; return; }
    if (!a) return;
    unsigned o = 0;
    for (int sh = 0; sh < 32; sh += 8)
        o |= ((s >> sh & 255) + mul8(*d >> sh & 255, 255 - a)) << sh;
    *d = o;
}
static unsigned *deco_read(const char *rel, int *w, int *h)
{
    char path[180];
    struct ustat st;
    unsigned *px = 0;
    if (!pub_t || !theme_file(pub_t, rel, path, sizeof path) || sys_stat(path, &st) < 0)
        return 0;
    if (zt_png_argb(path, &px, w, h) < 0 || *w < 1 || *h < 1 || *w > 2048 || *h > 2048) {
        free(px);
        return 0;
    }
    return px;
}
static unsigned *deco_lay(int k, unsigned *b, const unsigned *px, int w, int h)  /* -> b, or a new copy, or 0 */
{
    if (k != ZP_FRAME_A && k != ZP_FRAME_I)
        return b;
    int act = k == ZP_FRAME_A, tw, th, bw, bh;
    unsigned *tp = deco_read(act ? "title-active.png" : "title-inactive.png", &tw, &th);
    unsigned *bp = deco_read(act ? "border-active.png" : "border-inactive.png", &bw, &bh);
    if (!tp && !bp)
        return b;
    if (!b && (b = malloc((u32)w * (u32)h * 4)))
        memcpy(b, px, (u32)w * (u32)h * 4);
    const u8 *in = pub_t->part[k].ins;
    int l = in[0], t = in[1], r = w - in[2], bo = h - in[3];
    if (b && tp && t > 0)               /* the title: the top rows, the picture scaled to them */
        for (int y = 0; y < t; y++)
            for (int x = 0; x < w; x++)
                over(&b[y * w + x], tp[(y * th / t) * tw + x * tw / w]);
    if (b && bp && h > t)               /* the borders: the sides and the bottom, tiled */
        for (int y = t; y < h; y++)
            for (int x = 0; x < w; x++)
                if (x < l || x >= r || y >= bo)
                    over(&b[y * w + x], bp[(y % bh) * bw + x % bw]);
    free(tp);
    free(bp);
    return b;
}
static int band_upload(int k, int w, int *h, const unsigned *px)
{
    unsigned *b = band_px(k, px, w, h);
    b = deco_lay(k, b, px, w, *h);
    int r = upload_px(k, w, *h, b ? b : px);
    free(b);
    return r;
}
static int part_upload(int k, const char *path, const char *name, int *w, int *h)
{
    int r;
    unsigned *px = name && pk_buf ? pk_px(name, w, h) : 0;
    if (px) {
        r = band_upload(k, *w, h, px);
        free(px);
        return r;
    }
    const unsigned *c = ztc_find(k, w, h);
    if (c)
        return band_upload(k, *w, h, c);
    if ((r = zt_png_argb(path, &px, w, h)) < 0)
        return r;
    int h0 = *h;
    r = band_upload(k, *w, h, px);
    ztc_add(k, px, *w, h0);              /* (the cache keeps the picture as drawn) */
    free(px);
    return r;
}
#define NXG 15                          /* D122's gadget pictures: iconify, depth, front, back, size; n, h, p */
#define NPUB (ZP_N + 2 * ZI_N + NXG)   /* the parts, then each icon at 16 and 32, then D122's gadgets */
#define PUB_XG (ZP_N + 2 * ZI_N)
#define ZTC_XG 160                      /* (the cache's records of D122's gadgets: 160-174) */
static const char *const xgpart[NXG] = { "gad-iconify-n", "gad-iconify-h", "gad-iconify-p", "gad-depth-n",
                                         "gad-depth-h", "gad-depth-p", "gad-front-n", "gad-front-h", "gad-front-p",
                                         "gad-back-n", "gad-back-h", "gad-back-p", "gad-size-n", "gad-size-h",
                                         "gad-size-p" };
static u16 pub[NPUB];
static void pub_name(int i, char *nm)   /* published image i's name */
{
    if (i < ZP_N)
        snprintf(nm, DPYIMG_NAME, "zt/%s", zt_partname[i]);
    else if (i < PUB_XG)
        snprintf(nm, DPYIMG_NAME, "icon/%d/%s", (i - ZP_N) & 1 ? 32 : 16, zt_iconname[(i - ZP_N) / 2]);
    else
        snprintf(nm, DPYIMG_NAME, "zt/%s", xgpart[i - PUB_XG]);
}
unsigned *zt_wall_px[2];                /* the wallpaper's tile and art the publisher read (premultiplied; 0: none),
                                         * kept until its next run */
int zt_wall_w[2], zt_wall_h[2];
/* the theme's 8-bit palette (its "pal8" lines: a ramp each, "pal8+" goes on with the last one; "pal8-limit N") for
 * DPY_WM_PAL8 -> the entries in tab (at most DPY_PAL8MAX), the limit in *lim */
static int pal8_read(const struct zt_theme *t, unsigned *tab, int *lim)
{
    char path[180];
    u32 len;
    snprintf(path, sizeof path, "%s/theme", t->dir);
    char *f = zslurp(path, 32768, &len);
    int n = 0;
    *lim = 24;
    for (char *l = f, *nl; l && *l; l = nl) {
        nl = strchr(l, '\n');
        if (nl)
            *nl++ = 0;
        while (*l == ' ' || *l == '\t') l++;
        int cont = !strncmp(l, "pal8+", 5) && (l[5] == ' ' || l[5] == '\t');
        if (!strncmp(l, "pal8-limit", 10) && (l[10] == ' ' || l[10] == '\t')) {
            int v = atoi(l + 11);
            *lim = v < 0 ? 0 : v > 255 ? 255 : v;
            continue;
        }
        if (!cont && !(!strncmp(l, "pal8", 4) && (l[4] == ' ' || l[4] == '\t')))
            continue;
        int first = !cont;
        for (char *p = l + (cont ? 5 : 4); *p;) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p || (*p == '#' && (p[1] == ' ' || p[1] == '\t' || !p[1])))
                break;
            char *e = p;
            while (*e && *e != ' ' && *e != '\t') e++;
            char c = *e;
            *e = 0;
            unsigned v;
            if (n < DPY_PAL8MAX && !hexcol(p, &v)) {
                tab[n++] = v | (first ? PAL8_START : 0);
                first = 0;
            }
            *e = c;
            p = e;
        }
    }
    free(f);
    return n;
}
int zt_wmfont[2];                       /* the frames' fonts (title, menus) this program holds as the window manager */               /* the images this program named last (freed after the next theme's) */
static unsigned short rgb12(unsigned v) { return (unsigned short)((v >> 12 & 0xF00) | (v >> 8 & 0xF0) | (v >> 4 & 0xF)); }

/* the line "gadgets left|right" (D112 step 5): the gadgets the theme has on the other side moved over, mirrored: the
 * outermost as far from its new edge as it was from the old one, the room between them as it was; where the theme has
 * gadgets on that side already, after those. Until 2026-12-24 only the number of pixels changed sides, but it is to a
 * gadget's near edge from the left and to its far edge from the right: Daylight's stood 20 pixels in with "left", and
 * "right" drew the close gadget of Heritage and the WB themes past the window's edge */
static void gadgets_side(const struct zt_theme *t, struct dpystyle2 *s2, const int *xw)
{
    if (xg_side == LK_NONE)
        return;
    int at = -1, was = 0;               /* the next one's gap from the new edge; where the last one ended, in the old gaps */
    u8 *pl[XG_N];
    int gw[XG_N], n = 0;
    for (int i = 0; i < XG_N; i++) {
        u8 *p = i < 3 ? &s2->gadx[i] : &s2->gadx2[i - 3];
        int w = i < 3 ? (s2->gad[3 * i] ? t->part[ZP_GAD + 3 * i].w : 0) : xw[3 * (i - 3)];
        if (!*p || !w)
            continue;
        if ((*p < 128) == (xg_side == 1)) {     /* (on that side already: its inner edge) */
            int in = *p < 128 ? *p + w : *p - 128;
            if (in + xg_gap > at) at = in + xg_gap;
            continue;
        }
        int k = n++;                    /* (in the order from the old edge inwards) */
        int gap = *p < 128 ? *p : *p - 128 - w;
        for (; k > 0 && (*pl[k - 1] < 128 ? *pl[k - 1] : *pl[k - 1] - 128 - gw[k - 1]) > gap; k--)
            pl[k] = pl[k - 1], gw[k] = gw[k - 1];
        pl[k] = p;
        gw[k] = w;
    }
    for (int k = 0; k < n; k++) {
        int gap = *pl[k] < 128 ? *pl[k] : *pl[k] - 128 - gw[k];
        if (k) at += gap > was ? gap - was : 0;
        else if (at < 0) at = gap;
        was = gap + gw[k];
        if (at < 0) at = 0;
        if (at + gw[k] <= 127)          /* (no room in the style's number: left where it was) */
            *pl[k] = (u8)(xg_side == 1 ? (at ? at : 1) : 128 + at + gw[k]);
        at += gw[k];
    }
}
/* D122 (docs/d122-workbench-themes.md 3.3): the user's window-gadgets line laid out: the gadgets named, on their side,
 * in their order, from the theme's outermost place on each side, each its picture's width + gadget-gap apart; the
 * others hidden. A gadget the theme has no picture for is left out. No line: the theme's places */
static void gadgets_lay(const struct zt_theme *t, struct dpystyle2 *s2, const int *xw)
{
    if (xg_n == LK_NONE)
        return;
    int gw[XG_N], lx = -1, rx = -1;     /* the theme's outermost margins: from the left edge, from the right one */
    for (int i = 0; i < XG_N; i++) {
        int g = i < 3 ? s2->gadx[i] : s2->gadx2[i - 3];
        gw[i] = i < 3 ? (s2->gad[3 * i] ? t->part[ZP_GAD + 3 * i].w : 0) : xw[3 * (i - 3)];
        if (g && g < 128 && (lx < 0 || g < lx)) lx = g;
        if (g >= 128 && g - 128 - gw[i] >= 0 && (rx < 0 || g - 128 - gw[i] < rx)) rx = g - 128 - gw[i];
    }
    int x0 = lx >= 0 ? lx : rx >= 0 ? rx : 4, x1 = rx >= 0 ? rx : x0;
    u8 place[XG_N];
    memset(place, 0, sizeof place);
    for (int i = 0; i < xg_n; i++) {    /* the left ones, left to right */
        int g = xg_ord[i] & 0xF, w = gw[g];
        if ((xg_ord[i] & XG_RIGHT) || !w || x0 + w > 127)
            continue;
        place[g] = (u8)(x0 ? x0 : 1);
        x0 += w + xg_gap;
    }
    for (int i = xg_n - 1; i >= 0; i--) {     /* the right ones, from the edge inwards */
        int g = xg_ord[i] & 0xF, w = gw[g];
        if (!(xg_ord[i] & XG_RIGHT) || !w || x1 + w > 127)
            continue;
        place[g] = (u8)(128 + x1 + w);
        x1 += w + xg_gap;
    }
    memcpy(s2->gadx, place, 3);
    memcpy(s2->gadx2, place + 3, 4);
}
static struct dpystyle2 last_s2;        /* (D112 step 11: the style last published, its pictures still named) */
static int have_s2;
int zt_theme_resend(void) { return have_s2 ? dpy_style2(&last_s2) : -ENOENT; }
/* a font of the frames' this program no longer needs: given back, unless it is one of a, b (the ones in use; a client
 * holds a font once, however often it asked) or the kit's */
static void wmfont_drop(int id, int a, int b)
{
    if (id > 0 && id != a && id != b && !zt_font_held(id))
        dpy_fontfree(id);
}
int zt_theme_publish(struct zt_theme *t)
{
    char path[180], nm[DPYIMG_NAME];
    u16 now[NPUB];
    memset(now, 0, sizeof now);
    /* the frame's numbers within DPY_WM_STYLE2's ranges first: a theme the server would refuse changes nothing */
    if (t->frame[0] > 64 || t->frame[1] > 64 || t->frame[2] > 64 || t->frame[3] > 64 || t->tbar > t->frame[1] ||
        t->corners[0] > 32 || t->corners[1] > 32 || t->corners[0] > t->frame[1] || t->corners[1] > t->frame[3] ||
        t->shadow[0] > 64 || t->shadow[1] > 64 || t->shadow[2] > 64 || t->shadow[3] > 64) {
        dprintf(2, "zenith: theme %s: its frame's numbers are out of range\n", t->name);
        return -EINVAL;
    }
    pub_t = t;
    rc_from = t->acc0;                  /* (D70 stage 12: the user's accent in the parts) */
    rc_to = t->col[ZC_ACCENT];
    pk_open(t);
    if (!pk_buf)
        ztc_open(t);
    ztc_new = ztc_buf || pk_buf ? 0 : malloc(ztc_newcap = 64u << 10);  /* (no valid cache: one is made from the decodes) */
    ztc_newlen = sizeof(struct ztc_head);
    ztc_newn = 0;
    for (int i = 0; i < ZP_N; i++) {
        int w, h;
        char rel[48];
        snprintf(rel, sizeof rel, "%s%s.png", t->x2 && i >= ZP_BUTTON ? "2x/" : "", zt_partname[i]);
        theme_file(t, rel, path, sizeof path);
        if (!t->part[i].w)
            continue;
        int id = part_upload(i, path, zt_partname[i], &w, &h);
        if (id <= 0) {
            t->part[i].w = t->part[i].h = 0;    /* (missing or broken: the colours; a size line not trusted) */
            continue;
        }
        t->part[i].w = (unsigned short)w;       /* (the picture's own size wins over the theme file's line) */
        t->part[i].h = (unsigned short)h;
        snprintf(nm, sizeof nm, "zt/%s", zt_partname[i]);
        int nr;
        TP(3, nr = dpy_image_name(id, nm));
        if (nr < 0) {
            dpy_image_free(id);
            continue;
        }
        now[i] = (u16)id;
        t->part[i].id = (unsigned short)id;
    }
    snprintf(path, sizeof path, "%s/icons", t->dir);
    int ownic = !strcmp(path, t->idir); /* (the pack holds the theme's own icons, not another theme's) */
    for (int i = 0; i < 2 * ZI_N && t->idir[0]; i++) {    /* the icons, 16 and 32 (32 and 64 pixels at 2x) */
        int w, h, sz = i & 1 ? 32 : 16, id;
        snprintf(nm, sizeof nm, "icons/%d/%s", sz, zt_iconname[i / 2]);
        snprintf(path, sizeof path, "%s/%d/%s.png", t->idir, sz * (t->x2 ? 2 : 1), zt_iconname[i / 2]);
        if ((id = part_upload(ZTC_ICON + i, path, ownic ? nm : 0, &w, &h)) <= 0)
            continue;                   /* (missing or broken: no icon of this name) */
        snprintf(nm, sizeof nm, "icon/%d/%s", sz, zt_iconname[i / 2]);
        if (dpy_image_name(id, nm) < 0) {
            dpy_image_free(id);
            continue;
        }
        now[ZP_N + i] = (u16)id;
    }
    /* D122 (docs/d122-workbench-themes.md 3.3): the iconify, depth and size gadgets, only where the theme has them
     * (a theme without: nine names looked up in its pack, or nine failed opens, at a publish) */
    int xw[NXG];
    for (int i = 0; i < NXG; i++) {
        int w, h, id;
        char rel[24];
        xw[i] = 0;
        snprintf(rel, sizeof rel, "%s.png", xgpart[i]);
        theme_file(t, rel, path, sizeof path);
        if ((id = part_upload(ZTC_XG + i, path, xgpart[i], &w, &h)) <= 0)
            continue;
        pub_name(PUB_XG + i, nm);
        if (dpy_image_name(id, nm) < 0) {
            dpy_image_free(id);
            continue;
        }
        now[PUB_XG + i] = (u16)id;
        xw[i] = w;
    }
    for (int i = 0; i < NPUB; i++)      /* a part or an icon the new theme lacks: its old name goes */
        if (!now[i] && pub[i]) {
            pub_name(i, nm);
            if (i < ZP_N)
                t->part[i].id = 0;
            dpy_image_name(0, nm);
        }
    bg_publish();                       /* (D112 step 7: nothing made while no background line names a picture) */
    /* every picture decoded before the frames change (D70 stage 8): after DPY_WM_STYLE2 the server holds the screen
     * until the programs have drawn, the session's own desktop included, which it draws when this returns */
    int w, h, pw = 0, ph = 0, ww[2] = { 0, 0 }, wh[2] = { 0, 0 };
    unsigned *wpx[2];                   /* (the session's only when the frames are taken) */
    theme_file(t, t->x2 ? "2x/pointer.png" : "pointer.png", path, sizeof path);
    int pid = part_upload(ZTC_PTR, path, "pointer", &pw, &ph);
    for (int k = 0; k < 2; k++) {       /* the wallpaper's tile and art, for the session (desk.c) */
        wpx[k] = 0;
        const char *f = k ? t->wallart : t->wallkind == 2 ? t->walltile : "";
        if (!*f)
            continue;
        theme_file(t, f, path, sizeof path);
        char pn[32];                    /* (its name in the pack: the file's without ".png") */
        int fl = (int)strlen(f);
        snprintf(pn, sizeof pn, "%.*s", fl > 4 && !strcmp(f + fl - 4, ".png") ? fl - 4 : fl, f);
        unsigned *px = pk_buf ? pk_px(pn, &w, &h) : 0;
        const unsigned *c = px ? 0 : ztc_find(ZTC_WALL + k, &w, &h);
        if (c && (px = malloc((u32)w * (u32)h * 4)))
            memcpy(px, c, (u32)w * (u32)h * 4);
        else if (!px && !c && zt_png_argb(path, &px, &w, &h) == 0)
            ztc_add(ZTC_WALL + k, px, w, h);
        wpx[k] = px;
        ww[k] = w;
        wh[k] = h;
    }
    static unsigned p8tab[DPY_PAL8MAX];
    int p8lim, p8cnt = pal8_read(t, p8tab, &p8lim);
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
    s2.flags = (unsigned short)((t->centre ? DS2_CENTRE : 0) | (xg_textbg ? DS2_TEXTBG : 0) | (xg_tab ? DS2_TAB : 0));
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
    s2.shadow[0] = t->noshadow ? 0 : t->part[ZP_SHADOW_I].id;  /* (D70 stage 12: the user's "shadows no") */
    s2.shadow[1] = t->noshadow ? 0 : t->part[ZP_SHADOW_A].id;
    memcpy(s2.sins, t->part[ZP_SHADOW_A].ins, 4);
    for (int i = 0; i < 4; i++)
        s2.sext[i] = (u8)(t->shadow[i] * m);
    for (int i = 0; i < 9; i++)
        s2.gad[i] = t->part[ZP_GAD + i].id;
    for (int i = 0; i < NXG; i++)
        s2.gad2[i] = now[PUB_XG + i];   /* (D122: iconify, depth, front, back, size) */
    for (int i = 0; i < 3; i++)
        s2.gadx[i] = (u8)(t->gadx[i] >= 128 ? 128 + (t->gadx[i] - 128) * m : t->gadx[i] * m);
    for (int i = 0; i < 4; i++)
        s2.gadx2[i] = now[PUB_XG + 3 * i] ? xg_x[i] : 0;
    gadgets_side(t, &s2, xw);
    gadgets_lay(t, &s2, xw);
    memcpy(t->gadx, s2.gadx, 3);        /* (as published: ztgallery says them) */
    /* the title's font: the table's, held by this program for as long as it is the manager */
    static int tfont, mfont;
    struct dpyfont fi;
    int f = dpy_fontload(t->font[ZF_TITLE].name, (t->font[ZF_TITLE].size * 2 + t->q / 2) / t->q, DPYFN_SMOOTH, &fi);
    s2.font = (unsigned short)(f > 0 ? f : DPYF_UI);
    /* panel-menus window (docs/d122-workbench-themes.md 3.9): a row of the menus' titles in every frame, a menu row's
     * height in the normal text's font (the kit's own is only read at DPYS_THEME: this one is asked for here) */
    int mf = 0;
    if (pmspec == 2) {
        int un = t->unit > 0 ? t->unit : 4;
        mf = dpy_fontload(t->font[ZF_UI].name, (t->font[ZF_UI].size * 2 + t->q / 2) / t->q, DPYFN_SMOOTH, &fi);
        s2.mfont = (unsigned short)(mf > 0 ? mf : DPYF_UI);
        int mh = (mf > 0 ? fi.height : 8) + un + 2;
        s2.mrow = (u8)(mh > 64 ? 64 : mh);
        s2.mpad = (u8)(un + un / 2);
        s2.mrgb[0] = t->col[ZC_WINDOW] & 0xFFFFFF;
        s2.mrgb[1] = t->col[ZC_TEXT] & 0xFFFFFF;
        s2.mrgb[2] = t->col[ZC_DIM] & 0xFFFFFF;
        s2.mrgb[3] = t->col[ZC_SELECT] & 0xFFFFFF;
        s2.mrgb[4] = t->col[ZC_SELECT_TEXT] & 0xFFFFFF;
    }
    s2.drag = 0;                        /* (the whole window: a card and the deep screen) */
    int r = dpy_style2(&s2);
    if (r >= 0) {                       /* (D112 step 11: kept for zt_theme_resend) */
        last_s2 = s2;
        have_s2 = 1;
    }
    if (r < 0) {                        /* refused: the new pictures go, the last theme's keep their names */
        for (int i = 0; i < NPUB; i++) {
            pub_name(i, nm);
            if (now[i])
                dpy_image_free(now[i]);
            if (pub[i])
                dpy_image_name(pub[i], nm);
        }
        wmfont_drop(f, tfont, mfont);
        if (mf != f)
            wmfont_drop(mf, tfont, mfont);
        if (pid > 0)
            dpy_image_free(pid);
        free(wpx[0]);
        free(wpx[1]);
        free(ztc_new);
        free(ztc_buf);
        ztc_new = ztc_buf = 0;
        pk_close();
        return r;
    }
    for (int k = 0; k < 2; k++) {
        free(zt_wall_px[k]);
        zt_wall_px[k] = wpx[k];
        zt_wall_w[k] = ww[k];
        zt_wall_h[k] = wh[k];
    }
    wmfont_drop(tfont, f, mf);
    if (mfont != tfont)
        wmfont_drop(mfont, f, mf);
    tfont = f > 0 ? f : 0;
    mfont = mf > 0 ? mf : 0;
    zt_wmfont[0] = tfont;
    zt_wmfont[1] = mfont;
    /* the 8-bit palette (after the frames: its push joins their redraw on an 8-bit card) */
    {
        dpy_call(DPY_WM_PAL8, (unsigned)p8tab, (unsigned)p8cnt, (unsigned)p8lim, 0);
    }
    if (ztc_new)
        ztc_write(t);
    free(ztc_buf);
    ztc_buf = 0;
    pk_close();
    if (pid > 0) {
        int hx = t->hotx * m, hy = t->hoty * m;
        dpy_pointer2(pid, hx < pw ? hx : 0, hy < ph ? hy : 0);
        dpy_image_free(pid);            /* (copied by the server) */
    }
    for (int i = 0; i < NPUB; i++)      /* the last theme's images: no longer named, freed */
        if (pub[i] && pub[i] != now[i])
            dpy_image_free(pub[i]);
    memcpy(pub, now, sizeof pub);
#ifdef ZT_PROFILE
    dprintf(1, "zt: publish prof read %u decode %u (memory %u) upload %u name %u sizes %u\n", tprof[0], tprof[1], tprof[5], tprof[2], tprof[3], tprof[4]);
    memset(tprof, 0, sizeof tprof);
#endif
    return r;
}
