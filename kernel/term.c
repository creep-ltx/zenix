/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "mmu.h"
#ifndef WCOLS
#define WCOLS COLS                      /* the columns in use: COLS on the console; term's model (D38) sets its window's */
#endif

/* Virtual consoles, as on Linux: NCONS (10) of them, /dev/tty1 .. /dev/tty10,
 * switched with Amiga+F1..F10. Each has its own text grid (80 columns, all the
 * rows of the screen: 32 on PAL, 25 on NTSC, with attributes and colours), its
 * own scrollback and its own tty. Only the current console is drawn; switching
 * redraws from the grid. The terminal understands the usual ANSI/VT100/xterm
 * sequences (cursor movement, erase, insert/delete line and character, scroll
 * regions, bold/underline/inverse, the 16 colours; 256 and true colours are
 * shown as the nearest of the 16) so ordinary programs and editors work. Erased
 * cells take the current background colour, as on Linux and xterm. A console's
 * grid and scrollback are allocated when it is first used.
 *
 * For BBS terminals (DESIGN D20 4.2-4.5) a console may get a loaded 8-bit font (CON_FONT: each byte one glyph of it)
 * and seven rules (CON_RULES, CONR_*), each set by a program through a descriptor of that console and dropped when its
 * last setter ends. The colour rules act when a cell is stored: the colour byte in the grid (and the scrollback)
 * already holds the bright foreground or background, so redraws and console switches stay right.
 *
 * UTF-8 (DESIGN D28, docs/d28-console-text.md): the bytes written are UTF-8, decoded here, in put1: a pending
 * character is one more parser state (E_UTF), so ASCII pays one test of a byte it already holds. Nothing is decoded
 * inside an escape sequence (a window title's UTF-8 is swallowed with it). A byte that cannot be part of a character
 * is one cell: its Latin-1 glyph (0xA0-0xFF; old Amiga text stays readable), else the box (0x80-0x9F, stored as the
 * byte); never a control; C1 controls written as UTF-8 are ignored. A cell is a 16-bit value: today's byte is its low
 * byte, and a cell above U+00FF has A_HI in `at` and its high byte in `hi`, a plane allocated the first time the
 * console stores such a character (2,560 bytes; the scrollback keeps an 80-byte high row only for the lines that
 * need one, from a pool). 0xFFFE is a character beyond U+FFFF (its width kept, drawn as the box), 0xFFFF the right
 * half (tail) of a wide character. Widths are the kernel's (confont.c, the C library's own tables). In 8-bit mode (a
 * CON_FONT, or the rule CONR_8BIT) nothing is decoded and a cell above U+00FF draws as '?'. */

#ifndef HLINES                          /* (D70 stage 11: Zenith's terminal builds this file with more) */
#define HLINES 200                      /* scrollback lines per console with fast RAM; without, half (hlines) */
#define HSLOT u8                        /* a scrollback line's high row: 1..HLINES (u16 past 255) */
#endif
static int hlines = HLINES;             /* audit OS-4: 100 lines (16 KB a console) on a machine with chip RAM only */

/* the escape parser's states (ECMA-48): after ESC; inside CSI; inside a control string (OSC, DCS, APC, PM, SOS:
 * swallowed up to BEL or ESC); after ESC and an intermediate byte (ESC ( B: swallowed up to the final byte) */
#define E_ESC 1
#define E_CSI 2
#define E_STR 3
#define E_ESCI 4
#define E_UTF 5                         /* D28: inside a UTF-8 character (the decoder's state below) */
#define NPAR 16                         /* CSI parameters kept; more are read and ignored */
#define PMAX 9999                       /* a parameter's largest value: more digits keep it there */

#define A_INV 1
#define A_UND 2
#define A_BOLD 4
#define A_HI 8                          /* D28: the cell's high byte is in hi (a value above 0xFF) */
#define V_BIG 0xFFFE                    /* D28: a character beyond U+FFFF */
#define V_TAIL 0xFFFF                   /* D28: the right half of a wide character */
#define CO_DEF 0x07                     /* colour byte: foreground in the low nibble, background in the high one */

/* The second screen (ESC[?1049h, D14 12): while a full-screen program has it, what the console showed before, kept here:
 * the grids' block, the high plane, the new ones of a resize, the cursor and the colours, the saved ones of ESC 7 */
struct scr {
    u8 *ch, *hi, *ng, *nhi;
    int cx, cy, sx, sy;
    u8 attr, colour, cor, sattr, scolour, scor;
};
struct term {
    struct scr *under;                  /* the main screen while the second is shown, else 0 */
    u8 *ch, *at, *co;                   /* D28 22: the grids, one block of 3 x n bytes (rows of stride cells): the
                                         * glyph bytes, the attributes and the colours, n bytes apart */
    u32 n;
    u8 seven;                           /* D133: its cells are 7 x 7 (the system's font is, and no program set one) */
    u8 rows, cols, stride;              /* D133: the console's own size; stride: cols rounded up to 4, a row's length in
                                         * the grids and the scrollback (they are read a long at a time) */
    u16 *rx;                            /* D28 21: display row y's first cell in each grid (a scroll turns it); D65: in
                                         * the grids' block after them, an entry a row */
    int cx, cy, sx, sy;                 /* cursor and its saved position */
    u8 attr, colour;                    /* attributes and colours for new characters */
    u8 sattr, scolour;                  /* saved with the cursor by ESC 7 */
    u8 ckm;                             /* cursor-key mode (DECCKM, ESC[?1h): arrows are sent as ESC O A */
    u8 wsgr;                            /* the program takes the mouse's wheel as xterm reports it (ESC[?1006h, D135) */
    int top, bot;                       /* scroll region (rows, inclusive) */
    int wrap;                           /* last column written: wrap before the next character */
    int curvis;
    u8 esc, priv, inter;                /* escape sequence parser: state (E_*), private marker, intermediate seen */
    u8 nparam;                          /* parameters seen (up to NPAR are kept) */
    u16 sub;                            /* bit i: parameter i came after ':' (a sub-parameter, 38:5:196) */
    u16 param[NPAR];
    u8 *hist;                           /* scrollback: the oldest line is HIST(t, (hhead - hn) mod hlines); its colours */
    int hn, hhead;                      /* are HIST(t, hlines + the same index) (inverse folded in); stride bytes a line */
    int back;                           /* lines scrolled back (0 = live) */
    u8 con;                             /* its console's number: where its answers (ESC[6n) go */
    u8 rules;                           /* CONR_* (D20 4.3) */
    u8 cor, scor;                       /* or-ed into stored colours: 0x08 bright (CONR_BRIGHT's SGR 1), 0x80 iCE's
                                         * bright background (SGR 5); scor saved by ESC 7 */
    struct gfont *font;                 /* a loaded 8-bit font (CON_FONT), 0: Topaz */
    int fowner, rowner;                 /* who set the font, the rules: dropped when that process ends */
    u32 changes;                        /* raised on every write and font or rules change (CON_READ, D24 6.1) */
    u8 *hi;                             /* D28: n high bytes of A_HI cells (as a grid), allocated on first use */
    u8 *ng, *nhi;                       /* D28 22: the grids for the next number of rows (term_regrid) */
    struct hpool *hp;                   /* D28: the scrollback's high rows */
    struct udec {                       /* D28: the decoder (8 bytes): the bytes held (a lead and its */
        u8 ub[4];                       /* continuations), how many, how many still wanted, the next byte's */
        u8 un, uneed, ulo, uhi;         /* allowed range */
    } u;
};

/* D28: the scrollback's high rows. For each of its lines a slot: 0 none, else an 80-byte row of a pool that grows
 * in chunks of HCHUNK rows (a line pushed with any A_HI cell takes one; its other cells get 0), given back when the
 * line leaves the scrollback. */
#define HCHUNK 16
#define HNCH ((HLINES + HCHUNK - 1) / HCHUNK)
struct hpool {
    HSLOT slot[HLINES];
    u8 used[(HLINES + 7) / 8];          /* bit r - 1: row r is taken */
    u8 nch;
    u8 *ch[HNCH];
};

/* D133: the size of the console at hand (t): a program's font may give it another than the others' */
#undef COLS
#define COLS ((int)t->cols)
#define ROWS ((int)t->rows)
#define STRIDE4(cols) (((cols) + 3) & ~3)
#define COLS7 91                        /* a row of 7 x 7 cells: 637 pixels */
static struct gfont *sys7;              /* the system's 7 x 7 font's glyphs of the bytes (CON_UFONT), 0: Topaz 8 x 8 */
int term_seven(void) { return sys7 != 0; }

static struct term *wsp[NCONS + 1];
int con_cur = 1;
u16 con_want;                           /* bit n: console n was shown with nobody on it: init starts a login there */
static u8 panicked;                     /* D28: a panic prints: nothing is allocated any more */
static u8 nomem_say;                    /* D28: a high plane or row could not be had ('?' shown): said once, after */
static u8 nomem_said;

/* D28: 8-bit mode (a CON_FONT, or CONR_8BIT): no decoding, the keys Latin-1, cells above 0xFF drawn as '?' */
static inline int eight(const struct term *t) { return t->font || (t->rules & CONR_8BIT); }
int term_eight(int con) { return con >= 1 && con <= NCONS && wsp[con] && eight(wsp[con]); }

/* Each display row's first cell in the grids, as a table (rx): indexing [y][x] costs a 32-bit multiply by COLS on
 * every character (gcc, tuned for the 060, makes even shift-and-add one), up to 44 cycles on a 68020 (DESIGN D28 15).
 * D28 21: the table is the console's own and a ring: a scroll turns the table, so no cell is copied (three moves of
 * 31 rows of 80 bytes a line before). ROW(t, g, y) is row y of grid g (ch, at, co); the high plane uses rx too. */
#define RX(t, y) ((t)->rx[y])
#define HIST(t, i) ((t)->hist + (u32)(i) * (t)->stride)
#define ROW(t, g, y) ((t)->g + RX(t, y))
_Static_assert((TROWS_MAX & (TROWS_MAX - 1)) == 0, "the row ring (lz_c) has a power of two entries");

static void reset_term(struct term *t)
{
    for (int y = 0, o = 0; y < ROWS; y++, o += t->stride)
        t->rx[y] = (u16)o;
    memset(t->ch, ' ', t->n);
    memset(t->at, 0, t->n);
    memset(t->co, CO_DEF, t->n);
    t->cx = t->cy = t->sx = t->sy = 0;
    t->attr = t->sattr = 0;
    t->colour = t->scolour = CO_DEF;
    t->ckm = t->wsgr = 0;
    t->top = 0;
    t->bot = ROWS - 1;
    t->wrap = 0;
    t->curvis = 1;
    t->esc = 0;
    t->cor = t->scor = 0;               /* ESC c keeps the font and the rules (D20 4.2), not their colour flags */
}

/* the grids' block for rows x cols cells: the three grids, then the row table (D65) */
static u32 grid_bytes(int rows, int cols) { return 3u * (u32)rows * (u32)STRIDE4(cols) + 2u * (u32)rows; }
static void set_grid(struct term *t, u8 *g, int rows, int cols)     /* the console's size from now on, its grids in g */
{
    t->rows = (u8)rows;
    t->cols = (u8)cols;
    t->stride = (u8)STRIDE4(cols);
    t->n = (u32)rows * t->stride;
    t->ch = g;
    t->at = g + t->n;
    t->co = g + 2 * t->n;
    t->rx = (u16 *)(g + 3 * t->n);
}

/* the two screens change places; rows x cols: the size of the one that comes to the front */
KCOLD static void scr_swap(struct term *t, int rows, int cols)
{
    struct scr *o = t->under, s = { t->ch, t->hi, t->ng, t->nhi, t->cx, t->cy, t->sx, t->sy, t->attr, t->colour, t->cor,
                                    t->sattr, t->scolour, t->scor };
    set_grid(t, o->ch, rows, cols);
    t->hi = o->hi, t->ng = o->ng, t->nhi = o->nhi;
    t->cx = o->cx, t->cy = o->cy, t->sx = o->sx, t->sy = o->sy;
    t->attr = o->attr, t->colour = o->colour, t->cor = o->cor;
    t->sattr = o->sattr, t->scolour = o->scolour, t->scor = o->scor;
    *o = s;
}

