/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt, Zenith's widget kit (DESIGN D70 8, docs/d70-zenith.md 21; docs/d70-zenith.md 21.4): a small library over
 * libdisplay, linked into each Zenith program (static, --gc-sections: each program keeps what it uses). It reads the
 * theme (theme.c: one parser for the kit, the session and settings), finds the theme's pictures the window manager
 * named (DPY_IMAGE_FIND), lays widgets out on the theme's 4-pixel grid, draws them (smooth text, nine-part pictures)
 * and routes events (hover through EV_ENTER and motion, presses, keyboard focus, menus through DPY_MENU).
 *
 * A program builds a tree of widgets (boxes holding controls), opens a window on it and runs the loop:
 *
 *     struct zt_w *box = zt_vbox();
 *     zt_add(box, zt_label("Name"));
 *     zt_add(box, zt_field(buf, sizeof buf, 0));
 *     zt_add(box, zt_button("OK", ok))->flags |= ZWF_DEFAULT;
 *     zt_window("Hello", box, 0, 0);
 *     zt_run();
 *
 * Nothing is drawn by the program: the kit draws a widget when it changes and the window when the server asks
 * (EV_EXPOSE), each change one DPY_DRAW batch. On a server without Zenith's drawing (DPYCAP_SHARED) the kit draws
 * flat colours with the pens (the classic look). */
#pragma once
#include "../display.h"

/* ---- the theme (theme.c; the format: docs/d70-zenith.md 21.3) ---- */
enum {                                  /* colours by role */
    ZC_DESKTOP, ZC_WINDOW, ZC_TEXT, ZC_DIM, ZC_ACCENT, ZC_ACCENT_TEXT, ZC_SELECT, ZC_SELECT_TEXT, ZC_FIELD,
    ZC_FIELD_TEXT, ZC_BORDER, ZC_PANEL, ZC_PANEL_TEXT, ZC_TITLE_A, ZC_TITLE_I, ZC_TTEXT_A, ZC_TTEXT_I, ZC_DANGER,
    ZC_OK, ZC_WARN, ZC_SHADOW, ZC_GROUP, ZC_N
};
enum {                                  /* the parts (NAME.png in the theme's folder, named "zt/NAME" by the window manager) */
    ZP_FRAME_A, ZP_FRAME_I, ZP_SHADOW_A, ZP_SHADOW_I,
    ZP_GAD,                             /* 9: close, min, zoom x normal, hover, pressed */
    ZP_BUTTON = ZP_GAD + 9, ZP_BUTTON_H, ZP_BUTTON_P, ZP_BUTTON_D, ZP_DEF, ZP_DEF_H, ZP_DEF_P,
    ZP_FIELD, ZP_FIELD_D, ZP_FIELD_F, ZP_LIST, ZP_GROUP, ZP_MENU, ZP_FOCUS,
    ZP_CHECK0, ZP_CHECK0_H, ZP_CHECK1, ZP_CHECK1_H, ZP_RADIO0, ZP_RADIO0_H, ZP_RADIO1, ZP_RADIO1_H,
    ZP_TRACK, ZP_THUMB, ZP_THUMB_H, ZP_STRACK, ZP_SFILL, ZP_KNOB, ZP_KNOB_H, ZP_PTRACK, ZP_PFILL,
    ZP_TABBAR, ZP_TAB, ZP_TAB_H, ZP_TAB_A, ZP_ROWSEL, ZP_ROWHOV, ZP_MENUSEL, ZP_TOOLTIP, ZP_N
};
extern const char *const zt_partname[ZP_N];
enum {                                  /* the icons (icons/16/NAME.png, icons/32/NAME.png, icons/64/NAME.png in the theme's
                                         * icon folder; named "icon/16/NAME" and "icon/32/NAME" by the window manager) */
    ZI_HOME, ZI_FOLDER, ZI_FOLDER_OPEN, ZI_DISK, ZI_FLOPPY, ZI_CD, ZI_RAM, ZI_NETWORK, ZI_TRASH,
    ZI_FILE, ZI_TEXT, ZI_PICTURE, ZI_SOUND, ZI_MODULE, ZI_ARCHIVE, ZI_PROGRAM, ZI_SCRIPT, ZI_FONT, ZI_PACKAGE,
    ZI_CONFIG, ZI_DOCUMENT,
    ZI_TERMINAL, ZI_FILES, ZI_SETTINGS, ZI_SCREEN, ZI_MOUSE, ZI_EDITOR, ZI_VIEWER, ZI_PLAYER, ZI_SEARCH, ZI_ZENITH,
    ZI_INFO,
    ZI_CALCULATOR, ZI_MONITOR, ZI_CAMERA, ZI_SOFTWARE, ZI_HELP, ZI_MARKDOWN, ZI_ARCHIVER, ZI_PDF, ZI_CALENDAR,   /* D73 */
    ZI_MAIL,                            /* D77 */
    ZI_CHAT,                            /* D77 (zenith-irc) */
    ZI_N
};
extern const char *const zt_iconname[ZI_N];
struct zt_part {
    unsigned short id;                  /* the named image (0: missing, drawn from the colours) */
    unsigned short w, h;                /* its size (the PNG's) */
    unsigned char ins[4];               /* nine-part insets: left, top, right, bottom (scaled) */
    unsigned char out;                  /* drawn this much outside its control */
};
enum { ZF_UI, ZF_BOLD, ZF_TITLE, ZF_MONO, ZF_SMALL, ZF_HEAD,
       ZF_ITALIC,                       /* D72: the theme's font-italic (an older server: the UI font) */
       ZF_N };                          /* ZF_MONO is fixed width always (D72 3: a proportional one is replaced by Go Mono) */
