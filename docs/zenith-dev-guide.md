# Writing Zenith programs

This guide is installed by the package `zenith-dev` as `/usr/share/doc/zenith-dev/guide.md` (open it in zenith-mdview
or zenith-help). It shows how to write a desktop program for Zenith on Zenix itself, in C or in Lua, how to build,
run and debug it, and the few rules that keep a Zenith program small and fast. The design behind it is DESIGN D74
(`docs/d74-zenith-dev.md` in the source tree).

## 1. What you need

`zpkg -S zenith-dev` installs everything: the headers (`/usr/include/zenith`), the start file and the import list
(`/usr/lib/zenith`), `zenith-new`, `zenith-lua`, `zenith-debug`, the examples (`/usr/share/zenith-dev/examples`) and
this guide. It brings `devel` (tcc, zld, zas, zdb), `make` and `zenith` (the desktop and its kit) with it.

## 2. A first program in C

```
zenith-new hello
cd hello
make run
```

`zenith-new` makes three files. `main.c`:

```c
#include "libz.h"                 /* Zenix's small C library: strings, memory, files, printf to a descriptor */
#include "zt.h"                   /* the kit: windows and widgets */

static struct zt_w *label;
static int presses;
static char text[48];

static void pressed(struct zt_w *w)
{
    (void)w;
    presses++;
    snprintf(text, sizeof text, "Pressed %d times", presses);
    zt_settext(label, text);      /* the kit draws the label again - only the label */
}

int main(int argc, char **argv)
{
    if (zt_open("hello") < 0) {   /* the display, the theme, its fonts */
        dprintf(2, "hello: %s\n", zwhy("no desktop"));
        return 1;
    }
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Hello"));
    label = zt_add(box, zt_label("Not pressed yet"));
    zt_add(box, zt_button("Press me", pressed))->flags |= ZWF_DEFAULT;
    zt_window("Hello", box, 0, 0);
    zt_run();                     /* until the window's close gadget */
    zt_end();
    return 0;
}
```

The `Makefile` builds it with `tcc -zenith -g`, and has `make run`, `make debug` (zenith-debug), `make install` (the
program to `~/bin`) and `make clean`. `hello.app` is the launcher's entry (`name`, `exec`, `icon` lines).

In zenith-edit: Build -> New Zenith app... does the same and opens `main.c`; **F7** builds, **F5** runs, **Shift-F7**
debugs, **F8** goes to the next error.

### What `tcc -zenith` does

