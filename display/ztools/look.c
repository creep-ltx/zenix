/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-look: Zenith's look, set by the user (DESIGN D112, docs/d112-zenith-prefs.md 4.7; docs/man/zenith-look.txt).
 * The look's lines of ~/.config/zenith/settings (docs/man/zenith.txt) in one window: categories at the left (Text,
 * Spacing, Frames, Lists, Colours, Windows, Top bar, Themes), each category's rows at the right, a sample of the kit's
 * widgets below them. Every change is written at once and the session told (SIGHUP): every running program, this one
 * too, draws in the new look. Undo puts back the file as the window found it; Defaults removes the look's lines.
 * `zenith-look PROGRAM` sets one program's own lines (`@PROGRAM key value`); the rows only the session draws (the
 * title bars, the top bar) are hidden then. Made of the kit's classes only (D112 10, step I). */
#include "zx.h"
#include "../zt/tscope.h"          /* (D123: which look lines belong to a theme) */
#include <stdarg.h>

static const char USAGE[] = "usage: zenith-look [-v] [-at X Y] [-size W H] [PROGRAM]\n"
                            "       zenith-look -K\n";
#define ME "zenith-look"

/* ================================================================ the rows */
enum { C_TEXT, C_SPACING, C_FRAMES, C_LISTS, C_COLOURS, C_BACK, C_PROGRAMS, C_WINDOWS, C_BAR, C_THEMES, C_N };
static const char *const catname[C_N] = { "Text", "Spacing", "Frames", "Lists", "Colours", "Backgrounds", "Programs",
                                          "Windows", "Top bar",
                                          "Themes" };
enum { K_SEG, K_NUM, K_FONT, K_GAD };     /* (K_GAD, D122: one gadget's side in the window-gadgets line) */
struct row {
    u8 cat, kind, global;               /* global: the session's (hidden for one program) */
    const char *label, *key;
    const char *const *ch;              /* K_SEG: the choices' labels; the first is the default (no line) */
    const char *const *val;             /* their values (val[0] unused) */
    u8 nch;
    const char *hint;                   /* K_NUM, K_FONT: what an empty field means */
};
static const char *const st_btn[] = { "Theme's", "Flat", "Line", "Plain" }, *const v_btn[] = { 0, "flat", "line", "plain" };
static const char *const st_frm[] = { "Theme's", "Flat", "Line", "None" }, *const v_frm[] = { 0, "flat", "line", "none" };
static const char *const st_sb[] = { "Theme's", "Flat", "Thin" }, *const v_sb[] = { 0, "flat", "thin" };
static const char *const st_sp[] = { "Normal", "-2", "-1", "+1", "+2", "+3", "+4" },
                  *const v_sp[] = { 0, "-2", "-1", "1", "2", "3", "4" };