struct zt_theme {
    char name[24];                      /* the folder's name ("daylight") */
    char title[24];                     /* its name to show ("Daylight") */
    char dir[112];                      /* its folder */
    unsigned col[ZC_N];                 /* 0x00RRGGBB */
    unsigned classic[16];               /* the 16 pens of classic programs */
    unsigned char dark, gamma;          /* gamma in tenths */
    unsigned char q, x2;                /* the scale in halves (2: 1x); the 2x pictures in use */
    short unit, control, pad, gap, row, radius, scrollbar;     /* pixels at the scale */
    unsigned char frame[4], tbar, corners[2], centre, tpad, gady;      /* the window frame (DPY_WM_STYLE2) */
    unsigned char gadx[3], shadow[4];
    struct { char name[24]; unsigned char size; } font[ZF_N];
    unsigned char hotx, hoty;           /* the pointer's hot spot */
    unsigned char wallkind;             /* 0 the desktop colour, 1 a gradient, 2 a tile */
    unsigned char nwall;                /* the gradient's colours (2-4, evenly from the top to the bottom) */
    unsigned wall[4];
    char walltile[32];
    char wallart[32];                   /* a picture over the bottom of the wallpaper, repeated across ("": none) */
    char idir[112];                     /* the icons' folder ("": none) */
    struct zt_part part[ZP_N];
    /* D70 stage 11: the terminal's (term-palette, term-cursor, term-select, term-font); the VGA's colours and the mono
     * font when the theme names none */
    unsigned term[16], tcursor, tselect;
    struct { char name[24]; unsigned char size; } tfont;
    unsigned acc0;                      /* D70 stage 12: the theme's own accent (col's may be the user's) */
    unsigned char noshadow;             /* the user's "shadows no" */
    /* D70 stage 13: the editor's colours (syntax-NAME, editor-line, editor-gutter; a theme without them: made from its
     * field, text and accent colours) */
    unsigned syn[11];
    /* (the end: frozen at this size, D74. Programs keep a struct zt_theme of their own, so it never grows again; the
     * kit's newer values are in zt_lk below. D108 step 2's margin, bar and status stood here under __zl_abi_6 and moved
     * to zt_lk with __zl_abi_7, docs/d112-zenith-prefs.md 5) */
};
/* D112 (docs/d112-zenith-prefs.md 5): the look in use, beside zt_th. Only the kit allocates it, so it grows at its end
 * (__zl_abi_N marks each growth); programs read it */