/* Console w's record and grids, made at its first use (about 13 KB). With memory full (audit 2026-12-24 K-14: this was
 * a panic, so any program that took the memory and a press of Amiga+Fn stopped the machine): 0, and the callers that
 * can refuse do (con_ready: the switch, the open of /dev/ttyN). get() itself never fails: the few paths left write to
 * console 1 instead, whose record the boot made (a panic only there, when the machine has no memory at boot). */
static struct term *make(int w)
{
    if (!wsp[w]) {
        struct term *t = kmalloc(sizeof *t);
        u8 *g = kmalloc(grid_bytes(trows, tcols));
        if (!t || !g) {
            kfree(t);
            kfree(g);
            return 0;
        }
        memset(t, 0, sizeof *t);
        set_grid(t, g, trows, tcols);
        t->con = (u8)w;
        t->seven = sys7 != 0;
        reset_term(t);
        wsp[w] = t;
    }
    return wsp[w];
}

static struct term *get(int w)
{
    struct term *t = make(w);
    if (!t && !(t = wsp[1]))
        panic("term: out of memory");
    return t;
}

/* console w can be used: its record and its tty exist or could be made now (0: no memory, said once a console) */
int con_ready(int w)
{
    static u16 told;
    if (w < 1 || w > NCONS)
        return 0;
    if (make(w) && tty_ready(w))
        return 1;
    if (!(told & (1u << w))) {
        told |= (u16)(1u << w);
        kprintf("console %d: no memory for it\n", w);
    }
    return 0;
}

/* the colour of an erased cell: the default foreground on the current background */
static u8 bce(struct term *t) { return (u8)(((t->colour | t->cor) & 0xF0) | (CO_DEF & 0x0F)); }


/* D28: a cell above 0xFF, drawn from the stored cells (never from today's widths, so a font change cannot orphan a
 * half): a tail is its lead's right half (if the lead is a cell above 0xFF), else blank; a lead whose next cell is a
 * tail is the left half; in 8-bit mode '?' (a tail blank) */
/* audit OS-5: CON_UFONT's a3 CONUF_LAZY: no font yet, and init loads it when a character first needs one (here): init's
 * wait (WAIT_CONSOLE) returns ST_CONSOLE + 0, as con_switch asks for a login (the same wake-up rule) */
static u8 uf_lazy;
static void init_ask(int bit);
static __attribute__((noinline)) void ufont_ask(void)
{
    if (panicked)
        return;
    uf_lazy = 0;
    init_ask(0);
}

static void udraw(int row, int x, u32 v, u32 prev, u32 next, u8 a, u8 co, int eb)
{
    a &= (u8)~A_HI;
    if (eb)
        gfx_cell(row, x, v == V_TAIL ? ' ' : '?', a, co);
    else if (v == V_TAIL) {
        if (prev > 0xFF && prev != V_TAIL)
            gfx_ucell(row, x, (u16)prev, a, co, 2);
        else
            gfx_cell(row, x, ' ', a, co);
    } else {
        if (uf_lazy)                                    /* (a lead: its tail follows it; cleared when a font is set) */
            ufont_ask();
        gfx_ucell(row, x, (u16)v, a, co, next == V_TAIL);
    }
}

static inline u32 cellv(const struct term *t, u32 o)       /* a cell's value */
{
    u32 c = t->ch[o];
    return (t->at[o] & A_HI) ? (u32)t->hi[o] << 8 | c : c;
}

static __attribute__((noinline)) void draw_hi(struct term *t, int y, int x, u32 o, u8 a)
{
    udraw(y, x, cellv(t, o), x ? cellv(t, o - 1) : 0, x < WCOLS - 1 ? cellv(t, o + 1) : 0, a, t->co[o],
          eight(t));
}

/* D133: cells of a console of 7 x 7 cells: whole rows go to the drawing, which needs a cell's neighbours */
static void draw7(struct term *t, int y, int x0, int x1, int cur)
{
    struct row7 r = { ROW(t, ch, y), ROW(t, at, y), ROW(t, co, y), t->hi ? ROW(t, hi, y) : 0, 0, WCOLS, 0, (u8)(eight(t) != 0) };
    gfx_row7(y, x0, x1, &r, cur);
}

static void drawx(struct term *t, int y, int x, u8 axor)
{
    if (t->seven) {
        draw7(t, y, x, x + 1, axor ? x : -1);
        return;
    }
    u32 o = RX(t, y) + (u32)x;
    u8 a = t->at[o];
    if (a & A_HI)
        draw_hi(t, y, x, o, a ^ axor);
    else
        gfx_cell(y, x, t->ch[o], a ^ axor, t->co[o]);
}

/* ---- DESIGN D28 21: drawing deferred to the end of a write ----
 * The shown console's changes are only noted while a write runs: the cells changed on each row (a span), the rows to
 * fill and draw whole (a bit each), and the full-screen scrolls (a count). At the write's end (flush) the screen is
 * brought to the grid in one go: one gfx_jump for all the scrolls (the Copper's pointers; never more than a
 * screenful drawn, whatever scrolled past), then each row's cells, four at a time where they allow it (gfx_cells):
 * a whole row is drawn cell by cell, blank ones included (four blank cells are four long-word stores a plane and
 * line, no glyph read: the CPU's 32-bit writes to the A1200's chip RAM are faster than the 16-bit blitter's fill). So between writes the planes equal the grid, as D28 20's
 * rule wants. Anything that draws at once (the cursor, a region scroll by the blitter) flushes first. The notes
 * are of the shown console only: they are made only while it is written to and is visible (vis), and a write
 * always ends with its flush. */
static struct { u8 x0, x1, w; } lz_c[TROWS_MAX];    /* cells [x0, x1) of row y to draw (LZ(y)); x1 0: none; w: the
                                                     * row is drawn whole */
static u8 lz_off;                       /* a ring as rx: LZ(y) is display row y's (a scroll turns it) */
#define LZ(y) lz_c[((y) + lz_off) & (TROWS_MAX - 1)]
static u8 lz_n, lz_on, lz_busy;         /* full-screen scrolls pending; anything noted; a flush running */
static u8 lz_a = TROWS_MAX, lz_b;       /* the rows noted are in [lz_a, lz_b) (a scroll: all), so a key's echo looks at one */
static int lz_cur = -1;                 /* D133: the cursor's column when the flush draws it too, in its group; else -1 */
static void rows(int y0, int y1)
{
    if (y0 < lz_a)
        lz_a = (u8)y0;
    if (y1 > lz_b)
        lz_b = (u8)y1;
    lz_on = 1;
}

static void span(int y, int x0, int x1)  /* (vis: the shown console) cells x0..x1-1 of row y to be drawn */
{
    if (!LZ(y).x1 || x0 < LZ(y).x0)
        LZ(y).x0 = (u8)x0;
    if (x1 > LZ(y).x1)
        LZ(y).x1 = (u8)x1;
    rows(y, y + 1);
}
static void draw(struct term *t, int y, int x) { (void)t; span(y, x, x + 1); }

static void whole(int y, int n)         /* rows y..y+n-1 to be drawn whole */
{
    rows(y, y + n);
    while (n-- > 0)
        LZ(y + n).w = 1;
}

/* cells x0..x1-1 of row y as the grid has them: a run without cells above 0xFF at a time */
static void draw_cells(struct term *t, int y, int x0, int x1)
{
    if (t->seven) {
        draw7(t, y, x0, x1, y == t->cy ? lz_cur : -1);
        return;
    }
    const u8 *at = ROW(t, at, y);
    while (x0 < x1) {
        int x = x0;
        while (x < x1 && !(at[x] & A_HI))
            x++;
        if (x > x0)
            gfx_cells(y, x0, x, ROW(t, ch, y) + x0, at + x0, ROW(t, co, y) + x0);
        if (x < x1)
            draw_hi(t, y, x, RX(t, y) + (u32)x, at[x]);
        x0 = x + 1;
    }
}

/* a whole row after its fill in colour c: the cells not blank in c's background (lo << 8 | hi; lo == hi: none), four
 * at a time; a loaded font's space may not be blank, a panic draws every cell */
static u32 blanks(struct term *t, int y, u8 c)
{
    if (t->font || panicked)
        return WCOLS;
    const u32 *ch = (const u32 *)ROW(t, ch, y), *at = (const u32 *)ROW(t, at, y), *co = (const u32 *)ROW(t, co, y);
    u32 c4 = c & 0xF0, lo = WCOLS, hi = 0;
    c4 |= c4 << 8;
    c4 |= c4 << 16;
    for (u32 x = 0; x < (u32)WCOLS; x += 4, ch++, at++, co++)
        if (*ch != 0x20202020u || *at || ((*co ^ c4) & 0xF0F0F0F0u)) {
            if (lo == (u32)WCOLS)
                lo = x;
            hi = x + 4;
        }
    return lo >= hi ? 0 : lo << 8 | hi;
}

static void flush(struct term *t)
{
    if (lz_busy)
        return;
    lz_busy = 1;
    while (lz_on) {
        lz_on = 0;
        if (lz_n) {
            int n = gfx_jump(lz_n);
            lz_n = 0;
            if (n >= ROWS)
                whole(0, ROWS);
        }
        int y = lz_a, y1 = lz_b < ROWS ? lz_b : ROWS;
        lz_a = TROWS_MAX;
        lz_b = 0;
        for (int k = 0; y < y1; y++) {
            int x0 = LZ(y).x0, x1 = LZ(y).x1, w = LZ(y).w;
            LZ(y).x1 = LZ(y).w = 0;
            if (w) {                                    /* a whole row: filled, then its cells not blank in that */
                u8 c = ROW(t, co, y)[WCOLS - 1];
                if (!k) {                               /* the rows after it to fill in the same colour */
                    k = 1;                              /* (this row's flag is cleared already) */
                    while (y + k < ROWS && LZ(y + k).w && ROW(t, co, y + k)[WCOLS - 1] == c)
                        k++;
                    gfx_fill_rows(y, k, c);
                }
                k--;
                x0 = x1 = blanks(t, y, c);
                x0 >>= 8;
                x1 &= 0xFF;
            }
            if (x1 > x0)
                draw_cells(t, y, x0, x1 > WCOLS ? WCOLS : x1);
        }
        gfx_done();
    }
    lz_busy = 0;
}

static void cursor(struct term *t, int on)
{
    if (!t->curvis || t->back)
        return;
    flush(t);
    drawx(t, t->cy, t->cx, on ? A_INV : 0);    /* no multiply by COLS per key echoed (audit 2026-10-29 B2-12) */
}

static void redraw_all(struct term *t)
{
    whole(0, ROWS);
    flush(t);
}

/* ---- scrollback ---- */

/* D28: the high row of scrollback line h (0: none) */
static u8 *hrow(const struct term *t, int h)
{
    const struct hpool *hp = t->hp;
    u32 r = hp ? hp->slot[h] : 0;
    return r ? hp->ch[(r - 1) / HCHUNK] + (r - 1) % HCHUNK * t->stride : 0;
}

/* a free row of the pool (its number), growing it by a chunk when it is full; 0: no memory. The bits are scanned a
 * byte at a time (audit B3-17: a full byte is one test, not eight) */
_Static_assert(HCHUNK % 8 == 0 && HLINES % 8 == 0, "the pool's bits come in whole bytes");
static u32 hrow_take(struct term *t)
{
    struct hpool *hp = t->hp;
    if (!hp) {
        if (panicked || !(hp = kmalloc(sizeof *hp)))
            return 0;
        memset(hp, 0, sizeof *hp);
        t->hp = hp;
    }
    u32 nb = (u32)hp->nch * (HCHUNK / 8);
    if (nb > sizeof hp->used)
        nb = sizeof hp->used;
    for (u32 i = 0; i < nb; i++)
        if (hp->used[i] != 0xFF) {
            u32 b = 0;
            while (hp->used[i] >> b & 1)
                b++;
            hp->used[i] |= (u8)(1u << b);
            return i * 8 + b + 1;
        }
    if (hp->nch >= HNCH || panicked || !(hp->ch[hp->nch] = kmalloc(HCHUNK * (u32)t->stride)))
        return 0;
    u32 r = (u32)hp->nch++ * HCHUNK;
    hp->used[r >> 3] |= (u8)(1u << (r & 7));
    return r + 1;
}

