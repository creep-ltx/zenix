/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith, Zenith's session (DESIGN D70 section 10; docs/d70-zenith.md 22; docs/man/zenith.txt): the window manager
 * (placing, focus, raising, the nine workspaces and the desktop's keys file, zdesk's model), the theme and its
 * pictures for every program (libzt's publisher), the wallpaper, the panel at the top (the Zenith menu, the focused
 * program's menus, a window list, the workspaces, the clock), the launcher, logging out. */
#pragma once
#include "libz.h"
#include "zt.h"
#include "../zdesk/wmkeys.h"
#include "zclock.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

/* ---- the windows (zenith.c) ---- */
#define NZW 64                          /* (the display server has room for 64 windows on a big machine: desktop-12) */
struct zw {
    int id, ws;                         /* 0 free; its workspace 1..9 */
    u8 min, zoomed, part;               /* minimised; maximised; a requester on its program's window (WF_PART) */
    u16 icon;                           /* D122: iconified (an icon on the desktop): its order, 0 not */
    char iname[24];                     /* (its icon's name, the program's) */
    short ox, oy;                       /* the place before zoom */
    u16 ow, oh;
    int pid;
    char title[DPY_TITLE];
};
extern struct zw zws[NZW];
extern int cur_ws, focus_id, panel_id, desk_id, panel_h, verbose;
/* D112 step 6: the panel's top line, and the area windows are placed and zoomed in (panel-position top|bottom) */
extern int panel_y, area_y0, area_y1;
extern volatile int quit;
struct zw *zw_get(int id);
void focus_win(int id);                 /* raised and given the keyboard (0: nobody) */
void focus_other(int gone);             /* the last shown window of the workspace focused (not gone) */
void minimise(int id);
void unminimise(int id);
void iconify(int id);                   /* D122: hidden, an icon on the desktop (docs/d122-workbench-themes.md 3.2) */
void workspace(int n);
void run(const char *cmd);              /* a command line through /bin/sh -c */
enum { LV_LOGOUT, LV_ZENIX, LV_AMIGAOS, LV_MENU, LV_HALT };   /* what follows the session's end (the partner, 2026-12-26) */
extern int leave_then;
void leave(int then);                   /* leave.c: as Log out, then /bin/reboot (reboot(8): someone at the screen may) */
void logout(void);                      /* leave.c: the programs' windows asked to close; the end with the last */
extern int leaving;
int leave_win(int id);                  /* the window listing what did not close */
void leave_top(void);                   /* that window in front again, without the keyboard */
int leave_wait(int ticks);              /* the loop's wait while logging out */
void leave_poll(void);                  /* each pass: the last window gone ends the session; the list after 2 s */
void leave_kill(int sig);               /* the session's end: the programs asked, signalled */
void theme_switch(const char *name);    /* the user's theme from now on, live */
int own_win(int id);                    /* a window of the session's own (panel, desktop, menus, launcher) */
void place_own(int id, int w, int h);   /* one of the session's own windows centred under the panel and focused */

/* ---- a program that could not start (notice.c) ---- */
void notice(const char *a, const char *b);      /* a small window: two lines and OK */
int notice_win(int id);
void started(const char *cmd, int pid, int err, int sh);     /* run()'s: pid < 0 not loaded (err the reason), else
                                         * watched; sh: started through /bin/sh */
void started_window(int pid);           /* a window of pid's appeared */
void started_poll(void);
int started_any(void);

/* ---- the panel and its menus (panel.c) ---- */
void panel_open(void);
void panel_place(void);                 /* the panel's height from the theme's font, its width the screen's */
void screen_changed(void);              /* zenith.c: a new screen size or theme: the panel and the wallpaper follow */
void panel_draw(void);                  /* (what changed of it, now) */
void panel_later(void);                 /* at the end of the events at hand (panel_due) */
void panel_whole(void);                 /* the same, all of it (a theme, a size) */
void panel_due(void);
void panel_tick(void);                  /* the clock: only its own area drawn again when its text changed */
int panel_wait(void);                   /* ticks the loop may wait before the clock's next change is due (<= 50) */
extern struct zc_cfg clock_cfg;         /* the clock's settings (zclock.h; settings_read) */
void clock_changed(void);               /* the settings were read again: the panel drawn whole */
void panel_event(const struct dpyev *e);
int panel_win(int id);                  /* the panel or one of its menus' windows */
void panel_menus_changed(void);         /* the focused program's menus changed (EV_WM_MENU) */
void menu_hold(int button);             /* a button held anywhere: the menus at the panel (the Amiga's way) */
void menu_row(int id, int button, int x, int y);     /* EV_WM_FRAME's FP_MENU (panel-menus window) */
int row_height(int id);                 /* what that row adds to a frame's top, 0 none */
void menu_keyboard(void);
void menu_key(int code);
void menu_close(void);
int menu_open(void);
void grabs_set(int menu);               /* zenith.c: the keys file's grabs (and the menus' keys while one is open) */

/* ---- the launcher (launch.c): /usr/share/zenith/apps/NAME.app ---- */
#define NAPP 48
struct app { char name[32], exec[96], icon[24]; };
extern struct app apps[NAPP];
extern int napps;
void apps_load(void);
void launch_open(void);
int launch_win(int id);
void launch_poll(void);                 /* after each pass: the list follows what was typed */

/* ---- the clock's calendar pop-up (cal.c, docs/d73-zenith-clock.md 6) ---- */
extern const char cal_keys_def[];       /* its built-in keys (zenith -K) */
void cal_open(int right);               /* under the panel, its right edge at x = right */
void cal_toggle(int right);
void cal_close(void);
int cal_win(int id);
int cal_open_p(void);
void cal_event(const struct dpyev *e);
void cal_poll(void);                    /* after each pass: the calendars read once it is drawn */
void cal_tick(void);                    /* the day changed: today's mark moves */
void cal_keyboard(void);                /* panel.c: the desktop key "calendar": opened under the clock */

/* ---- the desktop (desk.c): the theme's wallpaper on a WK_DESKTOP window ---- */
void desk_open(void);
void desk_drop(int handle);             /* D70 stage 9: files dropped on the desktop: opened (zenith-files -o) */
void desk_theme(void);                  /* the new theme's wallpaper (its picture made again) */
int desk_art(void);                     /* the theme's art over the wallpaper: 0 on a machine short of memory */
int desk_resized(void);                 /* a new screen size: 1 when the theme must be published again for it */
void desk_draw(int x, int y, int w, int h);
int desk_busy(void);                    /* D70 stage 12: the user's wallpaper picture is being decoded */
void desk_icons(void);                  /* D122: the iconified windows' icons changed: their column drawn again */
int desk_icon_at(int x, int y);         /* D122: the window whose icon is at x, y of the desktop, 0 none */
void desk_step(void);                   /* its next rows (each pass of the session's loop) */