struct zt_look {
    /* D108 step 2 (docs/d108-ui-rework.md 4): heights from the UI font, for the hand-drawn programs too: a window's
     * inside to its first widget, a header/path/find/inline bar, a status line (pixels at the scale) */
    short margin, bar, status;
    short pad_;
    /* D112 step 1: a check of every look line the settings had when last read (zt_prefs_read, the theme's load), the
     * "@NAME" lines of every program included: the session publishes again when it changed */
    unsigned sum;
    /* D112 step 2 (docs/d112-zenith-prefs.md 4.1, 4.6): the session's panel, from the settings (global lines only):
     * its height and its menus' rows in lines at 1x (0: auto, the kit's control + 1 and row), its place (0 top,
     * 1 bottom), its window buttons (0 as wide as their titles, 1 all the widest) */
    short panel_h, menu_row;
    unsigned char panel_pos, panel_btn;
    unsigned char stripes;              /* D112 step 9: every second row of a list or a table a shade darker */
    unsigned char pad2_;
    /* D112 step 5: the frames' styles in use: button, field, list, group, scroll bar (ZTS_*) */
    unsigned char style[8];
    /* D112 step 7: a picture behind a class (ZTB_*): window, group, button, list, field, panel, menu (ZTBG_*); the
     * picture is the window manager's image "zt/bg-CLASS" */
    unsigned char bg[8];
    unsigned short bgsz[8][2];          /* (step 7) their pictures' sizes in pixels (0: none) */
    /* D112 step 11: a check of the global look lines the window manager's pictures and frames follow (title-height,
     * font-title, colour-*, background-*): when only the others changed, the session sends the style again without
     * making a picture (zt_theme_resend) */
    unsigned psum;
    /* D122 (__zl_abi_8; docs/d122-workbench-themes.md 3.4-3.5): the panel's menus (global: 0 their titles always
     * shown, 1 only while the right button is held, the Amiga's way) and its title meanwhile ("": the session's);
     * every kit scroll bar with two arrow buttons at its end (scroll-arrows) */
    unsigned char panel_menus, sarrows;
    char panel_title[32];
};
enum { ZTBG_WINDOW, ZTBG_GROUP, ZTBG_BUTTON, ZTBG_LIST, ZTBG_FIELD, ZTBG_PANEL, ZTBG_MENU, ZTBG_N };
enum { ZTB_NONE, ZTB_STRETCH, ZTB_TILE, ZTB_CENTRE };    /* (D112) how a class's background picture is laid */
/* D112 step 7: class cls's background picture over the area ox, oy, ow, oh of win, drawn where it meets x, y, w, h
 * -> 1 drawn, 0 none (fill the class's colour then) */
int zt_bg_draw(int win, int cls, int ox, int oy, int ow, int oh, int x, int y, int w, int h);
enum { ZTS_PICTURE, ZTS_FLAT, ZTS_LINE, ZTS_PLAIN, ZTS_NONE, ZTS_THIN };   /* (D112) a frame's style */
#define ZT_NSTYLE 8                     /* (button, field, list, group, scroll bar; step 9: slider, menu, tab) */
enum { ZS_KEYWORD, ZS_TYPE, ZS_COMMENT, ZS_STRING, ZS_NUMBER, ZS_PREPROC, ZS_SPECIAL, ZS_ADD, ZS_DELETE, ZS_LINE,
       ZS_GUTTER, ZS_N };
extern const char *const zt_synname[ZS_N];
/* the theme NAME (0: the user's setting, else "daylight") at the scale q, from ~/.config/zenith/themes/NAME/ or
 * /usr/share/themes/NAME/: its settings and its parts' sizes (no ids yet) -> 0, -errno (t holds the built-in
 * colours of Daylight then: the kit still runs) */
int zt_theme_read(struct zt_theme *t, const char *name, int q);
int zt_theme_find(struct zt_theme *t);  /* the parts' ids from the server (DPY_IMAGE_FIND) -> how many found */
/* the window manager's side (the session, the gallery): the parts decoded and named, the frames (DPY_WM_STYLE2),
 * the classic palette (DPY_WM_STYLE), the pointer (DPY_POINTER2); the previous theme's images freed after -> 0,
 * -errno. Frees nothing of t's on failure */
int zt_theme_publish(struct zt_theme *t);
int zt_png_upload(const char *path, int *w, int *h);
/* a wallpaper's tile: the PNG repeated to at least 128 x 128 (whole tiles, at most 256 a side) before its upload, so
 * a small tile is a few drawing orders a screen, not thousands (D70 stage 7) -> its id, -errno; its size in w, h */
int zt_tile_upload(const char *path, int *w, int *h);
/* a PNG decoded into premultiplied ARGB (malloc's: the caller frees it) -> 0, -errno; its size in *w, *h */
int zt_png_argb(const char *path, unsigned **px, int *w, int *h);
int zt_tile_px(const unsigned *px, int tw, int th, int *w, int *h);    /* zt_tile_upload's of pixels (kept) */
/* the wallpaper's tile [0] and art [1] as the last zt_theme_publish read them (premultiplied, 0: none; the
 * publisher's, kept until its next run) */
extern unsigned *zt_wall_px[2];
extern int zt_wall_w[2], zt_wall_h[2];
extern int zt_wmfont;                   /* the window manager's title font (theme.c), never freed by the kit */
int zt_font_held(int id);               /* the kit holds this font of the table */    /* a PNG as an IMG_ARGB image -> its id, -errno */
/* the user's settings (~/.config/zenith/settings, else /etc/zenith): "theme NAME", "scale 1|1.5|2"; the theme's name
 * into name (24 bytes) -> the scale in halves */