static const char *const st_rs[] = { "0", "1", "2", "3", "4", "6", "8" }, *const v_rs[] = { 0, "1", "2", "3", "4", "6", "8" };
static const char *const st_pp[] = { "Top", "Bottom" }, *const v_pp[] = { 0, "bottom" };
static const char *const st_pb[] = { "Fit", "Fixed" }, *const v_pb[] = { 0, "fixed" };
static const char *const st_ls[] = { "No", "Yes" }, *const v_ls[] = { 0, "yes" };
static const char *const st_ta[] = { "Theme's", "Centre", "Left" }, *const v_ta[] = { 0, "centre", "left" };
static const char *const st_gs[] = { "Theme's", "Right", "Left" }, *const v_gs[] = { 0, "right", "left" };
static const char *const st_gd[] = { "Theme's", "Left", "Right", "Off" };      /* (D122: a gadget's side) */
static const char *const st_yn[] = { "Theme's", "Yes", "No" }, *const v_yn[] = { 0, "yes", "no" };
static const char *const st_pm[] = { "Always", "While held", "In the window" }, *const v_pm[] = { 0, "held", "window" };
static const struct row rows[] = {
    { C_TEXT, K_FONT, 0, "Normal text", "font-ui", 0, 0, 0, "the theme's (NAME SIZE)" },
    { C_TEXT, K_FONT, 0, "Fixed width", "font-mono", 0, 0, 0, "the theme's (NAME SIZE)" },
    { C_TEXT, K_FONT, 0, "Buttons", "font-bold", 0, 0, 0, "the theme's (NAME [SIZE])" },
    { C_TEXT, K_FONT, 0, "Titles", "font-title", 0, 0, 0, "the theme's (NAME [SIZE])" },
    { C_TEXT, K_FONT, 0, "Headings", "font-head", 0, 0, 0, "the theme's (NAME [SIZE])" },
    { C_TEXT, K_FONT, 0, "Small print", "font-small", 0, 0, 0, "the theme's (NAME [SIZE])" },
    { C_SPACING, K_SEG, 0, "Spacing", "spacing", st_sp, v_sp, 7, 0 },
    { C_SPACING, K_NUM, 0, "Window margin", "window-margin", 0, 0, 0, "auto (0-16 pixels)" },
    { C_SPACING, K_NUM, 0, "Group gap", "group-gap", 0, 0, 0, "auto (0-16 pixels)" },
    { C_FRAMES, K_SEG, 0, "Buttons", "button-style", st_btn, v_btn, 4, 0 },
    { C_FRAMES, K_SEG, 0, "Fields", "frame-field", st_frm, v_frm, 4, 0 },
    { C_FRAMES, K_SEG, 0, "Lists", "frame-list", st_frm, v_frm, 4, 0 },
    { C_FRAMES, K_SEG, 0, "Groups", "frame-group", st_frm, v_frm, 4, 0 },
    { C_FRAMES, K_SEG, 0, "Sliders", "slider-style", st_btn, v_btn, 3, 0 },
    { C_FRAMES, K_SEG, 0, "Menus", "menu-style", st_btn, v_btn, 3, 0 },
    { C_FRAMES, K_SEG, 0, "Tabs", "tab-style", st_btn, v_btn, 3, 0 },
    { C_LISTS, K_SEG, 0, "Row spacing", "row-spacing", st_rs, v_rs, 7, 0 },
    { C_LISTS, K_NUM, 0, "Scroll bar", "scrollbar", 0, 0, 0, "auto (6-32 pixels)" },
    { C_LISTS, K_SEG, 0, "Scroll bars", "scrollbar-style", st_sb, v_sb, 3, 0 },
    { C_LISTS, K_SEG, 0, "Stripes", "list-stripes", st_ls, v_ls, 2, 0 },
    { C_LISTS, K_SEG, 0, "Arrows", "scroll-arrows", st_yn, v_yn, 3, 0 },          /* (D122) */
    { C_BACK, K_FONT, 0, "Windows", "background-window", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 0, "Groups", "background-group", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 0, "Buttons", "background-button", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 0, "Lists", "background-list", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 0, "Fields", "background-field", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 1, "Top bar", "background-panel", 0, 0, 0, 0 },
    { C_BACK, K_FONT, 1, "Menus", "background-menu", 0, 0, 0, 0 },
    { C_WINDOWS, K_NUM, 1, "Title bar", "title-height", 0, 0, 0, "auto (10-64 pixels)" },
    { C_WINDOWS, K_SEG, 1, "Title", "title-align", st_ta, v_ta, 3, 0 },
    { C_WINDOWS, K_SEG, 1, "Gadgets", "gadgets", st_gs, v_gs, 3, 0 },
    { C_WINDOWS, K_GAD, 1, "Close", "close", st_gd, 0, 4, 0 },     /* (D122: the gadget editor) */
    { C_WINDOWS, K_GAD, 1, "Iconify", "iconify", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_GAD, 1, "Minimise", "min", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_GAD, 1, "Zoom", "zoom", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_GAD, 1, "Depth", "depth", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_GAD, 1, "To front", "front", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_GAD, 1, "To back", "back", st_gd, 0, 4, 0 },
    { C_WINDOWS, K_FONT, 1, "Order", "window-gadgets", 0, 0, 0, "the theme's (close|iconify,zoom,depth)" },
    { C_BAR, K_NUM, 1, "Height", "panel-height", 0, 0, 0, "auto (10-64 pixels)" },
    { C_BAR, K_SEG, 1, "Place", "panel-position", st_pp, v_pp, 2, 0 },
    { C_BAR, K_SEG, 1, "Buttons", "panel-buttons", st_pb, v_pb, 2, 0 },
    { C_BAR, K_NUM, 1, "Menu rows", "menu-row", 0, 0, 0, "auto (10-64 pixels)" },
    { C_BAR, K_SEG, 1, "Menus", "panel-menus", st_pm, v_pm, 3, 0 },               /* (D122: the Amiga's way; Windows') */
    { C_BAR, K_FONT, 1, "Title", "panel-title", 0, 0, 0, "Zenith (while the menus are hidden)" },
};
#define NROW (int)(sizeof rows / sizeof *rows)
#define colname zt_colname              /* (the kit's: docs/man/zenith.txt "colour-ROLE") */

/* ================================================================ the settings file */
static char prog[24];                   /* "" all programs, else the one whose @ lines are set */
static char *orig;                      /* the file as the window found it (Undo) */
static u32 origlen;
static int had;                         /* the file existed */
static int verbose, quit;
static char spath[160];
static void say(const char *fmt, ...)
{
    if (!verbose) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
static void key_of(const char *k, char *out, int cap)  /* "spacing", or "@zenith-edit spacing" */
{
    if (prog[0]) snprintf(out, (u32)cap, "@%s %s", prog, k);
    else snprintf(out, (u32)cap, "%s", k);
}
static int get1(const char *f, const char *key, char *out, int cap)     /* the value of key's last line -> 1 found */
{
    u32 kl = strlen(key);
    int found = 0;
    for (const char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        e = e ? e + 1 : l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (strncmp(l, key, kl) || (l[kl] != ' ' && l[kl] != '\t')) continue;
        const char *v = l + kl;
        while (*v == ' ' || *v == '\t') v++;
        int n = 0;
        while (v + n < e && v[n] != '\n' && v[n] != '#' && n < cap - 1) n++;
        while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t' || v[n - 1] == '\r')) n--;
        memcpy(out, v, (u32)n);
        out[n] = 0;
        found = 1;
    }
    return found;
}
/* the value of k's line -> 1 found. D123: a theme's line (zt_settings_lines files fonts, colours, backgrounds, frames
 * and title bars under the theme in use: "[NAME] KEY") is the theme in use's, else an older file's line without one */
static int get(const char *k, char *out, int cap)
{
    char key[64];
    char *f = zslurp(spath, 16384, 0);
    int found = 0;
    if (!prog[0] && ts_themed(k)) {
        snprintf(key, sizeof key, "[%s] %s", zt_th.name, k);
        found = get1(f, key, out, cap);
    }
    key_of(k, key, sizeof key);
    if (!found)
        found = get1(f, key, out, cap);
    free(f);
    return found;
}
static void hup(void)                   /* the session reads the settings again; every program follows */
{
    struct uproc pr;
    int n = 0;
    for (u32 i = 0; i < 128; i++)
        if (sys_procinfo(i, &pr) >= 0 && pr.pid && !strcmp(pr.name, "zenith") && sys_killsig((int)pr.pid, SIGHUP) == 0)
            n++;
    if (!n) zt_reload();                /* (no session: this window at least) */
}
static struct zt_w *bar, *stat_l;
static char stattext[160];
static void status(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(stattext, sizeof stattext, fmt, ap);
    va_end(ap);
    zt_settext(stat_l, stattext);
    say("%s", stattext);
}
static int set(const char *k, const char *v)    /* k's line written (v 0: removed) and every program told */
{
    char key[64], line[160];
    key_of(k, key, sizeof key);
    const char *kp = key, *lp = line;
    if (v) snprintf(line, sizeof line, "%s %s", key, v);
    int r = zt_settings_lines(&kp, 1, &lp, v ? 1 : 0);
    if (r < 0) {
        zt_info(bar, ZTI_ERROR, zwhy("the settings were not written"), 0, 0, 0);
        say("%s: %s", key, zwhy("not written"));
        return r;
    }
    say("set %s %s%s%s", key, v ? v : "(removed)", !prog[0] && ts_themed(k) ? ", the theme " : "",
        !prog[0] && ts_themed(k) ? zt_th.name : "");     /* (D123: filed under the theme in use) */
    status(v ? "%s %s" : "%s: the default", key, v);
    hup();
    return 0;
}

/* ================================================================ the window */
static struct zt_win *win;
static struct zt_w *cat_l, *page[C_N], *ctl[NROW], *col_t, *col_f, *th_l, *th_f, *for_l, *pg_l, *rowbox[NROW];
static char fortext[64];
static char fbuf[NROW][48], colbuf[16], thname[24];
static int ccat;
static const char *cat_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < C_N ? catname[i] : 0; }
static void show_cat(int c)
{
    for (int i = 0; i < C_N; i++)
        page[i]->flags = (u8)(i == c ? page[i]->flags & ~ZWF_HIDE : page[i]->flags | ZWF_HIDE);
    ccat = c;
    if (win) zt_relayout(win);
}
static void cat_changed(struct zt_w *w) { show_cat(w->value); }
static int row_of(struct zt_w *w) { for (int i = 0; i < NROW; i++) if (ctl[i] == w) return i; return -1; }
/* ---- D122 (docs/d122-workbench-themes.md 3.3): the gadget editor: each gadget's side over the window-gadgets line
 * ("close|iconify,zoom,depth": the left ones | the right ones, left to right); without a line, the theme's places ---- */