A Zenith program does not carry the kit: it is bound at load to the one copy of `/lib/libzt.1` every Zenith program
shares (DESIGN D72). `tcc -zenith` compiles against `/usr/include/zenith` (libz.h and the kit's headers) and links with
zld: `/usr/lib/zenith/crt0-zl.o`, your objects, the import list `/usr/lib/zenith/libzt.imp.ld` and libgcc. hello is
under 1 KB on the disk.

Two rules come with that:

- **Use libz, not the C library.** A Zenith program takes `malloc`, `snprintf`, `strlen`, the directory helpers and
  the rest from the library (libz.h lists them). There is no stdio and no floating-point printf (use Lua, or integer
  arithmetic). A function the library does not export fails to link with its name.
- **Never touch the register a5.** It points at the library's data. tcc never uses it; inline assembly naming a5 is
  refused, and zld refuses any object whose code uses it.

## 3. The kit's widgets

Everything is a `struct zt_w` in a tree of boxes. `zt_add(box, w)` returns `w`, so a widget can be made, added and
kept in one line. Flags: `ZWF_GROW` (takes spare room), `ZWF_FILL` (as wide or tall as its box), `ZWF_DEFAULT`
(Return presses it), `ZWF_DIM`, `ZWF_SMALL`, `ZWF_RIGHT`. A row with `ZWX_EVEN` in its `xflags` makes its growing
children equally wide whatever their words say (a pad of keys; a Zenith before 2026122808 leaves them uneven).

| Widget | Made by | Notes |
|---|---|---|
| boxes | `zt_vbox()`, `zt_hbox()`, `zt_group()` | a group is a card of controls |
| text | `zt_label(t)`, `zt_head(t)` | the kit keeps the pointer: keep the text alive |
| button | `zt_button(t, fn)` | `fn(w)` when pressed |
| check, radio | `zt_check(t, on, fn)`, `zt_radio(t, group, on, fn)` | `w->value` 0 or 1 |
| field | `zt_field(buf, cap, fn)` | edits your buffer; `fn` on Return; `zt_secret` for passwords |
| list | `zt_list(count, item, fn)` | `item(w, i)` returns row i's text; only shown rows are asked |
| table | `zt_table(cols, n, count, cell, fn)` | sortable, resizable columns; `w->sort` reorders your rows |
| grid | `zt_grid(count, item, icon, fn)` | icons with names |
| slider, progress | `zt_slider(min, max, v, fn)`, `zt_progress(v, max)` | |
| tabs | `zt_tabs(fn)`, `zt_tab(tabs, name, page)` | |
| segments | `zt_segment(labels, n, sel, fn)` | Day / Week / Month |
| inline bar | `zt_infobar()`, `zt_info(w, kind, text, buttons, n, fn)` | messages in the window, never a requester |
| canvas | `zt_canvas(w, h, paint, input)` | your own drawing (section 4) |
| file chooser | `zt_choose(title, dir, name, save, done)` | a window of its own; `done(path)` or `done(0)` |
| document view | `zt_docview(paint, input, fn)`, `zt_docview_set(w, total, top)` | a canvas with the kit's scroll bar: a page, a text (D112) |

Changing a widget: `zt_settext`, `zt_set` (a value, a list's choice, a tab), `zt_setcount` (a list's rows),
`zt_enable`, `zt_draw` (draw it again), `zt_rows(w, n)` (a list or a table n rows high, for small windows), and for a
table's marked rows and dragging rows out (D112): `w->mark`, `w->marked`, `w->dragout`. Files dropped on a window:
`zt_accept_drops(win, fn)`. A window shown in other sizes over time (a chooser, then a result): close it and open
another window on another root tree (`zt_close`, `zt_window_at` at the place you read before). Menus: `zt_menu(win, text)` puts them in the panel; `win->menu` gets the
picks. Keys no widget took: `win->key(win, code)`.

The examples show each: `list` (a list, a field, Add and Remove), `canvas`, `form` (checks, radios, a slider, a field,
a settings file).

## 4. Drawing: themes, scale, damage

Zenith draws only what changed, and every program follows the same three rules:

1. **Never draw outside a canvas.** The kit draws every widget when it changes and when the server asks; a program
   that changes a widget calls `zt_settext`, `zt_set` or `zt_draw`, never draws it itself.
2. **A canvas draws only the part it is given.** `paint(w, x, y, ww, hh)` is called with a damaged rectangle (window
   coordinates) and the kit clips to it. To show a change, ask for its rectangle with `zt_draw_part(w, x, y, ww, hh)`
   - the canvas example draws one dot's square for a click, not the whole canvas.
3. **Use the theme, not numbers.** Colours by role: `zt_th.col[ZC_ACCENT]`, `ZC_TEXT`, `ZC_FIELD`, `ZC_BORDER` ...;
   fonts by role: `ZF_UI`, `ZF_MONO`, `ZF_BOLD`, `ZF_SMALL`; sizes in grid units: `zt_px(units)`, the kit's heights `zt_th.control`, `zt_th.row` and (D112) `zt_lk.margin`,
   `zt_lk.bar`, `zt_lk.status`. A `struct zt_theme` of your own (for `zt_theme_read`) is fine: it never grows; the
   kit's newer values are in `zt_lk`, which only the kit allocates. Then every
   theme and the scales 1, 1.5 and 2 are right without a line of your own.

**The look is the user's (D112).** Fonts, spacing, the frames' styles, the colours, background pictures and the
window decorations come from the user's settings (`zenith-look(1)`, `zenith(1)`) and the theme; a program made of
the kit's widgets follows every one of them without a line of its own, also when they change while it runs (the kit
reads them again at `DPYS_THEME`; `zt_theme_hook` tells your program after). Lines starting `@NAME` are for the
program that opened the kit as NAME (`zt_open(NAME)`): give your program its own name there. In a canvas, draw the
background with the kit's colours (or `zt_bg_draw` for the class's picture) and blend text (`bg` -1) so a background
picture shows. `tools/zt-draw-check.py` lists every function that calls a drawing primitive outside a canvas:
Zenith's own programs keep that list at zero (docs/d112-zenith-prefs.md 10).