int zt_settings(char *name);
int zt_settings_set(const char *theme);         /* the user's theme from now on (written into the settings) */
/* D70 stage 12 (docs/d70-zenith.md 28.3): every setting of the file, as the kit and the session read it */
#define ZT_THEMES 0xFFFFFFFFu           /* accent: the theme's own */
#define ZT_NSTART 8
struct zt_prefs {
    char theme[24];
    int q;                              /* the scale in halves (2 1x, 3 1.5x, 4 2x); 0 automatic (zt_autoscale) */
    int drag;                           /* 2 auto, 1 outline, 0 whole */
    unsigned accent;                    /* 0x00RRGGBB, or ZT_THEMES */
    int shadows;                        /* 1 the theme's soft shadows, 0 none */
    int wallkind;                       /* 0 the theme's wallpaper, 1 a colour, 2 a picture */
    unsigned wallcol;
    char wallpath[128];
    int wallfit;                        /* 0 fill, 1 fit, 2 centre, 3 tile */
    struct { char name[24]; unsigned char size; } font[2];     /* ui, mono ("": the theme's); size in lines at 1x */
    int nstart;
    char start[ZT_NSTART][96];          /* programs the session starts (command lines, through /bin/sh -c) */
};
int zt_prefs_read(struct zt_prefs *p);  /* -> 0 the user's file, 1 the system's, -ENOENT none (the defaults) */
int zt_autoscale(int w);                /* the automatic scale in halves for a screen w pixels across */
/* the user's file: every line whose first word is one of key[0..nk) replaced by lines[0..nl), the others kept */
int zt_settings_lines(const char *const *key, int nk, const char *const *lines, int nl);