/* D28: line hhead of the scrollback, row y's copy (l), gives back its old high row and takes one if it has A_HI cells;
 * a line with high cells takes over the leaving line's row as it is (audit B3-17: no search once the scrollback is
 * full of such lines, as box-drawing output fills it) */
static __attribute__((noinline)) void hist_high(struct term *t, int y, u8 *l, int high)
{
    struct hpool *hp = t->hp;
    u32 r = 0;
    if (hp && hp->slot[t->hhead]) {                     /* the line leaving the scrollback had a row */
        r = hp->slot[t->hhead];
        hp->slot[t->hhead] = 0;
        if (!high) {                                    /* given back */
            r--;
            hp->used[r >> 3] &= (u8)~(1u << (r & 7));
            return;
        }
    }
    if (!high)
        return;
    if (!r)
        r = hrow_take(t);
    if (r) {
        t->hp->slot[t->hhead] = (HSLOT)r;
        u8 *h = hrow(t, t->hhead);
        for (int x = 0; x < COLS; x++)
            h[x] = (ROW(t, at, y)[x] & A_HI) ? t->hi[RX(t, y) + (u32)x] : 0;
    } else {                                            /* no row: the line's high cells are kept as '?' */
        for (int x = 0; x < COLS; x++)
            if (ROW(t, at, y)[x] & A_HI)
                l[x] = ROW(t, ch, y)[x] == 0xFF && t->hi[RX(t, y) + (u32)x] == 0xFF ? ' ' : '?';
        nomem_say = 1;
    }
}

static void hist_push(struct term *t, int y)
{
    if (t->under)
        return;                                         /* (the second screen has no scrollback) */
    if (!t->hist) {
        if (panicked)
            return;                                     /* nothing allocated while a panic prints */
        u32 chip, fast;
        mem_totals(&chip, &fast);
        hlines = fast ? HLINES : HLINES / 2;            /* (the same for every console: the machine's) */
        t->hist = kmalloc(2 * (u32)hlines * t->stride);       /* (HIST) */
        if (!t->hist)
            return;
        t->hn = t->hhead = 0;
    }
    u8 *c = HIST(t, hlines + t->hhead);
    u8 *l = HIST(t, t->hhead);
    memcpy(l, ROW(t, ch, y), t->stride);
    u32 any = 0;                                        /* D28 21: a row without attributes: its colours as they are */
    for (const u32 *a = (const u32 *)ROW(t, at, y), *e = a + t->stride / 4; a < e; a++)
        any |= *a;
    if (!(any & 0x09090909u) && !t->hp) {               /* (no A_INV, no A_HI) */
        memcpy(c, ROW(t, co, y), t->stride);
        goto pushed;
    }
    int high = 0;
    for (int x = 0; x < COLS; x++) {                    /* one colour byte: inverse is kept as swapped colours */
        u8 v = ROW(t, co, y)[x];
        if (ROW(t, at, y)[x] & A_INV)
            v = (v & 15) == v >> 4 ? 0x70 : (u8)(v << 4 | v >> 4);
        c[x] = v;
        high |= ROW(t, at, y)[x] & A_HI;
    }
    if (t->hp || high)
        hist_high(t, y, l, high);
pushed:
    t->hhead = (t->hhead + 1) % hlines;
    if (t->hn < hlines)
        t->hn++;
}

/* cells x0 to x1 - 1 of a row in runs (CON-07: cell by cell cost about four times the writes), blank ends left out: the
 * screen was cleared */
KCOLD static void back_cells(int r, int x0, int x1, const u8 *ch, const u8 *at, const u8 *co)
{
    while (x0 < x1 && ch[x0] == ' ' && !at[x0] && co[x0] == CO_DEF)
        x0++;
    while (x0 < x1 && ch[x1 - 1] == ' ' && !at[x1 - 1] && co[x1 - 1] == CO_DEF)
        x1--;
    if (x0 < x1)
        gfx_cells(r, x0, x1, ch + x0, at + x0, co + x0);
}

/* the value of cell x of a scrollback line (l, its high bytes hr) or, with y not negative, of grid row y (0 outside) */
KCOLD static u32 back_v(struct term *t, int y, const u8 *l, const u8 *hr, int x)
{
    return (u32)x >= (u32)WCOLS ? 0 : y >= 0 ? cellv(t, RX(t, y) + (u32)x) : hr[x] ? (u32)hr[x] << 8 | l[x] : 0;
}

KCOLD static void show_back(struct term *t)
{
    u8 no[COLS_MAX];                                    /* the scrollback's lines have no attributes */
    memset(no, 0, sizeof no);
    flush(t);
    gfx_clear_text(CO_DEF);
    for (int r = 0; r < ROWS; r++) {
        int k = t->hn - t->back + r, y = k - t->hn;     /* in the composite (scrollback then grid), 0 the oldest */
        const u8 *l, *c, *at = no, *hr = 0;
        if (y >= 0)
            l = ROW(t, ch, y), c = ROW(t, co, y), at = ROW(t, at, y);
        else {
            int h = (t->hhead - t->hn + k + hlines * 2) % hlines;
            l = HIST(t, h), c = HIST(t, hlines + h), hr = hrow(t, h);
        }
        if (t->seven) {
            struct row7 w = { l, at, c, y >= 0 ? (t->hi ? ROW(t, hi, y) : 0) : hr, 0, WCOLS, y < 0, (u8)(eight(t) != 0) };
            gfx_row7(r, 0, WCOLS, &w, -1);
            continue;
        }
        for (int x = 0, a = 0;; x++) {                  /* runs of byte cells; a high cell (D28) by itself */
            if (x < WCOLS && !(hr ? hr[x] : at[x] & A_HI))
                continue;
            back_cells(r, a, x, l, at, c);
            a = x + 1;
            if (x >= WCOLS)
                break;
            udraw(r, x, back_v(t, y, l, hr, x), back_v(t, y, l, hr, x - 1), back_v(t, y, l, hr, x + 1), at[x], c[x], eight(t));
        }
    }
}

static void leave_back(struct term *t, int vis)
{
    if (!t->back)
        return;
    t->back = 0;
    if (vis)
        redraw_all(t);
}

void term_scroll_view(int delta)
{
    struct term *t = get(con_cur);
    if (!gfx_up())
        return;
    int nb = t->back + delta;
    if (nb < 0) nb = 0;
    if (nb > t->hn) nb = t->hn;
    if (nb == t->back)
        return;
    cursor(t, 0);
    t->changes++;
    t->back = nb;
    if (nb)
        show_back(t);
    else {
        redraw_all(t);
        cursor(t, 1);
    }
}

/* ---- DESIGN D28 22: a new number of rows (CON_MODE); D65: and of columns (a card's consoles); D133: a console's own ----
 * term_regrid(rows, cols, rows8): every console's grids (and high plane) for that size, before the switch; none can be had:
 * those taken are given back, -ENOMEM. term_regrid(0, 0, 0), right after the display has changed trows and tcols to
 * that size (nothing drawn between): each console's text into its new grids, top-left aligned (a row cut or padded
 * with blanks); when the cursor's row would not fit, the rows above it that do not go into the scrollback, so the
 * cursor's row is the last one. The scrollback is kept: with other columns its lines are copied, cut or padded (D133;
 * no memory for the copy: dropped). The scroll region is the whole screen again, the scrollback view ends, each
 * console's foreground gets SIGWINCH. */
static int clamp(int v, int lo, int hi);
static int nrows, ncols, nrows8;        /* (between the two steps) the size the new grids were taken for */
/* D133: beside a 7 x 7 system font a console with a program's own is 80 columns of rows8 rows, not the others' size */
#define ODD8(t) (sys7 && !(t)->seven && nrows8)
KCOLD static void notes_clear(void)
{
    for (int y = 0; y < TROWS_MAX; y++)
        lz_c[y].x1 = lz_c[y].w = 0;
    lz_n = 0;
}
KCOLD static void pool_free(struct hpool *hp)
{
    if (hp)
        for (int i = 0; i < hp->nch; i++)
            kfree(hp->ch[i]);
    kfree(hp);
}
KCOLD static void hist_drop(struct term *t)   /* the scrollback freed (made again at the next scroll) */
{
    kfree(t->hist);
    t->hist = 0;
    pool_free(t->hp);
    t->hp = 0;
    t->hn = t->hhead = t->back = 0;
}
/* a row's m cells moved to a row of n (cut, or padded with v), 4-rounded lengths apart */
KCOLD static void row_fit(u8 *d, const u8 *s, int m, int n, int v)
{
    int k = m < n ? m : n;
    memcpy(d, s, (u32)k);
    memset(d + k, v, (u32)(STRIDE4(n) - k));
}
/* D133: the scrollback's lines copied from the console's columns to cols; no memory: the scrollback is dropped. A
 * wide character cut in half by a narrower row is a space */
