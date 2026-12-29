/* SPDX-License-Identifier: GPL-2.0-only */
/* term's cell model (DESIGN D38 5, "one parser, two users"): the console's own kernel/term.c and its widths
 * (kernel/confont.c), compiled here unchanged, as tools/term-test.c compiles them on the PC. term.c draws through the
 * gfx_* calls; here they become drawing orders (term.c's other file, display/term/term.c, sends them through
 * libdisplay), and the few kernel calls it makes are answered by the stand-ins below. This file sees only the
 * kernel's headers; term.c (the program) only libz's: the two meet through model.h. */
int m_cols = 80;                        /* the window's columns: the model's width in use (its rows stay 80 long) */
#define WCOLS m_cols
#include "../../kernel/term.c"
#undef COLS                             /* (term.c's own is the console at hand's, D133) */
#define COLS tcols
#include "../../kernel/confont.c"
#include "model.h"

/* D70 stage 11: the window's tabs are the model's consoles 1..NCONS (term has one: 1); m_tab the one in use, and the
 * one written to and drawn (con_cur, so term.c draws only it) */
int m_tab = 1;
static int m_curs;                      /* the cell being drawn is the cursor's (m_cell gets colour | M_CURSOR) */

int trows = 24;
int tcols = 80;                         /* (D65: the console's columns; a window's rows stay 80 long) */
int gfx_depth = 4;
const u16 gfx_palette[16] = { 0x000, 0xC22, 0x2B2, 0xBB2, 0x45E, 0xB3B, 0x2BB, 0xBBB,
                              0x666, 0xF66, 0x6F6, 0xFF6, 0x88F, 0xF7F, 0x6FF, 0xFFF };   /* kernel/gfx.c's */
volatile u32 ticks;
volatile int kwork_pending;
volatile u8 need_resched;
static struct proc proc_table[NPROC_MAX];
struct proc *procs = proc_table;
int nproc = NPROC_MAX;
static struct proc me;
struct proc *current = &me;

int gfx_up(void) { return 1; }
/* the cells, a run at a time: cells next to each other on a row, in one colour and attribute, are one text order */
void gfx_cell(int row, int col, u8 ch, u8 attr, u8 colour) { m_cell(row, col, ch, attr & 7, colour | m_curs); }
void gfx_ucell(int row, int col, u16 v, u8 attr, u8 colour, int part)
{
    /* a wide character's halves: its glyph, then blank */
    m_cell(row, col, part == 2 ? ' ' : v, attr & 7, colour | m_curs);
}
/* D28 21: the screen up k rows (term.c fills and draws the rows that come in); what was drawn is shown at once */
int gfx_jump(int k) { if (k > trows) k = trows; if (k < trows) m_move(0, k, trows - k); return k; }
void gfx_done(void) { }
/* a whole row (term.c draws a row whole after a scroll or an erase): a fill in its last cell's background, then the
 * cells up to the last one that is not blank in it, as before D28 21 (one fill order, not a run of spaces) */