/* ---- widgets ---- */
enum {                                  /* zt_w.kind */
    ZW_VBOX, ZW_HBOX, ZW_GROUP, ZW_LABEL, ZW_HEAD, ZW_BUTTON, ZW_CHECK, ZW_RADIO, ZW_FIELD, ZW_LIST, ZW_SCROLL,
    ZW_SLIDER, ZW_PROGRESS, ZW_TABS, ZW_SEP, ZW_SPACE, ZW_GRID,
    ZW_TABLE, ZW_SEGMENT, ZW_INFOBAR, ZW_CANVAS,        /* D72 (ztw.c, docs/d72-zenith-kit.md 4) */
    ZW_SHEET                            /* D127 (ztsheet.c, docs/d127-office.md 5.4) */
};
#define ZWF_GROW    1                   /* takes a share of its box's spare room (along the box) */
#define ZWF_FILL    2                   /* as wide (vbox) or tall (hbox) as its box */
#define ZWF_DEFAULT 4                   /* the default button (accent; Return presses it) */
#define ZWF_OFF     8                   /* disabled */
#define ZWF_HIDE    16                  /* not shown, no room (a tab's page not chosen) */
#define ZWF_DIM     32                  /* a label in the dim colour */
#define ZWF_SMALL   64                  /* a label in the small font */
#define ZWF_RIGHT   128                 /* a label's text at its right (numbers) */
struct zt_win;
struct zt_w;
typedef void (*zt_cb)(struct zt_w *w);
struct zt_w {
    unsigned char kind, flags;
    unsigned char hot, down;            /* under the pointer; pressed (its part) */
    short x, y, w, h;                   /* placed, inside-relative */
    short mw, mh;                       /* wanted (measured), and at least what the program set */
    short sw, sh;                       /* the program's own least size (0: none) */
    const char *text;                   /* a label's, a button's text (kept: the program's) */
    int value, min, max;                /* check/radio 0/1, slider and progress, list's choice, tabs' page */
    int top;                            /* a list's first row shown, a field's first byte shown */
    struct zt_w *parent, *child, *next;
    struct zt_win *win;
    zt_cb fn;                           /* pressed, toggled, changed, chosen (Return in a list or a field) */
    void *user;
    char *buf;                          /* a field's text */
    unsigned short cap, len, cur;       /* its room, bytes, the cursor */
    unsigned char group;                /* radio buttons of one group */
    const char *(*item)(struct zt_w *w, int i);     /* a list's row i (0: none) */
    int count;                          /* its rows */
    const char *(*icon)(struct zt_w *w, int i);     /* a list's or a grid's icon of row i (an icon's name; 0: none) */
    /* D72 (ztw.c): the table, the segments, the inline bar, the canvas; a field's secret flag */
    const struct zt_col *cols;          /* a table's columns (the program's array of ncol) */
    short *cw;                          /* their widths in pixels (the kit's: set at the first layout, then dragged) */
    unsigned char ncol, sortcol, desc;  /* a table's columns; the sort column and order (desc 1: reversed) */
    unsigned char xflags;               /* ZWX_* */
    const char *(*cell)(struct zt_w *w, int row, int col);     /* a table's cell (0: empty) */
    void (*sort)(struct zt_w *w, int col, int desc);           /* a header clicked: the program reorders its rows */
    unsigned (*colour)(struct zt_w *w, int row, int col);      /* a cell's text colour 0x00RRGGBB (0: the theme's) */
    const char *const *labels;          /* a segment's pieces, an inline bar's buttons (count of them) */
    void (*paint)(struct zt_w *w, int x, int y, int ww, int hh);   /* a canvas: draw the part x, y, ww x hh */
    int (*input)(struct zt_w *w, const struct dpyev *e);          /* a canvas's pointer and keys (window coords) -> 1 taken */
    unsigned until;                     /* an inline bar's end (sys_ticks; 0: stays) */
    int nlab;                           /* labels' count */
    /* D77 (__zl_abi_3): a table's cell font (ZF_*; 0: none, the UI font): unread mail in bold */
    int (*font)(struct zt_w *w, int row, int col);
    /* D112 (__zl_abi_7): the rows a list or a table wants to show (zt_rows; 0: the kit's 6) */
    short rows;
    /* D112 (__zl_abi_7): a table's marked rows (the program keeps them): mark(w, row) on Space or a Ctrl+click,
     * marked(w, row) asked when drawn (marked rows drawn as chosen); dragout(w, row) once when a row pressed is
     * dragged past a few pixels with the button held (the program starts its DPY_DND there). 0: none */
    void (*mark)(struct zt_w *w, int row);
    int (*marked)(struct zt_w *w, int row);
    void (*dragout)(struct zt_w *w, int row);
    void *ext;                          /* D127 (__zl_abi_10): a sheet grid's struct zt_sheet */
};
#define ZWX_SECRET  1                   /* a field shows its text as stars (a password) */
#define ZWX_DRAG    2                   /* (a table's column edge being dragged) */
#define ZWX_OVER    4                   /* (D108 step 7) a button its row has no room for: in the row's More menu */
#define ZWX_KIT     8                   /* (D108 step 7) the kit's own More button at a row's end */
#define ZWX_DOC     16                  /* (D112 10.3) a document view: a canvas with the kit's scroll bar */
#define ZWX_PEND    32                  /* (D112) a table's row pressed: a drag out may begin */
#define ZWX_OWN     64                  /* (D124) a canvas that draws all of itself: the kit never fills it first (its
                                         * paint is called for what was damaged; what is on the screen stays) */
#define ZWX_ALL     128                 /* (2026-12-22) a field's whole text chosen (Ctrl-A): typing replaces it */
struct zt_col {                         /* a table's column */
    const char *name;
    short w;                            /* its width in units of the grid (0: a share of what is left) */
    unsigned char flags;                /* ZTC_* */
};
#define ZTC_RIGHT   1                   /* its text at its right (numbers) */
#define ZTC_NOSORT  2                   /* its header does not sort */
enum { ZTI_INFO, ZTI_OK, ZTI_WARN, ZTI_ERROR };     /* an inline bar's kinds */
struct zt_w *zt_new(int kind, const char *text);
struct zt_w *zt_add(struct zt_w *box, struct zt_w *w);     /* -> w (at the end of box) */
struct zt_w *zt_vbox(void);
struct zt_w *zt_hbox(void);
struct zt_w *zt_group(void);            /* a vbox on the theme's group picture (a card of controls) */
struct zt_w *zt_label(const char *text);
struct zt_w *zt_head(const char *text); /* a heading (font-head) */
struct zt_w *zt_button(const char *text, zt_cb fn);
struct zt_w *zt_check(const char *text, int on, zt_cb fn);
struct zt_w *zt_radio(const char *text, int group, int on, zt_cb fn);
struct zt_w *zt_field(char *buf, int cap, zt_cb fn);
struct zt_w *zt_list(int count, const char *(*item)(struct zt_w *, int), zt_cb fn);
/* a grid of icons with their names below (D70 stage 8): count cells, item(i) the name, icon(i) the icon's name; the
 * choice in value; fn on Return or a double click */
struct zt_w *zt_grid(int count, const char *(*item)(struct zt_w *, int), const char *(*icon)(struct zt_w *, int),
                     zt_cb fn);