#define NG 7
static const char *const gname[NG] = { "close", "min", "zoom", "iconify", "depth", "front", "back" };
static int gad_of(const char *k) { for (int g = 0; g < NG; g++) if (!strcmp(k, gname[g])) return g; return -1; }
static int gads_parse(const char *v, int *ord, int *side)   /* -> how many (ord: gadgets left to right) */
{
    int n = 0, sd = 0;
    for (const char *q = v; *q && n < NG;) {
        if (*q == '|') { sd = 1; q++; continue; }
        if (*q == ',' || *q == ' ') { q++; continue; }
        int l = 0;
        while (q[l] && q[l] != ',' && q[l] != '|' && q[l] != ' ') l++;
        char nm[12];
        snprintf(nm, sizeof nm, "%.*s", l < 11 ? l : 11, q);
        int g = gad_of(nm);
        if (g >= 0) { ord[n] = g; side[n++] = sd; }
        q += l;
    }
    return n;
}
static int gads_theme(int *ord, int *side)  /* the theme's places ("gadget NAME left|right X"), left to right */
{
    char p[200];
    int n = 0, x[NG];
    for (int pass = 0; pass < 2 && !n; pass++) {        /* (its own lines, else its base's) */
        char *f;
        if (!pass) snprintf(p, sizeof p, "%s/theme", zt_th.dir);
        f = zslurp(p, 32768, 0);
        char base[24] = "";
        for (char *l = f, *e; l && *l; l = e) {
            e = strchr(l, '\n');
            if (e) *e++ = 0; else e = l + strlen(l);
            char *w[4];
            int c = 0;
            for (char *q = l; *q && c < 4;) {   /* (the line's first words) */
                while (*q == ' ' || *q == '\t') *q++ = 0;
                if (!*q || *q == '#') break;
                w[c++] = q;
                while (*q && *q != ' ' && *q != '\t') q++;
            }
            for (char *q = c ? w[c - 1] : l; *q; q++)
                if (*q == ' ' || *q == '\t' || *q == '\r') { *q = 0; break; }
            if (c == 4 && !strcmp(w[0], "gadget") && gad_of(w[1]) >= 0 && n < NG) {
                int r = !strcmp(w[2], "right"), v = atoi(w[3]), k = n++;
                while (k > 0 && (side[k - 1] > r || (side[k - 1] == r && (r ? x[k - 1] < v : x[k - 1] > v)))) {
                    ord[k] = ord[k - 1]; side[k] = side[k - 1]; x[k] = x[k - 1];
                    k--;
                }
                ord[k] = gad_of(w[1]); side[k] = r; x[k] = v;
            } else if (c >= 2 && !strcmp(w[0], "base") && strlen(w[1]) < sizeof base && !strchr(w[1], '/'))
                strcpy(base, w[1]);
        }
        free(f);
        if (!base[0]) break;
        snprintf(p, sizeof p, "/usr/share/themes/%s/theme", base);
        if (!pass && !n) {
            const char *h = getenv("HOME");
            char q[200];
            struct ustat st;
            snprintf(q, sizeof q, "%s/.local/share/zenith/themes/%s/theme", h ? h : "/nonexistent", base);
            if (sys_stat(q, &st) == 0) snprintf(p, sizeof p, "%s", q);
        }
    }
    return n;
}
static void gad_changed(int i, int c)
{
    int g = gad_of(rows[i].key), ord[NG + 1], side[NG + 1], n;
    char v[80];
    if (g < 0) return;
    if (c == 0) { set("window-gadgets", 0); return; }       /* (Theme's: every gadget at the theme's place) */
    n = get("window-gadgets", v, sizeof v) && strcmp(v, "theme") ? gads_parse(v, ord, side) : gads_theme(ord, side);
    for (int k = 0; k < n; k++)
        if (ord[k] == g) { memmove(ord + k, ord + k + 1, (u32)(n - k - 1) * sizeof *ord);
                           memmove(side + k, side + k + 1, (u32)(n - k - 1) * sizeof *side); n--; break; }
    if (c == 1 || c == 2) {             /* Left: after the left ones; Right: before the right ones (the inner end) */
        int k = 0;
        while (k < n && !side[k]) k++;
        memmove(ord + k + 1, ord + k, (u32)(n - k) * sizeof *ord);
        memmove(side + k + 1, side + k, (u32)(n - k) * sizeof *side);
        ord[k] = g;
        side[k] = c == 2;
        n++;
    }
    int o = 0, bar = 0;
    for (int k = 0; k < n; k++) {
        if (side[k] && !bar) { o += snprintf(v + o, sizeof v - (u32)o, "|"); bar = 1; }
        else if (k) o += snprintf(v + o, sizeof v - (u32)o, ",");
        o += snprintf(v + o, sizeof v - (u32)o, "%s", gname[ord[k]]);
    }
    if (!bar) snprintf(v + o, sizeof v - (u32)o, "|");
    set("window-gadgets", v);
}
static void rows_read(void);
static void seg_changed(struct zt_w *w)
{
    int i = row_of(w);
    if (i >= 0 && rows[i].kind == K_GAD) {
        gad_changed(i, w->value);
        rows_read();                    /* (the other gadgets' rows follow the line) */
        return;
    }
    if (i >= 0) set(rows[i].key, w->value > 0 && w->value < rows[i].nch ? rows[i].val[w->value] : 0);
}
static void field_entered(struct zt_w *w)
{
    int i = row_of(w);
    if (i < 0) return;
    char *v = fbuf[i];
    while (*v == ' ') v++;
    if (rows[i].kind == K_NUM && *v && strcmp(v, "auto") && (*v < '0' || *v > '9')) {
        zt_info(bar, ZTI_ERROR, "A number, or empty for the default", 0, 0, 0);
        return;
    }
    set(rows[i].key, *v && strcmp(v, "auto") ? v : 0);
}
static void rows_read(void)             /* every control from the file */
{
    char gv[80];
    int gord[NG + 1], gside[NG + 1], gn = get("window-gadgets", gv, sizeof gv) && strcmp(gv, "theme") ? gads_parse(gv, gord, gside) : -1;
    for (int i = 0; i < NROW; i++) {
        char v[48];
        if (rows[i].kind == K_GAD) {    /* (D122: Theme's without a line; else its side, or Off) */
            int c = gn < 0 ? 0 : 3, g = gad_of(rows[i].key);
            for (int k = 0; k < gn; k++) if (gord[k] == g) c = gside[k] ? 2 : 1;
            zt_set(ctl[i], c);
            continue;
        }
        int f = get(rows[i].key, v, sizeof v);
        if (rows[i].kind == K_SEG) {
            int c = 0;
            for (int k = 1; f && k < rows[i].nch; k++) if (!strcmp(v, rows[i].val[k])) c = k;
            zt_set(ctl[i], c);
        } else {
            snprintf(fbuf[i], sizeof fbuf[i], "%s", f ? v : "");
            ctl[i]->len = ctl[i]->cur = (unsigned short)strlen(fbuf[i]);
            ctl[i]->top = 0;
            zt_draw(ctl[i]);
        }
    }
    zt_draw(col_t);
}

