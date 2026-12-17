/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-lua: Lua for Zenith programs (DESIGN D74 5, docs/d74-zenith-dev.md; docs/man/zenith-lua.txt). Lua built as a
 * ZEXL program over the kit's shared library /lib/libzt.1, with the module "zt" (package.preload): windows, the kit's
 * widgets, events, timers, the clipboard, the file chooser and a message window. A small app is one .lua file:
 *
 *     local zt = require "zt"
 *     local label = zt.label("Hello")
 *     zt.window("Hello", zt.vbox(label, zt.button("Press", function() label:text("Pressed") end)))
 *     zt.run()
 *
 * The display is opened at the first widget, so zenith-lua runs plain Lua scripts too. Everything the kit keeps a
 * pointer to (a label's text, a field's buffer, a list's rows, a table's columns) lives in the widget's own memory;
 * widgets live as long as the program (the registry's table "zt.keep" holds them). Every Lua callback runs protected:
 * an error is said on the error stream and in a small window, the loop goes on.
 *
 * Coordinates of a canvas are its own (0, 0 its top left corner); colours are 0xRRGGBB numbers or the theme's role
 * names ("accent", "text", "field" ...); fonts the kit's roles ("ui", "bold", "mono" ...). */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include "libz.h"                       /* (ports/lua/zenix/shim's: the system calls over the C library's headers) */
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "zt.h"

/* the library's zwhy (the kit's errors are in the library's zerrno; the program's C library has a zwhy of its own):
 * the Makefile's libzt-lua.imp.ld names the library's slot so */
const char *zl_zwhy(const char *dflt);

static lua_State *LS;                   /* (callbacks come from the kit without one) */
static int opened;
static char progname[24] = "zenith-lua";
static int nwins;

/* ---- widgets ---- */
struct lw {
    struct zt_w *w;
    int fn, fn2;                        /* the callback (pressed, changed, chosen; a canvas's paint), a canvas's input */
    int rows;                           /* a list's or a table's rows (a Lua table of strings or of tables of strings) */
    char *text;                         /* a label's or a button's text (the kit keeps the pointer) */
    char *buf;                          /* a field's text */
    char **labels;                      /* a segment's labels */
    struct zt_col *cols;                /* a table's columns */
    int ncols, nlabels;
};
#define WMETA "zt.widget"
#define NMETA "zt.window"
#define TMETA "zt.timer"

static void keep(lua_State *L, int idx)
{
    idx = lua_absindex(L, idx);
    lua_getfield(L, LUA_REGISTRYINDEX, "zt.keep");
    lua_pushvalue(L, idx);
    lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1);
    lua_pop(L, 1);
}
static int ref(lua_State *L, int idx)
{
    if (lua_isnoneornil(L, idx))
        return LUA_NOREF;
    luaL_checktype(L, idx, LUA_TFUNCTION);
    lua_pushvalue(L, idx);
    return luaL_ref(L, LUA_REGISTRYINDEX);
}
static void need_display(lua_State *L)
{
    if (opened)
        return;
    int r = zt_open(progname);
    if (r < 0)
        luaL_error(L, "zt: no desktop to open a window on (%s)", zl_zwhy("the display server did not answer"));
    opened = 1;
}
static char *dupstr(lua_State *L, const char *s)
{
    char *d = malloc(strlen(s) + 1);
    if (!d)
        luaL_error(L, "zt: out of memory");
    strcpy(d, s);
    return d;
}
static struct lw *neww(lua_State *L, struct zt_w *w)
{
    if (!w)
        luaL_error(L, "zt: out of memory");
    struct lw *u = lua_newuserdatauv(L, sizeof *u, 1);
    memset(u, 0, sizeof *u);
    u->w = w;
    u->fn = u->fn2 = u->rows = LUA_NOREF;
    w->user = u;
    luaL_setmetatable(L, WMETA);
    keep(L, -1);
    return u;
}
static struct lw *checkw(lua_State *L, int i) { return luaL_checkudata(L, i, WMETA); }

/* a Lua error inside a callback: said, and shown in a small window (the loop goes on) */
static void lua_err(lua_State *L)
{
    const char *m = lua_tostring(L, -1);
    if (!m) m = "an error (not a string)";
    fprintf(stderr, "%s: %s\n", progname, m);
    fflush(stderr);
    if (opened) {
        static struct zt_w *box, *msg;
        static char *last;
        static struct zt_win *ew;
        char *t = malloc(strlen(m) + 1);
        if (t) strcpy(t, m);
        if (!ew || ew->gone) {
            box = zt_vbox();
            if (box) {
                zt_add(box, zt_head("Lua error"));
                msg = zt_add(box, zt_label(t ? t : ""));
                ew = zt_window("Lua error", box, 0, 0);
            }
        } else if (msg)
            zt_settext(msg, t ? t : "");
        free(last);
        last = t;
    }
    lua_pop(L, 1);
}
static int traceback(lua_State *L)
{
    luaL_traceback(L, L, lua_tostring(L, 1), 1);
    return 1;
}
/* call the function behind ref with nargs arguments already pushed above it -> its first result's boolean */
static int call(int fref, int nargs, int nres)
{
    lua_State *L = LS;
    if (fref == LUA_NOREF || fref == LUA_REFNIL) {
        lua_pop(L, nargs);
        return 0;
    }
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_rawgeti(L, LUA_REGISTRYINDEX, fref);
    for (int i = 1; i <= nargs; i++)
        lua_pushvalue(L, base + i);
    int r = lua_pcall(L, nargs, nres, base + nargs + 1);
    int v = 0;
    if (r != LUA_OK)
        lua_err(L);
    else {
        if (nres)
            v = lua_toboolean(L, -1);
        lua_pop(L, nres);
    }
    lua_settop(L, base);
    return v;
}
static void push_w(struct zt_w *w)
{
    /* the userdata of w: found through the keep table by its pointer (each widget is kept once) */
    lua_State *L = LS;
    lua_getfield(L, LUA_REGISTRYINDEX, "zt.byptr");
    lua_pushlightuserdata(L, w);
    lua_rawget(L, -2);
    lua_remove(L, -2);
}
static void remember(lua_State *L, struct zt_w *w)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "zt.byptr");
    lua_pushlightuserdata(L, w);
    lua_pushvalue(L, -3);
    lua_rawset(L, -3);
    lua_pop(L, 1);
}
static void cb(struct zt_w *w)
{
    struct lw *u = w->user;
    if (!u) return;
    push_w(w);
    call(u->fn, 1, 0);
}