struct zt_w *zt_slider(int min, int max, int value, zt_cb fn);
struct zt_w *zt_progress(int value, int max);
struct zt_w *zt_tabs(zt_cb fn);         /* its children are its pages: zt_tab adds one */
struct zt_w *zt_tab(struct zt_w *tabs, const char *name, struct zt_w *page);
struct zt_w *zt_sep(void);
struct zt_w *zt_space(void);            /* spare room (ZWF_GROW) */
/* D72 (ztw.c, docs/d72-zenith-kit.md 4): a table: count rows of ncol columns (cols kept: the program's), cell(row, col)
 * their text, value the row chosen (-1), fn on Return or a double click; a header click sorts (sort(w, col, desc):
 * the program reorders, the kit draws again), the line between two headers drags a column's width; icon (zt_w's)
 * draws an icon in the first column */
struct zt_w *zt_table(const struct zt_col *cols, int ncol, int count,
                      const char *(*cell)(struct zt_w *w, int row, int col), zt_cb fn);
void zt_table_widths(const struct zt_w *w, short *out);     /* the columns' widths now, pixels (ncol of them) */
void zt_table_setwidths(struct zt_w *w, const short *px);   /* (a program's remembered widths) */
/* segments: n pieces side by side, one chosen (value), fn on a change */
struct zt_w *zt_segment(const char *const *labels, int n, int sel, zt_cb fn);
/* an inline bar (no room while empty): zt_info shows kind's message (copied) with up to 3 buttons (labels kept: the
 * program's; fn(w) with w->value the button pressed, -1 when it went by itself), text 0 hides it */
struct zt_w *zt_infobar(void);
void zt_info(struct zt_w *w, int kind, const char *text, const char *const *buttons, int nbtn, zt_cb fn);
void zt_info_timeout(struct zt_w *w, int ticks);    /* it goes by itself after ticks (100 Hz) */
/* a canvas of at least w x h: paint(w, x, y, ww, hh) draws the part asked for (clipped to it; window coords), input
 * gets the pointer and keys (focusable when it has one); zt_draw_part damages a part of it */
struct zt_w *zt_canvas(int w, int h, void (*paint)(struct zt_w *, int, int, int, int),
                       int (*input)(struct zt_w *, const struct dpyev *));
void zt_secret(struct zt_w *field, int on);         /* a field shown as stars */
/* D112 (docs/d112-zenith-prefs.md 10.3): a document view, a canvas for content the program draws (a page, a text)
 * with the kit's own scroll bar at its right (always room for it: the content is w->w - zt_th.scrollbar wide).
 * zt_docview_set gives the content's height (total) and the first line shown (top), clamped; the kit scrolls it
 * when its bar is pressed or dragged and then calls fn(w) with w->top the new first line; paint(w, x, y, ww, hh)
 * draws the content's part (window coordinates; the content's line y0 + w->top is at w->y + y0); input as a canvas */
struct zt_w *zt_docview(void (*paint)(struct zt_w *, int, int, int, int), int (*input)(struct zt_w *, const struct dpyev *),
                        zt_cb fn);
void zt_docview_set(struct zt_w *w, int total, int top);
/* D112: a list or a table wants n rows (1-60; 0: the kit's 6): one shorter than 6 fits a 640 x 256 window */
void zt_rows(struct zt_w *w, int n);
/* D112 10.4 A: paths dropped on window w (DND_PATHS: one a line) given to fn (0: no more drops) */
void zt_accept_drops(struct zt_win *w, void (*fn)(struct zt_win *, const char *paths));
/* D127 (docs/d127-office.md 5.4): a sheet grid, rows x cols cells under headers A, B .. and 1, 2 .., drawn by the
 * program: cell(w, r, c, x, y, ww, hh, sel) draws one cell's contents (its background is there: the field's colour, or
 * the select colour when sel; the drawing is clipped to it) and says 1 when its text goes on into the cell at its
 * right (no line between them; that one draws the rest). The struct is the program's, kept, zeroed at first */