/* ---- colours: a table of the 22 roles, a field for the chosen one's ---- */
static const struct zt_col ccols[] = { { "Role", 0, ZTC_NOSORT }, { "Colour", 30, ZTC_NOSORT } };
static const char *col_cell(struct zt_w *w, int r, int c)
{
    (void)w;
    static char b[48];
    if (r < 0 || r >= ZC_N) return 0;
    if (!c) return colname[r];
    char k[40];
    snprintf(k, sizeof k, "colour-%s", colname[r]);
    if (!get(k, b, sizeof b)) snprintf(b, sizeof b, "theme's (#%06X)", zt_th.col[r] & 0xFFFFFF);
    return b;
}
static void col_chosen(struct zt_w *w)
{
    if (w->value < 0) return;
    snprintf(colbuf, sizeof colbuf, "#%06X", zt_th.col[w->value] & 0xFFFFFF);
    col_f->len = col_f->cur = (unsigned short)strlen(colbuf);
    zt_draw(col_f);
}
static void col_set(struct zt_w *w)
{
    (void)w;
    int r = col_t->value;
    if (r < 0 || r >= ZC_N) { zt_info(bar, ZTI_INFO, "Choose a colour's role first", 0, 0, 0); return; }
    const char *s = colbuf[0] == '#' ? colbuf + 1 : colbuf;
    int n = 0;
    while ((s[n] >= '0' && s[n] <= '9') || (s[n] >= 'a' && s[n] <= 'f') || (s[n] >= 'A' && s[n] <= 'F')) n++;
    if (n != 6 || s[n]) { zt_info(bar, ZTI_ERROR, "A colour is #RRGGBB", 0, 0, 0); return; }
    char k[40], v[8];
    snprintf(k, sizeof k, "colour-%s", colname[r]);
    snprintf(v, sizeof v, "#%.6s", s);
    set(k, v);
    zt_draw(col_t);
}
static void col_theme(struct zt_w *w)
{
    (void)w;
    int r = col_t->value;
    if (r < 0 || r >= ZC_N) return;
    char k[40];
    snprintf(k, sizeof k, "colour-%s", colname[r]);
    set(k, 0);
    zt_draw(col_t);
}

