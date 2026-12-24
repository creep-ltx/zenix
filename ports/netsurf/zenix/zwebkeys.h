/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's key actions and its built-in keys (docs/man/zenith-web.txt; display/keys.h's format), in one place:
 * zweb.c binds them, zenith-web-options (zoptions.c) reads the user's keys file with them to show which keys do
 * what (D120: the JavaScript keys in the Scripts tab). Included once per program. */
#ifndef ZWEBKEYS_H
#define ZWEBKEYS_H
enum { A_NONE, A_BACK, A_FWD, A_RELOAD, A_STOP, A_HOME, A_ADDRESS, A_NEWTAB, A_CLOSETAB, A_NEXTTAB, A_PREVTAB,
       A_TAB, A_BMADD, A_BOOKMARKS, A_HISTORY, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PGUP, A_PGDN, A_TOP, A_END,
       A_DOWNLOADS, A_HELP, A_QUIT, A_JSRELOAD, A_JSSTOP, A_JSSET, A_OPTIONS, A_RSWITCH, A_RSITE,
       A_SOUND, A_VOLDN, A_VOLUP, A_COPY, A_PASTE, A_CUT, A_N };    /* (D124: sound and volume are zremote.c's only;
                                                                  * copy, paste and cut both engines') */
static const char *const actname[A_N] = { "none", "back", "forward", "reload", "stop", "home", "address", "new_tab",
    "close_tab", "next_tab", "prev_tab", "tab", "bookmark", "bookmarks", "history", "up", "down", "left", "right",
    "page_up", "page_down", "top", "end", "downloads", "help", "quit", "javascript_reload", "stop_scripts",
    "javascript", "options", "render_switch", "render_site",      /* (D119: the last two, zremote.c's too) */
    "sound", "volume_down", "volume_up", "copy", "paste", "cut" };     /* (D124: external rendering's) */
static const char defkeys[] =
    "# zenith-web's keys (docs/man/zenith-web.txt): KEYS ACTION [N], one a line; ACTION none takes a key away.\n"
    "# In the address field and in a page's text field the typing keys (letters, arrows, Backspace, Return) type.\n"
    "[main]\n<M-Left> back\n<M-Right> forward\n<C-r> reload\n<F5> reload\n<Esc> stop\n<C-l> address\n"
    "<C-t> new_tab\n<C-w> close_tab\n<C-Tab> next_tab\n<S-Tab> prev_tab\n<C-d> bookmark\n<C-b> bookmarks\n"
    "<C-h> history\n<C-j> downloads\n<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> page_up\n"
    "<S-Down> page_down\n<Space> page_down\n<C-Up> top\n<C-Down> end\n<F1> help\n<Help> help\n<C-q> quit\n"
    "<F6> javascript_reload\n<S-F6> javascript\n<C-o> options\n<F7> render_switch\n"
    "<F8> sound\n<S-F8> volume_down\n<S-F9> volume_up\n<C-c> copy\n<C-v> paste\n<C-x> cut\n";
#endif
