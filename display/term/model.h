/* SPDX-License-Identifier: GPL-2.0-only */
/* Between term's cell model (model.c: the kernel's term.c) and the programs (term.c, zterm.c): plain C types only. */
#pragma once
/* the model calls the program: */
void m_cell(int row, int col, unsigned v, int attr, int colour);    /* a cell: its value, attributes, colours (the
                                         * colour byte, | M_CURSOR for the cursor's cell) */
#define M_CURSOR 0x100
void m_fill(int row, int n, int colour);    /* n rows cleared in the colour byte's background */
void m_move(int dst, int src, int n);       /* n rows moved */
void *m_alloc(unsigned n);
void m_free(void *p);
void m_bell(void);
void m_answer(int tab, const char *s);  /* the terminal answers tab's program (ESC[6n): into its pty */
void m_panic(const char *why);          /* the model cannot go on (no memory for a tab's grids): said, the end */
/* the program calls the model: */
extern int m_tab;                       /* the tab (the model's console, 1..10) written to and drawn */
extern int tcols;                       /* the grids' columns (80; Zenith's terminal sets more before the first write) */
void m_write(const char *s, unsigned n);
void m_redraw(void);
int m_rows(int rows);                   /* every tab's grids for rows rows -> 0, -ENOMEM */
void m_setcols(int cols);               /* the window's columns (8..tcols): wraps, erases and the cursor stay inside */
void m_draw_cells(int y, int x0, int x1);   /* draw those cells now, from the model (the cursor inverted) */
int m_back(void);                       /* the scrollback is shown */
int m_ckm(void);
int m_wheel(int up, int x, int y, char *s); /* a step of the wheel at a cell, for a full-screen program (20 bytes); 0: none */
void m_scrollback(int delta);
/* D70 stage 11 (zenith-term): tabs, its own scrollback view and selection, the console rules (OSC 7730) */
void m_tab_set(int n);
void m_write_to(int tab, const char *s, unsigned n);    /* a tab not shown: its grids only */
void m_tab_free(int n);
int m_hist(void);                       /* lines in the tab's scrollback */
int m_cursor(int *x, int *y);           /* the cursor's place -> shown */
int m_rules(int set, int mask);         /* the CONR_* bits in mask set as in set -> the rules now */
void m_view_row(int r, int back, int x0, int x1);   /* display row r with the view back lines up, through m_cell */
int m_text(int k, int x0, int x1, char *o, int n);  /* composite line k's text (0 the oldest), UTF-8 -> its bytes */
