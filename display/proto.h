/* SPDX-License-Identifier: GPL-2.0-only */
/* The display protocol, version 1 (DESIGN D38 section 4, docs/d38-desktop.md): between displayd (the display server)
 * and its clients (libdisplay, display/display.h) and the window manager (zdesk). Frozen once released, as
 * kernel/fsproto.h: message types, structs and drawing orders only grow at the end, never change meaning
 * (docs/frozen-interfaces.md). Numbers claimed in docs/claims.md.
 *
 * One port, "display", created by displayd. A client calls it (SYS_call: synchronous, answered at once; the server
 * never waits for a client) with a struct umsg whose type is a DPY_* and whose a[0..3] are the arguments below; the
 * answer is the message's result (negative: -errno). Pointers in a request are the client's own memory: displayd
 * checks each one with SYS_peer before it reads or writes there.
 *
 * Events go the other way into a ring in the client's own memory, registered at DPY_HELLO together with a port of
 * the client's: displayd writes records into it with SYS_post (the kernel checks the ring is still the client's at
 * every write) and that wakes the client's poll (POLLPORT | POLLRDBAND on its port). A slow client never blocks the
 * server: a full ring sets DPYR_LOST, and the client asks for its windows' state again (DPY_WIN_INFO). */
#pragma once

#define DPY_PORTNAME    "display"
#define DPY_VERSION     1

/* ---- requests (umsg.type) ---- */
#define DPY_HELLO       1   /* a[0] struct dpyhello * -> the server's version, or -errno (a second hello -EBUSY) */
#define DPY_WIN_NEW     2   /* a[0] struct dpywin * -> the new window's id (1..), its place and size filled back */
#define DPY_WIN_SET     3   /* a[0] id, a[1] what (WS_*), a[2], a[3] */
#define DPY_WIN_CLOSE   4   /* a[0] id: the window goes */
#define DPY_DRAW        5   /* a[0] id, a[1] the orders (the client's memory), a[2] their bytes -> 0, or -EINVAL with
                             * the bad order's byte offset in a[3] */
#define DPY_FONT        6   /* a[0] the name ("topaz"), a[1] the size in pixels -> id << 16 | width << 8 | height: the
                             * 8 x 8 (id 0) for any name; a[0] 0: the desktop's font (DPYF_UI, its nominal width) */
#define DPY_IMAGE       7   /* a[0] struct dpyimage * -> the image's id (1..); the server keeps a copy */
#define DPY_PALETTE     8   /* a[0] u16 * (12 bits 0x0RGB), a[1] the room in entries -> the screen's depth */
#define DPY_BYE         9   /* the client leaves: its windows go */
#define DPY_WIN_INFO    10  /* a[0] id, a[1] struct dpyinfo * -> 0: the window's place, size, state, title */
#define DPY_IMAGE_FREE  11  /* a[0] id */
#define DPY_MENU        12  /* a[0] id, a[1] the window's menus (the client's memory), a[2] their bytes (at most
                             * DPY_MENUBIG; 0: none): "Title\tItem\tItem\nTitle\tItem..." - the bar draws them (D38
                             * revision 2), a pick comes back as EV_MENU (arg: the item, the sub-item + 1 << 8).
                             * D57: in a title or an item the bytes MNU_* below: menu := [MNU_OFF] title {\t item},
                             * item := {MNU_OFF|MNU_CHECKIT|MNU_CHECKED|MNU_BAR} label [MNU_KEY key]
                             * {MNU_SUB {flags} label [MNU_KEY key]} */
#define MNU_OFF         1   /* disabled (before a title: the whole menu) */
#define MNU_CHECKIT     2   /* room for a check mark */
#define MNU_CHECKED     3   /* checked (and MNU_CHECKIT) */
#define MNU_BAR         4   /* a separator, no label */
#define MNU_KEY         5   /* after the label: the shortcut's text */
#define MNU_SUB         6   /* after the label (and key): a sub-item */
#define DPY_SESSION     13  /* root only: a[0] the uid whose programs may use the desktop from now on (dlogin's, D38
                             * revision 3: the greeter's root, then the user's session, then root again) */
#define DPY_STAT        14  /* a[0] u32[6] (the client's memory): blits started, pixels drawn (a rectangle once for all
                             * its planes), glyphs drawn, DPY_DRAW batches, damage painted (a change of the windows),
                             * copies onto the screen; a[1] 1: then counted from 0 again. The tests' measure of what
                             * an action costs. a[1] 2: a[0] is u32[12], six more: a whole window's drag moves, their
                             * E-clock ticks, shows of the drawn screen onto the one on view (a whole drag draws off
                             * the screen), their ticks, the ticks waited for the beam, shows that missed its rule;
                             * a[1] 4 (D61): u32[15], three more: a card's pointer shows, their 100 Hz ticks from the
                             * kernel's record to the card, the most; a[1] 8 (D70 29, displayd-zenith only; the
                             * base build writes 15 at most): u32[17], two more: pixels pushed onto the card, the
                             * rectangles they came in */
#define DPY_MODE        15  /* a[0] the screen's mode (DPYM_*; DPYM_ASK: none changed) -> the mode now, or -EBUSY (a
                             * drag under way, the console not shown), -ENOMEM (no chip RAM for it: unchanged). Every
                             * client gets EV_SCREEN; windows are kept on the screen and drawn again (D38 "Screen
                             * modes": a preferences program's Test, Use and Cancel) */
#define DPYM_HIRES      0   /* 640 x 256 (PAL), 640 x 200 (NTSC) */
#define DPYM_LACE       1   /* hires interlaced: 640 x 512, 640 x 400 */
#define DPYM_RTG        2   /* (D43) a graphics card's screen, the size AmigaOS gave it (zenixboot RTG): only answered;
                             * asked for hires or interlace there, the answer is still DPYM_RTG and nothing changes */
#define DPYM_ASK        0xFF
/* D62 (docs/d62-screen-modes.md 5): super-hires, AGA only (-EINVAL elsewhere), 3 or 4 planes at the 64-bit fetch;
 * DPY_MODE's a[1]: the depth (0 as it is; 3, or 4 on AGA; -EINVAL another), and with a[1] not 0 the answer is the
 * mode | the depth << 8; a[1] DPYMD_ASK only asks for both */
#define DPYM_SHRES      3   /* 1280 x 256 (PAL), 1280 x 200 (NTSC) */
#define DPYM_SHRES_LACE 4   /* 1280 x 512, 1280 x 400 */
#define DPYMD_ASK       0xFF
#define DPY_FONT_INFO   16  /* a[0] a font (0 the 8 x 8, DPYF_UI the desktop's), a[1] struct dpyfont * (the client's
                             * memory) -> 0, its metrics and widths written there; -EINVAL another number. The
                             * desktop's font is /etc/zdesk/screen's "font NAME SIZE" (an AmigaOS bitmap font in
                             * /usr/share/fonts/amiga/), or the 8 x 8 when none is set or it could not be read
                             * (docs/d38-desktop.md "Fonts") */
#define DPY_FONT_SET    17  /* a[0] 32 bytes (the client's memory): the font's name, ended by a 0 (0: the 8 x 8), a[1] its
                             * size -> 0: the desktop's font from now on, every client told (EV_SCREEN with DPYS_FONT)
                             * and every window drawn again; -ENOENT (no such font or size), -EINVAL (a file that cannot
                             * be read), -ENOMEM: the font in use stays; -EBUSY (a drag). Any client of the desktop's
                             * session, as DPY_MODE (docs/d38-desktop.md "Preferences": Test, Use, Cancel) */
#define DPY_FONTNAME    32
/* DESIGN D55 (docs/d55-screens.md): a screen of the program's own, its mode and palette, its planes in its own chip
 * RAM, a Copper list displayd checks and translates. At most one a client; its events carry win 0. Each answer that
 * changes the picture is the vertical-blank count from which it shows (CON_VBLANK, libdisplay's dpy_vwait) */
#define DPY_SCREEN      18  /* a[0] struct dpyscr * -> the count, or -EINVAL, -EFAULT, -EBUSY, -ENODEV, -ENOMEM, -ENOSPC */
#define DPY_SCR_SET     19  /* a[0] what (SS_*), a[1], a[2] -> the count (SS_FRONT: 0), -ENOENT no screen */
#define DPY_SCR_CLOSE   20  /* -> 0: the screen goes (the desktop in front if it was) */
#define SS_PALETTE      1   /* a[1] first | count << 16, a[2] the colours (0x00RRGGBB): in place */
#define SS_COPPER       2   /* a[1] struct dpycop[], a[2] their count (0 .. ncop): a flip; -EINVAL with the index in a[3] */
#define SS_PLANES       3   /* a[1] plane 0's offset in the planes' memory: a flip; (D139) a[2], on a screen with
                             * DPYSF_SPRITES: SS_SPRITES' table, both from the same frame on; 0: the sprites as they are */
#define SS_FRONT        4   /* a[1] 1 in front, 0 behind (-EBUSY during a drag) */
#define SS_COLOURS      5   /* a[1] first instruction | count << 16, a[2] count colours: the next count CO_COLOURs from
                             * that instruction on (other instructions passed over) get them, in place; -EINVAL with
                             * a[3] the colours set when the list has fewer */