KCOLD static void hist_fit(struct term *t, int cols)
{
    int oc = t->cols, os = t->stride, ns = STRIDE4(cols);
    if (!t->hist || oc == cols)
        return;
    struct hpool *op = t->hp, *np = 0;
    u8 *nh = kmalloc(2 * (u32)hlines * (u32)ns);
    if (nh && op && (np = kmalloc(sizeof *np))) {
        memcpy(np, op, sizeof *np);
        for (np->nch = 0; np->nch < op->nch; np->nch++)
            if (!(np->ch[np->nch] = kmalloc(HCHUNK * (u32)ns)))
                break;
    }
    if (!nh || (op && (!np || np->nch < op->nch))) {
        kfree(nh);
        pool_free(np);
        hist_drop(t);
        return;
    }
    for (int h = 0; h < 2 * hlines; h++)
        row_fit(nh + (u32)h * (u32)ns, t->hist + (u32)h * (u32)os, oc, cols, h < hlines ? ' ' : CO_DEF);
    for (int h = 0; op && h < hlines; h++) {
        u32 r = op->slot[h];
        if (!r)
            continue;
        r--;
        const u8 *o = op->ch[r / HCHUNK] + r % HCHUNK * (u32)os, *ol = t->hist + (u32)h * (u32)os;
        u8 *n = np->ch[r / HCHUNK] + r % HCHUNK * (u32)ns;
        row_fit(n, o, oc, cols, 0);
        if (cols < oc && o[cols] == 0xFF && ol[cols] == 0xFF) {
            n[cols - 1] = 0;
            nh[(u32)h * (u32)ns + (u32)cols - 1] = ' ';
        }
    }
    kfree(t->hist);
    pool_free(op);
    t->hist = nh;
    t->hp = np;
}
/* the new grids of one console for rows x cols cells: taken (-ENOMEM: none), given back */
KCOLD static void grid_untake(struct term *t)
{
    struct scr *o = t->under;
    kfree(t->ng);
    kfree(t->nhi);
    t->ng = t->nhi = 0;
    if (o) {
        kfree(o->ng);
        kfree(o->nhi);
        o->ng = o->nhi = 0;
    }
}
KCOLD static int grid_take(struct term *t, int rows, int cols)
{
    struct scr *o = t->under;
    u32 n = (u32)rows * (u32)STRIDE4(cols);
    t->ng = kmalloc(grid_bytes(rows, cols));
    if (t->hi)
        t->nhi = kmalloc(n);
    if (o) {
        o->ng = kmalloc(grid_bytes(rows, cols));
        if (o->hi)
            o->nhi = kmalloc(n);
    }
    if (t->ng && (!t->hi || t->nhi) && (!o || (o->ng && (!o->hi || o->nhi))))
        return 0;
    grid_untake(t);
    return -ENOMEM;
}
/* one screen's text into the grids taken: it has rows x cols cells from now on */
KCOLD static void grid_move1(struct term *t, int rows, int cols)
{
    if (!t->ng || (t->hi && !t->nhi))
        panic("term: a console without its new grids");         /* (nothing but the scrollback allocates between) */
    int orows = t->rows, oc = t->cols, drop = t->cy >= rows ? t->cy - rows + 1 : 0;
    for (int y = 0; y < drop; y++)
        hist_push(t, y);
    if (!t->under)                                      /* (the main screen's: fitted with it) */
        hist_fit(t, cols);
    u8 *och = t->ch, *ohi = t->hi;
    const u16 *orx = t->rx;                             /* (in the old block, freed after the move) */
    u32 on = t->n;
    set_grid(t, t->ng, rows, cols);
    t->hi = t->nhi;
    t->ng = t->nhi = 0;
    for (int y = 0, o = 0; y < rows; y++, o += t->stride) {
        t->rx[y] = (u16)o;
        int k = drop + y;
        for (u32 g = 0; g < 4; g++) {                   /* ch, at, co (a grid apart), the high plane if any */
            u8 *d = g < 3 ? t->ch + g * t->n + (u32)o : t->hi ? t->hi + o : 0;
            if (d)
                row_fit(d, k < orows ? (g < 3 ? och + g * on : ohi) + orx[k] : d, k < orows ? oc : 0, cols,
                        "\40\0\7"[g]);                  /* (a blank cell: a space, no attributes, CO_DEF) */
        }
        if (cols < oc && k < orows && ohi) {            /* a wide character's lead left at the new last column */
            u32 e = (u32)(o + cols) - 1, oe = orx[k] + (u32)cols;
            if ((och[on + oe] & A_HI) && och[oe] == 0xFF && ohi[oe] == 0xFF) {
                t->ch[e] = ' ';
                t->at[e] = 0;
            }
        }
    }
    kfree(och);
    kfree(ohi);
    t->cy -= drop;
    if (t->cx >= cols)
        t->cx = cols - 1;
    t->sy = clamp(t->sy - drop, 0, rows - 1);
    t->sx = clamp(t->sx, 0, cols - 1);
    t->top = 0;
    t->bot = rows - 1;
    t->back = 0;
    t->wrap = 0;
    t->changes++;
}
/* the console's: both screens', the main one first (its rows go into the scrollback) */
KCOLD static void grid_move(struct term *t, int rows, int cols)
{
    struct scr *o = t->under;
    int or = t->rows, oc = t->cols;
    if (o) {
        scr_swap(t, or, oc);
        t->under = 0;
        grid_move1(t, rows, cols);
        t->under = o;
        scr_swap(t, or, oc);
    }
    grid_move1(t, rows, cols);
}
KCOLD void term_regrid_cancel(void)           /* D65: the new grids given back (the switch failed after term_regrid(rows)) */
{
    for (int w = 1; w <= NCONS; w++)
        if (wsp[w])
            grid_untake(wsp[w]);
}
KCOLD int term_regrid(int rows, int cols, int rows8)
{
    if (rows) {
        nrows = rows;
        ncols = cols;
        nrows8 = rows8;
        for (int w = 1; w <= NCONS; w++)
            if (wsp[w] && grid_take(wsp[w], ODD8(wsp[w]) ? rows8 : rows, ODD8(wsp[w]) ? 80 : cols) < 0) {
                term_regrid_cancel();
                return -ENOMEM;
            }
        return 0;
    }
    for (int w = 1; w <= NCONS; w++)
        if (wsp[w])
            grid_move(wsp[w], ODD8(wsp[w]) ? nrows8 : nrows, ODD8(wsp[w]) ? 80 : ncols);
    notes_clear();
    tty_winch_consoles();
    return 0;
}

static void show(struct term *t)       /* the console's font, palette, mode and cells are the screen's */
{
    gfx_show(t->font ? t->font : t->seven ? sys7 : 0, t->rules & CONR_CGAPAL, eight(t), t->seven);
}

void term_redraw(void)
{
    if (!gfx_up())
        return;                                         /* no display, or a display server has it (D38) */
    struct term *t = get(con_cur);
    t->changes++;                                       /* what the display shows of it changed (CON_READ) */
    show(t);                                            /* its font, palette (D20), 8-bit mode (D28) */
    if (t->back)
        show_back(t);
    else {
        redraw_all(t);
        cursor(t, 1);
    }
}


/* the console on the screen asked for cursor-key mode (kbd.c sends ESC O A for the arrows then) */
int term_ckm(void) { return wsp[con_cur] ? wsp[con_cur]->ckm : 0; }
/* two numbers of at most three digits and their ends into b at k (audit 2026-12-24 CON-04: a card's console has 100
 * columns by default and up to 128 x 100) -> the new k */
KCOLD static int two(char *b, int k, int v, int w, char end)
{
    for (int i = 0; i < 2; i++, v = w) {
        if (v >= 100) b[k++] = (char)('0' + v / 100);
        if (v >= 10) b[k++] = (char)('0' + v / 10 % 10);
        b[k++] = (char)('0' + v % 10);
        b[k++] = i ? end : ';';
    }
    b[k] = 0;
    return k;
}
/* D135: what a step of the mouse's wheel is to a full-screen program (the second screen) into s (20 bytes): xterm's
 * report at the cell x, y when it asked for that (ESC[?1006h), else three cursor keys -> its length; 0: no such
 * program, the scrollback's */
KCOLD int term_wheel(int up, int x, int y, char *s)
{
    struct term *t = wsp[con_cur];
    int k = 0;
    if (!t || !t->under)
        return 0;
    if (t->wsgr) {
        s[k++] = 27; s[k++] = '['; s[k++] = '<'; s[k++] = '6'; s[k++] = up ? '4' : '5'; s[k++] = ';';
        return two(s, k, x + 1, y + 1, 'M');
    }
    while (k < 9) {
        s[k++] = 27; s[k++] = t->ckm ? 'O' : '['; s[k++] = up ? 'A' : 'B';
    }
    s[k] = 0;
    return k;
}

/* ---- scrolling inside the region ---- */

static void blank_rows(struct term *t, int y, int n)
{
    for (u8 c = bce(t); n > 0; n--, y++) {
        memset(ROW(t, ch, y), ' ', t->stride);
        memset(ROW(t, at, y), 0, t->stride);
        memset(ROW(t, co, y), c, t->stride);
    }
}

/* D28 21: rows top..bot turn by n, up (row top + n becomes row top) or down; the rows that went round are blanked by
 * the caller. Only the table moves (the high plane with it). */
static void rev_rows(u16 *a, u32 n)
{
    for (u32 i = 0, j = n - 1; i < j; i++, j--) {
        u16 v = a[i];
        a[i] = a[j];
        a[j] = v;
    }
}
static void turn_rows(struct term *t, int top, int bot, int n, int up)
{
    u16 *r = t->rx + top;                               /* (a rotation by three reversals: no table on the stack) */
    u32 h = (u32)(bot - top + 1), k = up ? (u32)n : h - (u32)n;     /* row top + k becomes row top */
    if (!k || k >= h)
        return;
    rev_rows(r, k);
    rev_rows(r + k, h - k);
    rev_rows(r, h);
}

/* D28: is cell x of row y the right half of a wide character? */
static int is_tail(const struct term *t, int y, int x)
{
    u32 o = RX(t, y) + (u32)x;
    return (t->at[o] & A_HI) && t->ch[o] == 0xFF && t->hi[o] == 0xFF;
}

static void blank1(struct term *t, int vis, int y, int x)  /* a half blanked: a space, its colour kept */
{
    ROW(t, ch, y)[x] = ' ';
    ROW(t, at, y)[x] = 0;
    if (vis)
        draw(t, y, x);
}

/* D28: a cut between columns x - 1 and x of row y (a write, an erase or a move begins or ends there): a wide
 * character spanning it loses both halves, as xterm and VTE do */
static __attribute__((noinline)) void cut(struct term *t, int vis, int y, int x)
{
    if (x > 0 && x < WCOLS && is_tail(t, y, x)) {
        blank1(t, vis, y, x - 1);
        blank1(t, vis, y, x);
    }
}

/* rows top..bot move up (dir 1) or down (dir 0) by n; the rows that come in are blank with the background colour.
 * On the screen one blitter copy and one fill. */
static void region_move(struct term *t, int vis, int top, int n, int up)
{
    int h = t->bot - top + 1;
    if (n > h) n = h;
    if (n <= 0) return;
    if (vis)
        flush(t);                                       /* the screen at the grid before the blitter moves it */
    turn_rows(t, top, t->bot, n, up);
    blank_rows(t, up ? t->bot - n + 1 : top, n);
    if (vis) {
        if (up) {
            gfx_move_rows(top, top + n, h - n);
            gfx_fill_rows(t->bot - n + 1, n, bce(t));
        } else {
            gfx_move_rows(top + n, top, h - n);
            gfx_fill_rows(top, n, bce(t));
        }
    }
}

static void scroll_up(struct term *t, int vis)          /* the region moves up one line */
{
    if (t->top != 0 || t->bot != ROWS - 1) {
        region_move(t, vis, t->top, 1, 1);
        return;
    }
    hist_push(t, 0);
    u16 r0 = t->rx[0];                                  /* D28 21: the table turns by one: no cell moves */
    for (int y = 0; y < ROWS - 1; y++)
        t->rx[y] = t->rx[y + 1];
    t->rx[ROWS - 1] = r0;
    blank_rows(t, ROWS - 1, 1);
    if (vis) {                                          /* noted; the flush moves the Copper's pointers */
        if (lz_n < ROWS)
            lz_n++;
        lz_off++;
        rows(0, TROWS_MAX);
        LZ(ROWS - 1).x1 = 0;
        whole(ROWS - 1, 1);
    }
}

static void linefeed(struct term *t, int vis)
{
    if (t->cy == t->bot)
        scroll_up(t, vis);
    else if (t->cy < ROWS - 1)
        t->cy++;
}

static void clear_cells(struct term *t, int vis, int y, int x0, int x1)       /* [x0,x1) */
{
    if (t->hi) {                                        /* D28: the orphaned halves at the edges */
        cut(t, vis, y, x0);
        cut(t, vis, y, x1);
    }
    u8 c = bce(t);
    if (x0 == 0 && x1 == WCOLS) {
        int same = !panicked;                           /* a blank row erased again: no fill */
        for (int x = 0; x < WCOLS && same; x++)
            same = ROW(t, ch, y)[x] == ' ' && !ROW(t, at, y)[x] && ROW(t, co, y)[x] == c;
        blank_rows(t, y, 1);
        if (vis && !same)
            whole(y, 1);
        return;
    }
    for (int x = x0; x < x1; x++) {
        if (ROW(t, ch, y)[x] == ' ' && !ROW(t, at, y)[x] && ROW(t, co, y)[x] == c && !panicked)
            continue;                                   /* already blank in that colour (ESC[K after a line editor's
                                                         * redraw): nothing stored or drawn again */
        ROW(t, ch, y)[x] = ' ';
        ROW(t, at, y)[x] = 0;
        ROW(t, co, y)[x] = c;
        if (vis)
            draw(t, y, x);
    }
}

static void erase_screen(struct term *t, int vis, int mode)
{
    if (mode == 2 || mode == 3) {
        if (mode == 3)
            hist_drop(t);                               /* (CON-03: ESC[3J, as Linux and xterm: the scrollback too) */
        blank_rows(t, 0, ROWS);
        if (vis)
            whole(0, ROWS);
        return;
    }
    if (mode == 0) {
        clear_cells(t, vis, t->cy, t->cx, WCOLS);
        if (t->cy + 1 < ROWS) {
            blank_rows(t, t->cy + 1, ROWS - t->cy - 1);
            if (vis)
                whole(t->cy + 1, ROWS - t->cy - 1);
        }
    } else {
        if (t->cy) {
            blank_rows(t, 0, t->cy);
            if (vis)
                whole(0, t->cy);
        }
        clear_cells(t, vis, t->cy, 0, t->cx + 1);
    }
}