/* ---- themes: the folders (the user's first), Use, Save as theme ---- */
#define NTH 32
static char thn[NTH][24];
static int nth;
static char thline[NTH][64];            /* (a row: the theme's name line, its folder, whose) */
static const char *th_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nth ? thline[i] : 0; }
static void themes_read(void)
{
    const char *h = getenv("HOME");
    char dirs[3][120];
    snprintf(dirs[0], sizeof dirs[0], "%s/.local/share/zenith/themes", h ? h : "/nonexistent");
    snprintf(dirs[1], sizeof dirs[1], "%s/.config/zenith/themes", h ? h : "/nonexistent");
    strcpy(dirs[2], "/usr/share/themes");
    nth = 0;
    for (int d = 0; d < 3; d++) {
        char **names;
        int n = dir_list(dirs[d], &names);
        for (int i = 0; i < n && nth < NTH; i++) {
            char p[200];
            struct ustat st;
            int dup = 0;
            snprintf(p, sizeof p, "%s/%s/theme", dirs[d], names[i]);
            for (int k = 0; k < nth; k++) dup |= !strcmp(thn[k], names[i]);
            if (dup || names[i][0] == '.' || strlen(names[i]) >= 24 || sys_stat(p, &st) < 0) continue;
            char nm[32] = "", *f = zslurp(p, 32768, 0);
            for (char *l = f; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : 0)
                if (!strncmp(l, "name ", 5)) {          /* (its "name" line: Slate, Daylight) */
                    int k = 0;
                    for (const char *c = l + 5; k < 31 && *c && *c != '\n' && *c != '\r'; c++) nm[k++] = *c;
                    nm[k] = 0;
                    break;
                }
            free(f);
            snprintf(thline[nth], sizeof thline[0], "%s (%s%s)", nm[0] ? nm : names[i], names[i], d < 2 ? ", yours" : "");
            strcpy(thn[nth++], names[i]);
        }
        if (n >= 0) dir_free(names, n);
    }
    zt_setcount(th_l, nth);
}
static void th_use(struct zt_w *w)
{
    (void)w;
    int i = th_l->value;
    if (i < 0 || i >= nth) { zt_info(bar, ZTI_INFO, "Choose a theme first", 0, 0, 0); return; }
    if (zt_settings_set(thn[i]) < 0) { zt_info(bar, ZTI_ERROR, zwhy("the settings were not written"), 0, 0, 0); return; }
    say("theme %s", thn[i]);
    status("The theme %s", thn[i]);
    hup();
}
/* D122 (docs/d122-workbench-themes.md 3.3): the theme in use's "suggest LINE" lines: shown, written on a click (a theme
 * never sets behaviour itself) */
static struct zt_w *sug_l;
static char sugtext[160];
#define NSUG 8
static char sug[NSUG][64];
static int nsug;
static void sugg_read(void)
{
    char p[200];
    snprintf(p, sizeof p, "%s/theme", zt_th.dir);
    char *f = zslurp(p, 32768, 0);
    nsug = 0;
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (strncmp(l, "suggest ", 8) || nsug >= NSUG) continue;
        const char *v = l + 8;
        while (*v == ' ') v++;
        int n = (int)strlen(v);
        while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\r')) n--;
        if (n > 0 && n < (int)sizeof sug[0] && strchr(v, ' ') && *v != '@') snprintf(sug[nsug++], sizeof sug[0], "%.*s", n, v);
    }
    free(f);
    int o = snprintf(sugtext, sizeof sugtext, nsug ? "%s suggests:" : "%s suggests nothing.", zt_th.title);
    for (int i = 0; i < nsug && o < (int)sizeof sugtext - 1; i++)
        o += snprintf(sugtext + o, sizeof sugtext - (u32)o, "%s %s", i ? "," : "", sug[i]);
    if (sug_l) zt_settext(sug_l, sugtext);
}
static void sugg_use(struct zt_w *w)
{
    (void)w;
    for (int i = 0; i < nsug; i++) {
        char key[40], *sp = strchr(sug[i], ' ');
        snprintf(key, sizeof key, "%.*s", (int)(sp - sug[i]) < 39 ? (int)(sp - sug[i]) : 39, sug[i]);
        const char *kp = key, *lp = sug[i];
        if (zt_settings_lines(&kp, 1, &lp, 1) < 0) {
            zt_info(bar, ZTI_ERROR, zwhy("the settings were not written"), 0, 0, 0);
            return;
        }
        say("set %s", sug[i]);
    }
    status(nsug ? "The theme's suggestions are set" : "The theme suggests nothing");
    if (nsug) hup();
    rows_read();
}
static const char *const lookkey[] = { "font-", "colour-", "background-", "spacing", "row-spacing", "scrollbar",
                                       "scrollbar-style", "window-margin", "group-gap", "button-style", "frame-",
                                       "slider-style", "menu-style", "tab-style", "list-stripes", "title-height",
                                       "title-align", "gadgets", "window-gadgets", "scroll-arrows", 0 };