void gfx_cells(int row, int x0, int x1, const u8 *ch, const u8 *at, const u8 *co)
{
    if (x0 == 0 && x1 == m_cols) {
        u8 c = co[x1 - 1];
        while (x1 > 0 && ch[x1 - 1] == ' ' && !at[x1 - 1] && !((co[x1 - 1] ^ c) & 0xF0))
            x1--;
        m_fill(row, 1, c);
    }
    for (int x = x0; x < x1; x++)
        m_cell(row, x, ch[x - x0], at[x - x0] & 7, co[x - x0]);
}
void gfx_clear_text(u8 colour) { m_fill(0, trows, colour); }
void gfx_fill_rows(int row, int n, u8 colour) { m_fill(row, n, colour); }
void gfx_move_rows(int dst, int src, int n) { m_move(dst, src, n); }
void gfx_show(const struct gfont *f, int cga, int eight, int seven) { (void)f; (void)cga; (void)eight; (void)seven; }
void gfx_row7(int row, int x0, int x1, struct row7 *r, int cur) { (void)row; (void)x0; (void)x1; (void)r; (void)cur; }
int gfx_cell_rows(int h) { (void)h; return trows; }
void tty_winch(int con) { (void)con; }
struct gfont *gfx_font_new(const u8 *g) { (void)g; return 0; }
void gfx_font_free(struct gfont *f) { (void)f; }
long gfx_conline(u32 line, struct uconline *d) { (void)line; (void)d; return -ENODEV; }
void *kmalloc(u32 n) { return m_alloc(n); }
void kfree(void *p) { m_free(p); }
void mem_totals(u32 *c, u32 *f) { *c = 0; *f = 1; }   /* a window keeps term.c's HLINES lines of scrollback */
void tty_winch_consoles(void) { }                       /* (the program tells its pty itself) */
void kprintf(const char *f, ...) { (void)f; }
void panic(const char *why) { m_panic(why); for (;;) ; }
void beep(u32 hz, u32 ms) { (void)hz; (void)ms; m_bell(); }
void tty_inject(int tty, const char *s) { m_answer(tty, s); }   /* ESC[6n's answer: back to that tab's program */
void ev_post(struct proc *p, u32 bits) { (void)p; (void)bits; }
int tty_of(const struct proc *p) { (void)p; return 1; }
int tty_in_fg(int tty, const struct proc *p) { (void)tty; (void)p; return 1; }
int user_ok_rd(const struct proc *p, u32 ptr, u32 len) { (void)p; (void)ptr; (void)len; return 0; }
int user_ok_wr(const struct proc *p, u32 ptr, u32 len) { (void)p; (void)ptr; (void)len; return 0; }
int kbd_inject(const u8 *c, int n) { (void)c; (void)n; return -EINVAL; }
int tty_type(int con, const u8 *b, int n) { (void)con; (void)b; (void)n; return -ENXIO; }
int input_inject(const u8 *r, int n) { (void)r; (void)n; return -EINVAL; }
int gcon_away(int to) { (void)to; return 0; }
int gcon_shown(int con) { (void)con; return 0; }
long gcon_grab(int con, u32 a2) { (void)con; (void)a2; return -EPERM; }
long gcon_ack(struct file *f, u32 op, u32 seq, u32 m) { (void)f; (void)op; (void)seq; (void)m; return -EBADF; }

/* the program's side */
void m_write(const char *s, unsigned n) { term_write(m_tab, s, n); }
void m_write_to(int tab, const char *s, unsigned n) { if (tab >= 1 && tab <= NCONS) term_write(tab, s, n); }
void m_redraw(void) { term_redraw(); }
void m_tab_set(int n) { if (n >= 1 && n <= NCONS) m_tab = con_cur = n; }
void m_tab_free(int n)                  /* a closed tab's grids, scrollback and state given back */
{
    struct term *t = n >= 1 && n <= NCONS ? wsp[n] : 0;
    if (!t)
        return;
    screen2(t, 0, 0);
    hist_drop(t);
    kfree(t->ch);                       /* (the grids' block: ch is its start) */
    kfree(t->hi);
    kfree(t);
    wsp[n] = 0;
}
/* the window's rows: every tab's grids made again for them (D70 stage 11: before, trows changed alone and a window
 * made taller than it began wrote past its grids); the cursor's row stays on the screen (rows above it into the
 * scrollback) -> 0, -ENOMEM (nothing changed) */
int m_rows(int rows)
{
    if (rows < 4) rows = 4;
    if (rows > TROWS_MAX) rows = TROWS_MAX;
    if (rows == trows)
        return 0;
    int any = 0;
    for (int w = 1; w <= NCONS; w++)
        any |= wsp[w] != 0;
    if (any && term_regrid(rows, COLS, 0) < 0)
        return -ENOMEM;
    trows = rows;
    if (any)
        term_regrid(0, 0, 0);
    return 0;
}
void m_setcols(int cols)
{
    if (cols < 8) cols = 8;
    if (cols > COLS) cols = COLS;
    m_cols = cols;
    for (int w = 1; w <= NCONS; w++) {
        struct term *t = wsp[w];
        if (t && t->cx >= cols) { t->cx = cols - 1; t->wrap = 0; }
        if (t && t->sx >= cols) t->sx = cols - 1;   /* the saved cursor too (ESC 8, CSI u would put it past the row) */
    }
}
/* the cells x0..x1-1 of display row y as the model has them now (the scrollback view: its rows), the cursor in
 * them inverted (and marked M_CURSOR): term's presenting (term.c) */