/* ESC[?1049h, and the older ?47h and ?1047h: a second screen, blank, for a full-screen program; l: it is thrown away
 * and what stood there before is shown again, the cursor and the colours too. No memory for it: nothing happens, the
 * program draws over the text as it did before there was one. */
KCOLD static void screen2(struct term *t, int vis, int on)
{
    struct scr *o = t->under;
    int rows = ROWS, cols = COLS;
    if (on == (o != 0))
        return;
    if (on) {
        u8 *g = panicked ? 0 : kmalloc(grid_bytes(rows, cols));
        if (!g || !(o = kmalloc(sizeof *o))) {
            kfree(g);
            return;
        }
        *o = (struct scr){ g, 0, 0, 0, t->cx, t->cy, t->sx, t->sy, t->attr, t->colour, t->cor, t->sattr, t->scolour, t->scor };
        t->under = o;
        scr_swap(t, rows, cols);
        for (int y = 0, i = 0; y < rows; y++, i += t->stride)
            t->rx[y] = (u16)i;
        blank_rows(t, 0, rows);
    } else {
        scr_swap(t, rows, cols);
        t->under = 0;
        kfree(o->ch);
        kfree(o->hi);
        kfree(o);
        if (t->cx >= WCOLS)                             /* (a window made narrower meanwhile) */
            t->cx = WCOLS - 1;
        if (t->sx >= WCOLS)
            t->sx = WCOLS - 1;
    }
    t->top = 0;
    t->bot = rows - 1;
    t->wrap = 0;
    if (vis)
        whole(0, rows);
}