/* the theme's colour roles and font roles, by name */
static const char *const cnames[ZC_N] = { "desktop", "window", "text", "dim", "accent", "accent-text", "select",
    "select-text", "field", "field-text", "border", "panel", "panel-text", "title-active", "title-inactive",
    "title-text-active", "title-text-inactive", "danger", "ok", "warn", "shadow", "group" };
static const char *const fnames[ZF_N] = { "ui", "bold", "title", "mono", "small", "head", "italic" };
static unsigned colour(lua_State *L, int i, unsigned dflt)
{
    if (lua_isnoneornil(L, i))
        return dflt;
    if (lua_type(L, i) == LUA_TSTRING) {
        const char *n = lua_tostring(L, i);
        for (int k = 0; k < ZC_N; k++)
            if (!strcmp(n, cnames[k]))
                return zt_th.col[k];
        luaL_argerror(L, i, "not a colour of the theme (accent, text, field, ...)");
    }
    return (unsigned)luaL_checkinteger(L, i) & 0xFFFFFFu;
}
static int font(lua_State *L, int i)
{
    if (lua_isnoneornil(L, i))
        return ZF_UI;
    const char *n = luaL_checkstring(L, i);
    for (int k = 0; k < ZF_N; k++)
        if (!strcmp(n, fnames[k]))
            return k;
    return luaL_argerror(L, i, "not a font of the theme (ui, bold, title, mono, small, head, italic)");
}