static int look_key(const char *l)      /* a look line a theme may carry (not the top bar's: the session's own) */
{
    for (int i = 0; lookkey[i]; i++) {
        u32 n = strlen(lookkey[i]);
        if (!strncmp(l, lookkey[i], n) && (lookkey[i][n - 1] == '-' || l[n] == ' ' || l[n] == '\t')) return 1;
    }
    return 0;
}
static void th_save(struct zt_w *w)     /* the look now as a theme of its own over the theme in use */
{
    (void)w;
    const char *n = thname;
    int ok = *n && strlen(n) < 24;
    for (const char *c = n; *c; c++) ok &= (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_';
    if (!ok) { zt_info(bar, ZTI_ERROR, "A theme's name: small letters, digits, - and _", 0, 0, 0); return; }
    const char *h = getenv("HOME");
    if (!h || strlen(h) > 100) return;
    char d[200], p[220], cur[24] = "daylight";
    snprintf(d, sizeof d, "%s/.local", h); sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.local/share", h); sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.local/share/zenith", h); sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.local/share/zenith/themes", h); sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.local/share/zenith/themes/%s", h, n); sys_mkdir(d);
    zt_settings(cur);
    if (!strcmp(cur, n)) { zt_info(bar, ZTI_ERROR, "That is the theme in use: give the new one another name", 0, 0, 0); return; }
    char *f = zslurp(spath, 16384, 0), *o = malloc(16384 + 200);
    if (!o) { free(f); return; }
    int k = snprintf(o, 200, "# a Zenith theme made by zenith-look (docs/zenith-themes.md)\nformat 2\nname %s\nbase %s\n", n, cur);
    for (char *l = f, *e; l && *l; l = e) {     /* the global look lines (a program's own @ lines stay its own) */
        e = strchr(l, '\n');
        u32 len = e ? (u32)(e - l) : (u32)strlen(l);
        e = e ? e + 1 : l + len;
        const char *sn, *sr;            /* (D123: the theme in use's own lines without their "[NAME]", no other's) */
        int sl = ts_scope(l, &sn, &sr);
        if (sl) {
            if ((u32)sl != strlen(cur) || strncmp(sn, cur, (u32)sl)) continue;
            len -= (u32)(sr - l);
            l = (char *)sr;
        } else if (ts_themed(l) && ts_has(f, cur, l))
            continue;                   /* (an older line the theme's own replaces) */
        if (look_key(l) && k + (int)len + 2 < 16384 + 200) { memcpy(o + k, l, len); k += (int)len; o[k++] = '\n'; }
    }
    free(f);
    snprintf(p, sizeof p, "%s/theme", d);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC), r = fd < 0 ? fd : sys_write(fd, o, (u32)k);
    if (fd >= 0) sys_close(fd);
    free(o);
    if (r != k) { zt_info(bar, ZTI_ERROR, zwhy("the theme was not written"), 0, 0, 0); return; }
    say("saved the theme %s over %s (%d bytes)", n, cur, k);
    status("Saved as the theme %s (over %s)", n, cur);
    themes_read();
}

/* ---- programs: the launcher's and those with lines of their own; one chosen, the window sets its look ---- */
#define NPG 48
static char pgn[NPG][24], pgline[NPG][48];
static int npg;
static int pg_add(const char *n, int own)
{
    for (int i = 0; i < npg; i++)
        if (!strcmp(pgn[i], n)) { if (own) snprintf(pgline[i], sizeof pgline[i], "%s (a look of its own)", n); return i; }
    if (npg == NPG || !*n || strlen(n) >= sizeof pgn[0]) return -1;
    strcpy(pgn[npg], n);
    snprintf(pgline[npg], sizeof pgline[0], own ? "%s (a look of its own)" : "%s", n);
    return npg++;
}
static const char *pg_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < npg ? pgline[i] : 0; }
static void programs_read(void)
{
    char *f = zslurp(spath, 16384, 0);
    npg = 0;
    for (char *l = f, *e; l && *l; l = e) {     /* (the settings' "@NAME" lines first: those have a look of their own) */
        e = strchr(l, '\n');
        e = e ? e + 1 : l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (*l != '@') continue;
        char n[24];
        int k = 0;
        for (l++; k < 23 && l < e && *l > ' '; l++) n[k++] = *l;
        n[k] = 0;
        pg_add(n, 1);
    }
    free(f);
    char **names;
    int n = dir_list("/usr/share/zenith/apps", &names);
    for (int i = 0; i < n; i++) {       /* (the launcher's programs: each .app file's exec line) */
        char p[200], *a;
        snprintf(p, sizeof p, "/usr/share/zenith/apps/%s", names[i]);
        if (!(a = zslurp(p, 4096, 0))) continue;
        for (char *l = a; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : 0)
            if (!strncmp(l, "exec ", 5)) {
                char x[24];
                int k = 0;
                for (const char *c = l + 5; k < 23 && *c > ' '; c++) x[k++] = *c;
                x[k] = 0;
                pg_add(x, 0);
            }
        free(a);
    }
    if (n >= 0) dir_free(names, n);
    zt_setcount(pg_l, npg);
}
static void rows_read(void);
static void set_for(const char *p)      /* the window for every program (p "") or for one */
{
    snprintf(prog, sizeof prog, "%s", p);
    zt_look_as(prog[0] ? prog : 0);
    snprintf(fortext, sizeof fortext, "For: %s", prog[0] ? prog : "All programs");
    zt_settext(for_l, fortext);
    for (int i = 0; i < NROW; i++)
        if (rows[i].global)
            rowbox[i]->flags = (u8)(prog[0] ? rowbox[i]->flags | ZWF_HIDE : rowbox[i]->flags & ~ZWF_HIDE);
    zt_setcount(cat_l, prog[0] ? C_PROGRAMS + 1 : C_N);
    zt_relayout(win);
    rows_read();
    say("for %s", prog[0] ? prog : "all programs");
    status(prog[0] ? "Only %s's own lines" : "Applied to every program at once", prog);
}
static void pg_choose(struct zt_w *w)
{
    (void)w;
    if (pg_l->value < 0 || pg_l->value >= npg) { zt_info(bar, ZTI_INFO, "Choose a program first", 0, 0, 0); return; }
    set_for(pgn[pg_l->value]);
}
static void pg_all(struct zt_w *w) { (void)w; set_for(""); }