void m_draw_cells(int y, int x0, int x1)
{
    struct term *t = wsp[m_tab];
    if (!t || y < 0 || y >= trows)
        return;
    if (x1 > m_cols) x1 = m_cols;
    if (t->back) {                      /* the scrollback is shown: its own redraw (all of it, rarely) */
        if (y == 0 && x0 == 0) show_back(t);
        return;
    }
    for (int x = x0; x < x1; x++) {
        int cur = t->curvis && y == t->cy && x == t->cx;
        m_curs = cur ? M_CURSOR : 0;
        drawx(t, y, x, cur ? A_INV : 0);
    }
    m_curs = 0;
}
int m_back(void) { return wsp[m_tab] && wsp[m_tab]->back; }
int m_ckm(void) { return term_ckm(); }
int m_wheel(int up, int x, int y, char *s) { return term_wheel(up, x, y, s); }
void m_scrollback(int d) { term_scroll_view(d); }

/* ---- D70 stage 11: Zenith's terminal reads the model directly (its own scrollback view, selection, rules) ---- */
int m_hist(void) { return wsp[m_tab] ? wsp[m_tab]->hn : 0; }   /* lines in the scrollback */
int m_cursor(int *x, int *y)            /* the cursor's place -> shown */
{
    struct term *t = wsp[m_tab];
    if (!t) { *x = *y = 0; return 0; }
    *x = t->cx;
    *y = t->cy;
    return t->curvis;
}
int m_rules(int set, int mask)          /* OSC 7730: the console rules (CONR_*) of the tab -> the rules now */
{
    struct term *t = get(m_tab);
    if (mask)
        rules_set(t, (u8)((t->rules & ~mask) | (set & mask)));
    return t->rules;
}
/* line k of the composite (0 the oldest scrollback line, m_hist() the screen's first row): cell x's value, attributes
 * (A_HI cleared) and colour -> 0, -1 past the end */
static int cell_at(struct term *t, int k, int x, u32 *v, int *a, int *co)
{
    if (k < 0 || x < 0 || x >= m_cols)
        return -1;
    if (k >= t->hn) {
        int y = k - t->hn;
        if (y >= trows)
            return -1;
        u32 o = RX(t, y) + (u32)x;
        *v = cellv(t, o);
        *a = t->at[o] & 7;
        *co = t->co[o];
        return 0;
    }
    int h = (t->hhead - t->hn + k + hlines * 2) % hlines;
    const u8 *l = HIST(t, h), *c = HIST(t, hlines + h), *hr = hrow(t, h);
    *v = hr && hr[x] ? (u32)hr[x] << 8 | l[x] : l[x];
    *a = 0;
    *co = c[x];
    return 0;
}
/* display row r with the view back lines up the scrollback (0: live): each cell through m_cell (wide characters'
 * tails blank, the cursor marked when shown) */
void m_view_row(int r, int back, int x0, int x1)
{
    struct term *t = wsp[m_tab];
    if (!t || r < 0 || r >= trows)
        return;
    if (back > t->hn) back = t->hn;
    if (back <= 0) {
        m_draw_cells(r, x0, x1);
        return;
    }
    if (x1 > m_cols) x1 = m_cols;
    int k = t->hn - back + r;
    for (int x = x0; x < x1; x++) {
        u32 v;
        int a, co;
        if (cell_at(t, k, x, &v, &a, &co) < 0)
            break;
        if (v == V_TAIL)
            v = ' ';
        else if (v == V_BIG || (v > 0xFF && eight(t)))
            v = '?';
        m_cell(r, x, v, a, co);
    }
}
/* the text of composite line k, cells x0..x1-1, as UTF-8 into o (at most n - 1 bytes and a 0; blanks at its end
 * dropped) -> its bytes */
int m_text(int k, int x0, int x1, char *o, int n)
{
    struct term *t = wsp[m_tab];
    int len = 0, keep = 0;
    if (!t || n < 1)
        return 0;
    for (int x = x0; x < x1 && len + 3 < n; x++) {
        u32 v;
        int a, co;
        if (cell_at(t, k, x, &v, &a, &co) < 0)
            break;
        if (v == V_TAIL)
            continue;
        if (v == V_BIG || v < 32 || (v >= 0x80 && v < 0xA0))
            v = '?';
        if (v < 0x80)
            o[len++] = (char)v;
        else if (v < 0x800) {
            o[len++] = (char)(0xC0 | v >> 6);
            o[len++] = (char)(0x80 | (v & 0x3F));
        } else {
            o[len++] = (char)(0xE0 | v >> 12);
            o[len++] = (char)(0x80 | (v >> 6 & 0x3F));
            o[len++] = (char)(0x80 | (v & 0x3F));
        }
        if (v != ' ')
            keep = len;
    }
    o[keep] = 0;
    return keep;
}