struct zt_sheet {
    int rows, cols;                     /* how many there are */
    int urows, ucols;                   /* how many are used (the scroll bars' reach) */
    int cr, cc, ar, ac;                 /* the cursor's cell; the chosen area is from it to ar, ac */
    int top, left, fr, fc;              /* the first row and column shown after the fr rows, fc columns that stay */
    short rowh;                         /* the rows' height in pixels, 0 the font's */
    short rh, hh, hw, ew;               /* the kit's: a row, the headers, the edited text's box */
    unsigned char lines, edit;          /* the lines between the cells; the kit's: a cell is being edited */
    int (*colw)(struct zt_w *w, int c); /* a column's width in pixels */
    int (*cell)(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel);
    int (*joined)(struct zt_w *w, int r, int c);        /* 1: the cell at its left goes on into this one (0: none does) */
    void (*moved)(struct zt_w *w);      /* the cursor or the area changed */
    void (*scrolled)(struct zt_w *w);
    void (*resize)(struct zt_w *w, int c, int px);      /* a width dragged; px 0: let go; -1: a double click, what fits */
    int (*pick)(struct zt_w *w, int r, int c, int drag);    /* a cell pressed while one is edited -> 1: used by it */
    int (*ended)(struct zt_w *w, int how);      /* another cell pressed: the edited text to be taken -> 0: it is wrong */
    void (*typed)(struct zt_w *w);      /* the edited text changed (w->buf, len, cur) */
    const unsigned *hid;                /* rows that are not shown: bit r & 31 of hid[r / 32], for rows below nhid (a */
    int nhid;                           /* multiple of 32; 0: all are shown). The program's: zt_draw after a change */
    /* what lies over the cells (charts): drawn after the cells of each pane (bit 0: right of the columns that stay, bit
     * 1: below the rows that stay), clipped to x0, y0 .. x1, y1, the part of it being drawn; zt_sheet_at has the places */
    void (*over)(struct zt_w *w, int pane, int x0, int y0, int x1, int y1);
    int (*press)(struct zt_w *w, int x, int y, int pane, int dbl);      /* a press on the cells -> 1: used, drag gets the rest */
    void (*drag)(struct zt_w *w, int x, int y, int up);
};
struct zt_w *zt_sheet(struct zt_sheet *s, zt_cb open);      /* open: a double click on the cursor's cell */
void zt_sheet_goto(struct zt_w *w, int r, int c, int extend);   /* the cursor there, in view; extend: the area up to there */
void zt_sheet_select(struct zt_w *w, int r0, int c0, int r1, int c1);
void zt_sheet_scroll(struct zt_w *w, int top, int left);
void zt_sheet_cells(struct zt_w *w, int r0, int c0, int r1, int c1);    /* drawn again */
/* the upper left corner of a cell as a pane has it: it may lie far outside the window */
void zt_sheet_at(const struct zt_w *w, int pane, int r, int c, int *x, int *y);
int zt_sheet_row(const struct zt_w *w, int r, int n);   /* the row n shown rows below r (n < 0: above), as far as there are any */
/* the cursor's cell edited in place: its text in buf (cap bytes; w->len, w->cur, as a field), all: chosen whole; buf 0: it
 * ends, with cap -1: the program changed the text or the cursor itself, drawn again */
void zt_sheet_edit(struct zt_w *w, char *buf, int cap, int all);
int zt_sheet_page(const struct zt_w *w, int *cols);     /* the whole rows (and columns) shown */
void zt_set(struct zt_w *w, int value); /* a check, a radio, a slider, a progress bar, a list's choice, a tab */
void zt_settext(struct zt_w *w, const char *text);
void zt_setcount(struct zt_w *w, int count);   /* a list's rows */
void zt_enable(struct zt_w *w, int on);
void zt_draw(struct zt_w *w);           /* drawn again (in this pass's batch) */
/* D70 29: only the part x, y, w x h (inside-relative) of w drawn again: a list's row, a grid's cell (the rest of the
 * widget untouched on the screen) */
void zt_draw_part(struct zt_w *w, int x, int y, int ww, int hh);
void zt_damage(struct zt_win *z, int x, int y, int w, int h);  /* (D70 29) a part of a kit window drawn again this pass */

/* ---- damage (D70 29, docs/d70-zenith.md 29): what to draw again, as a few rectangles, for the kit's windows and a
 * program's own (the settings' rows, the viewer, the panel) ---- */
#define ZT_NDMG 8
struct zt_dmg {
    unsigned char n;
    short r[ZT_NDMG][4];                /* x0, y0, x1, y1: apart, joined only where that draws little more */
};
void zt_dmg_add(struct zt_dmg *d, int x, int y, int w, int h);
/* each rectangle: win's clips kept inside it (dpy_clip_base), fn(x, y, w, h) draws what lies there; d emptied after */
void zt_dmg_draw(int win, struct zt_dmg *d, void (*fn)(int x, int y, int w, int h));