/* ---- Undo, Defaults ---- */
static void undo(struct zt_w *w)
{
    (void)w;
    if (!had) sys_unlink(spath);
    else {
        char tmp[170];
        snprintf(tmp, sizeof tmp, "%s.new", spath);
        int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC), r = fd < 0 ? fd : sys_write(fd, orig, origlen);
        if (fd >= 0) sys_close(fd);
        if (r != (int)origlen || sys_rename(tmp, spath) < 0) {
            sys_unlink(tmp);
            zt_info(bar, ZTI_ERROR, zwhy("the settings were not written"), 0, 0, 0);
            return;
        }
    }
    say("undo: the settings as they were (%u bytes)", had ? origlen : 0);
    status("The settings as they were");
    hup();
    rows_read();
}
static void defaults(struct zt_w *w)    /* every look line of these rows (and the colours) removed */
{
    (void)w;
    char keys[NROW + ZC_N][64];
    const char *kp[NROW + ZC_N];
    int n = 0;
    for (int i = 0; i < NROW; i++)
        if (!(prog[0] && rows[i].global) && rows[i].kind != K_GAD) {     /* (D122: the gadgets are the Order row's line) */
            key_of(rows[i].key, keys[n], 64);
            kp[n] = keys[n];
            n++;
        }
    for (int i = 0; i < ZC_N; i++) {
        char k[40];
        snprintf(k, sizeof k, "colour-%s", colname[i]);
        key_of(k, keys[n], 64);
        kp[n] = keys[n];
        n++;
    }
    if (zt_settings_lines(kp, n, 0, 0) < 0) { zt_info(bar, ZTI_ERROR, zwhy("the settings were not written"), 0, 0, 0); return; }
    say("defaults: %d keys removed%s%s", n, prog[0] ? " for " : "", prog);
    status(prog[0] ? "%s follows the look of every program again" : "The theme's look again", prog);
    hup();
    rows_read();
}

/* ---- keys ---- */
enum { A_NONE, A_UNDO, A_DEFAULTS, A_NEXT, A_PREV, A_HELP, A_QUIT, A_N };
static const char *const actname[A_N] = { "none", "undo", "defaults", "next", "previous", "help", "quit" };
static const char kdefaults[] =
    "# zenith-look's keys (docs/man/zenith-look.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<C-z> undo\n<C-d> defaults\n<C-PageDown> next\n<C-PageUp> previous\n<F1> help\n<Help> help\n"
    "<C-q> quit\n<C-w> quit\n<Esc> quit\n";
