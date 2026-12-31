/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
/* DESIGN D65 (docs/d65-native-rtg.md 4-6): a graphics card's driver, kernel code loaded from /lib/card/NAME.card by
 * CON_CARD's CARD_LOAD. The file is a ZEXE image (relocated by the kernel's loader) with the ZCRD header at offset 32;
 * its entry (offset 0) is called once with struct cardenv and answers its struct cardops, or 0 (not its card).
 * cardenv and cardops are internal to a kernel and the drivers built with it: CARD_LAYOUT guards them (one system
 * update carries both). The kernel and the PC's test (tools/card-host-test.c) include this. */

#define CARD_MAGIC      0x5A435244u     /* "ZCRD" */
#define CARD_HDR_OFF    32
#define CARD_LAYOUT     2               /* 2: D66's cells (con_geom, con_set take one; con_cell) */
#define CARD_NMATCH     8
#define CARDH_PI4       1               /* a Raspberry Pi 4 / CM4 under Emu68, or a test's pretend Pi */

struct cardhdr {                        /* at offset 32 of the image, 64 bytes */
    uint32_t magic, layout;         /* CARD_MAGIC, CARD_LAYOUT */
    uint32_t crc;                   /* CRC32 of the file with these four bytes 0 (gfxcard checks it) */
    uint32_t flags;                 /* CARDH_* */
    struct { uint16_t manufacturer; uint8_t product, pad; } match[CARD_NMATCH];    /* 0: the end */
    char name[16];
};

#define CARDV_CHIP      0               /* view: the chipset's picture (the Amiga's video; the Pi: the C790's list) */
#define CARDV_CON       1               /* the consoles' picture */
#define CARDV_DESK      2               /* the desktop's picture */
#define CARDF_PI        1
#define CARDF_TEST      2
#define CARDF_CHIP      4               /* view can show the chipset's picture (kernel/cardproto.h's UCARDF_* are these times 8) */

struct gfont;
struct hwinfo;
struct uconline;
struct ucard;
struct ucardmode;

struct cardenv {                        /* the kernel's, given to the driver's entry */
    uint32_t layout;
    const struct hwinfo *hw;            /* the kernel's copy of the hardware table (a test kernel: the one in low memory) */
    const void *hwdisp;                 /* struct hwdisp (D63) */
    uint32_t (*hr_time)(void);      /* E-clock ticks, eclock_hz a second */
    uint32_t eclock_hz;
    void *(*alloc)(uint32_t n);     /* kernel memory, 0 none */
    void (*free)(void *p);
    void (*log)(const char *fmt, ...);  /* the kernel log and the serial port only, never the screen */
    const uint8_t *(*glyph)(uint32_t v, int part);   /* gfx_glyph: a cell's 8 glyph bytes (the shown font) */
    const uint16_t *palette;      /* the 16 colours (12 bits), and CGA's */
    const uint16_t *cga;
};

struct cardops {                        /* the driver's; every operation leaves the card idle and consistent */
    const char *name;
    uint32_t vram;                  /* picture memory, bytes */
    uint16_t ow, oh;              /* the output's own size (the HDMI's), 0 not fixed */
    uint16_t flags;               /* CARDF_* */
    int (*modes)(struct ucardmode *m, int max);
    /* the consoles (card/con.c's, every driver): */
    int (*con_geom)(int w, int h, int *cell, int *cols, int *rows); /* the text a picture would give, nothing changed */
    int (*con_set)(int w, int h, int *cell, int *cols, int *rows);  /* the consoles' picture (0: the default); *cell
                                         * (D66) in: cw | ch << 8 (8x8, 8x16, 16x16, 16x32), 0 the driver's auto,
                                         * | CELL_KEEP: the consoles are shown, keep their picture when its size is
                                         * the same; out: the cell taken */
    void (*con_cells)(int row, int x0, int x1, const uint8_t *ch, const uint8_t *at, const uint8_t *co);
    void (*con_ucell)(int row, int col, uint16_t v, uint8_t attr, uint8_t colour, int part);
    void (*con_fill)(int row, int n, uint8_t colour);
    void (*con_move)(int dst, int src, int n);
    int (*con_jump)(int k);
    void (*con_clear)(uint8_t colour);
    void (*con_show)(int cga);
    long (*con_line)(uint32_t line, struct uconline *d);    /* d and its pens checked by the kernel */
    void (*con_panic)(void);
    uint16_t (*con_size)(int which);  /* 0 the consoles' picture's width, 1 its height */
    /* the desktop: */
    int (*desk_set)(int w, int h, int bits, struct ucard *out);
    void (*desk_pal)(int first, int n, const uint32_t *rgb);
    /* both: */
    void (*view)(int what);             /* CARDV_* */
};
#define CELL_KEEP       0x10000         /* (D66) con_set's *cell: the shown consoles' picture kept at the same size */

typedef const struct cardops *(*card_entry_fn)(const struct cardenv *env);

#ifdef ZENIX_KERNEL_CARD                /* the kernel's side (card.c, gfx.c, gcon.c, zine.c) */
/* the card span (docs/d45-boot-memory.md): given back at the end of the boot where card_board() is 0 */
#define KHWCARD __attribute__((section(".zhwcard.text"), noinline, cold, optimize("Os", "no-function-cse")))
int card_board(void);                   /* a board a driver may serve (CARD_PROBE; the span kept) */
long card_req(uint32_t fd1, uint32_t a2, uint32_t a3);  /* the span's entry */
extern const struct cardops *cardcon;   /* the driver while the consoles are on its card, else 0 (gfx.c's hooks) */
void card_hand(int server);             /* gfx_hand: a display server's screen is shown (1) or the kernel's (0) */
void card_grab_end(int pid);            /* end_grab (interrupts off): the desktop picture is gone */
void card_work(void);                   /* kwork: a switch noted with the interrupts off */
void card_panic_begin(void);            /* panic_begin: before any text */
void card_stop(int chip);               /* halt (0) and reboot (1) */
void card_zine(int going);              /* ZINE takes the chips (1) and gives them back (0) */
long card_op(uint32_t fd1, uint32_t a2, uint32_t a3);   /* SYS_console's CON_CARD */
long card_conline(u32 line, struct uconline *d);    /* gfx_conline with the consoles on the card */
struct file;
struct zexe;
int gcon_is(struct file *f);            /* f is the grab's descriptor, of the calling process */
const u8 *gfx_glyph(u32 v, int part);   /* a cell's 8 glyph bytes, the shown font's */
int gfx_rows(void);                     /* the chipset's own text rows */
const u16 *gfx_cga_palette(void);
const char *zexe_bad(const struct zexe *h, u32 fsize);  /* proc.c's loader checks */
int zexe_relocs_ok(const u32 *rel, const struct zexe *h);
void zexe_relocate(u8 *base, const u32 *rel, u32 n);
void term_regrid_cancel(void);          /* term_regrid's new grids given back (a switch that failed) */
void klog_quiet(const char *fmt, ...);  /* the log and the serial port, not the screen */
extern u8 boot_lmb;                     /* the left mouse button was held at the kernel's start (mmu.c) */
#endif