/* ---- windows ---- */
struct zt_win {
    int id;                             /* the server's */
    short w, h;                         /* the inside */
    struct zt_w *root, *focus, *hot, *press;
    const char *title;
    unsigned char active, dirty, kind, gone;   /* gone: closed, freed after this pass's events; dirty: dmg has some */
    struct zt_dmg dmg;                  /* (D70 29) what to draw again: EV_EXPOSE's rectangles */
    void (*close)(struct zt_win *w);    /* the close gadget (0: zt_quit) */
    void (*menu)(struct zt_win *w, int menu, int item);
    void (*key)(struct zt_win *w, int code);        /* a key no widget took */
    void *user;
    struct zt_win *next;
};
/* a window of kind WK_NORMAL on root, at least w x h (0: the root's wanted size), its title kept -> 0 and errno */
struct zt_win *zt_window(const char *title, struct zt_w *root, int w, int h);
/* the same, the frame wanted at x, y (-1, -1: where the window manager puts it; it may place it elsewhere) */
struct zt_win *zt_window_at(const char *title, struct zt_w *root, int x, int y, int w, int h);
void zt_close(struct zt_win *w);
void zt_relayout(struct zt_win *w);     /* (D77) laid out again and drawn whole: after widgets were hidden or shown */
int zt_menu(struct zt_win *w, const char *menus);  /* DPY_MENU's text: the panel shows them; picks call w->menu */
/* D70 stage 13 (choose.c): the kit's file chooser, a window of its own: the folder dir, a name (for saving), save: its
 * button says Save; done(path) once with the path chosen (0: cancelled) -> the window, 0 */
struct zt_win *zt_choose(const char *title, const char *dir, const char *name, int save, void (*done)(const char *path));

/* ---- the program ---- */
extern struct zt_theme zt_th;           /* the theme in use */
extern const char *const zt_colname[ZC_N];   /* (D112) the colours' role names, as "colour-ROLE" lines say them */
extern struct zt_look zt_lk;            /* (D112) the look in use: zt_th's companion, filled by the kit's theme load */
extern struct dpycaps zt_caps;
extern struct dpyfont zt_font[ZF_N];    /* the theme's fonts (their ids in the server's table) */
extern int zt_rgb;                      /* the server draws Zenith's orders (DPYCAP_SHARED) */
int zt_open(const char *prog);          /* the connection, the theme, its fonts -> 0, -errno */
void zt_end(void);
int zt_step(int ticks);                 /* events for at most ticks (-1: until one) handled, the changes drawn -> 1
                                         * while running, 0 after zt_quit, -errno */
void zt_run(void);                      /* zt_step until zt_quit */
void zt_quit(void);
extern int (*zt_event_hook)(struct dpyev *e);   /* sees every event first (a window manager's own): 1 taken */
extern void (*zt_theme_hook)(void);     /* after the theme changed (DPYS_THEME) */
extern void (*zt_lost_hook)(void);      /* events were lost (a full ring): the program's own windows drawn again */
int zt_reload(void);
/* D112 4.7: the look of another program (its "@PROG" lines, not this one's) from now on, reloaded (zenith-look's
 * sample); 0 or "": this program's own again */
int zt_look_as(const char *prog);
/* D112 step 11 (the window manager's): the last published style sent again, no picture made or uploaded: every
 * program reads the look again (DPYS_THEME) -> 0, -errno (-ENOENT: nothing published yet) */
int zt_theme_resend(void);
#ifdef ZT_PROFILE
void zt_prof(void);                     /* (UDIAG=-DZT_PROFILE: the kit's reload and drawing, E-clock ticks, said) */
#endif
void zt_redraw_all(void);               /* every window drawn again */                    /* the theme read again (the setting's), parts found, all laid out and drawn */

/* drawing in the theme's way (for a program's own widgets, the session's panel) */
void zt_fill(int win, int x, int y, int w, int h, unsigned rgb);
void zt_part(int win, int part, int x, int y, int w, int h);       /* nine-part (outset included) */
int zt_textw(int font, const char *s, int n);
void zt_text(int win, int font, int x, int y, unsigned fg, int bg, const char *s, int n);   /* bg -1: none */
int zt_px(int units);                   /* units of the grid in pixels at the scale */
int zt_cpu_fast(void);                  /* a 68040, 68060 or Emu68 (the kernel's ZINE_INFO): whole-window drags, smoothing */
/* the theme's icon NAME (zt_iconname's) at 16 or 32 (logical) -> the shared image's id, 0 none; zt_iconpx(size) its
 * pixels a side at the scale (the 2x pictures at 2x) */
int zt_icon(const char *name, int size);
int zt_iconpx(int size);
void zt_icon_draw(int win, int id, int size, int x, int y);