#define SS_POINTER      6   /* (D57 21.3) a[1] a struct dpyptr * (the client's memory) or 0: the pointer's picture
                             * while this screen is in front (its colours 17-19 the struct's), 0 the desktop's again
                             * -> 0; -EINVAL (a screen without DPYSF_POINTER, a hot spot out of range), -EFAULT */
#define SS_SPRITES      7   /* (D139, docs/d139-chips-for-programs.md 4) a[1] eight longs: where in the planes' memory each
                             * sprite's data is (the chips' own layout: two control words, two words a line, 16 pixels
                             * wide, two words of 0; even, on AGA a multiple of 8), ~0: none; a[2] 0: a flip. -EINVAL: a
                             * screen without DPYSF_SPRITES, a place outside the memory, sprite 0 with DPYSF_POINTER, or one the
                             * planes' fetch takes the time of (DPYSF_SCROLL leaves sprites 0-6 on OCS/ECS lores, all in
                             * hires; on AGA 0 alone in lores, 0-4 in hires). The data may be changed at any time by the
                             * program itself: at line 25 (NTSC 20) the chips read the first control words */
#define SS_COPPLANES    8   /* (D139 15) a[1] first instruction | count << 16, a[2] count offsets: the next count CO_PLANEs from
                             * that instruction on (others passed over) get them: a flip, checked as SS_COPPER checks them
                             * and without translating the list again. -EINVAL with a[3] the CO_PLANEs found (fewer
                             * than count, or as many: their fetch outside the memory), nothing changed; an older server: -EINVAL */
#define DPYSCR_COPMAX   1024
struct dpyptr {              /* SS_POINTER, WS_POINTER (D57 21.3): a pointer of the client's own (first size
                              * DPYPTR_FIRST 76) */
    unsigned short size;     /* DPYPTR_FIRST or more */
    signed char hotx, hoty;  /* its hot spot in the picture, 0..15 (lores pixels, lines) */
    unsigned short colour[3];   /* sprite colours 17-19, 0x0RGB (SS_POINTER only; WS_POINTER keeps the desktop's) */
    unsigned short pad;
    unsigned short image[32];   /* its picture: 16 rows of two words, sprite 0's own layout (as struct dpymouse) */
};
#define DPYPTR_FIRST    76
#define DPY_JOY         55  /* (D139 5) a[0] 1: the joystick's port -> DPYJ_* bits: what it does now, for the client in front
                             * (its screen, or its window with the keyboard), 0 for every other; asked once a frame. An older
                             * server: -EINVAL */
#define DPYJ_UP         1
#define DPYJ_DOWN       2
#define DPYJ_LEFT       4
#define DPYJ_RIGHT      8
#define DPYJ_FIRE       16
#define DPYJ_FIRE2      32
/* DESIGN D61 (docs/d61-mouse.md 5): the mouse's setting. Any client of the desktop's session, as DPY_MODE */
#define DPY_MOUSE       21  /* a[0] struct dpymouse * (the client's memory), a[1] DPYMO_SET or DPYMO_GET -> 0, -EINVAL
                             * (a value out of range: nothing changes), -EFAULT */
#define DPYMO_SET       0
#define DPYMO_GET       1   /* the setting in effect, and the pointer's place in x, y */
struct dpymouse {
    unsigned short size;     /* DPYMOUSE_FIRST or more */
    unsigned short speed;    /* percent: 100 moves one pixel of the screen a count at slow speed (10..800) */
    unsigned short mult;     /* percent (100..800): in a frame (a fiftieth of a second) the counts beyond thresh count
                              * this much (AmigaOS's acceleration; 100 is none) */
    unsigned char thresh;    /* 0..127 */
    unsigned char flags;     /* DPYMF_* */
    unsigned short dclick;   /* the double-click time, 100 Hz ticks (10..300) */
    signed char hotx, hoty;  /* the pointer's hot spot in its picture (0..15) */
    unsigned short colour[3];   /* the pointer's colours 1-3, 0x0RGB */
    unsigned short image[32];   /* its picture: 16 rows of two words, sprite 0's own layout (plane 0, plane 1) */
    short x, y;              /* DPYMO_GET: the pointer's place on the screen */
};
#define DPYMOUSE_FIRST  86
#define DPYMF_SWAP      1   /* the left and right buttons swapped */
/* DESIGN D63 (docs/d63-pistorm-gfx.md 8): a graphics card's picture, its size changed live where the server can (the
 * Pi's own picture). Any client of the desktop's session, as DPY_MODE */