static int arg(struct term *t, int i, int def)
{
    return (i < t->nparam && t->param[i] > 0) ? t->param[i] : def;
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* the nearest of the 16 colours (gfx_palette, 12 bits) to an 8-bit r, g, b */
static int nearest(int r, int g, int b)
{
    int best = 0;
    u32 bd = ~0u;
    for (int i = 0; i < 16; i++) {
        u16 p = gfx_palette[i];
        int dr = r - (p >> 8 & 15) * 17, dg = g - (p >> 4 & 15) * 17, db = b - (p & 15) * 17;
        u32 d = (u32)(dr * dr + dg * dg + db * db);
        if (d < bd) bd = d, best = i;
    }
    return best;
}

/* xterm's 256 colours: 0-15 the 16, 16-231 a 6x6x6 cube, 232-255 greys */
static int map256(int n)
{
    static const u8 lev[6] = { 0, 95, 135, 175, 215, 255 };
    if (n < 16) return n;
    if (n < 232) { n -= 16; return nearest(lev[n / 36], lev[n / 6 % 6], lev[n % 6]); }
    if (n < 256) { int v = 8 + 10 * (n - 232); return nearest(v, v, v); }
    return -1;
}

/* SGR (CSI ... m): attributes and colours. 38/48 take 5;n (256 colours) or 2;r;g;b (true colour), also with ':'
 * (38:5:n, 38:2::r:g:b), shown as the nearest of the 16. Bold stays bold (it never brightens the colour) unless the
 * console has CONR_BRIGHT; 5 and 6 are the bright background with CONR_ICE. 2 3 5 8 9 and other codes are ignored. */
static void sgr(struct term *t)
{
    int n = t->nparam ? t->nparam : 1;
    if (!t->nparam) t->param[0] = 0;
    for (int i = 0; i < n; i++) {
        int p = t->param[i];
        if (t->sub >> i & 1)
            continue;                                   /* a sub-parameter nobody took */
        if (p == 0) { t->attr = 0; t->colour = CO_DEF; t->cor = 0; }
        else if (p == 1) {
            if (t->rules & CONR_BRIGHT) t->cor |= 0x08;         /* D20: the bright foreground, not bold */
            else t->attr |= A_BOLD;
        }
        else if ((p == 5 || p == 6) && (t->rules & CONR_ICE)) t->cor |= 0x80;     /* iCE: the bright background */
        else if (p == 25) t->cor &= (u8)~0x80;
        else if (p == 4) t->attr = (i + 1 < n && (t->sub >> (i + 1) & 1) && !t->param[i + 1]) ?
                                   (u8)(t->attr & ~A_UND) : (u8)(t->attr | A_UND);     /* 4:0 is "no underline" */
        else if (p == 7) t->attr |= A_INV;
        else if (p == 22) { t->attr &= (u8)~A_BOLD; t->cor &= (u8)~0x08; }
        else if (p == 24) t->attr &= (u8)~A_UND;
        else if (p == 27) t->attr &= (u8)~A_INV;
        else if (p >= 30 && p <= 37) t->colour = (u8)((t->colour & 0xF0) | (p - 30));
        else if (p == 39) t->colour = (u8)((t->colour & 0xF0) | (CO_DEF & 15));
        else if (p >= 40 && p <= 47) t->colour = (u8)((t->colour & 0x0F) | (p - 40) << 4);
        else if (p == 49) t->colour = (u8)((t->colour & 0x0F) | (CO_DEF & 0xF0));
        else if (p >= 90 && p <= 97) t->colour = (u8)((t->colour & 0xF0) | (p - 90 + 8));
        else if (p >= 100 && p <= 107) t->colour = (u8)((t->colour & 0x0F) | (p - 100 + 8) << 4);
        else if (p == 38 || p == 48) {
            int k = i + 1, c = -1, colon = k < n && (t->sub >> k & 1);
            if (k < n && t->param[k] == 5 && k + 1 < n) {
                c = map256(t->param[k + 1]);
                i = k + 1;
            } else if (k < n && t->param[k] == 2) {
                int r = k + 1;
                if (colon && k + 4 < n && (t->sub >> (k + 4) & 1))
                    r++;                                /* 38:2:<colour space>:r:g:b */
                if (r + 2 < n) {
                    c = nearest(t->param[r] > 255 ? 255 : t->param[r], t->param[r + 1] > 255 ? 255 : t->param[r + 1],
                                t->param[r + 2] > 255 ? 255 : t->param[r + 2]);
                    i = r + 2;
                } else
                    i = n;
            }
            while (i + 1 < n && (t->sub >> (i + 1) & 1))
                i++;                                    /* the rest of a ':' group */
            if (c >= 0)
                t->colour = p == 38 ? (u8)((t->colour & 0xF0) | c) : (u8)((t->colour & 0x0F) | c << 4);
        }
    }
}

static __attribute__((noinline)) void csi(struct term *t, int vis, char c)
{
    int n = arg(t, 0, 1);
    if (t->priv && c != 'h' && c != 'l')
        return;                                         /* private sequences (CSI > c, CSI ? 6 n ...): not ours */
    if (c != 'm' && c != 'n')                           /* (a colour or a question does not move the cursor: the full
                                                         * row still wraps before the next character) */
        t->wrap = 0;
    switch (c) {
    case 'A': t->cy = clamp(t->cy - n, t->cy >= t->top ? t->top : 0, ROWS - 1); break;
    case 'B': t->cy = clamp(t->cy + n, 0, t->cy <= t->bot ? t->bot : ROWS - 1); break;
    case 'C': t->cx = clamp(t->cx + n, 0, WCOLS - 1); break;
    case 'D': t->cx = clamp(t->cx - n, 0, WCOLS - 1); break;
    case 'E': t->cy = clamp(t->cy + n, 0, ROWS - 1); t->cx = 0; break;
    case 'F': t->cy = clamp(t->cy - n, 0, ROWS - 1); t->cx = 0; break;
    case 'G': t->cx = clamp(arg(t, 0, 1) - 1, 0, WCOLS - 1); break;
    case 'd': t->cy = clamp(arg(t, 0, 1) - 1, 0, ROWS - 1); break;
    case 'H': case 'f':
        t->cy = clamp(arg(t, 0, 1) - 1, 0, ROWS - 1);
        t->cx = clamp(arg(t, 1, 1) - 1, 0, WCOLS - 1);
        break;
    case 'J':
        if (t->nparam && t->param[0] > 3)
            break;                                      /* (CON-09: an unknown mode erased up to the cursor) */
        erase_screen(t, vis, t->nparam ? t->param[0] : 0);
        if ((t->rules & CONR_CLRHOME) && t->nparam && t->param[0] == 2)
            t->cx = t->cy = 0;                          /* D20: as ANSI.SYS and BBS terminals */
        break;
    case 'K': {
        int m = t->nparam ? t->param[0] : 0;
        if (m == 0) clear_cells(t, vis, t->cy, t->cx, WCOLS);
        else if (m == 1) clear_cells(t, vis, t->cy, 0, t->cx + 1);
        else if (m == 2) clear_cells(t, vis, t->cy, 0, WCOLS);     /* (CON-09: an unknown mode erases nothing, as
                                                                     * xterm and Linux; it erased the whole line) */
        break;
    }
    case 'L': case 'M':                                 /* insert / delete lines at the cursor */
        if (t->cy < t->top || t->cy > t->bot) break;
        region_move(t, vis, t->cy, n, c == 'M');
        t->cx = 0;
        break;
    case 'P':                                           /* delete characters */
    case '@': {                                         /* insert characters */
        if (n > WCOLS - t->cx) n = WCOLS - t->cx;
        int ins = c == '@', m = WCOLS - t->cx - n;
        if (t->hi) {                                    /* D28: the halves cut at both edges, then the high bytes */
            cut(t, vis, t->cy, t->cx);                  /* (inserted: a character split at the cursor, one pushed off) */
            cut(t, vis, t->cy, ins ? WCOLS - n : t->cx + n);
        }
        u8 *r = ROW(t, ch, t->cy) + t->cx, b = bce(t);
        for (int g = 0; g < (t->hi ? 4 : 3); g++) {     /* ch, at, co, and the high plane: a grid apart (hi its own) */
            u8 *q = g == 3 ? t->hi + RX(t, t->cy) + t->cx : r + (u32)g * t->n;
            memmove(ins ? q + n : q, ins ? q : q + n, (u32)m);
            if (g < 3)
                memset(ins ? q : q + m, g == 0 ? ' ' : g == 1 ? 0 : b, (u32)n);
        }
        if (vis)
            span(t->cy, t->cx, WCOLS);
        break;
    }
    case 'X':                                           /* erase characters */
        clear_cells(t, vis, t->cy, t->cx, t->cx + n > WCOLS ? WCOLS : t->cx + n);
        break;
    case 'S':                                           /* scroll up: the whole screen into the scrollback, as a */
        if (t->top == 0 && t->bot == ROWS - 1)         /* line feed at the bottom would */
            for (int i = 0; i < n && i < ROWS; i++) scroll_up(t, vis);
        else
            region_move(t, vis, t->top, n, 1);
        break;
    case 'T': region_move(t, vis, t->top, n, 0); break;
    case 'r': {                                         /* scroll region */
        int tp = arg(t, 0, 1) - 1, bt = arg(t, 1, ROWS) - 1;
        if (tp >= 0 && bt < ROWS && tp < bt) { t->top = tp; t->bot = bt; }
        t->cx = t->cy = 0;
        break;
    }
    case 's': t->sx = t->cx; t->sy = t->cy; break;
    case 'u': t->cx = t->sx; t->cy = t->sy; break;
    case 'm': sgr(t); break;
    case 'h': case 'l':
        if (t->priv == '?')
            for (int i = 0; i < t->nparam; i++) {
                if (t->param[i] == 25) t->curvis = (c == 'h');
                else if (t->param[i] == 1) t->ckm = (c == 'h');     /* DECCKM */
                else if (t->param[i] == 1006) t->wsgr = (c == 'h');
                else if (t->param[i] == 1049 || t->param[i] == 1047 || t->param[i] == 47) {
                    t->wsgr = 0;                        /* (asked for after it: a program that crashed leaves none) */
                    screen2(t, vis, c == 'h');
                }
            }
        break;
    case 'n':
        if (t->nparam && t->param[0] == 6) {            /* cursor position report */
            char b[16];
            int k = 0;
            b[k++] = 27; b[k++] = '[';
            two(b, k, t->cy + 1, t->cx + 1, 'R');
            tty_inject(t->con, b);          /* the asking program's console, not the one on screen (audit3 B9) */
        }
        break;
    }
}

static void put1(struct term *t, int vis, u8 ch);
static void utf_start(struct term *t, int vis, u8 ch);
static void utf_more(struct term *t, int vis, u8 ch);

/* D28: the cell at the cursor is taken by a character of w columns (the deferred wrap done): a wide character it
 * cuts loses both halves */
static __attribute__((noinline)) void unhalf(struct term *t, int vis, int w)
{
    cut(t, vis, t->cy, t->cx);
    cut(t, vis, t->cy, t->cx + w);
}

/* the cursor after a character of w columns: the last column defers the wrap (or wraps at once: CONR_WRAPNOW) */
static void advance(struct term *t, int vis, int w)
{
    if (t->cx + w <= WCOLS - 1)
        t->cx += w;
    else if (!(t->rules & CONR_WRAPNOW)) {
        t->cx = WCOLS - 1;
        t->wrap = 1;
    } else {                                            /* CONR_WRAPNOW (D20): ANSI.SYS and the Amiga console */
        t->cx = 0;
        linefeed(t, vis);
    }
}

/* a byte as a cell of its own (D28: a byte that is not part of a character: its Latin-1 glyph, or the box) */
static __attribute__((noinline)) void cell8(struct term *t, int vis, u8 ch)
{
    if (t->wrap) {
        t->cx = 0;
        linefeed(t, vis);
        t->wrap = 0;
    }
    u32 o = RX(t, t->cy) + (u32)t->cx;
    if (t->at[o] & A_HI)
        unhalf(t, vis, 1);
    u8 co = t->colour | t->cor;
    if (vis && (t->ch[o] != ch || t->at[o] != t->attr || t->co[o] != co || panicked))
        draw(t, t->cy, t->cx);                          /* unchanged: not drawn again (as put1) */
    t->ch[o] = ch;
    t->at[o] = t->attr;
    t->co[o] = co;
    advance(t, vis, 1);
}

/* D28: the cell at grid offset o is the right half of a wide character (the plane exists) */
static inline int tail_at(const struct term *t, u32 o)
{
    return (t->at[o] & A_HI) && t->ch[o] == 0xFF && t->hi[o] == 0xFF;
}

/* D28: the high plane, on first use (never while a panic prints); 0: no memory (said once, after the write) */
static int hi_get(struct term *t)
{
    if (t->hi)
        return 1;
    if (!panicked && (t->hi = kmalloc(t->n)))
        return 1;
    nomem_say = 1;
    return 0;
}

/* D28: a decoded character (section 5's putcp): C1 ignored; Latin-1 a byte cell; else its width (0: not stored),
 * the deferred wrap (a wide one at the last column wraps first), the halves it cuts, the store, the draw */
static __attribute__((noinline)) void putcp(struct term *t, int vis, u32 cp)
{
    if (cp < 0xA0)
        return;                                         /* C1 controls written as UTF-8: ignored */
    if (cp <= 0xFF) {
        cell8(t, vis, (u8)cp);
        return;
    }
    int w = con_cwidth(cp);
    if (w <= 0)
        return;                                         /* zero-width: not stored (the program counted 0 too) */
    u32 v = cp > 0xFFFF ? V_BIG : cp >= 0xFFFE ? 0xFFFD : cp;      /* U+FFFE/FFFF are noncharacters: the box */
    if (!hi_get(t)) {                                   /* no memory: '?' (a wide one '?' and a space) */
        cell8(t, vis, '?');
        if (w == 2)
            cell8(t, vis, ' ');
        return;
    }
    if (t->wrap) {
        t->cx = 0;
        linefeed(t, vis);
        t->wrap = 0;
    }
    if (w == 2 && t->cx == WCOLS - 1) {                  /* a wide character at the last column wraps first */
        t->cx = 0;
        linefeed(t, vis);
    }
    u32 o = RX(t, t->cy) + (u32)t->cx, ow = o + (t->cx + w < WCOLS ? (u32)w : 0);
    if (tail_at(t, o) || tail_at(t, ow))
        unhalf(t, vis, w);                              /* a wide character it cuts loses both halves */
    u8 a = t->attr | A_HI, c = t->colour | t->cor;
    t->ch[o] = (u8)v;
    t->hi[o] = (u8)(v >> 8);
    t->at[o] = a;
    t->co[o] = c;
    if (w == 2) {
        t->ch[o + 1] = 0xFF;
        t->hi[o + 1] = 0xFF;
        t->at[o + 1] = a;
        t->co[o + 1] = c;
    }
    if (vis) {
        draw(t, t->cy, t->cx);
        if (w == 2)
            draw(t, t->cy, t->cx + 1);
    }
    advance(t, vis, w);
}

/* D28 4: a byte of 0x80 or more outside a sequence, not in 8-bit mode: a lead starts a character (its next byte's
 * range by Unicode's Table 3-7: no overlong forms, no surrogates, nothing above U+10FFFF); any other is a cell */
static __attribute__((noinline)) void utf_start(struct term *t, int vis, u8 ch)
{
    if (ch < 0xC2 || ch > 0xF4) {
        cell8(t, vis, ch);                              /* a lone continuation, C0, C1, F5-FF */
        return;
    }
    t->u.ub[0] = ch;
    t->u.un = 1;
    t->u.uneed = ch < 0xE0 ? 1 : ch < 0xF0 ? 2 : 3;
    t->u.ulo = ch == 0xE0 ? 0xA0 : ch == 0xF0 ? 0x90 : 0x80;
    t->u.uhi = ch == 0xED ? 0x9F : ch == 0xF4 ? 0x8F : 0xBF;
    t->esc = E_UTF;
}

/* D28 4: the next byte of a pending character: in range, held (the last one finishes it); else each byte held is a
 * cell of its own and the breaking byte is taken afresh (a control or ESC acts after those cells) */
static __attribute__((noinline, optimize("O2"))) void utf_more(struct term *t, int vis, u8 ch)
{
    if (ch >= t->u.ulo && ch <= t->u.uhi) {
        t->u.ub[t->u.un++] = ch;
        t->u.ulo = 0x80;
        t->u.uhi = 0xBF;
        if (--t->u.uneed)
            return;
        t->esc = 0;
        const u8 *b = t->u.ub;
        u32 cp = t->u.un == 2 ? (u32)(b[0] & 0x1F) << 6 | (b[1] & 0x3F) :
                 t->u.un == 3 ? (u32)(b[0] & 0x0F) << 12 | (u32)(b[1] & 0x3F) << 6 | (b[2] & 0x3F) :
                 (u32)(b[0] & 0x07) << 18 | (u32)(b[1] & 0x3F) << 12 | (u32)(b[2] & 0x3F) << 6 | (b[3] & 0x3F);
        putcp(t, vis, cp);
        return;
    }
    t->esc = 0;
    for (u32 i = 0; i < t->u.un; i++)
        cell8(t, vis, t->u.ub[i]);
    put1(t, vis, ch);
}

/* the rest of put1: the bytes of an escape sequence and the controls (put1 sends UTF-8 and the other cells straight to
 * their own paths; the same tests stay here, so any byte is right here too) */
static __attribute__((noinline, optimize("O2"))) void put1_more(struct term *t, int vis, u8 ch)
{
    if (t->esc) {
        if (t->esc == E_UTF) {                          /* D28: inside a character (before CAN/SUB: they break it) */
            utf_more(t, vis, ch);
            return;
        }
        if (ch == 0x18 || ch == 0x1A) {                 /* CAN, SUB: the sequence is cancelled */
            t->esc = 0;
            return;
        }
        if (t->esc == E_STR) {                          /* OSC and other strings (window titles): swallowed */
            if (ch == 7)
                t->esc = 0;
            else if (ch == 27)
                t->esc = E_ESC;                         /* ESC \ ends it (the \ is then an unknown final, swallowed) */
            return;
        }
        if (ch < 0x20 && ch != 27)                      /* a control inside a sequence acts and the sequence goes on */
            goto control;
        if (t->esc == E_ESC) {                          /* after ESC */
            t->esc = 0;
            switch (ch) {
            case 27: t->esc = E_ESC; return;
            case '[': t->esc = E_CSI; t->nparam = 0; t->priv = 0; t->inter = 0; t->sub = 0; t->param[0] = 0; return;
            case ']': case 'P': case '_': case '^': case 'X': t->esc = E_STR; return;
            case '7': t->sx = t->cx; t->sy = t->cy; t->sattr = t->attr; t->scolour = t->colour; t->scor = t->cor; return;
            case '8': t->cx = t->sx; t->cy = t->sy; t->attr = t->sattr; t->colour = t->scolour; t->cor = t->scor; t->wrap = 0; return;
            case 'D': linefeed(t, vis); return;
            case 'E': t->cx = 0; linefeed(t, vis); return;
            case 'M':
                if (t->cy == t->top) region_move(t, vis, t->top, 1, 0); else if (t->cy > 0) t->cy--;
                return;
            case 'c': screen2(t, vis, 0); reset_term(t); if (vis) whole(0, ROWS); return;
            }
            if (ch >= 0x20 && ch <= 0x2F)               /* ESC ( B and the like: swallowed up to the final byte */
                t->esc = E_ESCI;
            return;                                     /* any other: an unknown sequence, swallowed */
        }
        if (t->esc == E_ESCI) {
            if (ch == 27)
                t->esc = E_ESC;
            else if (ch >= 0x30)
                t->esc = 0;
            return;
        }
        /* CSI: parameter bytes 0x30-0x3F, intermediate bytes 0x20-0x2F, a final byte 0x40-0x7E */
        if (ch >= '0' && ch <= '9') {
            if (!t->nparam) t->nparam = 1;
            if (t->nparam <= NPAR) {
                u16 *v = &t->param[t->nparam - 1];
                u32 nv = (u32)*v * 10 + (ch - '0');
                *v = (u16)(nv > PMAX ? PMAX : nv);
            }
            return;
        }
        if (ch == ';' || ch == ':') {
            if (!t->nparam) { t->nparam = 1; t->param[0] = 0; }
            if (t->nparam < NPAR) {
                if (ch == ':') t->sub |= (u16)(1u << t->nparam);
                t->param[t->nparam] = 0;
            }
            if (t->nparam <= NPAR) t->nparam++;
            return;
        }
        if (ch >= '<' && ch <= '?') { t->priv = ch; return; }
        if (ch >= 0x20 && ch <= 0x2F) { t->inter = 1; return; }
        if (ch == 27) { t->esc = E_ESC; return; }
        t->esc = 0;
        if (ch >= 0x40 && ch <= 0x7E && !t->inter) {
            if (t->nparam > NPAR) t->nparam = NPAR;
            csi(t, vis, (char)ch);
        }
        return;                                         /* with an intermediate, or a byte that ends it badly: swallowed */
    }
control:
    switch (ch) {
    case 27: t->esc = E_ESC; return;
    case '\n':                                          /* newline = CR+LF on output, as ttys do; LF alone with */
        if (!(t->rules & CONR_LFONLY))                  /* CONR_LFONLY (D20), as xterm and ANSI.SYS */
            t->cx = 0;
        t->wrap = 0;
        linefeed(t, vis);
        return;
    case '\r': t->cx = 0; t->wrap = 0; return;
    case '\b': if (t->cx) t->cx--; t->wrap = 0; return;
    case '\t': t->cx = (t->cx + 8) & ~7; if (t->cx >= WCOLS) t->cx = WCOLS - 1; t->wrap = 0; return;
    case 7: beep(880, 80); return;                      /* bell */
    }
    if (ch < 32 && (t->esc || !ch || !(t->rules & CONR_PCCTRL)))
        return;                                         /* CONR_PCCTRL (D20): the other controls are glyphs */
    if (ch >= 0x80 && !eight(t)) {                      /* D28: UTF-8 (in 8-bit mode the byte is the cell) */
        utf_start(t, vis, ch);
        return;
    }
    cell8(t, vis, ch);
}

/* one character; the caller hides and redraws the cursor around a batch. term.c is built -Os (DESIGN D14: room on the
 * RAM floppy); this, every character's path, -O2: a printable ASCII byte outside a sequence (0x20-0x7F) is stored and
 * drawn here, everything else (a deferred wrap, half of a wide character, UTF-8, a sequence) one step away, so the
 * common path keeps its few registers (audit B3-18: about 4% fewer instructions per character) */
static __attribute__((optimize("O2"))) void put1(struct term *t, int vis, u8 ch)
{
    if (__builtin_expect(t->esc || (s8)ch < 32 || t->wrap, 0)) {   /* (a deferred wrap, as terminals do: cell8) */
        if (t->esc == E_UTF)                            /* D28: inside a character (before CAN/SUB: they break it) */
            utf_more(t, vis, ch);
        else if (t->esc || ch < 32)
            put1_more(t, vis, ch);
        else if (ch >= 0x80 && !eight(t))               /* D28: UTF-8 (in 8-bit mode the byte is the cell) */
            utf_start(t, vis, ch);
        else
            cell8(t, vis, ch);
        return;
    }
    u32 o = RX(t, t->cy) + (u32)t->cx;
    u8 *c = t->ch + o, *ca = t->at + o, *cc = t->co + o;     /* the cell's byte, attributes and colour */
    if (*ca & A_HI) {                                   /* D28: over half of a wide character: cell8 (unhalf) */
        cell8(t, vis, ch);
        return;
    }
    u8 co = t->colour | t->cor, a = t->attr;
    if (vis && (*c != ch || *ca != a || *cc != co || panicked))
        draw(t, t->cy, t->cx);                          /* a cell stored again as it is is not drawn again */
    *c = ch;
    *ca = a;
    *cc = co;
    if (t->cx != WCOLS - 1)
        t->cx++;
    else
        advance(t, vis, 1);                             /* the last column: the wrap deferred, or CONR_WRAPNOW's */
}

/* Draw s; bounded: stop early once two ticks (10-20 ms) have passed while input waits or a better process is ready,
 * and say how many bytes were taken (tty_write then lets kwork and that process run: D20 section 6). D28 4: a piece
 * never ends inside a UTF-8 character: the early stop waits for its end, and a piece of n bytes that ends inside one
 * takes up to max bytes (at most 3 more), so kwork's echo between two pieces cannot break it. */
static u32 write_(int w, const char *s, u32 n, u32 max, int bounded)
{
    struct term *t = get(w);
    int vis = (w == con_cur) && gfx_up();
    u32 i = 0, t0 = ticks;
    t->changes++;
    if (t->back)
        leave_back(t, vis);                             /* output brings the live screen back */
    if (vis) {
        if (n && (s8)s[0] >= 32 && !t->esc && !t->wrap && t->curvis)
            span(t->cy, t->cx, t->cx + 1);              /* a character over the cursor: one draw removes both */
        else
            cursor(t, 0);
    }
    while (i < n) {
        if (!t->esc && !t->wrap && (s8)s[i] >= 32) {    /* D28 21: a run of printable ASCII on one row, the put1 */
            int x = t->cx, x0 = WCOLS, x1 = 0;          /* path without its call and tests per byte: three pointers */
            u8 *c = ROW(t, ch, t->cy) + x, *ca = ROW(t, at, t->cy) + x, *cc = ROW(t, co, t->cy) + x;   /* stepped */
            u8 co = t->colour | t->cor, a = t->attr;
            const char *q = s + i, *qe = s + n;
            for (u8 ch; q < qe && x < WCOLS - 1 && (s8)(ch = (u8)*q) >= 32 && !(*ca & A_HI); x++, q++, c++, ca++, cc++)
                if (*c != ch || *ca != a || *cc != co || panicked) {
                    *c = ch;
                    *ca = a;
                    *cc = co;
                    if (x0 == WCOLS)
                        x0 = x;
                    x1 = x + 1;
                }
            i = (u32)(q - s);
            t->cx = x;
            if (vis && x1)
                span(t->cy, x0, x1);
            if (i == n)
                break;
        }
        put1(t, vis, (u8)s[i++]);
        if (bounded && (u32)(ticks - t0) >= 2 && (kwork_pending || need_resched) && t->esc != E_UTF)
            break;
    }
    while (i < max && t->esc == E_UTF)
        put1(t, vis, (u8)s[i++]);
    if (vis) {
        int x = t->cx, x1 = LZ(t->cy).x1;
        if (t->seven && t->curvis && !lz_busy && x1 && x >> 3 >= LZ(t->cy).x0 >> 3 && x >> 3 <= (x1 - 1) >> 3 && !LZ(t->cy).w) {
            lz_cur = x;                            /* D133: the cursor in a group drawn anyway: drawn with it */
            span(t->cy, x, x + 1);
        }
        flush(t);                                       /* D28 21: everything noted drawn now */
        if (lz_cur < 0)                                 /* (or a log line in the flush took it) */
            cursor(t, 1);
        lz_cur = -1;
    }
    if (nomem_say) {                                    /* D28: said once, after the write (kprintf draws too) */
        nomem_say = 0;
        if (!nomem_said++)
            kprintf("term: no memory for the cells above U+00FF: shown as '?' (said once)\n");
    }
    return i;
}

void term_write(int w, const char *s, u32 n) { write_(w, s, n, n, 0); }

/* a tty write's piece (tty.c): at least one byte, perhaps fewer than n, perhaps up to max (above) */
u32 term_write_some(int w, const char *s, u32 n, u32 max) { return write_(w, s, n, max < n ? n : max, 1); }

/* kernel log text onto the visible console (kprintf mirror during boot). D28: a program's pending UTF-8 character
 * is put aside and back, so a log line in its middle does not break it. */
void term_log(const char *s, u32 n)
{
    struct term *t = wsp[con_cur];
    if (!t && panicked)
        return;                                         /* a console never used: nothing allocated in a panic */
    if (t && t->esc == E_UTF) {
        struct udec u = t->u;
        t->esc = 0;
        term_write(con_cur, s, n);
        if (t->esc == 0) {                              /* the log ended outside any sequence: the character goes on */
            t->u = u;
            t->esc = E_UTF;
        }
        return;
    }
    term_write(con_cur, s, n);
}

void term_putc(int w, char c)
{
    term_write(w, &c, 1);
}

int term_size(int con)                  /* console con's rows << 16 | columns (D133: its own; one never used: the next's) */
{
    struct term *t = con >= 1 && con <= NCONS ? wsp[con] : 0;
    return t ? ROWS << 16 | COLS : trows << 16 | tcols;
}
int term_page(void) { return (term_size(con_cur) >> 16) - 1; }      /* Shift+Page's step: the shown console's */

/* is anyone on console w? (a live process whose controlling tty it is) */
int con_in_use(int w)
{
    for (int i = 1; i < nproc; i++) {
        struct proc *p = &procs[i];
        if (p->state != P_FREE && p->state != P_ZOMBIE && p->ctty == w)
            return 1;
    }
    return 0;
}

static void font_drop(struct term *t);
static void rules_set(struct term *t, u8 r);
/* CON-01, CON-03 (tty.c tty_hangup): console w as a new session finds it: the last session's font and rules gone,
 * the terminal reset, the screen cleared and the scrollback dropped (it showed the last user's text to the next) */
void term_hangup(int w)
{
    struct term *t = wsp[w];
    if (!t)
        return;
    if (t->rowner) {
        rules_set(t, 0);
        t->rowner = 0;
    }
    if (t->fowner)
        font_drop(t);
    hist_drop(t);
    term_write(w, "\033c\033[2J\033[H", 9);
}

/* bit w of con_want, init's wait woken (D16: WAIT_CONSOLE): console w wants a login, bit 0 the Unicode font */
static void init_ask(int bit)
{
    con_want |= (u16)(1u << bit);
    for (int i = 1; i < nproc; i++)
        if (procs[i].wait_con)
            ev_post(&procs[i], EV_CON);
}

/* Amiga+Fn or the serial hook: show console w. A console nobody is on asks init for a login there (init waits for
 * that in SYS_wait with WAIT_CONSOLE) - like Linux's autovt. Called in process context only: from kwork, or from
 * SYS_console's CON_INPUT raw keys in their caller's system call (D24 6.3). Neither can run between init's check and
 * its block (the kernel is not preempted, and kwork runs at none of those points), and ev_post's bit catches the rest,
 * so the wakeup cannot be lost. */
void con_switch(int w)
{
    if (w < 1 || w > NCONS)
        return;
    if (!con_ready(w)) {                /* K-14: memory is full: the console shown stays, the bell says no */
        beep(880, 80);
        return;
    }
    if (!con_in_use(w))
        init_ask(w);
    if (w == con_cur)
        return;
    if (gcon_away(w))
        return;                                         /* D38: the display server is asked to let go first */
    con_show(w);
}

/* show console w now: con_switch's end, or (gcon.c) once the display server has let go. The console in graphics
 * mode is its server's to draw (D38 step 2) */
void con_show(int w)
{
    if (w < 1 || w > NCONS)
        return;
    if (wsp[con_cur])
        wsp[con_cur]->changes++;                        /* no longer shown (CON_READ's flag) */
    con_cur = w;
    if (gcon_shown(w))
        return;
    if (gfx_up())
        term_redraw();
}

/* ---- DESIGN D20 4.5: a console's font and rules (SYS_console CON_FONT, CON_RULES) ---- */

/* D133: one console into the grids taken for it (grid_take), of 7 x 7 cells or 8 x 8 */
KCOLD static void cell_set(struct term *t, int seven)
{
    grid_move(t, seven ? gfx_cell_rows(7) : gfx_cell_rows(8), seven ? COLS7 : 80);
    t->seven = (u8)seven;
    if (t->con == con_cur)
        notes_clear();
    tty_winch(t->con);
}

/* the font dropped: the console drawn again in Topaz when it is shown (its bytes are Latin-1 again) */
static void font_drop(struct term *t)
{
    if (!t->font)
        return;
    struct gfont *f = t->font;
    if (t->esc == E_UTF)
        t->esc = 0;                                     /* D28: a pending character is dropped with the mode */
    t->changes++;
    t->font = 0;
    t->fowner = 0;
    if (sys7 && !panicked && grid_take(t, gfx_cell_rows(7), COLS7) == 0)
        cell_set(t, 1);                                 /* D133: (no memory: it stays 80 columns, in Topaz) */
    if (t->con == con_cur && gfx_up())
        term_redraw();
    gfx_font_free(f);
}

static void rules_set(struct term *t, u8 r)
{
    u8 old = t->rules;
    t->changes++;
    t->rules = r;
    if (!(r & CONR_BRIGHT)) { t->cor &= (u8)~0x08; t->scor &= (u8)~0x08; }
    if (!(r & CONR_ICE)) { t->cor &= (u8)~0x80; t->scor &= (u8)~0x80; }
    if (((old ^ r) & CONR_8BIT) && t->esc == E_UTF)
        t->esc = 0;                                     /* D28: the 8-bit mode set or cleared: nothing pending */
    if (t->con == con_cur && gfx_up()) {
        if (((old ^ r) & CONR_8BIT) && !t->font)
            term_redraw();                              /* D28: cells above 0xFF and 0x80-0x9F look different now */
        else if ((old ^ r) & CONR_CGAPAL)
            show(t);
    }
}

/* ---- DESIGN D24 6.1-6.3: the remote control's ops (root only; nothing allocated: a console never used is -ENXIO) ---- */

/* CON_READ: the grid (not the scrollback view) and its header into the caller's struct uconread and cell buffer;
 * cells of 3 bytes (the stored byte, the attributes, the colour), or (D28, CONRF_CELL4) of 4: the 16-bit value
 * big-endian first */
static long con_read(struct term *t, struct uconread *r, u32 cs)
{
    u32 k = r->ncells / cs, all = (u32)ROWS * COLS;
    if (k > all)
        k = all;
    if (k && !user_ok_wr(current, r->cells, k * cs))
        return -EFAULT;
    u8 *o = (u8 *)r->cells;
    for (u32 n = 0, y = 0, x = 0; n < k; n++, o += cs, x = x == (u32)COLS - 1 ? (y++, 0) : x + 1) {
        u32 i = RX(t, y) + x;
        u8 a = t->at[i], *c = o;
        if (cs == 4)
            *c++ = (a & A_HI) ? t->hi[i] : 0;
        c[0] = t->ch[i];
        c[1] = a & (A_INV | A_UND | A_BOLD);
        c[2] = t->co[i];
    }
    r->rows = (u16)ROWS;
    r->cols = COLS;
    r->crow = (u16)t->cy;
    r->ccol = (u16)t->cx;
    r->changes = t->changes;
    r->flags = (u8)((t->con == con_cur ? CONRD_SHOWN : 0) | (t->font ? CONRD_FONT : 0) | (t->back ? CONRD_BACK : 0) |
                    (t->curvis ? CONRD_CURSOR : 0));
    r->csize = (u8)cs;
    r->pad = 0;
    r->size = UCONREAD_FIRST;                           /* the bytes of the struct the kernel filled */
    return (long)(k * cs);
}

/* the caller's struct for CON_READ / CON_LINE: its first word its size (0: the first size, which is all there is so
 * far; smaller -EINVAL), the struct writable -> 0 */
static long ustruct(u32 a, u32 first)
{
    if (!user_ok_wr(current, a, 4))
        return -EFAULT;
    u32 n = *(u32 *)a;
    if (n && n < first)
        return -EINVAL;
    return user_ok_wr(current, a, first) ? 0 : -EFAULT;
}

/* op word: op | (fd + 1) << 8. CON_FONT and CON_RULES: the descriptor must be a console that is the caller's
 * controlling tty, with the caller in its foreground (asking the rules excepted), or root's on any console; a display
 * must be there. CON_READ, CON_LINE, CON_INPUT (D24): root's only, on any console's descriptor. */
long term_conop(u32 op, u32 a2, u32 a3)
{
    u32 fd = (op >> CON_FD_SHIFT) - 1;
    op &= (1u << CON_FD_SHIFT) - 1;
    if (op == CON_BLIT && fd == ~0u)    /* D139 3: no descriptor: any process, in its own chip RAM */
        return cblit(a2, a3, 0);
    if (cbl_usr)
        cblit_own();
    if (op != CON_FONT && op != CON_RULES && op != CON_HOLD && op != CON_BLIT && op != CON_COPPER && op != CON_JOY &&
        (op < CON_READ || op > CON_MOUSE))
        return -EINVAL;
    if (op == CON_GACK || op == CON_MOUSE || op == CON_HOLD || op == CON_BLIT || op == CON_COPPER || op == CON_JOY) {
        struct file *g = fd < NFD ? current->fd[fd] : 0;        /* D38, D55, D69: the grab's own descriptor */
        return !g ? -EBADF : op == CON_HOLD ? gcon_hold(g, a2, a3) : op >= CON_BLIT ? gcon_chips(g, op, a2, a3) :
               gcon_ack(g, op, a2, a3);
    }
    int d24 = op >= CON_READ;
    if (d24 && current->uid != 0)
        return -EPERM;
    struct file *f = fd < NFD ? current->fd[fd] : 0;
    if (!f)
        return -EBADF;
    if (f->type != FT_TTY || f->off < 1 || f->off > NCONS)
        return -ENOTTY;
    int con = (int)f->off, own = con == tty_of(current);
    if (op == CON_GRAB)
        return gcon_grab(con, a2);                      /* D38 step 2: root (gcon.c checks) */
    if (d24) {
        if (op == CON_INPUT) {
            u32 n = a3 & 0xFFFF, kind = a3 >> 16;
            if (kind > CONI_JOY || n > CONI_MAX)
                return -EINVAL;
            if (n && !user_ok_rd(current, a2, n))
                return -EFAULT;
            if (kind == CONI_RAW)                       /* the keyboard: the shown console's (any console names it) */
                return kbd_inject((const u8 *)a2, (int)n);
            if (kind == CONI_JOY) {
                if (n != 1)
                    return -EINVAL;
                input_joyset(*(const u8 *)a2);
                return 1;
            }
            if (kind == CONI_MOUSE)                     /* D38: the mouse, as the port's counters would move */
                return input_inject((const u8 *)a2, (int)n);
            return wsp[con] ? tty_type(con, (const u8 *)a2, (int)n) : -ENXIO;
        }
        if (op == CON_LINE && !gfx_up())
            return -ENODEV;
        if (!wsp[con] || (op == CON_LINE && con != con_cur))
            return -ENXIO;
        long e = ustruct(op == CON_READ ? a2 : a3, op == CON_READ ? UCONREAD_FIRST : UCONLINE_FIRST);
        if (e)
            return e;
        if (op == CON_READ)
            return a3 > CONRF_CELL4 ? -EINVAL : con_read(wsp[con], (struct uconread *)a2, a3 == CONRF_CELL4 ? 4 : 3);
        return gfx_conline(a2, (struct uconline *)a3);
    }
    if (!own && current->uid != 0)
        return -EPERM;
    if (own && !(op == CON_RULES && !a3) && !tty_in_fg(con, current))
        return -EPERM;                                  /* a background job never changes the screen */
    if (!gfx_up())
        return -ENODEV;
    struct term *t = get(con);
    if (op == CON_RULES) {
        if ((a2 | a3) & ~(u32)CONR_ALL)
            return -EINVAL;                             /* unknown bits: later bits keep their meaning */
        u8 old = t->rules;
        if (a3) {
            rules_set(t, (u8)((old & ~a3) | (a2 & a3)));
            t->rowner = t->rules ? current->pid : 0;
        }
        return old;
    }
    if (!a2) {
        font_drop(t);
        return 0;
    }
    if (a3 != 2052)                                     /* PSF1: 4 bytes of header, 256 glyphs of 8 bytes */
        return -EINVAL;
    if (!user_ok_rd(current, a2, a3))
        return -EFAULT;
    const u8 *p = (const u8 *)a2;
    if (p[0] != 0x36 || p[1] != 0x04 || p[2] != 0 || p[3] != 8)
        return -EINVAL;                                 /* magic, mode 0 (256 glyphs, no Unicode table), height 8 */
    struct gfont *nf = gfx_font_new(p + 4);
    if (!nf)
        return -ENOMEM;
    if (t->seven && grid_take(t, gfx_cell_rows(8), 80) < 0) {   /* D133: 80 columns while it has the font */
        gfx_font_free(nf);
        return -ENOMEM;
    }
    struct gfont *of = t->font;
    if (t->esc == E_UTF)
        t->esc = 0;                                     /* D28: 8-bit mode from now on: nothing pending */
    t->font = nf;
    t->fowner = current->pid;                           /* one owner: the last setter */
    if (t->seven)
        cell_set(t, 0);
    t->changes++;
    if (con == con_cur)
        term_redraw();                                  /* the grid holds bytes: everything in the new font */
    gfx_font_free(of);
    return 0;
}

void term_release(int pid)
{
    for (int i = 1; i <= NCONS; i++) {
        struct term *t = wsp[i];
        if (!t)
            continue;
        if (t->rowner == pid) {
            rules_set(t, 0);
            t->rowner = 0;
        }
        if (t->fowner == pid)
            font_drop(t);
    }
}

/* a panic draws into the shown console: Topaz and no rules, whatever a board set (D20 4.2); no pending UTF-8
 * character, and nothing allocated from now on (D28) */
void term_panic(void)
{
    struct term *t = wsp[con_cur];
    panicked = 1;
    if (t) {
        t->rules = 0;
        t->cor = 0;
        t->wrap = 0;
        if (t->esc == E_UTF)
            t->esc = 0;
    }
    gfx_show(t && t->seven ? sys7 : 0, 0, 0, t && t->seven);
}

/* DESIGN D28 7: SYS_console CON_UFONT, the console's Unicode font for every console (no descriptor; root). The size is
 * bounded before anything is allocated; the checks run on the kernel's own copy (confont.c); one pointer store
 * switches to it; then the old copy is freed, every console's pending character cleared and the shown console drawn
 * again. a2 0 drops the font (every character above U+00FF the box; widths do not change); a2 0 and a3 CONUF_LAZY
 * instead asks init for it at the first such character (audit OS-5: the stock A1200's 10 KB). Kept when its setter
 * ends: it is the system's (term_release leaves it). */
static u8 on_card, was7;                /* D133: a card has the consoles; it took them from a 7 x 7 font */
/* the system's font is n7 (7 x 7) from now on, or Topaz 8 x 8 (0): the consoles without a program's font change their
 * cells and their size; -ENOMEM: nothing changed. The old font is freed; the caller draws */
KCOLD static int cells7(struct gfont *n7)
{
    int seven = n7 != 0, rows = gfx_cell_rows(seven ? 7 : 8), cols = seven ? COLS7 : 80, w;
    struct gfont *old = sys7;
    if (seven != (sys7 != 0)) {
        for (w = 1; w <= NCONS; w++)
            if (wsp[w] && !wsp[w]->font && wsp[w]->seven != seven && grid_take(wsp[w], rows, cols) < 0) {
                term_regrid_cancel();
                return -ENOMEM;
            }
        trows = rows;
        tcols = cols;
    }
    sys7 = n7;
    for (w = 1; w <= NCONS; w++)
        if (wsp[w] && wsp[w]->ng)
            cell_set(wsp[w], seven);
    if (old && gfx_up() && wsp[con_cur])
        show(wsp[con_cur]);                             /* (the old one is no longer the screen's) */
    gfx_font_free(old);
    return 0;
}
/* D65, D133: a card takes the consoles (before their new grids), or has given them back: it draws 8 x 8 glyphs, so a
 * 7 x 7 font goes and init is asked for the font that fits, now and when the consoles come back */
KCOLD void term_card(int on)
{
    on_card = (u8)on;
    if (on ? !sys7 : !was7)
        return;
    was7 = (u8)on;
    if (on) {
        if (cells7(0) < 0)
            return;
        kfree(confont_set(0));
    }
    init_ask(0);
}
long term_ufont(u32 a2, u32 a3)
{
    if (current->uid != 0)
        return -EPERM;
    if (!gfx_up())
        return -ENODEV;
    u8 *c = 0;
    struct gfont *n7 = 0;
    if (!a2 && a3 == CONUF_LAZY) {
        uf_lazy = !cf_index;
        return 0;
    }
    if (a2) {
        if (a3 > CONF_MAXSIZE || a3 < CONF_HDR + CONF_INDEX)
            return -EINVAL;
        if (!user_ok_rd(current, a2, a3))
            return -EFAULT;
        if (!(c = kmalloc(a3)))
            return -ENOMEM;
        memcpy(c, (const void *)a2, a3);
        if (confont_check(c, a3)) {
            kfree(c);
            return -EINVAL;
        }
        if (c[8] == 7) {                                /* D133: a 7 x 7 one: the bytes' glyphs are its own */
            u8 *g = on_card ? 0 : kmalloc(2048);
            if (g) {
                confont_bytes(c, g);
                n7 = gfx_font_new(g);
                kfree(g);
            }
            if (!n7) {
                kfree(c);
                return on_card ? -EBUSY : -ENOMEM;      /* (a card draws 8 x 8 glyphs) */
            }
        }
    }
    if (cells7(n7) < 0) {
        kfree(c);
        gfx_font_free(n7);
        return -ENOMEM;
    }
    uf_lazy = 0;                                        /* a font set or dropped: nothing more to ask for (OS-5) */
    con_want &= (u16)~1u;
    kfree(confont_set(c));
    for (int i = 1; i <= NCONS; i++)
        if (wsp[i]) {
            if (wsp[i]->esc == E_UTF)
                wsp[i]->esc = 0;
            wsp[i]->changes++;
        }
    term_redraw();
    return 0;
}
