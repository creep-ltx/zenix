/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* DESIGN D65 (docs/d65-native-rtg.md 6.1; frozen, docs/frozen-interfaces.md): SYS_console op 14 CON_CARD, a graphics
 * card's driver in the kernel. a2 a struct ucard in the caller's memory (first size UCARD_FIRST), a3 the request
 * (CARD_*). The op word's descriptor is the grab's for CARD_DESK and CARD_PAL (op | (fd + 1) << 8), none otherwise.
 * The kernel, gfxcard, screenprefs and displayd include this; it grows only at its end. */
#define CON_CARD        14
#define CON_CARD_FD(fd) ((unsigned)((fd) + 1) << 8)   /* the op word with a descriptor (SYS_console's op | (fd + 1) << 8) */

#define CARD_INFO       0       /* any process: the state -> 0; -ENODEV no driver */
#define CARD_PROBE      1       /* any process: a board a driver may serve -> 1, or 0 */
#define CARD_LOAD       2       /* root: data, len the driver's file -> 0; -ENODEV -EEXIST -ENOEXEC -ENOMEM */
#define CARD_MODES      3       /* any process: data, len a buffer of struct ucardmode -> how many */
#define CARD_CON        4       /* root: the consoles on the card at w x h (0: the default) -> 0 */
#define CARD_CONOFF     5       /* root: the consoles back on the chipset -> 0 */
#define CARD_DESK       6       /* the grab's descriptor: the desktop's picture at w x h x bits -> 0, base bpr format */
#define CARD_PAL        7       /* the grab's descriptor (or root, no grab): len colours 0x00RRGGBB at data from pen
                                 * `first` (first + len at most 256) -> 0 */
#define CARD_CLOSE      8       /* root (init): no CARD_LOAD after this, this boot -> 0 */
#define CARD_SHOW       9       /* root, no grab: w 0 the consoles' picture (or the chipset's), 1 the desktop's -> 0 */
#define CARD_GEOM       10      /* (D66) any process, size >= UCARD_CELL: the text w x h (0: the default) with cells
                                 * cellw x cellh (0 x 0 auto) would give -> 0, cols, rows and the cell taken; nothing
                                 * changes; -EINVAL a size or cell it does not take */
#define CARD_GLASS      11      /* (D139 13) the grab's descriptor, its desktop on the card: w 1 the monitor shows the
                                 * chipset's picture while this console is shown, 0 the desktop's again -> 0 */

struct ucard {                  /* 64 bytes, UCARD_FIRST (68 with D66's cell, UCARD_CELL); every u32 4-aligned */
    unsigned short size;        /* 0: in, UCARD_FIRST or more */
    unsigned short flags;       /* 2: out, UCARDF_* */
    unsigned int data, len;     /* 4, 8: CARD_LOAD the file; CARD_MODES a buffer of struct ucardmode; CARD_PAL colours */
    unsigned short w, h;        /* 12, 14: CARD_CON, CARD_DESK in (0: the default); out: the consoles' picture */
    unsigned char bits, first;  /* 16: CARD_DESK in (0: the default), out; 17: CARD_PAL's first pen */
    unsigned short cols, rows;  /* 18, 20: out, the consoles' text (0: not on the card) */
    unsigned short ow;          /* 22: out, the output's own width (the HDMI's), 0 not fixed */
    unsigned int base, bpr;     /* 24, 28: CARD_DESK out, the desktop picture's first pixel and bytes a row */
    unsigned int vram;          /* 32: out, the card's picture memory */
    unsigned short oh, dw, dh;  /* 36, 38, 40: out, the output's height; the desktop picture's size (0 none) */
    unsigned char format, pad;  /* 42: out, its Picasso96 RGBFormat number (1 CLUT, 4 R5G6B5PC, 9 B8G8R8A8) */
    char name[20];              /* 44: out, the driver's name */
    /* D66 (docs/d66-ui-scaling.md 4.1), read and written only with size >= UCARD_CELL: */
    unsigned char cellw, cellh; /* 64, 65: CARD_CON in, the consoles' cell (0 x 0 auto; 8x8, 8x16, 16x16, 16x32; a
                                 * smaller size: 8 x 8); CARD_INFO out, the cell in use (0 x 0: not on the card) */
    unsigned short pad3;        /* 66 */
};
_Static_assert(sizeof(struct ucard) == 68, "struct ucard is 68 bytes");
#define UCARD_FIRST     64
#define UCARD_CELL      68
#define UCARDF_LOADED   1
#define UCARDF_CON      2       /* the consoles are on the card */
#define UCARDF_DESK     4       /* a desktop picture is made (a grab holds it) */
#define UCARDF_PI       8
#define UCARDF_TEST     16      /* a test's pretend card */
#define UCARDF_CHIP     32      /* the driver can show the chipset's picture on its monitor (CARD_GLASS, D139 13) */

struct ucardmode {              /* 8 bytes */
    unsigned short w, h;
    unsigned char bits;         /* UCMB_* */
    unsigned char flags;        /* UCMF_* */
    unsigned short pad;
};
#define UCMB_8          1
#define UCMB_16         2
#define UCMB_32         4
#define UCMF_NATIVE     1       /* the output's own size */
#define UCMF_PREF       2       /* the monitor's preferred size */
#define UCMF_CON        4       /* a size the consoles take */
#define UCMF_DESK       8       /* the desktop's default */
#define UCMF_CDEF       16      /* the consoles' default */
#define UCARD_MAXMODES  32