/* ---- boxes and widgets ---- */
static int box_of(lua_State *L, struct zt_w *(*mk)(void))
{
    need_display(L);
    struct zt_w *b = mk();
    neww(L, b);
    remember(L, b);
    int n = lua_gettop(L) - 1;
    for (int i = 1; i <= n; i++) {
        struct lw *c = checkw(L, i);
        if (c->w->parent)
            luaL_argerror(L, i, "this widget is in a box already");
        zt_add(b, c->w);
    }
    return 1;
}
static int l_vbox(lua_State *L) { return box_of(L, zt_vbox); }
static int l_hbox(lua_State *L) { return box_of(L, zt_hbox); }
static int l_group(lua_State *L) { return box_of(L, zt_group); }
static int text_widget(lua_State *L, struct zt_w *(*mk)(const char *))
{
    const char *t = luaL_optstring(L, 1, "");
    need_display(L);
    char *c = dupstr(L, t);
    struct lw *u = neww(L, mk(c));
    u->text = c;
    remember(L, u->w);
    return 1;
}
static int l_label(lua_State *L) { return text_widget(L, zt_label); }
static int l_head(lua_State *L) { return text_widget(L, zt_head); }
static int l_sep(lua_State *L) { need_display(L); neww(L, zt_sep()); remember(L, checkw(L, -1)->w); return 1; }
static int l_space(lua_State *L) { need_display(L); neww(L, zt_space()); remember(L, checkw(L, -1)->w); return 1; }
static int l_button(lua_State *L)
{
    lua_settop(L, 2);                  /* (missing arguments nil: the widget is pushed above them) */
    const char *t = luaL_checkstring(L, 1);
    need_display(L);
    char *c = dupstr(L, t);
    struct lw *u = neww(L, zt_button(c, cb));
    u->text = c;
    u->fn = ref(L, 2);
    remember(L, u->w);
    return 1;
}
static int l_check(lua_State *L)
{
    lua_settop(L, 3);                  /* (missing arguments nil: the widget is pushed above them) */
    const char *t = luaL_checkstring(L, 1);
    need_display(L);
    char *c = dupstr(L, t);
    struct lw *u = neww(L, zt_check(c, lua_toboolean(L, 2), cb));
    u->text = c;
    u->fn = ref(L, 3);
    remember(L, u->w);
    return 1;
}
static int l_radio(lua_State *L)
{
    lua_settop(L, 4);                  /* (missing arguments nil: the widget is pushed above them) */
    const char *t = luaL_checkstring(L, 1);
    int g = (int)luaL_checkinteger(L, 2);
    need_display(L);
    char *c = dupstr(L, t);
    struct lw *u = neww(L, zt_radio(c, g, lua_toboolean(L, 3), cb));
    u->text = c;
    u->fn = ref(L, 4);
    remember(L, u->w);
    return 1;
}
#define FIELDCAP 256
static int l_field(lua_State *L)
{
    lua_settop(L, 2);                  /* (missing arguments nil: the widget is pushed above them) */
    const char *t = luaL_optstring(L, 1, "");
    need_display(L);
    char *b = malloc(FIELDCAP);
    if (!b) return luaL_error(L, "zt: out of memory");
    snprintf(b, FIELDCAP, "%s", t);
    struct zt_w *w = zt_field(b, FIELDCAP, cb);
    struct lw *u = neww(L, w);
    u->buf = b;
    w->len = w->cur = (unsigned short)strlen(b);
    u->fn = ref(L, 2);
    remember(L, w);
    return 1;
}
static int l_slider(lua_State *L)
{
    lua_settop(L, 4);                  /* (missing arguments nil: the widget is pushed above them) */
    int mn = (int)luaL_checkinteger(L, 1), mx = (int)luaL_checkinteger(L, 2), v = (int)luaL_optinteger(L, 3, mn);
    need_display(L);
    struct lw *u = neww(L, zt_slider(mn, mx, v, cb));
    u->fn = ref(L, 4);
    remember(L, u->w);
    return 1;
}
static int l_progress(lua_State *L)
{
    int v = (int)luaL_optinteger(L, 1, 0), mx = (int)luaL_optinteger(L, 2, 100);
    need_display(L);
    neww(L, zt_progress(v, mx));
    remember(L, checkw(L, -1)->w);
    return 1;
}
/* a list's rows: a copy of the table as strings (the kit keeps the pointers the item function returns) */
static int rows_copy(lua_State *L, int i, int nested)
{
    luaL_checktype(L, i, LUA_TTABLE);
    lua_Integer n = luaL_len(L, i);
    lua_createtable(L, (int)n, 0);
    for (lua_Integer k = 1; k <= n; k++) {
        lua_geti(L, i, k);
        if (nested) {
            int t = lua_gettop(L);
            if (lua_type(L, t) != LUA_TTABLE)
                luaL_error(L, "zt: a table's row %d is not a table", (int)k);
            rows_copy(L, t, 0);
            lua_remove(L, t);
        } else
            luaL_tolstring(L, -1, 0), lua_remove(L, -2);
        lua_seti(L, -2, k);
    }
    return luaL_ref(L, LUA_REGISTRYINDEX);
}
static const char *list_item(struct zt_w *w, int i)
{
    struct lw *u = w->user;
    lua_State *L = LS;
    if (!u || u->rows == LUA_NOREF) return 0;
    lua_rawgeti(L, LUA_REGISTRYINDEX, u->rows);
    lua_rawgeti(L, -1, i + 1);
    const char *s = lua_tostring(L, -1);   /* (a string of the copy: kept alive by it) */
    lua_pop(L, 2);
    return s;
}
static int l_list(lua_State *L)
{
    lua_settop(L, 2);                  /* (missing arguments nil: the widget is pushed above them) */
    need_display(L);
    int r = rows_copy(L, 1, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, r);
    int n = (int)lua_rawlen(L, -1);
    lua_pop(L, 1);
    struct lw *u = neww(L, zt_list(n, list_item, cb));
    u->rows = r;
    u->fn = ref(L, 2);
    u->w->flags |= ZWF_GROW | ZWF_FILL;
    remember(L, u->w);
    return 1;
}
static const char *table_cell(struct zt_w *w, int row, int col)
{
    struct lw *u = w->user;
    lua_State *L = LS;
    if (!u || u->rows == LUA_NOREF) return 0;
    lua_rawgeti(L, LUA_REGISTRYINDEX, u->rows);
    lua_rawgeti(L, -1, row + 1);
    if (!lua_istable(L, -1)) { lua_pop(L, 2); return 0; }
    lua_rawgeti(L, -1, col + 1);
    const char *s = lua_tostring(L, -1);
    lua_pop(L, 3);
    return s;
}
static void table_sort(struct zt_w *w, int col, int desc)
{
    struct lw *u = w->user;
    lua_State *L = LS;
    if (!u || u->rows == LUA_NOREF) return;
    lua_getfield(L, LUA_REGISTRYINDEX, "zt.sort");
    lua_rawgeti(L, LUA_REGISTRYINDEX, u->rows);
    lua_pushinteger(L, col + 1);
    lua_pushboolean(L, desc);
    if (lua_pcall(L, 3, 0, 0) != LUA_OK)
        lua_err(L);
}
static int l_table(lua_State *L)
{
    lua_settop(L, 3);                  /* (missing arguments nil: the widget is pushed above them) */
    luaL_checktype(L, 1, LUA_TTABLE);
    need_display(L);
    int nc = (int)luaL_len(L, 1);
    if (nc < 1 || nc > 12)
        return luaL_argerror(L, 1, "one to twelve columns");
    struct zt_col *cols = calloc((size_t)nc, sizeof *cols);
    if (!cols) return luaL_error(L, "zt: out of memory");
    for (int k = 0; k < nc; k++) {
        lua_geti(L, 1, k + 1);
        if (lua_istable(L, -1)) {
            lua_geti(L, -1, 1);
            cols[k].name = dupstr(L, luaL_optstring(L, -1, ""));
            lua_pop(L, 1);
            lua_getfield(L, -1, "width");
            cols[k].w = (short)luaL_optinteger(L, -1, 0);
            lua_pop(L, 1);
            lua_getfield(L, -1, "right");
            if (lua_toboolean(L, -1)) cols[k].flags |= ZTC_RIGHT;
            lua_pop(L, 1);
        } else
            cols[k].name = dupstr(L, luaL_tolstring(L, -1, 0)), lua_pop(L, 1);
        lua_pop(L, 1);
    }
    int r = rows_copy(L, 2, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, r);
    int n = (int)lua_rawlen(L, -1);
    lua_pop(L, 1);
    struct zt_w *w = zt_table(cols, nc, n, table_cell, cb);
    struct lw *u = neww(L, w);
    u->rows = r;
    u->cols = cols;
    u->ncols = nc;
    u->fn = ref(L, 3);
    w->sort = table_sort;
    w->flags |= ZWF_GROW | ZWF_FILL;
    remember(L, w);
    return 1;
}
static int l_segment(lua_State *L)
{
    lua_settop(L, 3);                  /* (missing arguments nil: the widget is pushed above them) */
    luaL_checktype(L, 1, LUA_TTABLE);
    need_display(L);
    int n = (int)luaL_len(L, 1);
    if (n < 1 || n > 8)
        return luaL_argerror(L, 1, "one to eight labels");
    char **lab = calloc((size_t)n, sizeof *lab);
    if (!lab) return luaL_error(L, "zt: out of memory");
    for (int k = 0; k < n; k++) {
        lua_geti(L, 1, k + 1);
        lab[k] = dupstr(L, luaL_tolstring(L, -1, 0));
        lua_pop(L, 2);
    }
    struct lw *u = neww(L, zt_segment((const char *const *)lab, n, (int)luaL_optinteger(L, 2, 1) - 1, cb));
    u->labels = lab;
    u->nlabels = n;
    u->fn = ref(L, 3);
    remember(L, u->w);
    return 1;
}
static int l_tabs(lua_State *L)
{
    lua_settop(L, 2);                  /* (missing arguments nil: the widget is pushed above them) */
    luaL_checktype(L, 1, LUA_TTABLE);
    need_display(L);
    struct zt_w *t = zt_tabs(cb);
    struct lw *u = neww(L, t);
    remember(L, t);
    int ud = lua_gettop(L);
    lua_newtable(L);                    /* the pages' names, kept with the widget */
    lua_setiuservalue(L, ud, 1);
    lua_Integer n = luaL_len(L, 1);
    for (lua_Integer k = 1; k <= n; k++) {
        lua_geti(L, 1, k);
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_geti(L, -1, 1);
        const char *name = luaL_checkstring(L, -1);
        char *c = dupstr(L, name);
        lua_pop(L, 1);
        lua_geti(L, -1, 2);
        struct lw *p = checkw(L, -1);
        zt_tab(t, c, p->w);
        lua_pop(L, 2);
    }
    u->fn = ref(L, 2);
    lua_settop(L, ud);
    return 1;
}
/* a canvas: paint(c, x, y, w, h) with the part to draw (the canvas's own coordinates), input(c, event) */
static struct zt_w *painting;           /* the canvas being painted (its drawing methods' window and offset) */
static void can_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    struct lw *u = w->user;
    lua_State *L = LS;
    if (!u) return;
    struct zt_w *was = painting;
    painting = w;
    push_w(w);
    lua_pushinteger(L, x - w->x);
    lua_pushinteger(L, y - w->y);
    lua_pushinteger(L, ww);
    lua_pushinteger(L, hh);
    call(u->fn, 5, 0);
    painting = was;
}
static int can_input(struct zt_w *w, const struct dpyev *e)
{
    struct lw *u = w->user;
    lua_State *L = LS;
    if (!u || u->fn2 == LUA_NOREF) return 0;
    push_w(w);
    lua_createtable(L, 0, 6);
    lua_pushstring(L, e->type == EV_KEY ? "key" : e->type == EV_BUTTON ? ((e->code & 0x80) ? "release" : "press") :
                   e->type == EV_MOTION ? "motion" : "other");
    lua_setfield(L, -2, "kind");
    lua_pushinteger(L, e->x - w->x);
    lua_setfield(L, -2, "x");
    lua_pushinteger(L, e->y - w->y);
    lua_setfield(L, -2, "y");
    lua_pushinteger(L, e->code & 0x7F);
    lua_setfield(L, -2, e->type == EV_KEY ? "code" : "button");
    if (e->type == EV_BUTTON) {
        lua_pushboolean(L, e->arg == 2);
        lua_setfield(L, -2, "double");
    }
    if (e->type == EV_KEY && e->ch[0]) {
        int n = 0;
        while (n < 4 && e->ch[n]) n++;
        lua_pushlstring(L, (const char *)e->ch, (size_t)n);
        lua_setfield(L, -2, "char");
    }
    return call(u->fn2, 2, 1);
}
static int l_canvas(lua_State *L)
{
    lua_settop(L, 4);                  /* (missing arguments nil: the widget is pushed above them) */
    int w = (int)luaL_checkinteger(L, 1), h = (int)luaL_checkinteger(L, 2);
    need_display(L);
    struct lw *u = neww(L, zt_canvas(w, h, can_paint, lua_isnoneornil(L, 4) ? 0 : can_input));
    u->fn = ref(L, 3);
    u->fn2 = ref(L, 4);
    remember(L, u->w);
    return 1;
}