static struct kbind binds[24];
static struct keyset K = { actname, A_N, binds, 0, 24, "" };
static void act(int a)
{
    switch (a) {
    case A_UNDO: undo(0); break;
    case A_DEFAULTS: defaults(0); break;
    case A_NEXT: case A_PREV: {
        int c = ccat;
        do c = (c + (a == A_NEXT ? 1 : C_N - 1)) % C_N; while (prog[0] && c > C_PROGRAMS);
        zt_set(cat_l, c);
        show_cat(c);
        break;
    }
    case A_HELP:
        zt_info(bar, ZTI_INFO, "A change counts at once. Ctrl+Z undoes all, Ctrl+D the defaults, Ctrl+PageDown the next page", 0, 0, 0);
        zt_info_timeout(bar, 1200);
        break;
    case A_QUIT: quit = 1; break;
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id) return 0;
    int k = keys_code(e);
    if (!k || win->focus == bar) return 0;
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    return 0;
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static char seen_theme[24];             /* (D123: the theme the rows show; another one's lines on a switch) */
static void look_changed(void)
{
    sugg_read();
    say("the look now: text %d lines, %s, theme %s", zt_th.font[ZF_UI].size, prog[0] ? prog : "all", zt_th.name);
    if (strcmp(seen_theme, zt_th.name)) {
        snprintf(seen_theme, sizeof seen_theme, "%s", zt_th.name);
        rows_read();
    }
}
static void sample_pressed(struct zt_w *w) { (void)w; }
static const char *sample_item(struct zt_w *w, int i)
{
    (void)w;
    static const char *const s[3] = { "A row of a list", "Another row", "The third" };
    return i >= 0 && i < 3 ? s[i] : 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", kdefaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    if (a < argc) {
        const char *p = argv[a];
        int ok = *p && strlen(p) < sizeof prog;
        for (const char *c = p; *c; c++) ok &= *c > ' ' && *c != '@' && *c != '/' && *c != '#';
        if (!ok) { dprintf(2, "%s: %s: %s\n", ME, p, zwhy("not a program's name")); return 2; }
        strcpy(prog, p);
    }
    const char *h = getenv("HOME");
    if (!h || strlen(h) > 120) { dprintf(2, "%s: %s\n", ME, zwhy("no home folder")); return 1; }
    snprintf(spath, sizeof spath, "%s/.config/zenith/settings", h);
    orig = zslurp(spath, 16384, &origlen);
    had = orig != 0;
    if (!orig && zerrno != ENOENT) { dprintf(2, "%s: %s: %s\n", ME, spath, zstrerror(-zerrno)); return 1; }
    u32 t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    if (prog[0]) zt_look_as(prog);      /* (the window and its sample in that program's look) */
    int u = zt_th.unit, sw = 150 * u, sh = 100 * u;
    zx_kit_app(ME, 0, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (keys_load(&K, kdefaults, sizeof kdefaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    snprintf(fortext, sizeof fortext, "For: %s", prog[0] ? prog : "All programs");
    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox()), *x;
    for_l = zt_add(head, zt_head(fortext));
    bar = zt_add(root, zt_infobar());
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    cat_l = zt_add(body, zt_list(prog[0] ? C_PROGRAMS + 1 : C_N, cat_item, cat_changed));
    cat_l->flags |= ZWF_FILL;
    cat_l->sw = (short)(28 * u);
    struct zt_w *right = zt_add(body, zt_vbox());
    right->flags |= ZWF_GROW | ZWF_FILL;
    for (int c = 0; c < C_N; c++) {
        page[c] = zt_add(right, zt_vbox());
        page[c]->flags |= ZWF_FILL | ZWF_HIDE;
    }
    for (int i = 0; i < NROW; i++) {
        struct zt_w *r = rowbox[i] = zt_add(page[rows[i].cat], zt_hbox());
        r->flags |= ZWF_FILL;
        x = zt_add(r, zt_label(rows[i].label));
        x->sw = (short)(30 * u);
        if (rows[i].kind == K_SEG || rows[i].kind == K_GAD)
            ctl[i] = zt_add(r, zt_segment(rows[i].ch, rows[i].nch, 0, seg_changed));
        else {
            ctl[i] = zt_add(r, zt_field(fbuf[i], sizeof fbuf[i], field_entered));
            ctl[i]->flags |= ZWF_GROW;
            if (rows[i].hint) {
                x = zt_add(r, zt_label(rows[i].hint));
                x->flags |= ZWF_SMALL | ZWF_DIM;
            }
        }
        if (prog[0] && rows[i].global) r->flags |= ZWF_HIDE;
    }
    x = zt_add(page[C_TEXT], zt_label("A font's name and its size in lines; Return sets it, empty: the theme's."));
    x->flags |= ZWF_SMALL | ZWF_DIM;
    x = zt_add(page[C_SPACING], zt_label("Every gap, margin and control follows the text size and the spacing."));
    x->flags |= ZWF_SMALL | ZWF_DIM;
    x = zt_add(page[C_BACK], zt_label("#RRGGBB, gradient #A #B [across], dither #A #B, pattern /FILE.png,"));
    x->flags |= ZWF_SMALL | ZWF_DIM;
    x = zt_add(page[C_BACK], zt_label("picture /FILE.png [fill|centre|tile]; Return sets it, empty: the theme's."));
    x->flags |= ZWF_SMALL | ZWF_DIM;
    col_t = zt_add(page[C_COLOURS], zt_table(ccols, 2, ZC_N, col_cell, 0));
    col_t->flags |= ZWF_GROW | ZWF_FILL;
    zt_rows(col_t, 4);
    col_t->fn = col_chosen;
    struct zt_w *cr = zt_add(page[C_COLOURS], zt_hbox());
    cr->flags |= ZWF_FILL;
    col_f = zt_add(cr, zt_field(colbuf, sizeof colbuf, col_set));
    col_f->flags |= ZWF_GROW;
    zt_add(cr, zt_button("Set", col_set));
    zt_add(cr, zt_button("Theme's", col_theme));
    pg_l = zt_add(page[C_PROGRAMS], zt_list(0, pg_item, pg_choose));
    pg_l->flags |= ZWF_GROW | ZWF_FILL;
    zt_rows(pg_l, 4);
    struct zt_w *pr = zt_add(page[C_PROGRAMS], zt_hbox());
    pr->flags |= ZWF_FILL;
    zt_add(pr, zt_button("Set its look", pg_choose));
    zt_add(pr, zt_button("All programs", pg_all));
    th_l = zt_add(page[C_THEMES], zt_list(0, th_item, 0));
    th_l->flags |= ZWF_GROW | ZWF_FILL;
    zt_rows(th_l, 4);
    struct zt_w *tr = zt_add(page[C_THEMES], zt_hbox());
    tr->flags |= ZWF_FILL;
    zt_add(tr, zt_button("Use", th_use));
    zt_add(tr, zt_space());
    th_f = zt_add(tr, zt_field(thname, sizeof thname, th_save));
    th_f->sw = (short)(40 * u);
    zt_add(tr, zt_button("Save as theme", th_save));
    struct zt_w *sr = zt_add(page[C_THEMES], zt_hbox());     /* (D122: the theme's suggestions) */
    sr->flags |= ZWF_FILL;
    sug_l = zt_add(sr, zt_label(sugtext));
    sug_l->flags |= ZWF_GROW | ZWF_SMALL;
    zt_add(sr, zt_button("Use its suggestions", sugg_use));
    x = zt_add(right, zt_space());
    struct zt_w *sample = zt_add(right, zt_group()), *s1 = zt_add(sample, zt_hbox());
    sample->flags |= ZWF_FILL;
    zt_add(s1, zt_button("Button", sample_pressed));
    x = zt_add(s1, zt_button("Default", sample_pressed));
    x->flags |= ZWF_DEFAULT;
    static char sbuf[32] = "A field";
    x = zt_add(s1, zt_field(sbuf, sizeof sbuf, 0));
    x->flags |= ZWF_GROW;
    zt_add(s1, zt_check("Check", 1, 0));
    x = zt_add(sample, zt_list(3, sample_item, 0));
    x->flags |= ZWF_FILL;
    zt_rows(x, 2);
    struct zt_w *st = zt_add(root, zt_hbox());
    st->flags |= ZWF_FILL;
    stat_l = zt_add(st, zt_label(prog[0] ? "Only this program's own lines." : "Applied to every program at once."));
    stat_l->flags |= ZWF_SMALL | ZWF_DIM | ZWF_GROW;
    zt_add(st, zt_button("Undo", undo));
    zt_add(st, zt_button("Defaults", defaults));
    show_cat(0);

    win = zt_window_at(prog[0] ? "Look of one program" : "Look", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->close = on_close;
    win->focus = cat_l;
    zt_event_hook = keyhook;
    zt_theme_hook = look_changed;
    snprintf(seen_theme, sizeof seen_theme, "%s", zt_th.name);
    themes_read();
    programs_read();
    rows_read();
    sugg_read();
    zt_step(0);
    say("shown in %u ms (%dx%d, %s)", (sys_hrtime() - t0) / 709u, win->w, win->h, prog[0] ? prog : "all programs");
    int lastcol = -1;
    while (!quit && zt_step(-1) > 0)
        if (col_t->value != lastcol) { lastcol = col_t->value; col_chosen(col_t); }   /* (a role chosen: its colour) */
    zx_size_save(ME, win->w, win->h);
    zt_end();
    free(orig);
    return 0;
}
