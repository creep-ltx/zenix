/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* DESIGN D69 (docs/d69-checked-chips.md; frozen): the checked blitter and Copper, SYS_console's ops on a checked grab's
 * descriptor (CON_GRAB with ucongrab.cop 0, full memory protection only; -EOPNOTSUPP without). Needs only u32
 * (usys.h and kernel.h both have them), so programs include it too. */

/* CON_BLIT (op | (fd + 1) << 8): a2 an array of struct ublit, a3 their count (0..UBLIT_MAX) | CONB_WAIT. Each record
 * is checked, in order, before it is queued (-EINVAL line mode, an odd pointer or modulo, a count over UBLIT_MAX, more
 * than UBLIT_AREA words; -EFAULT a channel reaching outside one block of the caller's own chip RAM: A, B, C readable, D
 * writable; a refused record ends the call, the ones before it run); each starts when the blitter is free. Returns when the last has started, or with CONB_WAIT when it has ended -> 0, -ETIMEDOUT (the
 * blitter stuck for 500 ms), -EINTR (killed while waiting). The bits of a3 above CONB_WAIT: 0 (-EINVAL else) */
/* DESIGN D139 (docs/d139-chips-for-programs.md): the same without a descriptor (the op word 15), for every process, on
 * every machine: the channels in the caller's own chip RAM, a record at most UBLIT_USER words. -> 0; k > 0: only the first k
 * records started, the next was refused (asked for alone it says why); -errno at the first: as above, or -ENODEV (no
 * display), -EOPNOTSUPP (a display server older than this), -EBUSY (someone else writes the blitter's registers: an AmigaOS
 * program in ZINE without memory protection). The caller's next system call of another kind waits for its last blit */
#define CON_BLIT        15
#define UBLIT_MAX       32
#define CONB_WAIT       0x100
#define UBLIT_USER      4096    /* ... a program's record (about 5 ms with all four channels) */
#define UBLIT_AREA      32768   /* the most words (width x lines) a record may blit */
struct ublit {               /* 40 bytes, fixed */
    unsigned short con0, con1;          /* BLTCON0, BLTCON1 (its LINE bit refused) */
    unsigned short afwm, alwm;          /* BLTAFWM, BLTALWM */
    u32 apt, bpt, cpt, dpt;  /* a channel off in con0 (USEx): its pointer is not read */
    short amod, bmod, cmod, dmod;
    unsigned short adat, bdat, cdat;
    unsigned short size;                /* BLTSIZE: lines << 6 | words (0 lines: 1024, 0 words: 64) */
};

/* CON_COPPER (op | (fd + 1) << 8): a2 the request, a3 its argument. The Copper lists live in "arenas" the kernel owns
 * (chip RAM the caller cannot touch); every instruction written is checked (docs/d69-checked-chips.md 5.3) */
#define CON_COPPER      16
#define COPA_INFO       0    /* a3 struct ucopinfo * -> 0 */
#define COPA_NEW        1    /* a3 bytes (1..COPA_MAXBYTES) -> the new arena's address (filled with the Copper's end),
                              * -ENOMEM, -EBUSY (NARENA held) */
#define COPA_FREE       2    /* a3 an arena's address -> 0, -EBUSY (a stub or a jump in another arena names it) */
#define COPA_WRITE      3    /* a3 struct ucopw * -> 0, -EINVAL/-EFAULT (nothing written), -ETIMEDOUT */
#define COPA_ENTRY      4    /* a3 struct ucopent * (each field's first list: an arena address, a multiple of 8 from its
                              * start) -> 0, -EINVAL */
#define COPA_BEAM       5    /* -> VPOSR << 16 | VHPOSR, read consistently */
#define COPA_POKE       6    /* a3 struct ucoppoke *: data words of instructions valid alone (a colour, a modulo, a
                              * WAIT's place; valid alone after too), each written at once -> 0, -EINVAL/-EFAULT at
                              * the first refused (those before it written) */
#define UCOPP_MAX       1024 /* words a COPA_POKE */
#define NARENA          6
#define COPA_MAXBYTES   (64u << 10)
#define UCOPW_MAX       8    /* segments a COPA_WRITE */
#define UCOPW_WORDS     8192 /* words a COPA_WRITE */
struct ucopinfo {            /* 16 bytes, fixed */
    u32 size;                /* the caller: 16 */
    u32 stub0, stub1;        /* COP1LC's two values (the long and the short field's stub) */
    u32 line;                /* the stubs' WAIT line: the lists run from it on */
};
struct ucopseg { u32 dst, src, words; };
struct ucopw {               /* 4 + 12 n bytes */
    u32 n;                   /* 1..UCOPW_MAX */
    struct ucopseg seg[UCOPW_MAX];
};
struct ucopent { u32 entry0, entry1; };
struct ucoppoke {            /* 4 + 8 n bytes */
    u32 n;                   /* 1..UCOPP_MAX */
    struct { u32 dst; unsigned short val, pad; } p[UCOPP_MAX];   /* dst: an instruction's second word in an arena */
};