/* ---- a widget's methods ---- */
static int m_text(lua_State *L)
{
    struct lw *u = checkw(L, 1);
    const char *t = luaL_checkstring(L, 2);
    if (u->buf) {                       /* a field */
        snprintf(u->buf, FIELDCAP, "%s", t);
        u->w->len = u->w->cur = (unsigned short)strlen(u->buf);
        u->w->top = 0;
        zt_draw(u->w);
        return 0;
    }
    char *c = dupstr(L, t), *old = u->text;
    u->text = c;
    zt_settext(u->w, c);
    free(old);
    return 0;
}
static int m_value(lua_State *L)
{
    struct lw *u = checkw(L, 1);
    struct zt_w *w = u->w;
    if (u->buf) {
        lua_pushlstring(L, u->buf, w->len);
        return 1;
    }
    switch (w->kind) {
    case ZW_CHECK: case ZW_RADIO: lua_pushboolean(L, w->value); return 1;
    case ZW_LIST: case ZW_TABLE: case ZW_TABS: case ZW_SEGMENT:
        if (w->value < 0) lua_pushnil(L); else lua_pushinteger(L, w->value + 1);
        return 1;
    case ZW_LABEL: case ZW_HEAD: case ZW_BUTTON:
        lua_pushstring(L, u->text ? u->text : "");
        return 1;
    }
    lua_pushinteger(L, w->value);
    return 1;
}
static int m_set(lua_State *L)
{
    struct lw *u = checkw(L, 1);
    struct zt_w *w = u->w;
    int v;
    if (lua_isboolean(L, 2)) v = lua_toboolean(L, 2);
    else v = (int)luaL_checkinteger(L, 2);
    if (w->kind == ZW_LIST || w->kind == ZW_TABLE || w->kind == ZW_TABS || w->kind == ZW_SEGMENT)
        v -= 1;
    if (w->kind == ZW_SEGMENT) {        /* (zt_set takes no segment: its value and a drawing) */
        w->value = v;
        zt_draw(w);
    } else
        zt_set(w, v);
    return 0;
}
static int m_items(lua_State *L)
{
    struct lw *u = checkw(L, 1);
    if (u->w->kind != ZW_LIST && u->w->kind != ZW_TABLE)
        return luaL_argerror(L, 1, "not a list or a table");
    int r = rows_copy(L, 2, u->w->kind == ZW_TABLE);
    if (u->rows != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, u->rows);
    u->rows = r;
    lua_rawgeti(L, LUA_REGISTRYINDEX, r);
    int n = (int)lua_rawlen(L, -1);
    lua_pop(L, 1);
    zt_setcount(u->w, n);
    if (u->w->value >= n) zt_set(u->w, n - 1);
    zt_draw(u->w);
    return 0;
}
static int m_enable(lua_State *L) { zt_enable(checkw(L, 1)->w, lua_isnone(L, 2) || lua_toboolean(L, 2)); return 0; }
static int m_flag(lua_State *L, int f) { struct lw *u = checkw(L, 1); u->w->flags |= (unsigned char)f; lua_settop(L, 1); return 1; }
static int m_grow(lua_State *L) { return m_flag(L, ZWF_GROW); }
static int m_fill(lua_State *L) { return m_flag(L, ZWF_FILL); }
static int m_default(lua_State *L) { return m_flag(L, ZWF_DEFAULT); }
static int m_dim(lua_State *L) { return m_flag(L, ZWF_DIM); }
static int m_size(lua_State *L)        /* the least size, in pixels */
{
    struct lw *u = checkw(L, 1);
    u->w->sw = (short)luaL_optinteger(L, 2, 0);
    u->w->sh = (short)luaL_optinteger(L, 3, 0);
    lua_settop(L, 1);
    return 1;
}
static int m_secret(lua_State *L) { zt_secret(checkw(L, 1)->w, lua_isnone(L, 2) || lua_toboolean(L, 2)); return 0; }
static int m_redraw(lua_State *L)
{
    struct lw *u = checkw(L, 1);
    if (lua_isnoneornil(L, 2))
        zt_draw(u->w);
    else
        zt_draw_part(u->w, u->w->x + (int)luaL_checkinteger(L, 2), u->w->y + (int)luaL_checkinteger(L, 3),
                     (int)luaL_checkinteger(L, 4), (int)luaL_checkinteger(L, 5));
    return 0;
}
static int m_add(lua_State *L)          /* a box's widget added at its end */
{
    struct lw *b = checkw(L, 1), *c = checkw(L, 2);
    if (b->w->kind != ZW_VBOX && b->w->kind != ZW_HBOX && b->w->kind != ZW_GROUP)
        return luaL_argerror(L, 1, "not a box");
    if (c->w->parent)
        return luaL_argerror(L, 2, "this widget is in a box already");
    zt_add(b->w, c->w);
    if (b->w->win) zt_draw(b->w);
    return 0;
}
static int canvas_check(lua_State *L, struct lw **u)
{
    *u = checkw(L, 1);
    if ((*u)->w->kind != ZW_CANVAS || !(*u)->w->win)
        return luaL_argerror(L, 1, "not a canvas in a window");
    if (painting != (*u)->w)
        return luaL_error(L, "zt: a canvas draws only inside its paint function (ask for it with :redraw)");
    return 0;
}
static int m_fill_rect(lua_State *L)
{
    struct lw *u;
    canvas_check(L, &u);
    struct zt_w *w = u->w;
    zt_fill(w->win->id, w->x + (int)luaL_checkinteger(L, 2), w->y + (int)luaL_checkinteger(L, 3),
            (int)luaL_checkinteger(L, 4), (int)luaL_checkinteger(L, 5), colour(L, 6, zt_th.col[ZC_TEXT]));
    return 0;
}
static int m_print(lua_State *L)
{
    struct lw *u;
    canvas_check(L, &u);
    struct zt_w *w = u->w;
    size_t n;
    const char *s = luaL_checklstring(L, 4, &n);
    zt_text(w->win->id, font(L, 6), w->x + (int)luaL_checkinteger(L, 2), w->y + (int)luaL_checkinteger(L, 3),
            colour(L, 5, zt_th.col[ZC_TEXT]), -1, s, (int)n);
    return 0;
}
static int m_textwidth(lua_State *L)
{
    size_t n;
    checkw(L, 1);
    const char *s = luaL_checklstring(L, 2, &n);
    lua_pushinteger(L, zt_textw(font(L, 3), s, (int)n));
    return 1;
}
static int m_width(lua_State *L) { lua_pushinteger(L, checkw(L, 1)->w->w); lua_pushinteger(L, checkw(L, 1)->w->h); return 2; }