#define DPY_CARD        22  /* a[0] struct dpycard * (the client's memory), a[1] DPYC_SET or DPYC_GET -> 0 (the struct
                             * filled with what is in effect), -ENODEV (no card, or one whose size counts only from the
                             * next start), -EINVAL, -E2BIG (too big for the output or the memory), -ENOMEM (no fast RAM
                             * for the pens), -EBUSY (a drag), -EIO (the HVS's list memory refused it), -EFAULT; an
                             * older server: -EINVAL */
#define DPYC_SET        0
#define DPYC_GET        1
struct dpycard {
    unsigned short size;        /* in: DPYCARD_FIRST or more */
    unsigned short flags;       /* out: DPYCF_* */
    unsigned short w, h;        /* DPYC_SET in: the size; out: the size in effect */
    unsigned char bits, pad;    /* DPYC_SET in: 8, 16 or 32; out: the picture's bits */
    unsigned short ow, oh;      /* out: the output's size (0: not known) */
    unsigned short pad2;
};
#define DPYCARD_FIRST   16
#define DPYCF_LIVE      1   /* DPYC_SET changes the size now */
#define DPYCF_PI        2   /* the Pi's own picture (D63) */
#define DPYCF_DRIVER    4   /* a card with a Zenix driver in the kernel (D65): the size changes live */
/* DESIGN D66 (docs/d66-ui-scaling.md 3.1): the desktop's scale on a card: the pens at the card's picture divided by it,
 * each enlarged by the server (frames, fonts, pictures, the pointer); programs see the logical size (dpy_w, dpy_h,
 * EV_SCREEN) and the scale (EV_SCREEN's y, the hello's scale). Any client of the desktop's session, as DPY_MODE */
#define DPY_SCALE       23  /* a[0] 0 asks, DPYSC_AUTO, or the scale in halves (2 1x, 3 1.5x, 4 2x, 6 3x, 8 4x), a[1] 0
                             * -> the scale in effect | DPYSCF_AUTO (auto's choice), -ENODEV (the chipset's screen),
                             * -EINVAL, -E2BIG (under 320 x 200), -ENOMEM (no fast RAM: nothing changed), -EBUSY (a
                             * drag); every client gets EV_SCREEN (the new size, y the scale); an older server -EINVAL */
#define DPYSC_AUTO      0xFF
#define DPYSCF_AUTO     0x100
/* DESIGN D57 (docs/d57-zine-guest.md 12.5): an AmigaOS window's picture, its planar canvas in the client's memory. One
 * band a request: the words covering x .. x + w times h lines times depth at most DPYCANVAS_BAND bytes (-E2BIG) */
#define DPY_CANVAS      24  /* a[0] the window, a[1] struct dpycanvas * -> 0, -ENOENT, -EINVAL, -E2BIG, -EFAULT, -ENOMEM */
struct dpycanvas {
    unsigned size;           /* DPYCANVAS_FIRST or more */
    unsigned data;           /* plane 0's first line (the inside's (0, 0)), the client's memory */
    unsigned pstride;        /* plane k + 1 starts this many bytes after plane k */
    unsigned short bpr;      /* a plane's line to its next */
    unsigned short depth;    /* planes, 1-4 */
    short x, y;              /* the rectangle of the inside to show */
    unsigned short w, h;
    unsigned char map[16];   /* (size DPYCANVAS_MAP or more, d57 22.12) the desktop's pen of each of the picture's; all 0:
                              * they are the desktop's already */
};
#define DPYCANVAS_FIRST 24
#define DPYCANVAS_MAP   40
#define DPYCANVAS_BAND  16384
/* DESIGN D70 (docs/d70-zenith.md 4.5): Zenith's server, the display server's second build (displayd-zenith), draws a
 * graphics card of 15-32 bits in RGB (its deep screen). The base displayd refuses these requests with an error (an
 * unknown request: -ENOSYS, or -ENOENT to the window manager's client) and skips the orders below by their length, so
 * a client asks DPY_CAPS once (any error: no RGB) and falls back to the pens */
#define DPY_CAPS        25  /* a[0] struct dpycaps * (the client's memory) -> 0, -EFAULT; filled up to its size */
struct dpycaps {
    unsigned short size;     /* in: DPYCAPS_FIRST or more: the server writes at most that many bytes */
    unsigned short flags;    /* DPYCAP_* */
    unsigned char bits;      /* the card picture's bits a pixel (15, 16, 24, 32; 8; 0 the chipset's screen) */
    unsigned char scale;     /* the screen's scale in halves (2: 1x), as the hello's */
    unsigned short w, h;     /* the screen's logical size, as the hello's */
    unsigned short fonts;    /* the font table's entries (DPY_FONT with DPYFN_LOAD), 0 none */
    unsigned short fontsfree;   /* of them free now */
    unsigned short pad;
    unsigned imgmax;         /* the bytes of IMG_ARGB images the client may hold now (its own limit or what is left of
                              * every client's, the smaller) */
    unsigned imgused;        /* this client's now */
};
#define DPYCAPS_FIRST   24
#define DPYCAP_RGB      1   /* O_RFILL, O_RTEXT, O_RIMAGE drawn exactly (else skipped, as by an older server) */
#define DPYCAP_ALPHA    2   /* IMG_ARGB images, alpha in O_RFILL and O_RIMAGE blended */
#define DPYCAP_AAFONT   4   /* DPYFN_SMOOTH: TrueType fonts drawn smooth (4-bit coverage) */
#define DPYCAP_SHARED   8   /* (D70 stage 4) shared images (DPY_IMAGE_NAME, DPY_IMAGE_FIND), O_NINE, DPY_WM_STYLE2,
                             * DPY_POINTER2 and EV_ENTER */
#define DPY_IMAGE_NAME  26  /* window manager only: a[0] one of its images (0: the name removed), a[1] a name (the
                             * client's memory: 1-31 bytes of 0x21-0x7E, then a 0) -> 0: any client may draw the image
                             * by its id from now on (O_IMAGE, O_RIMAGE, O_NINE); a name given before names this image
                             * from now on (the old one stays the manager's, unnamed). -EPERM (not the manager),
                             * -ENOENT (not its image; a[0] 0: no such name), -EINVAL (a bad name), -ENOSPC (the names'
                             * table full), -EFAULT. A named image freed (DPY_IMAGE_FREE, the manager's end) loses its
                             * name; an id once named is never given to another image in the server's life, and drawn
                             * after its image went it draws nothing (no error) */
#define DPY_IMAGE_FIND  27  /* a[0] a name (the client's memory, as DPY_IMAGE_NAME's) -> the named image's id (1-65535),
                             * -ENOENT, -EINVAL, -EFAULT. Ask again after EV_SCREEN with DPYS_THEME */
#define DPYIMG_NAME     32  /* a name's room, its 0 included */
#define DPY_FONT_FREE   28  /* a[0] a font id from DPY_FONT with DPYFN_LOAD: this client is done with it -> 0, -EINVAL
                             * (not one it holds); a font no client holds is freed and its id may name another */
#define DPY_TEXTW       29  /* a[0] a font (0, DPYF_UI or a table id), a[1] UTF-8 text (the client's memory), a[2] its
                             * bytes (at most DPY_TEXTMAX) -> its width in pixels, every code point counted (one the
                             * font lacks at the 8 x 8's 8); -EINVAL, -EFAULT */
#define DPY_TEXTMAX     4096
#define DPY_WM_STYLE2   30  /* window manager only: a[0] struct dpystyle2 * (the manager's memory; 0: DPY_WM_STYLE's
                             * frames again) -> 0: frames from pictures from now on (below), every client told
                             * (EV_SCREEN with DPYS_THEME) and every window drawn again (the kept copies dropped: each
                             * program draws its inside again); -EPERM, -EINVAL (a value out of range), -EFAULT,
                             * -ENODEV (not a deep screen; a[0] 0 is always taken), -EBUSY (a drag under way). The
                             * manager's end, or the screen no longer deep: DPY_WM_STYLE's frames (and drag) again */
#define DPY_POINTER2    31  /* window manager only: a[0] an image (its own or a named one; IMG_ARGB, at most 32 x 32; 0:
                             * the pointer of DPY_MOUSE again), a[1] its hot spot x << 8 | y -> 0: the desktop's
                             * pointer from now on on a deep screen (copied: the image may be freed); a program's own
                             * pointer (WS_POINTER, SS_POINTER) still wins while it is shown. -EPERM, -ENOENT, -EINVAL
                             * (not ARGB, too big, the hot spot outside), -ENODEV (not a deep screen) */
/* DPY_FONT's a[2] (D70; every older caller passed 0): DPYFN_LOAD: a[0] the name, a[1] the size in lines: a font of
 * the server's table, shared by every client that asks for it (held until DPY_FONT_FREE or the client's end): the
 * AmigaOS bitmap font /usr/share/fonts/amiga/NAME.font, else the TrueType /usr/share/fonts/truetype/NAME.ttf (drawn
 * once a size into /var/cache/fonts/NAME/, D51); with DPYFN_SMOOTH as well, the TrueType font smooth (DPYCAP_AAFONT;
 * an Amiga font of the name still wins). -> id << 16 | width << 8 | height (id 2 or more; width and height at most
 * 255), -ENOENT, -ENOSPC (the table full, or the client holds 8), -ENOMEM, -EINVAL (a bad name or size, a file that
 * cannot be read), -EFAULT; a server
 * without the table: the old answer (the 8 x 8) */
#define DPYFN_LOAD      1
#define DPYFN_SMOOTH    2

/* the window manager's (only after DPY_WM_HELLO; one window manager at a time) */
#define DPY_WM_HELLO    32  /* become the window manager -> 0, -EBUSY (another one), -EPERM (not the session's user) */
#define DPY_WM_STYLE    33  /* a[0] struct dpystyle *: frames from now on (and the screen's palette) */
#define DPY_WM_PLACE    34  /* a[0] id, a[1] x << 16 | y (the frame's top left), a[2] w << 16 | h (the inside), a[3] flags */
#define DPYPL_NEAR      1   /* the size to the nearest of the window's steps (keys that grow or shrink it by about a
                             * cell); without it, and on an older server, down to one */
#define DPY_WM_STACK    35  /* a[0] id, a[1] 0 to the front, 1 to the back, (D122) 2 to the back if it is the front
                             * shown window of its layer, else to the front (a depth gadget) */
#define DPY_WM_FOCUS    36  /* a[0] id (0: nobody): the keyboard's window */
#define DPY_WM_SHOW     37  /* a[0] id: shown (after DPY_WM_HIDE, or a new window's first showing) */
#define DPY_WM_HIDE     38  /* a[0] id, a[1] why (HIDE_MINIMISE, HIDE_WORKSPACE): not shown; a workspace's window
                             * gives up its kept copy */
#define DPY_WM_GRAB     39  /* a[0] struct dpykey *, a[1] how many (at most DPY_MAXGRAB): the keys the manager gets */
#define DPY_WM_DRAG     40  /* a[0] id, a[1] DRAG_* : the server follows the mouse until the button is released */
#define DPY_WM_CLOSE    41  /* a[0] id: ask the window's program to close it (EV_CLOSE) */
#define DPY_WM_KILL     42  /* a[0] id: the window goes now (a program that does not answer EV_CLOSE) */
#define DPY_WM_MENUGET  43  /* a[0] id, a[1] a buffer, a[2] its size -> the menus' bytes copied (DPY_MENU's text) */
#define DPY_WM_MENUPICK 44  /* a[0] id, a[1] the menu (0..), a[2] the item (0..): EV_MENU to the window's program */
#define MENUPICK_NULL   0xFFFF  /* (D57 (d)) with menu 255: the window's menus closed without a pick; only a WK_GUEST
                                 * window's client gets it (EV_MENU code 255), for any other window nothing is done */
#define MENUPICK_VERIFY 0xFFFE  /* (D57 (d)) with menu 255: its menus are about to show (the same rule) */
#define DPY_WM_PGRAB    45  /* a[0] one of the manager's windows: every pointer event goes to it until the buttons are
                             * all up (a menu held with the right button); -EINVAL if none is held */
#define DPY_WM_MENUROW  54  /* (docs/d122-workbench-themes.md 3.9) window manager only: a[0] a window, a[1] struct
                             * dpymenurow * filled with the row of menu titles in its frame (0: not wanted), a[2] the
                             * title drawn as open from now on, + 1 (0: none) -> 0, -ENOENT (no such window, or it has
                             * no row: no menus, no frame of the manager's, or mrow 0), -EFAULT. While a title is open
                             * the pointer over another one of that row is told too (EV_WM_FRAME, FP_MENU, arg 0) */
#define DPY_MENUROW_N   31
struct dpymenurow {
    short x, y, w, h;           /* the row on the screen */
    short n;                    /* its titles (a menu's number is its place; past the row's right end: not seen) */
    short t[DPY_MENUROW_N][2];  /* each one's left and right on the screen */
};
#define DPY_WM_BYE      46  /* the window manager leaves the role (dlogin before the user's session starts its own) */
#define DPY_WM_MOUSE    47  /* a[0] the mouse's acceleration: THRESHOLD | MULTIPLIER << 8 (the kernel's CON_MOUSE: in a
                             * frame, the counts beyond THRESHOLD count MULTIPLIER times; 0x100 none) */
#define DPY_DND         48  /* (D70 stage 9, a server with DPYCAP_SHARED; elsewhere an error) drag and drop between
                             * windows: a[0] what (DND_*) */
#define DND_START       1   /* a[1] struct dpydnd * (the client's memory): a drag of its data from the left button's
                             * press the client's window holds now; the data and type copied, the picture drawn with
                             * the pointer until the button is let go over a window with WF_DROP (EV_DROP DROP_DROP to
                             * its client), Esc or the right button (cancelled) -> the drag's handle (1-65535), -EBUSY
                             * (no left button held in one of the client's windows, another drag under way), -EINVAL
                             * (a size, flag or type out of range), -E2BIG (data past DPY_DNDMAX), -ENOENT (the
                             * picture not the client's nor named), -ENOMEM, -EFAULT */
#define DND_GET         2   /* a[1] a handle, a[2] struct dpydnd *: its type, flags, count and len (the data's bytes)
                             * written; at most len bytes (the struct's own len on the way in) into its data -> the
                             * data's bytes; -ENOENT (not the last drag, or its source left), -EPERM (not the client of
                             * its source or of the window it was dropped on), -EFAULT */
#define DND_CANCEL      3   /* a[1] a handle: the source ends its drag under way (DROP_END, nothing dropped) -> 0, -ENOENT */
#define DND_TYPE        24
#define DPYDND_FIRST    44
#define DPY_DNDMAX      16384
#define DNDF_MANY       1   /* several items: the picture shown as a small stack */
#define DND_PATHS       "paths"     /* absolute paths, each ended by a newline (a path with a newline is not dragged) */
struct dpydnd {
    unsigned short size;     /* DPYDND_FIRST or more */
    unsigned short flags;    /* DNDF_* */
    unsigned short image;    /* the picture shown with the pointer (an IMG_ARGB image of the client's or a named one,
                              * at most 32 x 32; 0 none) */
    signed char dx, dy;      /* its top left from the pointer's hot spot (-32..32) */
    unsigned short count;    /* the items (told to the target) */
    unsigned short pad;
    char type[DND_TYPE];     /* what the data is, 1-23 bytes of 0x21-0x7E, then a 0: DND_PATHS, or a client's own */
    unsigned data;           /* the data (the client's memory) */
    unsigned len;            /* its bytes (0 .. DPY_DNDMAX) */
};
#define DPY_WM_PAL8     49  /* (D70 stage 8) window manager only, a server with DPYCAP_SHARED: a[0] a[1] longs (the
                             * manager's memory), a[1] their count (0-DPY_PAL8MAX; 0: the server's own 8-bit palette
                             * again), a[2] the limit (0-255, in steps of a gun) -> 0: on an 8-bit card the deep screen
                             * is shown in the 16 pens, these colours and a small cube of the server's own from now on.
                             * Each long 0x00RRGGBB, with PAL8_START where a ramp (a run of colours in order) begins
                             * (the first always does); a colour within the limit of a ramp is dithered between two
                             * neighbouring colours of that ramp, any other colour in the cube. Kept on every depth
                             * for a later 8-bit picture. -EPERM (not the manager), -EINVAL (a count past
                             * DPY_PAL8MAX, a limit past 255, other bits set), -EFAULT. The manager's end: the server's
                             * own palette again */
#define DPY_PAL8MAX     112
#define PAL8_START      0x01000000
#define DPY_CLIP        50  /* (D70 stage 11, a server with DPYCAP_SHARED; elsewhere an error) the session's clipboard,
                             * one for every client: a[0] what, a[1] struct dpyclip * (the client's memory) */
#define CLIP_SET        1   /* the struct's type and its len bytes of data copied: the clipboard from now on -> its
                             * serial (1.., new at each set), -E2BIG (past DPY_CLIPMAX), -EINVAL (a bad type),
                             * -ENOMEM (the old one kept), -EFAULT */
#define CLIP_GET        2   /* the clipboard's type, its whole length (len) and serial written into the struct, and at
                             * most the struct's own len bytes of it into data -> the bytes written; -ENOENT (empty),
                             * -EINVAL (a size below DPYCLIP_FIRST), -EFAULT; both -ENODEV on a screen not deep */
#define DPY_CLIPMAX     65536
#define DPY_CLIPBIG     (1u << 20)  /* (D72) displayd-zenith takes up to 1 MB; an older server -E2BIG past DPY_CLIPMAX */
#define CLIP_TEXT       "text"  /* UTF-8 text, lines ended by a newline (the last may have none) */
#define CLIP_FILE       "file"  /* (D72) a file's absolute path (UTF-8, one line): "copy the file", for data too big
                                 * to hold (a screenshot past the server's room) */
struct dpyclip {
    unsigned short size;     /* DPYCLIP_FIRST or more */
    unsigned short pad;
    char type[16];           /* 1-15 bytes of 0x21-0x7E, then a 0: CLIP_TEXT, or a client's own */
    unsigned data;           /* the data (the client's memory) */
    unsigned len;            /* CLIP_SET: its bytes (0 .. DPY_CLIPMAX; D72 DPY_CLIPBIG); CLIP_GET: in, the room; out, the whole length */
    unsigned serial;         /* CLIP_GET: out, the clipboard's serial (0: never set) */
};
#define DPYCLIP_FIRST   32
/* DESIGN D24 (docs/d24-remote.md "Parity with the AmigaOS Wasabi"): the remote control's view of the desktop, for
 * wasabid. Root's callers only (-EPERM), no DPY_HELLO needed (the caller is not a client: it has no ring and no
 * windows); every server build answers it (an older server: -ENOTCONN, as any request before a hello). a[0] the op */
#define DPY_REMOTE      51
#define RM_INFO         1   /* a[1] struct dpyrinfo * -> 0, -EFAULT */
#define RM_PIXELS       2   /* a[1] struct dpyrpix *: the rectangle of the picture on the desktop (the screen's logical
                             * pixels, the overlays of a deep screen blended in, no pointer) as longs 0x00RRGGBB, row by
                             * row, into data -> the pixels written; -EINVAL (not inside the screen, empty), -E2BIG (more
                             * than len bytes or DPYR_PIXMAX), -ENODEV (no screen yet), -EFAULT */
#define DPYR_PIXMAX     65536
#define RM_WINS         3   /* a[1] struct dpyrwin[], a[2] their room (entries) -> the windows written, front first
                             * (minimised and other workspaces' too, as their state says), -EFAULT */
#define RM_MENUGET      4   /* a[1] a window's id, a[2] a buffer, a[3] its size -> its menus' bytes copied (DPY_MENU's
                             * text, as DPY_WM_MENUGET), -ENOENT, -EFAULT */
#define RM_MENUPICK     5   /* a[1] a window's id, a[2] the menu << 16 | the item (EV_MENU's arg: the item, the sub-item
                             * + 1 << 8) -> 0: EV_MENU to its program (as DPY_WM_MENUPICK); -ENOENT, -EINVAL */
#define RM_POINTER      6   /* a[1] x, a[2] y (the screen's logical pixels, signed), a[3] the buttons (GQ_*BUTTON) | the
                             * qualifiers (GQ_LSHIFT .. GQ_RAMIGA) | RMP_MOVE -> 0: with RMP_MOVE the pointer is put at x,
                             * y (clipped to the screen); the buttons are held from the next vertical blank until the next
                             * RM_POINTER (as CON_INPUT's mouse records); the qualifiers are added to the pointer's events
                             * until the next RM_POINTER, at most 1 s. -ENODEV: the desktop is not shown */
#define RMP_MOVE        0x10000
#define RM_FRONT        7   /* a[1] a window's id -> 0: to the front with the keyboard, as a click on it (with a window
                             * manager: EV_WM_CLICK to it, it decides), -ENOENT */
#define RM_UIASK        8   /* a[1] a WF_UI window's id -> 0: EV_UI to its program (its last answer dropped); -ENOENT,
                             * -EOPNOTSUPP (not WF_UI) */
#define RM_UIGET        9   /* a[1] the id, a[2] a buffer, a[3] its size -> the bytes of the answer to the last RM_UIASK
                             * (WS_UI's text, at most the size) and the answer dropped; -EAGAIN (none yet), -ENOENT */
#define RM_GADGETS      10  /* (D70 29, displayd-zenith only; the base build -EINVAL) a[1] a window's id, a[2] a buffer,
                             * a[3] its size -> the bytes of its frame's gadgets as WS_UI's lines ("KIND X Y W H - ID
                             * NAME", X and Y from the frame's top left: close 1 "close", button 2 "minimize", zoom 3
                             * "maximize", drag 4 "title" (the title bar), size 5 "size" (the resize corner; D122: the
                             * size gadget), D122: depth 6 "depth", button 7 "iconify", depth 8 "front",
                             * depth 9 "back"; KIND as an
                             * AmigaOS window's system gadgets in Wasabi), 0 none (no frame of the server's, a classic
                             * frame), -ENOENT, -EFAULT */
struct dpyrinfo {
    unsigned short size;     /* in: DPYRINFO_FIRST or more */
    unsigned short flags;    /* RMI_* */
    unsigned short con;      /* the console the server draws on (1-10; 0 none yet) */
    unsigned short w, h;     /* the screen's logical size (RM_PIXELS', RM_POINTER's, the windows' pixels) */
    unsigned char depth;     /* 32 the deep screen (RGB), 8 a card's pens, 1-4 planes (the chipset's) */
    unsigned char scale;     /* the screen's scale in halves (2: 1x), as the hello's */
    short x, y;              /* the pointer, logical */
    unsigned short buttons;  /* GQ_*BUTTON held */
    unsigned short focus;    /* the window with the keyboard (its id), 0 none */
    unsigned short nwin;     /* windows */
    unsigned short pad;
    unsigned changes;        /* moves on with the server's drawing (only != says something changed) */
    int wm;                  /* the window manager's pid, 0 none */
};
#define DPYRINFO_FIRST  32
#define RMI_SHOWN       1    /* the server's console is on the display (else a text console is) */
#define RMI_SCREEN      2    /* a program's own screen (DPY_SCREEN) is in front: RM_PIXELS reads the desktop behind it
                              * (the desktop on a card: x, y and RM_POINTER are in the Amiga's picture, 640 wide) */
#define RMI_DEEP        4    /* Zenith's deep screen */
struct dpyrpix {
    unsigned short size;     /* DPYRPIX_FIRST or more */
    unsigned short pad;
    short x, y;              /* the rectangle */
    unsigned short w, h;
    unsigned data;           /* the caller's memory, long-aligned */
    unsigned len;            /* its bytes */
};
#define DPYRPIX_FIRST   20
struct dpyrwin {
    unsigned short id, kind; /* the window's id, WK_* */
    unsigned short state;    /* WST_* (WST_FOCUS for the keyboard's) */
    unsigned short flags;    /* its WF_* */
    short fx, fy;            /* the frame's top left */
    unsigned short fw, fh;   /* the frame's size (the inside, the border, the title bar; no shadow) */
    short ix, iy;            /* the inside's top left */
    unsigned short iw, ih;   /* the inside's size */
    int pid;                 /* its program's */
    char name[16];           /* its program's name (DPY_HELLO's, DPY_NAME) */
    char title[40];          /* (DPY_TITLE) */
};
#define DPYRWIN_SIZE    84   /* (fixed: RM_WINS writes entries of exactly this size; a later field needs a new op) */
/* DESIGN D78 (docs/d78-media.md 5): a picture of 8-bit pixels and a palette in the client's memory, drawn into a window
 * by displayd-zenith (a video's frames: one pass from the client's bytes into the deep screen). The window's clip is
 * not used (as DPY_CANVAS); the base displayd answers -ENOSYS (an unknown request): ask DPY_CAPS for DPYCAP_PIXELS */
#define DPY_PIXELS      52  /* a[0] the window, a[1] struct dpypixels * -> 0, -ENOENT, -EINVAL, -EFAULT, -E2BIG */
struct dpypixels {
    unsigned short size;     /* DPYPIXELS_FIRST or more */
    unsigned char format;    /* PIXF_PAL8 */
    unsigned char scale;     /* 1-4: each pixel drawn scale x scale */
    unsigned data;           /* the rectangle's first pixel (the client's memory) */
    unsigned pal;            /* PIXF_PAL8: 256 longs 0x00RRGGBB (the client's memory; the top byte ignored) */
    unsigned short bpr;      /* bytes from a row to the next (at least w) */
    unsigned short w, h;     /* the rectangle in source pixels: w * h at most DPYPIX_MAX */
    short dx, dy;            /* its top left in the window's inside; drawn w * scale x h * scale */
    unsigned short pad[3];
    /* D113 (docs/d111-canvas-frames.md 2.2; size DPYPIXELS_D111 or more, a server with DPYCAP_PIXELS32): */
    unsigned short dw, dh;   /* PIXF_ARGB32: the drawn size (0, 0: w x h), each at most 4096; PIXF_PAL8: 0, 0 */
    short cx, cy;            /* PIXF_ARGB32: only cx..cx + cw, cy..cy + ch of the inside is drawn (the program's */
    unsigned short cw, ch;   /*   clip); cw 0: no clip, as before. PIXF_PAL8: all 0 */
};
#define DPYPIXELS_FIRST 28
#define DPYPIXELS_D111  40
#define PIXF_PAL8       1
#define PIXF_ARGB32     2   /* (D113) four bytes a pixel, premultiplied 0xAARRGGBB (a browser's canvas as it is): data
                             * 4-aligned, bpr a multiple of 4 and at least 4 * w, scale 1, pal 0; stretched (nearest
                             * pixel) to dw x dh, an opaque row written, a row with alpha blended */
/* DESIGN D137 (docs/d137-zine-rtg.md 4): an Amiga program's graphics-card screen as it is in its memory. The 40-byte form,
 * stretched (nearest pixel) and clipped as PIXF_ARGB32, scale 1, never blended; only a deep screen (elsewhere -EINVAL) */
#define PIXF_RGB32      3   /* four bytes a pixel, 0x00RRGGBB, the top byte ignored; data and bpr as PIXF_ARGB32's */
#define PIXF_RGB16      4   /* two bytes, RRRRRGGG GGGBBBBB (big-endian): data and bpr even, bpr at least 2 * w, pal 0 */
#define PIXF_LUT8       5   /* a byte, through pal (256 longs, as PIXF_PAL8's): bpr at least w */
#define DPYCAP_PIXFMT   256 /* (struct dpycaps' flags) DPY_PIXELS takes these three */
#define DPYCAP_PIXELS32 128 /* (struct dpycaps' flags, D113) DPY_PIXELS takes the 40-byte form and PIXF_ARGB32 */
#define DPYPIX_MAX      1048576
#define DPYCAP_PIXELS   16  /* (struct dpycaps' flags) the server takes DPY_PIXELS */
/* DESIGN D107 (docs/d94-render.md section 17): text turned and placed in fractions of a pixel, for the browser
 * (displayd-zenith; an older server draws such text upright and in whole pixels, the base displayd none of it) */
#define DPYCAP_TURN     32  /* (struct dpycaps' flags) O_RTEXT's TA_TURN */
#define DPYCAP_FRAC     64  /* (struct dpycaps' flags) O_RTEXT's TA_FRAC and DPY_FONT_FRAC */
#define DPY_FONT_FRAC   53  /* a[0] a table font (a smooth one), a[1] 256 bytes: each of code points 0-255 its exact
                             * advance minus its whole one (DPY_FONT_INFO's adv) in 1/64 pixel, a signed byte
                             * (-32 .. 32; all 0 for a font without fractions) -> 0, -EINVAL, -EFAULT */
#define DPY_UIMAX       8192 /* WS_UI's text */

/* DPY_WIN_SET's what */
#define WS_TITLE        1   /* a[2] the title (the client's memory, at most DPY_TITLE - 1 bytes) */
#define WS_SIZE         2   /* a[2] w << 16 | h: the inside's wanted size (with a manager: EV_WM_SIZE, it decides) */
#define WS_FRAME        3   /* (D57) a[2] FP_TITLE, FP_SIZE or FP_DEPTH: a press on the frame a WK_GUEST window draws
                             * itself, the left button's last (-EINVAL else): a drag as a server frame's press, from
                             * where it was (the grab dropped: the release goes to the drag; -> 1: let go before this
                             * call, the client has that release or gets it), or FP_DEPTH: to the back if it is
                             * the front shown window of its layer, else to the front (the focus kept) */
#define WS_FLAGS        4   /* (D57) a[2] the window's WF_* flags from now on */
#define WS_PLACE        5   /* (D57 (c)) a[2] x << 16 | y (signed): a WK_GUEST window's wanted frame place, a[3]
                             * w << 16 | h its inside (0: the present one); with a manager EV_WM_SIZE with both, it
                             * decides; EV_MOVED follows */
#define WS_STACK        6   /* (D57 (c)) a[2] 0 to the front, 1 to the back of its layer: a WK_GUEST window, the focus
                             * kept */
#define WS_POINTER      7   /* (D57 21.3) a[2] a struct dpyptr * or 0: a WK_GUEST window's pointer picture while it
                             * has the focus and no screen of its own is in front (the desktop's colours); 0 the
                             * desktop's again -> 0; -EINVAL (another kind, a hot spot out of range), -EFAULT,
                             * -ENOMEM */
#define WS_OVER         9   /* (D57 23.28) a[2] a window of the same client: this WK_GUEST window lies on it (a requester),
                             * raised, lowered, hidden and shown with it; 0 no more -> 0, -EINVAL (another kind, not
                             * the client's, itself, or one that lies on another) */
#define WS_UI           8   /* (D24 parity) a[2] the text (the client's memory), a[3] its bytes (0 .. DPY_UIMAX): the
                             * window's widgets, the answer to EV_UI (kept until wasabid reads it) -> 0, -EINVAL (too
                             * long, or not asked: no EV_UI since the last), -EFAULT. The text: a line a widget, "KIND\tX\tY\t
                             * W\tH\tFLAGS\tID\tLABEL\tVALUE\n", X, Y inside-relative, FLAGS letters (d disabled, s
                             * selected or checked, f the keyboard's) or "-", ID the program's own number for it (the same
                             * while its window's layout is), LABEL and VALUE UTF-8 without tabs or newlines; KIND a word
                             * (button, toggle, radio, string, list, row, prop, tab, label, progress, custom); a list's
                             * rows follow it as KIND row, VALUE the row's index, a box 0 0 0 0 when out of view */

/* DPY_WM_HIDE's why */
#define HIDE_MINIMISE   1
#define HIDE_WORKSPACE  2

/* DPY_WM_DRAG's modes */
#define DRAG_MOVE       1
#define DRAG_RESIZE     2
#define DRAG_OUTLINE    0x10 /* an outline (XOR) while dragging, the window moved once at the release */

#define DPY_TITLE       40
#define DPY_NAME        16
#define DPY_MAXGRAB     64
#define DPY_MENUMAX     512  /* the first limit; DPY_MENUBIG since D57 */
#define DPY_MENUBIG     4096

struct dpyhello {
    unsigned size;           /* sizeof (the first size: DPYHELLO_FIRST) */
    unsigned version;        /* DPY_VERSION */
    char name[DPY_NAME];     /* the program's name */
    unsigned ring;           /* the event ring: struct dpyring then records, in the client's memory */
    unsigned ringsize;       /* its bytes (at least 16 + 8 records) */
    int port;                /* the client's port: displayd posts into the ring through it (SYS_post POST_BUF) */
    unsigned short width, height, depth, id;    /* back: the screen and the client's number */
    unsigned short scale, pad;  /* (D66, size >= DPYHELLO_SCALE) back: the screen's scale in halves (2: 1x) */
};
#define DPYHELLO_FIRST  44
#define DPYHELLO_SCALE  48

/* the ring's head (the client's memory): displayd writes records and then head; the client reads and moves tail */
struct dpyring {
    unsigned head;           /* displayd: the next record it writes (a count, modulo nrec) */
    unsigned tail;           /* the client: the next record it reads */
    unsigned flags;          /* displayd: DPYR_* */
    unsigned nrec;           /* displayd at hello: the records the ring holds */
};
#define DPYR_LOST       1    /* records were dropped (a full ring): ask the windows' state again; the client clears it */

/* a window's request (DPY_WIN_NEW) */
struct dpywin {
    unsigned size;           /* sizeof (DPYWIN_FIRST) */
    unsigned short kind;     /* WK_* */
    unsigned short flags;    /* WF_* */
    short x, y;              /* the wanted place of the frame's top left (-1: the manager chooses); back: the place */
    unsigned short w, h;     /* the inside's wanted size in pixels; back: the size given */
    unsigned short minw, minh, maxw, maxh;      /* 0: no limit */
    unsigned short stepw, steph;                /* resizes in steps of this (a terminal's cell), 0: 1 */
    char title[DPY_TITLE];
};
#define DPYWIN_FIRST    68
#define WK_NORMAL       0
#define WK_DIALOG       1
#define WK_BAR          2    /* the manager's bar: no frame, always in front */
#define WK_DESKTOP      3    /* the manager's desktop: no frame, always at the back, the whole screen */
#define WK_GUEST        4    /* D57: no frame or shadow of the server's (an AmigaOS window draws its own); managed as
                              * WK_NORMAL otherwise */
#define WK_OVERLAY      5    /* D72: no frame or shadow, in front of the bars and every window, not the manager's (no
                              * EV_WM_NEW: shown where asked, given the keys); one a client (-EBUSY); a region picker */
#define WF_MOTION       1    /* motion events also without a button held */
#define WF_RMB          2    /* (D57) the program takes the right button: no EV_WM_CLICK for a right press on it */
#define WF_DROP         4    /* (D70 stage 9) the window takes drops (EV_DROP); a drag let go elsewhere is cancelled */
#define WF_NOFOCUS      16   /* (D57 22.6) a new window leaves the keys where they are while its own program has them */
#define WF_FRAME         32  /* (D57 22.8) a WK_GUEST window gets the server's frame all the same (an Amiga screen shown in a window) */
#define WF_BACK          64  /* (D57 22.19) a new window comes up behind the others, not active (an AppIcon) */
#define WF_PART         128  /* (D57 23.28) a part of another window of its program (a requester on it): not on the windows' list */
#define WF_UI           8    /* (D24 parity) the window's program answers EV_UI with WS_UI (its widgets, for wasabid) */

struct dpyinfo {             /* DPY_WIN_INFO */
    unsigned size;
    short x, y;              /* the frame's top left */
    unsigned short w, h;     /* the inside */
    short ix, iy;            /* the inside's top left on the screen */
    unsigned short state;    /* WST_* */
    unsigned short kind;
    int pid;                 /* the program's */
    char title[DPY_TITLE];
};
#define DPYINFO_FIRST   64
#define WST_SHOWN       1
#define WST_FOCUS       2
#define WST_MINIMISED   4
#define WST_WORKSPACE   8    /* hidden for a workspace */

struct dpyimage {            /* DPY_IMAGE: planar, rows of ((w + 15) / 16) words, plane after plane */
    unsigned size;
    unsigned short w, h, depth, flags;   /* depth 1..4; IMG_MASK: one more plane, the shape (1: drawn) */
    unsigned data;           /* the client's memory */
};
#define DPYIMAGE_FIRST  16
#define IMG_MASK        1
#define IMG_ARGB        2   /* (D70, DPYCAP_ALPHA) depth 32: rows of w longs, premultiplied 0xAARRGGBB (a gun above
                             * its alpha is taken as the alpha), 1-2048 x 1-2048, counted against dpycaps.imgmax
                             * (-ENOMEM past it); IMG_MASK not with it; the server keeps a copy in fast RAM */

struct dpykey {              /* DPY_WM_GRAB: a raw key code with exactly these qualifiers (in mask) */
    unsigned char code, flags;   /* DPYK_* (0 before 2026-12-23: the byte was padding, always 0) */
    unsigned short mask, qual;   /* GQ_* (usys.h): which qualifiers count, and their wanted state */
    unsigned short id;           /* the manager's own number, back in EV_WM_KEY */
};
#define DPYK_HOLD   1            /* after this key the server holds the keys that follow (in order, at most 16) until
                                  * the manager's next DPY_WM_GRAB, at most three seconds, then routes them by the
                                  * grabs then in force: the manager's answer (a menu's keys) is never overtaken */

/* the frame style (DPY_WM_STYLE) */
struct dpystyle {
    unsigned size;               /* sizeof (DPYSTYLE_FIRST) */
    unsigned short palette[16];  /* the screen's colours, 12 bits; at 8 colours the first 8 */
    unsigned char left, right, top, bottom;     /* border widths around the inside; top includes the title bar */
    unsigned char title;         /* the title bar's height within top (0: none) */
    unsigned char bevel;         /* 1: a light and a dark line on the border's edges (raised) */
    unsigned char shadow;        /* a drop shadow this many pixels right and down (0: none) */
    unsigned char centre;        /* the title centred (1) or left */
    unsigned char border[2], bar[2], text[2];   /* the colours [0] inactive [1] active */
    unsigned char light, dark;   /* the bevel's colours */
    unsigned char shadowc;       /* the shadow's colour */
    unsigned char stripes;       /* the active title bar striped every second line in this colour (0: none) */
    unsigned short gad[3];       /* the gadgets' images (DPY_IMAGE ids, 0 none): close, minimise, zoom */
    unsigned char gadx[3];       /* their place: a pixel from the left of the frame, or 128 + a pixel from the right */
    unsigned char drag;          /* the default drag: DRAG_OUTLINE or 0 (the whole window) */
};
#define DPYSTYLE_FIRST  64
/* frames from pictures (DPY_WM_STYLE2, D70 docs/d70-zenith.md 4.6). Pictures are image ids (the manager's own or named
 * ones; IMG_ARGB), 0 none. A window's frame is its picture frame[] stretched as a nine-part picture (O_NINE's rule,
 * insets fins) to the frame's rectangle, its middle under the inside never drawn; drawn opaque except its four
 * corners' squares (rtop x rtop at the top, rbot x rbot at the bottom), which are blended over what is under them
 * (rounded corners). Its shadow is the picture shadow[] stretched to the frame's rectangle grown by sext (left, top,
 * right, bottom), blended under the frame and over what is under it. The shadow and the corners are never drawn into
 * the screen's bitmap: they are blended where the screen is shown, only in its damage. Without a frame picture the
 * frame is frame_rgb, square */
struct dpystyle2 {
    unsigned short size;         /* DPYSTYLE2_FIRST or more */
    unsigned short flags;        /* DS2_* */
    unsigned char left, right, top, bottom;     /* the frame around the inside (0-64; top includes the title bar) */
    unsigned char title;         /* the title bar's lines from the frame's top (at most top; 0: none) */
    unsigned char rtop, rbot;    /* the see-through corners (0-32; rtop at most top, rbot at most bottom) */
    unsigned char gamma;         /* smooth text's gamma in tenths (10-30: 10 linear, more makes thin stems darker on
                                  * light colours); 0 the server's own (12) */
    unsigned short font;         /* the title's font: DPYF_UI, or a font of the table (another number: DPYF_UI) */
    unsigned char gady;          /* the gadgets' top line from the frame's top */
    unsigned char ty;            /* the title's top line from the frame's top (0: centred in the title bar) */
    unsigned title_rgb[2];       /* the title's colour, [0] inactive, [1] active: 0x00RRGGBB */
    unsigned frame_rgb[2];       /* the frame's colour where it has no picture */
    unsigned short frame[2];     /* the frame's pictures, [0] inactive, [1] active */
    unsigned char fins[4];       /* their insets: left, top, right, bottom */
    unsigned short shadow[2];    /* the shadow's pictures, inactive and active (0: no shadow) */
    unsigned char sins[4];       /* their insets */
    unsigned char sext[4];       /* the shadow's rectangle: the frame's grown by these (0-64) left, top, right, bottom */
    unsigned short gad[9];       /* the gadgets: close, minimise, zoom, each normal, under the pointer, pressed (a state
                                  * without a picture: the normal one; no normal one: no such gadget) */
    unsigned char gadx[3];       /* their places as dpystyle's gadx: a pixel from the frame's left, 128 + a pixel from
                                  * its right, 0 none */
    unsigned char drag;          /* the default drag: DRAG_OUTLINE or 0 (the whole window), as dpystyle's */
    unsigned char tpad;          /* the title's least gap to a gadget and to the frame's edges */
    unsigned char pad;
    /* D122 (docs/d122-workbench-themes.md 3.1; size DPYSTYLE2_D122 or more, else these are 0): more gadgets */
    unsigned short gad2[15];     /* iconify, depth, front, back, size: each normal, under the pointer, pressed (as
                                  * gad); depth: to the back if in front, else to the front; front and back: one way */
    unsigned char gadx2[4];      /* iconify's, depth's, front's and back's places as gadx (0 none); the size gadget sits
                                  * in the frame's bottom right corner, its rectangle the size area (else a 12 x 12
                                  * corner) */
    /* the menus in the window (docs/d122-workbench-themes.md 3.9; size DPYSTYLE2_MROW or more, else these are 0) */
    unsigned char mrow;          /* a framed window with menus (DPY_MENU) has a row of its titles this high (at most
                                  * 64; 0 none) between the title bar and its inside */
    unsigned char mpad;          /* a title's room at its left and at its right */
    unsigned char mpad2[2];
    unsigned short mfont;        /* the row's font, as font */
    unsigned mrgb[5];            /* 0x00RRGGBB: the row, its text, a disabled title, the open title's fill, its text */
};
#define DPYSTYLE2_FIRST 76
#define DPYSTYLE2_D122  110
#define DPYSTYLE2_MROW  136
#define DS2_CENTRE      1        /* the title centred in its bar (else after the left gadgets) */
#define DS2_TEXTBG      2        /* (D122) the title on a fill of frame_rgb (a gap of 2 pixels round it), over a
                                  * patterned bar: Workbench 1.3's stripes */
#define DS2_TAB         4        /* the title bar is a tab at the frame's top left, as wide as its title and gadgets need
                                  * (their places from the tab's edges); rtop is then 0 */

/* a screen of its own (DPY_SCREEN, DESIGN D55 section 3) */
struct dpyscr {
    unsigned size;               /* sizeof (DPYSCR_FIRST) */
    unsigned short w, h;         /* 320 (lores) or 640 (hires); 1 .. the display's lines (twice with DPYSF_LACE, even) */
    unsigned short depth;        /* planes 1-8 (OCS/ECS: lores 1-6, hires 1-4) */
    unsigned short flags;        /* DPYSF_* */
    unsigned planes;             /* the planes' memory: the base of a chip RAM region the client's memalloc gave, or (D139 14)
                                 * a place in the client's own data where that is in chip RAM (mkzexe.py --chipdata) */
    unsigned bytes;              /* the part every fetch stays in: [planes, planes + bytes) */
    unsigned pstride;            /* plane k + 1 is this many bytes after plane k */
    unsigned short bpr;          /* a plane's line to its next line */
    unsigned short ncop;         /* the most instructions SS_COPPER gives (0 .. DPYSCR_COPMAX) */
    unsigned short ncol;         /* colours in palette (0 .. 256; 32 on OCS/ECS) */
    unsigned short pad;
    unsigned palette;            /* ncol colours, 0x00RRGGBB */
};
#define DPYSCR_FIRST    36
#define DPYSF_LACE      1        /* interlaced */
#define DPYSF_HAM       2        /* HAM6 (6 planes) or HAM8 (8, AGA) */
#define DPYSF_EHB       4        /* Extra Half-Brite (6 planes) */
#define DPYSF_SCROLL    8        /* one more fetch unit on the left of each line (2 bytes OCS/ECS, 8 AGA) */
#define DPYSF_BACK      16       /* opened behind the desktop */
#define DPYSF_MOTION    32       /* EV_MOTION also without a button held */
#define DPYSF_POINTER   64       /* (D57 (f)) the desktop's pointer as sprite 0 (its colours 17-19); an older server: -EINVAL */
#define DPYSF_HAMTOP   128      /* (D57 22.17) HAM8 whose control planes are the client's top two, as AmigaOS's BitMaps are; an
                                 * older server: -EINVAL */
#define DPYSF_SPRITES  256      /* (D139) the eight sprites are the client's (SS_SPRITES), none at first; the palette has at
                                 * least 32 colours: the sprites' are 16-31 (17-19 the pointer's too, with DPYSF_POINTER); an
                                 * older server: -EINVAL */
#define DPYSF_OVERCARD 512      /* (D139 13) also while the desktop is on a graphics card: the monitor shows the Amiga's own
                                 * picture as long as this screen is in front (the Pi's HDMI, a card with a monitor switch).
                                 * -ENODEV as without it where the picture cannot be switched; an older server: -EINVAL */
struct dpycop { unsigned short op, a, b, c; };  /* SS_COPPER's instructions, in screen order */
#define CO_WAIT         1        /* a the line (interlaced: frame line a / 2), b the lores (hires) pixel across, 0 the start */
#define CO_COLOUR       2        /* a the colour register, b << 16 | c 0x00RRGGBB; on AGA neighbours of one bank of 32 are
                                  * written together: n of them take 2n + 2 moves of the line's 14 (D139 7) */
#define CO_PLANE        3        /* a the plane, b << 16 | c its offset from SS_PLANES' offset; only right after a CO_WAIT
                                  * with b 0 (or before the first): from that line on */
#define CO_MOD          4        /* a, b the odd and even planes' modulos (signed, the hardware's, not interlaced); as CO_PLANE */
#define CO_SCROLL       5        /* a BPLCON1 */
#define CO_COLOUR12     6        /* (D139 7) as CO_COLOUR, but only the upper four bits of red, green and blue count (0x1F8A03
                                  * shows as 0x118800): one move each (one more for another bank or after a
                                  * CO_COLOUR); SS_COLOURS sets it too. An older server: -EINVAL */

/* ---- drawing orders (DPY_DRAW): 16-bit words; each order's first word is op << 8 | its length in words (header
 * included), so an order the server does not know is skipped. Coordinates are window-relative pixels, clipped to
 * the window, the clip rectangle and what is visible. Colours are pens (0..15). ---- */
#define O_CLIP          1   /* x, y, w, h (w 0: no clip) */
#define O_FILL          2   /* x, y, w, h, pen */
#define O_TEXT          3   /* x, y, font, fg | bg << 8, attr (TA_*), nbytes, then the UTF-8 bytes, padded to a word */
#define O_COPY          4   /* sx, sy, w, h, dx, dy: inside the window (scrolling) */
#define O_IMAGE         5   /* id, sx, sy, w, h, dx, dy */
#define O_XLINE         6   /* x, y, w, h [, pen]: invert the pen's planes (all without one) - a cursor, an outline */
/* D70 (DPYCAP_RGB; skipped by a server without it): colours as two words, high then low, of 0xAARRGGBB (straight, not
 * premultiplied; A 255 opaque, 0 nothing) */
#define O_RFILL         7   /* x, y, w, h, argb high, argb low: a fill, blended when A is not 255 */
#define O_RTEXT         8   /* x, y, font, fg high, fg low, bg high, bg low, attr, nbytes, then the UTF-8 bytes padded to
                             * a word: text in RGB in font (0 the 8 x 8, DPYF_UI, or a table id; another the 8 x 8); fg's
                             * A 255 (other values reserved, drawn as 255); bg's A 255 the text's box (x .. x + its
                             * width, y .. y + the font's height) filled with bg first, 0 no background (the glyphs
                             * blended over what is there), between: bg blended over the box, then the glyphs (a
                             * smooth font's ink may reach past the box by its glyphs' overhang, at most 64). attr:
                             * TA_UNDER a line under the baseline, TA_INV fg and bg swapped (bg's alpha then decides the
                             * box; the glyphs are always opaque), TA_BOLD
                             * a bitmap font smeared one pixel right as O_TEXT's (a smooth font: ignored) */
#define O_RIMAGE        9   /* id, sx, sy, w, h, dx, dy, alpha: an image (IMG_ARGB blended; a planar one's pens in the
                             * screen's colours, its mask kept) at a global opacity 0-255 (255 as O_IMAGE) */
#define O_NINE          10  /* id, left, top, right, bottom, dx, dy, dw, dh, alpha | NINE_*: a nine-part picture (an
                             * IMG_ARGB image; a planar one draws nothing) on the rectangle dx, dy, dw x dh (0-4096):
                             * its corners (the insets: 0 .. its size, left + right at most its width, top + bottom
                             * its height) as they are, its edges and middle stretched (nearest pixel) between them;
                             * on a rectangle smaller than two insets the insets shrink in proportion. Blended at the
                             * global opacity alpha (0-255) */
#define NINE_HOLLOW     0x100   /* O_NINE: the middle part not drawn (a frame, a focus ring) */
/* O_TEXT's font word: 0 the 8 x 8 (Topaz from the ROM and the ZCF supplement: terminals' cells, 8 pixels a code
 * point), DPYF_UI the desktop's font (window titles, the bar, menus, labels: proportional, its own height; a code
 * point it lacks drawn by the 8 x 8 at its baseline), DPYF_CELL a terminal window's 7 x 7 cells (D133: the consoles'
 * font when that is 7 x 7; DPY_FONT_INFO loads it, and answers -EINVAL when the consoles are 8 x 8: use font 0; it is
 * never a table's id); another number: 0. The text's box is x .. x + its width
 * (DPY_FONT_INFO's widths), y .. y + the font's height: drawn in fg on bg, nothing outside it */
#define DPYF_UI         1
#define DPYF_CELL       255
#define TA_BOLD         1
#define TA_UNDER        2
#define TA_INV          4
/* (D107, O_RTEXT only, a server with DPYCAP_TURN / DPYCAP_FRAC; an older one reads attr & 7) */
#define TA_TURN         8   /* (x, y) is where the baseline starts; the run is turned about it by attr's bits 7-15,
                             * degrees clockwise (0-359); a smooth font's glyphs only (no box, TA_UNDER or TA_INV),
                             * a bitmap font's drawn upright with its box's top left at (x, y - its baseline) */
#define TA_FRAC         16  /* the pen moves by each glyph's exact advance (code points 0-255 of a smooth font:
                             * DPY_FONT_FRAC's fractions; others their whole advance) in 1/64 pixel, each glyph
                             * drawn at the pen rounded to a pixel; without TA_TURN bits 7-15 stretch the advances
                             * (s: x (1792 + s) / 2048, each rounded to 1/64; 256 none); the box's width: their sum
                             * rounded up */
#define TA_ANGLE(d)     ((d) << 7)  /* TA_TURN's degrees, TA_FRAC's stretch */

/* a font's metrics (DPY_FONT_INFO), for laying text out before it is drawn */
struct dpyfont {
    unsigned size;               /* sizeof (DPYFONT_FIRST) */
    unsigned short id;           /* O_TEXT's font word for it */
    unsigned short height;       /* lines */
    unsigned short baseline;     /* the baseline's line from the top (0 .. height - 1) */
    unsigned short xsize;        /* the nominal width (every character's in a fixed-width font) */
    unsigned short flags;        /* DPYFF_* */
    unsigned short other;        /* the width of a code point past 255 (drawn by the 8 x 8): 8 */
    char name[32];               /* "topaz 11" (the setting's name and size), "" the 8 x 8 */
    unsigned char adv[256];      /* the width of each code point 0-255 (the pen's advance) in pixels */
};
#define DPYFONT_FIRST   304
#define DPYFF_PROP      1        /* proportional */
#define DPYFF_BUILTIN   2        /* the 8 x 8 (no font set, or it could not be read) */
#define DPYFF_SMOOTH    4        /* (D70) a smooth (anti-aliased) font of the table */

/* ---- events (the ring's records, 16 bytes) ---- */
struct dpyev {
    unsigned char type;      /* EV_* */
    unsigned char code;      /* EV_KEY: the raw key code (bit 7 up); EV_BUTTON: which (1 left, 2 right, 3 middle),
                              * bit 7 up; EV_WM_FRAME: the part (FP_*); EV_WM_KEY: the grab's id (low byte) */
    unsigned short qual;     /* GQ_* (usys.h): qualifiers and buttons */
    unsigned short win;      /* the window */
    unsigned short arg;      /* EV_FOCUS 1 in / 0 out; EV_MINIMISED 1 hidden / 0 shown; EV_WM_KEY the grab's id */
    short x, y;              /* the pointer, window-relative (EV_WM_*: the screen's); EV_EXPOSE, EV_RESIZE: a place */
    union {
        struct { unsigned short w, h; };    /* EV_EXPOSE's rectangle, EV_RESIZE's new size */
        unsigned char ch[4];                /* EV_KEY: the character, UTF-8 */
    };
};
#define EV_KEY          1
#define EV_BUTTON       2   /* (D61) arg 2: a double click: the same button again within the double-click time and 4
                             * pixels of the last press (a third press counts as a first) */
#define EV_MOTION       3
#define EV_RESIZE       4   /* the inside is w x h now (and EV_EXPOSE follows for what must be drawn) */
#define EV_EXPOSE       5   /* x, y, w, h: draw this again */
#define EV_FOCUS        6
#define EV_CLOSE        7   /* the close gadget was used: the program decides */
#define EV_MINIMISED    8
#define EV_MENU         9   /* a menu item was picked: code the menu, arg the item */
#define EV_SCREEN       10  /* the screen's mode changed (DPY_MODE): w x h its size now, arg the mode (DPYM_*); code
                             * DPYS_FONT: the desktop's font changed (DPY_FONT_SET; ask DPY_FONT_INFO again); x (D62)
                             * the screen's depth (0 from an older server); y (D66) the scale in halves (2: 1x; 0 from
                             * an older server: as it was) */
#define DPYS_FONT       1
#define DPYS_THEME      2   /* (D70) the window manager's theme changed (DPY_WM_STYLE2): find the named images again
                             * (DPY_IMAGE_FIND), read the theme, draw again (EV_EXPOSE follows for every window) */
#define EV_MOVED        11  /* (D57) only to a WK_GUEST window's client: its frame's place changed to x, y */
#define EV_DROP         12  /* (D70 stage 9, a DPYCAP_SHARED server) drag and drop (DPY_DND): code DROP_*, arg the drag's
                             * handle, qual the qualifiers, x, y window-relative. To a WF_DROP window's client:
                             * DROP_OVER while the drag moves over its inside (one a pass of the server), DROP_LEAVE when
                             * it left or ended, DROP_DROP let go there (read the data with DND_GET; the qualifiers say
                             * how: the target's rule, Shift a move, Alt a link for files). To the source's client, on
                             * the window the drag began in: DROP_END, w the window it was dropped on (0: cancelled), h 1 dropped. No
                             * key goes to a window while a drag runs; a screen coming to the front cancels it */
#define DROP_OVER       1
#define DROP_LEAVE      2
#define DROP_DROP       3
#define DROP_END        4
#define EV_UI           14  /* (D24 parity, to a WF_UI window's client) describe the window win's widgets now (WS_UI) */
#define EV_ENTER        13  /* (D70, a DPYCAP_SHARED server) the pointer entered (arg 1) or left (arg 0) the window's
                             * inside: x, y its place, window-relative (hover states without motion events everywhere;
                             * 12 is left for D70 stage 9's EV_DROP). Not sent during a drag or a manager's menu grab */
/* to the window manager */
#define EV_WM_NEW       32  /* a window wants to appear: win, w, h its wanted inside, x, y its wanted place, arg kind, 0x100: there before
                             * the manager, 0x200: asks not to be given the keys (WF_NOFOCUS), 0x400: shown
                             * behind the others, not active (WF_BACK), 0x800: not for the windows' list (WF_PART) */
#define EV_WM_FRAME     33  /* a click on a frame: code the part (FP_*), qual the buttons, x, y */
#define EV_WM_KEY       34  /* a grabbed key: arg the grab's id, code the raw code */
#define EV_WM_GONE      35  /* a window ended */
#define EV_WM_DRAGEND   36  /* the drag ended: x, y the place, w, h the size */
#define EV_WM_TITLE     37  /* a window's title changed */
#define EV_WM_CLICK     38  /* a click on a window's inside (focus follows the manager): win, qual, x, y */
#define EV_WM_SIZE      39  /* a program asks for a new size (WS_SIZE): win, w, h; the manager decides (DPY_WM_PLACE) */
#define EV_WM_MENU      40  /* a window's menus changed (DPY_MENU) */
#define FP_TITLE        1
#define FP_CLOSE        2
#define FP_MIN          3
#define FP_ZOOM         4
#define FP_BORDER       5
#define FP_SIZE         6   /* the bottom right corner: resize */
#define FP_DEPTH        7   /* (D57) in WS_FRAME: the depth gadget a guest window draws; (D122) in EV_WM_FRAME: a
                             * frame's depth gadget (DPYSTYLE2_D122) */
#define FP_ICONIFY      8   /* (D122) in EV_WM_FRAME: a frame's iconify gadget (DPYSTYLE2_D122) */
#define FP_FRONT        9   /* (D122) in EV_WM_FRAME: a frame's to-front gadget (DPYSTYLE2_D122) */
#define FP_BACK         10  /* (D122) in EV_WM_FRAME: a frame's to-back gadget (DPYSTYLE2_D122) */
#define FP_MENU         11  /* in EV_WM_FRAME: a frame's row of menu titles (DPYSTYLE2_MROW); arg 0: the pointer came
                             * over another title while one is open (DPY_WM_MENUROW) */