Drawing calls for a canvas: `zt_fill(win, x, y, w, h, rgb)`, `zt_text(win, font, x, y, fg, bg, s, n)` (bg -1: none),
`zt_textw(font, s, n)`, `zt_part(win, part, x, y, w, h)` (the theme's pictures), `zt_icon` and `zt_icon_draw`.

## 5. Keys and settings

Every key is configurable. Use the keys files' parser (`keys.h`): your built-in keys as text, the user's
`~/.config/NAME/keys` read after them (`keys_load`), `NAME -K` printing the defaults, `keys_find` for a key's action.
Settings are `setting value` lines with `#` comments in `~/.config/NAME/settings` (the form example reads and writes
one). Usage lines go to the error stream with status 2; `--help` and `--version` work everywhere (`zopt`).

## 6. The same in Lua

```
zenith-new -l hello
cd hello
make run              # zenith-lua main.lua
```

```lua
local zt = require "zt"
local presses = 0
local label = zt.label("Not pressed yet")
local button = zt.button("Press me", function()
    presses = presses + 1
    label:text("Pressed " .. presses .. " times")
end)
button:default()
zt.window("Hello", zt.vbox(zt.head("Hello"), label, button))
zt.run()
```

`zenith-lua` is Lua 5.4 with the whole C library (io, os, floats, string.format) and the module `zt`: `zt.vbox`,
`hbox`, `group`, `label`, `head`, `button`, `check`, `radio`, `field`, `list`, `table`, `slider`, `progress`,
`segment`, `tabs`, `sep`, `space`, `canvas`; `zt.window(title, root)`; `zt.run()`, `zt.quit()`; `zt.timer(ms, fn,
repeat)`; `zt.copy`, `zt.paste`; `zt.choose{...}`; `zt.message(title, text, buttons, fn)`; `zt.colour(role)`,
`zt.px(units)`, `zt.theme()`. A widget's methods: `:text`, `:value`, `:set`, `:items`, `:enable`, `:grow`, `:fill`,
`:default`, `:dim`, `:redraw`. A canvas's paint function gets its own coordinates and draws with `c:rect` and
`c:print` (section 4's rules hold). `man zenith-lua` has every name; the Lua examples are in
`/usr/share/zenith-dev/examples/lua`. In zenith-edit, F5 runs a `.lua` file through zenith-lua.

## 7. Debugging

`make debug`, or Shift-F7 in zenith-edit, opens `zenith-debug ./PROG`: the source with the current line marked, a
click in the margin for a breakpoint, **F5** continue, **F6** next, **F7** step, **F8** finish, **F9** a breakpoint on
the chosen line, the calls and the variables beside. It needs a `-g` build (the template's Makefile has it): tcc then
writes `PROG.map` and `PROG.dbg` beside the program. A crash: `zenith-debug -c PROG` opens it at its line. From a
shell, `zdb PROG` is the same debugger without a window.

## 8. Packaging

- **For yourself:** `make install` puts the program in `~/bin`.
- **In the launcher:** the `.app` file in `/usr/share/zenith/apps` (as root) lists it in Zenith's launcher.
- **As a package:** a zpkg package of your program, its `.app` and its manual page (`docs/man`'s plain format); see
  `man zpkg`.

## 9. What is frozen (the promise to your program)

Since D74 the kit's interface is frozen: every function of `/lib/libzt.1` keeps its slot and meaning for ever (new
ones are added at the end), the structs you reach into (`zt_w`, `zt_win`, `zt_theme`, `zt_prefs`, `zt_dmg`,
`dpyev` ...) only grow at their end, and a change that cannot keep that would come as `/lib/libzt.2` beside `.1`. A
program built today runs on every later Zenix; one built against a newer kit is refused by an older one with
"library too old", never run half bound.

## 10. Games: a screen of your own and the machine's chips

A program may open a screen beside the desktop (`display/display.h`: `dpy_screen`, docs/d55-screens.md) and use the
chips on it, without root (DESIGN D139, docs/d139-chips-for-programs.md):

- **The blitter:** `dpy_blit(records, n, wait)` from `display/dblit.h`. A record is the blitter's own registers; the
  memory is your own chip RAM (`sys_memalloc_chip`), the screen's planes included. Send small records many at a time.
  Compile `/usr/include/zenith/display/lib/dblit.c` with your program: only programs that blit carry it. A program built
  on a PC can have its own `.data` and `.bss` in chip RAM: `tools/mkzexe.py --chipdata`, and a screen's planes may then be one
  of its arrays (aligned to 8 bytes).
- **Sprites:** open the screen with `DPYSF_SPRITES`, put the sprites' data in the planes' memory and name the places
  with `SS_SPRITES`, or with `SS_PLANES`' a[2] for planes and sprites in one flip. A sprite moves when you write its
  control long, `dpy_sprite_at(x, y, lines)`; that is no call at all.
- **A band of the screen** that swaps between two pictures: `CO_PLANE`s at its first line in the Copper list, and `SS_COPPLANES` with
  their new offsets for each swap. `SS_COPPER` translates the whole list again.
- **The joystick:** `dpy_joy()` once a frame: `DPYJ_*`, 0 while your program is not in front.
- **The frame:** `dpy_vwait`.

With the desktop on a graphics card `dpy_screen` answers -ENODEV unless the screen has the flag `DPYSF_OVERCARD`: then the
monitor shows the Amiga's own picture as long as your screen is in front. A display server from before it answers -EINVAL:
try again without the flag. Do not take the screen's height from `dpy_h` then (it is the card's desktop's): 256 lines are
refused (-EINVAL) on an NTSC machine, 200 always fit.