/* ---- windows ---- */
struct lwin { struct zt_win *z; int onclose, onkey, onmenu; };
static void win_close(struct zt_win *z)
{
    struct lwin *u = z->user;
    if (u && u->onclose != LUA_NOREF) {  /* (onclose decides: it may close the window or keep it) */
        call(u->onclose, 0, 0);
        return;
    }
    zt_close(z);
    if (u) u->z = 0;
    if (--nwins <= 0)
        zt_quit();
}
static void win_key(struct zt_win *z, int code)
{
    struct lwin *u = z->user;
    if (!u || u->onkey == LUA_NOREF) return;
    lua_pushinteger(LS, code);
    call(u->onkey, 1, 0);
}
static void win_menu(struct zt_win *z, int menu, int item)
{
    struct lwin *u = z->user;
    if (!u || u->onmenu == LUA_NOREF) return;
    lua_pushinteger(LS, menu + 1);
    lua_pushinteger(LS, item + 1);
    call(u->onmenu, 2, 0);
}
static int l_window(lua_State *L)
{
    const char *t = luaL_checkstring(L, 1);
    struct lw *r = checkw(L, 2);
    int ww = (int)luaL_optinteger(L, 3, 0), hh = (int)luaL_optinteger(L, 4, 0);
    need_display(L);
    lua_settop(L, 2);
    struct lwin *u = lua_newuserdatauv(L, sizeof *u, 1);
    u->onclose = u->onkey = u->onmenu = LUA_NOREF;
    luaL_setmetatable(L, NMETA);
    char *c = dupstr(L, t);
    u->z = zt_window(c, r->w, ww, hh);
    if (!u->z)
        return luaL_error(L, "zt: the window could not open (%s)", zl_zwhy("refused"));
    u->z->user = u;
    u->z->close = win_close;
    u->z->key = win_key;
    u->z->menu = win_menu;
    nwins++;
    keep(L, -1);
    return 1;
}
static struct lwin *checkwin(lua_State *L) { return luaL_checkudata(L, 1, NMETA); }
static int n_close(lua_State *L)
{
    struct lwin *u = checkwin(L);
    if (u->z) {
        zt_close(u->z);
        u->z = 0;
        if (--nwins <= 0)
            zt_quit();
    }
    return 0;
}
static int n_menu(lua_State *L)
{
    struct lwin *u = checkwin(L);
    const char *t = luaL_checkstring(L, 2);
    if (!u->z) return 0;
    if (u->onmenu != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, u->onmenu);
    u->onmenu = ref(L, 3);
    lua_pushinteger(L, zt_menu(u->z, t));
    return 1;
}
static int n_set(lua_State *L)          /* win.onclose = fn, win.onkey = fn */
{
    struct lwin *u = checkwin(L);
    const char *k = luaL_checkstring(L, 2);
    int *slot = !strcmp(k, "onclose") ? &u->onclose : !strcmp(k, "onkey") ? &u->onkey : 0;
    if (!slot)
        return luaL_error(L, "zt: a window has no field %s (onclose, onkey)", k);
    if (*slot != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, *slot);
    *slot = ref(L, 3);
    return 0;
}
static int n_get(lua_State *L)
{
    checkwin(L);
    luaL_getmetafield(L, 1, "methods");
    lua_getfield(L, -1, luaL_checkstring(L, 2));
    return 1;
}

/* ---- the loop and timers ---- */
#define NTIMER 32
static struct { unsigned due, every; int fn, on; } timers[NTIMER];
static int l_timer(lua_State *L)
{
    int ms = (int)luaL_checkinteger(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    int k;
    for (k = 0; k < NTIMER && timers[k].on; k++)
        ;
    if (k == NTIMER)
        return luaL_error(L, "zt: more than %d timers", NTIMER);
    unsigned t = (unsigned)(ms < 10 ? 1 : ms / 10);
    timers[k].due = (unsigned)sys_ticks() + t;
    timers[k].every = lua_toboolean(L, 3) ? t : 0;
    timers[k].fn = ref(L, 2);
    timers[k].on = 1;
    int *h = lua_newuserdatauv(L, sizeof *h, 0);
    *h = k;
    luaL_setmetatable(L, TMETA);
    return 1;
}
static int t_stop(lua_State *L)
{
    int k = *(int *)luaL_checkudata(L, 1, TMETA);
    if (k >= 0 && k < NTIMER && timers[k].on) {
        timers[k].on = 0;
        luaL_unref(L, LUA_REGISTRYINDEX, timers[k].fn);
    }
    return 0;
}
static int l_run(lua_State *L)
{
    need_display(L);
    for (;;) {
        int wait = -1;
        unsigned now = (unsigned)sys_ticks();
        for (int k = 0; k < NTIMER; k++)
            if (timers[k].on) {
                int d = (int)(timers[k].due - now);
                if (d < 0) d = 0;
                if (wait < 0 || d < wait) wait = d;
            }
        int r = zt_step(wait);
        if (r <= 0)
            break;
        now = (unsigned)sys_ticks();
        for (int k = 0; k < NTIMER; k++)
            if (timers[k].on && (int)(now - timers[k].due) >= 0) {
                int f = timers[k].fn;
                if (timers[k].every)
                    timers[k].due = now + timers[k].every;
                else
                    timers[k].on = 0;
                call(f, 0, 0);
                if (!timers[k].on && !timers[k].every)
                    luaL_unref(L, LUA_REGISTRYINDEX, f);
            }
    }
    return 0;
}
static int l_quit(lua_State *L) { (void)L; zt_quit(); return 0; }

/* ---- the clipboard, the file chooser, a message ---- */
static int l_copy(lua_State *L)
{
    size_t n;
    const char *s = luaL_checklstring(L, 1, &n);
    need_display(L);
    lua_pushboolean(L, dpy_clip_set(CLIP_TEXT, s, (unsigned)n) >= 0);
    return 1;
}
static int l_paste(lua_State *L)
{
    need_display(L);
    char type[16];
    unsigned len = 0;
    char *b = malloc(65536);
    if (!b) return luaL_error(L, "zt: out of memory");
    int r = dpy_clip_get(type, b, 65536, &len);
    if (r < 0 || strcmp(type, CLIP_TEXT)) lua_pushnil(L);
    else lua_pushlstring(L, b, r < 65536 ? (size_t)r : 65536);
    free(b);
    return 1;
}
static int choose_fn = LUA_NOREF;
static void chosen(const char *path)
{
    int f = choose_fn;
    choose_fn = LUA_NOREF;
    if (path) lua_pushstring(LS, path); else lua_pushnil(LS);
    call(f, 1, 0);
    if (f != LUA_NOREF) luaL_unref(LS, LUA_REGISTRYINDEX, f);
}
static int l_choose(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    need_display(L);
    static char title[64], dir[256], name[128];
    lua_getfield(L, 1, "title"); snprintf(title, sizeof title, "%s", luaL_optstring(L, -1, "Choose a file"));
    lua_getfield(L, 1, "dir"); snprintf(dir, sizeof dir, "%s", luaL_optstring(L, -1, ""));
    lua_getfield(L, 1, "name"); snprintf(name, sizeof name, "%s", luaL_optstring(L, -1, ""));
    lua_getfield(L, 1, "save"); int save = lua_toboolean(L, -1);
    lua_getfield(L, 1, "done");
    if (choose_fn != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, choose_fn);
    choose_fn = ref(L, -1);
    if (!dir[0]) { const char *h = getenv("HOME"); snprintf(dir, sizeof dir, "%s", h && *h ? h : "/"); }
    lua_pushboolean(L, zt_choose(title, dir, name[0] ? name : 0, save, chosen) != 0);
    return 1;
}
struct msgwin { struct zt_win *z; int fn; char *text; char *btn[3]; int n; };
static void msg_close(struct zt_win *z);
static void msg_button(struct zt_w *b)
{
    struct msgwin *m = b->user;
    int i = 0;
    while (i < m->n && strcmp(m->btn[i], b->text)) i++;
    lua_pushinteger(LS, i + 1);
    int f = m->fn;
    if (m->z) { zt_close(m->z); m->z = 0; }
    call(f, 1, 0);
}
static void msg_close(struct zt_win *z)
{
    struct msgwin *m = z->user;
    zt_close(z);
    m->z = 0;
    lua_pushnil(LS);
    call(m->fn, 1, 0);
}
static int l_message(lua_State *L)
{
    lua_settop(L, 4);                  /* (missing arguments nil: the widget is pushed above them) */
    const char *title = luaL_checkstring(L, 1), *text = luaL_checkstring(L, 2);
    need_display(L);
    struct msgwin *m = lua_newuserdatauv(L, sizeof *m, 0);
    memset(m, 0, sizeof *m);
    keep(L, -1);
    m->text = dupstr(L, text);
    if (lua_istable(L, 3)) {
        int n = (int)luaL_len(L, 3);
        for (int k = 0; k < n && k < 3; k++) {
            lua_geti(L, 3, k + 1);
            m->btn[m->n++] = dupstr(L, luaL_tolstring(L, -1, 0));
            lua_pop(L, 2);
        }
    }
    if (!m->n) m->btn[m->n++] = dupstr(L, "OK");
    m->fn = ref(L, 4);
    struct zt_w *box = zt_vbox(), *row;
    zt_add(box, zt_label(m->text));
    row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    zt_add(row, zt_space());
    for (int k = 0; k < m->n; k++) {
        struct zt_w *b = zt_add(row, zt_button(m->btn[k], msg_button));
        b->user = m;
        if (k == m->n - 1) b->flags |= ZWF_DEFAULT;
    }
    m->z = zt_window(dupstr(L, title), box, 0, 0);
    if (m->z) { m->z->user = m; m->z->close = msg_close; }
    lua_pushboolean(L, m->z != 0);
    return 1;
}
static int l_colour(lua_State *L) { need_display(L); lua_pushinteger(L, colour(L, 1, 0)); return 1; }
static int l_px(lua_State *L) { need_display(L); lua_pushinteger(L, zt_px((int)luaL_checkinteger(L, 1))); return 1; }
static int l_theme(lua_State *L)
{
    need_display(L);
    lua_createtable(L, 0, 4);
    lua_pushstring(L, zt_th.name); lua_setfield(L, -2, "name");
    lua_pushboolean(L, zt_th.dark); lua_setfield(L, -2, "dark");
    lua_pushnumber(L, zt_th.q / 2.0); lua_setfield(L, -2, "scale");
    lua_pushinteger(L, zt_th.unit); lua_setfield(L, -2, "unit");
    return 1;
}

static const luaL_Reg funcs[] = {
    { "vbox", l_vbox }, { "hbox", l_hbox }, { "group", l_group }, { "label", l_label }, { "head", l_head },
    { "button", l_button }, { "check", l_check }, { "radio", l_radio }, { "field", l_field }, { "list", l_list },
    { "table", l_table }, { "slider", l_slider }, { "progress", l_progress }, { "segment", l_segment },
    { "tabs", l_tabs }, { "sep", l_sep }, { "space", l_space }, { "canvas", l_canvas }, { "window", l_window },
    { "run", l_run }, { "quit", l_quit }, { "timer", l_timer }, { "copy", l_copy }, { "paste", l_paste },
    { "choose", l_choose }, { "message", l_message }, { "colour", l_colour }, { "px", l_px }, { "theme", l_theme },
    { 0, 0 } };
static const luaL_Reg wmethods[] = {
    { "text", m_text }, { "value", m_value }, { "set", m_set }, { "items", m_items }, { "enable", m_enable },
    { "grow", m_grow }, { "fill", m_fill }, { "default", m_default }, { "dim", m_dim }, { "size", m_size },
    { "secret", m_secret }, { "redraw", m_redraw }, { "add", m_add }, { "rect", m_fill_rect }, { "print", m_print },
    { "textwidth", m_textwidth }, { "dimensions", m_width }, { 0, 0 } };
static const luaL_Reg nmethods[] = { { "close", n_close }, { "menu", n_menu }, { 0, 0 } };

static const char SORT[] =
    "return function(t, c, d) table.sort(t, function(a, b) local x, y = a[c] or '', b[c] or '' "
    "local nx, ny = tonumber(x), tonumber(y) if nx and ny then x, y = nx, ny end "
    "if d then return x > y else return x < y end end) end";

int luaopen_zt(lua_State *L)
{
    LS = L;
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "zt.keep");
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "zt.byptr");
    if (luaL_dostring(L, SORT) != LUA_OK)
        return lua_error(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "zt.sort");
    luaL_newmetatable(L, WMETA);
    luaL_newlib(L, wmethods);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    luaL_newmetatable(L, NMETA);
    luaL_newlib(L, nmethods);
    lua_setfield(L, -2, "methods");
    lua_pushcfunction(L, n_get);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, n_set);
    lua_setfield(L, -2, "__newindex");
    lua_pop(L, 1);
    luaL_newmetatable(L, TMETA);
    lua_newtable(L);
    lua_pushcfunction(L, t_stop);
    lua_setfield(L, -2, "stop");
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    luaL_newlib(L, funcs);
    return 1;
}

/* registered for require (Lua's luaL_openlibs wrapped by the linker, as /bin/lua's zenix module) */
void __real_luaL_openlibs(lua_State *L);
void __wrap_luaL_openlibs(lua_State *L);
void __wrap_luaL_openlibs(lua_State *L)
{
    __real_luaL_openlibs(L);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_PRELOAD_TABLE);
    lua_pushcfunction(L, luaopen_zt);
    lua_setfield(L, -2, "zt");
    lua_pop(L, 1);
}

/* ---- the start: crt0-zl.S calls the library's _zlstart with this main; the C library's state is set as its own
 * start (libc/zenix/start.c) sets it, then Lua's main (lua.c, built with -Dmain=lua_main), then the C library's exit
 * (its streams flushed) ---- */
extern char **_zargv;
extern unsigned __zstart_tick;
void __libc_init_array(void);
int lua_main(int argc, char **argv);
static const char USAGE[] = "usage: zenith-lua [options] [script [argument...]]\n       zenith-lua [options] -\n";
int main(int argc, char **argv)
{
    __zstart_tick = (unsigned)sys_ticks();
    _zargv = argv;
    __libc_init_array();
    if (argc == 2 && !strcmp(argv[1], "--help")) { fputs(USAGE, stdout); exit(0); }
    if (argc == 2 && !strcmp(argv[1], "--version")) { printf("zenith-lua %s (Lua 5.4)\n", ZENIX_SERIES); exit(0); }
    for (int i = 1; i < argc; i++)      /* the program's name in the desktop: the script's */
        if (argv[i][0] != '-') {
            const char *b = strrchr(argv[i], '/');
            snprintf(progname, sizeof progname, "%s", b ? b + 1 : argv[i]);
            char *dot = strrchr(progname, '.');
            if (dot && !strcmp(dot, ".lua")) *dot = 0;
            break;
        }
    exit(lua_main(argc, argv));
}
