/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calc: Zenith's calculator (DESIGN D71 4.1, docs/d71-zenith-tools.md; docs/man/zenith-calc.txt). One window:
 * the header (Standard / Programmer, the tape shown or not), the expression as typed with its result below it as it
 * is typed, in the programmer's mode the four bases and the word, the keypad, and the tape of past results at the
 * right. Numbers and the parser are calcnum.c's. */
#include "zx.h"
#include "calcnum.h"

static const char USAGE[] = "usage: zenith-calc [-v] [-p] [-at X Y] [-size W H] [EXPRESSION]\n"
                            "       zenith-calc -K\n";

/* ================================================================ the state */
static struct calc_mode M = { 0, 32, 1, 10 };
static struct zx_field ex;              /* the expression (its editor; drawn by this program) */
static char res[80];                    /* the live result's text ("" none) */
static int res_err;                     /* the last "=" failed: res is the reason */
static int fresh;                       /* the expression is a result: a digit typed starts anew */
static struct calc_val val;             /* the value of the expression (valid: have) */
static int have;
static int tape_on = 1;
#define NTAPE 64
static struct { char ex[96], r[72]; } tape[NTAPE];
static int ntape;
static struct zx_bar bar;

/* ================================================================ the layout */
enum { D_HEAD = 1, D_DISP = 2, D_KEYS = 4, D_TAPE = 8, D_BAR = 16 };
static int hh, dx0, dy0, dw, dh, ky0, kh, kw, kx0, tx0, tw, ncols, nrows, kgap, ksmall;
static struct zx_seg modeseg, wordseg;
static const char *const modes[] = { "Standard", "Programmer" };
static const char *const words[] = { "8", "16", "32", "64" };
static int tape_bx, tape_bw, sign_bx, sign_bw, clr_bx, clr_bw, bases_y, base_h, wrow_y, sign_y;
static int bx0, bw, binper, binl;      /* the bases' area, the binary row's bits a line and its lines */
static int compact, side;               /* a low window (640 x 256): one display line; the bases in the side panel */

struct key { const char *label, *ins; char act; };
/* act: 0 insert, 'C' clear, 'D' delete, '=' evaluate, 'N' negate, 'I' 1/x, 'S' square */
static const struct key std_keys[] = {
    { "C", 0, 'C' }, { "(", "(", 0 }, { ")", ")", 0 }, { "%", "%", 0 }, { "\xc3\xb7", "/", 0 },
    { "7", "7", 0 }, { "8", "8", 0 }, { "9", "9", 0 }, { "sqrt", "sqrt(", 0 }, { "\xc3\x97", "*", 0 },
    { "4", "4", 0 }, { "5", "5", 0 }, { "6", "6", 0 }, { "x\xc2\xb2", 0, 'S' }, { "-", "-", 0 },
    { "1", "1", 0 }, { "2", "2", 0 }, { "3", "3", 0 }, { "1/x", 0, 'I' }, { "+", "+", 0 },
    { "\xc2\xb1", 0, 'N' }, { "0", "0", 0 }, { ".", ".", 0 }, { "Del", 0, 'D' }, { "=", 0, '=' },
};
static const struct key prog_keys[] = {
    { "AND", " and ", 0 }, { "OR", " or ", 0 }, { "XOR", " xor ", 0 }, { "NOT", "not ", 0 }, { "<<", "<<", 0 }, { ">>", ">>", 0 },
    { "A", "A", 0 }, { "B", "B", 0 }, { "7", "7", 0 }, { "8", "8", 0 }, { "9", "9", 0 }, { "\xc3\xb7", "/", 0 },
    { "C", "C", 0 }, { "D", "D", 0 }, { "4", "4", 0 }, { "5", "5", 0 }, { "6", "6", 0 }, { "\xc3\x97", "*", 0 },
    { "E", "E", 0 }, { "F", "F", 0 }, { "1", "1", 0 }, { "2", "2", 0 }, { "3", "3", 0 }, { "-", "-", 0 },
    { "(", "(", 0 }, { ")", ")", 0 }, { "mod", " mod ", 0 }, { "0", "0", 0 }, { "\xc2\xb1", 0, 'N' }, { "+", "+", 0 },
    { "rol", " rol ", 0 }, { "ror", " ror ", 0 }, { "Clear", 0, 'C' }, { "Del", 0, 'D' }, { "=", 0, '=' }, { 0, 0, 0 },
};
static const struct key *keys_now(int *n)
{
    if (M.prog) { *n = 35; return prog_keys; }
    *n = (int)(sizeof std_keys / sizeof *std_keys);
    return std_keys;
}
static int key_hot = -1, key_down = -1, hdr_hot = -1, base_hot = -1;

static void layout(void)
{
    int W = zx_W, H = zx_H, ch = zt_th.control;
    hh = zx_head_h();
    tw = tape_on && W >= 120 * U ? (W >= 170 * U ? 48 * U : 40 * U) : 0;    /* (D108: 256 -> 192 at 14 lines) */
    tx0 = W - tw;
    int cw = W - tw;
    ncols = M.prog ? 6 : 5;
    int klines = M.prog ? 6 : 5;
    nrows = klines;
    dx0 = 3 * U;
    dy0 = hh + (bar.kind ? zx_bar_h() : 0) + 2 * U;
    dw = cw - 6 * U;
    base_h = zx_fh(ZF_SMALL) + U;
    int cwm = zx_tw(ZF_MONO, "0");
    int full = zx_fh(ZF_UI) + zx_fh(ZF_HEAD) + 4 * U, need = klines * (zx_fh(ZF_BOLD) + U) + (klines - 1) * U;
    compact = H - (dy0 + full + 2 * U) - 3 * U < need + (M.prog ? 4 * base_h + ch + 4 * U : 0);
    side = compact && M.prog && W >= 100 * U;
    if (side) {                         /* the bases in the side panel, the tape not shown */
        tw = 52 * U;
        tx0 = W - tw;
        cw = W - tw;
        dw = cw - 6 * U;
    }
    bx0 = side ? tx0 + 3 * U : dx0;
    bw = side ? tw - 6 * U : dw;
    int lab = zx_tw(ZF_SMALL, "HEX") + 2 * U;
    binper = 39 * cwm <= bw - lab ? 32 : 19 * cwm <= bw - lab ? 16 : 8;
    if (binper > M.bits) binper = M.bits;
    binl = M.bits / binper;
    int disp = compact ? ch : full;
    int bases = 3 * base_h + binl * base_h + 2 * U + ch + 2 * U;
    if (M.prog && !side) disp += bases;
    dh = disp;
    bases_y = side ? hh + (bar.kind ? zx_bar_h() : 0) + 2 * U : dy0 + (compact ? ch : full);
    wrow_y = bases_y + (3 + binl) * base_h + 2 * U;
    sign_y = side ? wrow_y + ch + U : wrow_y;
    ky0 = dy0 + dh + 2 * U;
    int room = H - ky0 - 3 * U;
    kgap = compact ? 2 : U;
    kh = (room - (klines - 1) * kgap) / klines;
    if (kh > ch * 2) kh = ch * 2;
    ksmall = kh < zx_fh(ZF_BOLD) + 2;   /* (too low for the bold labels: the small font) */
    if (kh < zx_fh(ZF_SMALL) + 2) kh = zx_fh(ZF_SMALL) + 2;
    kx0 = 3 * U;
    kw = (cw - 6 * U - (ncols - 1) * kgap) / ncols;
}

/* ================================================================ the expression and its value */
static void evaluate_live(void)
{
    struct calc_val v;
    int e = calc_eval(ex.e.b, &M, &v);
    have = !e;
    res_err = 0;
    if (have) {
        val = v;
        if (M.prog) int_format(v.i, &M, M.base, res);
        else dec_format(&v.d, res);
    } else
        res[0] = 0;
    zx_dirty |= D_DISP;
}
static void set_expr(const char *s)
{
    zx_field_set(&ex, s);
    ex.e.pos = ex.e.n;
    evaluate_live();
}
static void value_text(char *o)         /* the value in the input base, as the expression takes it */
{
    if (M.prog) int_format(val.i, &M, M.base, o);
    else dec_format(&val.d, o);
}
static void equals(void)
{
    struct calc_val v;
    int e = calc_eval(ex.e.b, &M, &v);
    if (e == CE_EMPTY)
        return;
    if (e) {
        snprintf(res, sizeof res, "%s", calc_why[e]);
        res_err = 1;
        have = 0;
        zx_dirty |= D_DISP;
        zx_say_verbose("= %s -> error %s", ex.e.b, calc_why[e]);
        return;
    }
    val = v;
    have = 1;
    char r[80];
    value_text(r);
    if (ntape == NTAPE) { memmove(&tape[0], &tape[1], sizeof tape[0] * (NTAPE - 1)); ntape--; }
    snprintf(tape[ntape].ex, sizeof tape[0].ex, "%s", ex.e.b);
    if (M.prog) {
        char d[72], h[72];
        struct calc_mode m10 = M;
        int_format(v.i, &m10, 10, d);
        int_format(v.i, &m10, 16, h);
        snprintf(tape[ntape].r, sizeof tape[0].r, "%s (0x%s)", d, h);
    } else
        snprintf(tape[ntape].r, sizeof tape[0].r, "%s", r);
    ntape++;
    zx_say_verbose("= %s -> %s", ex.e.b, tape[ntape - 1].r);
    set_expr(r);
    fresh = 1;
    zx_dirty |= D_TAPE;
}
static int plain_number(const char *s)
{
    if (*s == '-') s++;
    if (!*s) return 0;
    for (; *s; s++)
        if (!((*s >= '0' && *s <= '9') || *s == '.' || (M.prog && ((*s >= 'A' && *s <= 'F') || (*s >= 'a' && *s <= 'f')))))
            return 0;
    return 1;
}
static void wrap(const char *pre, const char *post)
{
    char b[300];
    if (!ex.e.n) return;
    if (plain_number(ex.e.b) && !strcmp(pre, "(")) snprintf(b, sizeof b, "%s%s", ex.e.b, post);
    else snprintf(b, sizeof b, "%s%s%s", pre, ex.e.b, post);
    if (strlen(b) < sizeof ex.buf) set_expr(b);
    fresh = 0;
}
static void insert(const char *s)
{
    int digitish = (s[0] >= '0' && s[0] <= '9') || s[0] == '.' || (M.prog && s[0] >= 'A' && s[0] <= 'F' && !s[1]) ||
                   !strcmp(s, "sqrt(") || !strcmp(s, "(") || !strcmp(s, "not ");
    if (fresh && digitish)
        zx_field_set(&ex, "");
    fresh = 0;
    zled_insert(&ex.e, s, (int)strlen(s));
    evaluate_live();
}
static void key_act(const struct key *k)
{
    switch (k->act) {
    case 0: insert(k->ins); break;
    case 'C': set_expr(""); fresh = 0; break;
    case 'D': zled_key(&ex.e, 8); fresh = 0; evaluate_live(); break;
    case '=': equals(); break;
    case 'N':
        if (!ex.e.n) insert("-");
        else if (ex.e.b[0] == '-' && plain_number(ex.e.b)) { char b[256]; snprintf(b, sizeof b, "%s", ex.e.b + 1); set_expr(b); }
        else if (plain_number(ex.e.b)) { char b[260]; snprintf(b, sizeof b, "-%s", ex.e.b); set_expr(b); }
        else wrap("-(", ")");
        break;
    case 'I': wrap("1/(", ")"); break;
    case 'S': wrap("(", "^2"); break;
    }
}
static void set_base(int b)
{
    if (!M.prog || b == M.base) return;
    char t[80];
    int plain = have && plain_number(ex.e.b);
    M.base = b;
    if (plain) { int_format(val.i, &M, b, t); set_expr(t); }
    else evaluate_live();
    char v[8];
    snprintf(v, sizeof v, "%d", b);
    zx_setting_set("base", v);
    zx_dirty |= D_DISP | D_KEYS;
}
static void set_mode(int prog)
{
    if (prog == M.prog) return;
    M.prog = prog;
    set_expr("");
    fresh = 0;
    zx_setting_set("mode", prog ? "programmer" : "standard");
    layout();
    zx_dirty = ZX_ALL;
}
static void set_bits(int bits)
{
    M.bits = bits;
    char v[8];
    snprintf(v, sizeof v, "%d", bits);
    zx_setting_set("word", v);
    if (have && plain_number(ex.e.b)) { char t[80]; int_format(int_cut(val.i, &M), &M, M.base, t); set_expr(t); }
    else evaluate_live();
    layout();
    zx_dirty = ZX_ALL;
}

/* ================================================================ drawing */
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    modeseg = (struct zx_seg){ 3 * U, y, ch, 2, M.prog, hdr_hot == 0 ? modeseg.hot : -1, modes, { 0 } };
    zx_seg_draw(&modeseg, bg);
    tape_bw = zx_buttonw("Tape");
    tape_bx = zx_W - 3 * U - tape_bw;
    zx_button(tape_bx, y, tape_bw, ch, "Tape", (tape_on ? ZXB_ON : 0) | (hdr_hot == 1 ? ZXB_HOT : 0) | ZXB_FLAT, bg);
}
static void draw_bits(int y, unsigned bg)       /* the binary row: groups of four, bits clickable */
{
    char b[72];
    int bits = M.bits, cw = zx_tw(ZF_MONO, "0");
    cu64 u = bits >= 64 ? val.i : val.i & ((1ULL << bits) - 1);
    for (int line = 0; line < binl; line++) {
        int k = 0, hi = bits - 1 - line * binper;
        for (int i = 0; i < binper; i++) {
            int bit = hi - i;
            b[k++] = have && (u >> bit & 1) ? '1' : '0';
            if (bit % 4 == 0 && i < binper - 1) b[k++] = ' ';
        }
        int w = k * cw, x = bx0 + bw - w;
        zt_text(zx_win, ZF_MONO, x, y + line * base_h, M.base == 2 ? C(ZC_TEXT) : C(ZC_DIM), (int)bg, b, k);
    }
}
static int bit_at(int x, int y)         /* a click on the binary row -> the bit, -1 */
{
    int bits = M.bits, cw = zx_tw(ZF_MONO, "0"), by = bases_y + 3 * base_h;
    if (!M.prog || y < by || y >= by + binl * base_h) return -1;
    int line = (y - by) / base_h, chars = binper + (binper / 4 - 1), x0 = bx0 + bw - chars * cw;
    if (x < x0) return -1;
    int c = (x - x0) / cw;
    if ((c + 1) % 5 == 0) return -1;
    int i = c - c / 5, hi = bits - 1 - line * binper;
    return i < binper ? hi - i : -1;
}
static void draw_bases(unsigned bg)    /* the four bases, the word and the sign */
{
    static const struct { const char *n; int b; } bs[4] = { { "HEX", 16 }, { "DEC", 10 }, { "OCT", 8 }, { "BIN", 2 } };
    for (int i = 0; i < 4; i++) {
        int y = bases_y + i * base_h, on = M.base == bs[i].b;
        if (on || base_hot == i)
            zt_part(zx_win, on ? ZP_ROWSEL : ZP_ROWHOV, bx0 - U, y, bw + 2 * U, i == 3 ? binl * base_h : base_h);
        unsigned b2 = on ? C(ZC_SELECT) : base_hot == i ? zx_mix(bg, C(ZC_SELECT), 96) : bg;
        zt_text(zx_win, ZF_SMALL, bx0, y, on ? C(ZC_SELECT_TEXT) : C(ZC_DIM), (int)b2, bs[i].n, 3);
        if (bs[i].b == 2) { draw_bits(y, b2); continue; }
        char t[72] = "";
        if (have) int_format(val.i, &M, bs[i].b, t);
        zx_textr(ZF_MONO, bx0 + bw, y, on ? C(ZC_SELECT_TEXT) : C(ZC_TEXT), (int)b2, t);
    }
    int ch = zt_th.control;
    wordseg = (struct zx_seg){ bx0, wrow_y, ch, 4, M.bits == 8 ? 0 : M.bits == 16 ? 1 : M.bits == 32 ? 2 : 3,
                               wordseg.hot, words, { 0 } };
    zx_seg_draw(&wordseg, bg);
    int sx = bx0 + zx_segw(words, 4) + 2 * U;
    if (!side) zt_text(zx_win, ZF_SMALL, sx, zx_ty(ZF_SMALL, wrow_y, ch), C(ZC_DIM), (int)bg, "bits", 4);
    sign_bw = zx_buttonw("Unsigned");
    sign_bx = side ? bx0 : bx0 + bw - sign_bw;
    zx_button(sign_bx, sign_y, sign_bw, ch, M.sign ? "Signed" : "Unsigned", ZXB_FLAT | (hdr_hot == 2 ? ZXB_HOT : 0), bg);
}
static void draw_disp(void)
{
    unsigned bg = C(ZC_WINDOW);
    int y0 = hh + (bar.kind ? zx_bar_h() : 0), W = zx_W - tw;
    zt_fill(zx_win, 0, y0, W, ky0 - y0, bg);
    /* the expression, right-aligned, its cursor */
    int fy = dy0, fh = zx_fh(ZF_UI);
    const char *s = ex.e.n ? ex.e.b : "";
    int n = ex.e.n, tw0 = zt_textw(ZF_UI, s, n), x = dx0 + dw - tw0, from = 0;
    while (x < dx0 && from < n) {       /* too long: its start cut off */
        int j = from + 1;
        while (j < n && ((u8)s[j] & 0xC0) == 0x80) j++;
        x += zt_textw(ZF_UI, s + from, j - from);
        from = j;
    }
    if (!n)
        zx_textr(ZF_UI, dx0 + dw, fy, C(ZC_DIM), (int)bg, M.prog ? "Type an expression: 0xFF & 0x0F << 4" : "Type an expression: 12*(3+4)");
    else
        zt_text(zx_win, ZF_UI, x, fy, fresh ? C(ZC_DIM) : C(ZC_TEXT), (int)bg, s + from, n - from);
    if (zx_active && n) {
        int cx = x + zt_textw(ZF_UI, s + from, ex.e.pos - from > 0 ? ex.e.pos - from : 0);
        zt_fill(zx_win, cx, fy, 1, fh, C(ZC_ACCENT));
    }
    /* the result, large (a low window: in bold at the line's left) */
    int ry = fy + fh + 2 * U;
    unsigned rc = res_err ? C(ZC_DANGER) : fresh ? C(ZC_TEXT) : C(ZC_DIM);
    char r[96];
    snprintf(r, sizeof r, "%s%s", res[0] && !res_err && !fresh ? "= " : "", res);
    if (compact) {
        if (!fresh || res_err) zx_text(ZF_BOLD, dx0, fy, dw / 2, rc, (int)bg, r);
    } else {
        int rw = zx_tw(ZF_HEAD, r);
        zx_text(ZF_HEAD, rw < dw ? dx0 + dw - rw : dx0, ry, dw, rc, (int)bg, r);
    }
    if (M.prog && !side)
        draw_bases(bg);
}
static int key_ok(const struct key *k)  /* a digit the input base has */
{
    if (!M.prog || k->act || !k->ins || k->ins[1]) return 1;
    int c = k->ins[0], d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    return d < 0 || d < M.base;
}
static void key_rect(int i, int *x, int *y, int *w)
{
    int r = i / ncols, c = i % ncols;
    *x = kx0 + c * (kw + kgap);
    *y = ky0 + r * (kh + kgap);
    *w = kw;
    if (M.prog && i == 34) *w = 2 * kw + kgap;  /* "=" two wide */
}
static void draw_key(int i)
{
    int n;
    const struct key *k = keys_now(&n);
    if (i < 0 || i >= n || !k[i].label) return;
    int x, y, w;
    key_rect(i, &x, &y, &w);
    unsigned bg = C(ZC_WINDOW);
    zt_fill(zx_win, x - 2, y - 2, w + 4, kh + 4, bg);
    int st = (key_hot == i ? ZXB_HOT : 0) | (key_down == i ? ZXB_DOWN : 0) | (k[i].act == '=' ? ZXB_DEF : 0) |
             (key_ok(&k[i]) ? 0 : ZXB_OFF) | (ksmall ? ZXB_SMALL : 0);
    zx_button(x, y, w, kh, k[i].label, st, bg);
}
static void draw_keys(void)
{
    int n;
    keys_now(&n);
    zt_fill(zx_win, 0, ky0 - 2, zx_W - tw, zx_H - ky0 + 2, C(ZC_WINDOW));
    for (int i = 0; i < n; i++)
        draw_key(i);
}
static void draw_tape(void)
{
    if (!tw) return;
    unsigned bg = C(ZC_GROUP);
    int y0 = hh, h = zx_H - hh;
    zt_fill(zx_win, tx0, y0, tw, h, bg);
    zt_fill(zx_win, tx0, y0, 1, h, C(ZC_BORDER));
    if (side) { draw_bases(bg); return; }
    int ch = zt_th.control, x = tx0 + 3 * U, room = tw - 6 * U;
    zt_text(zx_win, ZF_BOLD, x, zx_ty(ZF_BOLD, y0 + U, ch), C(ZC_TEXT), (int)bg, "Tape", 4);
    clr_bw = zx_buttonw("Clear");
    clr_bx = tx0 + tw - 3 * U - clr_bw;
    if (ntape)
        zx_button(clr_bx, y0 + U, clr_bw, ch, "Clear", ZXB_FLAT | (hdr_hot == 3 ? ZXB_HOT : 0), bg);
    int top = y0 + ch + 3 * U, eh = zx_fh(ZF_SMALL) + zx_fh(ZF_UI) + 2 * U, y = zx_H - 2 * U - eh;
    if (!ntape) {
        zx_text(ZF_SMALL, x, top, room, C(ZC_DIM), (int)bg, "Results appear here.");
        zx_text(ZF_SMALL, x, top + zx_fh(ZF_SMALL), room, C(ZC_DIM), (int)bg, "Click one to use it again.");
        return;
    }
    for (int i = ntape - 1; i >= 0 && y >= top; i--, y -= eh) {
        int ew = zx_tw(ZF_SMALL, tape[i].ex), rw = zx_tw(ZF_UI, tape[i].r);
        zx_text(ZF_SMALL, ew < room ? x + room - ew : x, y, room, C(ZC_DIM), (int)bg, tape[i].ex);
        zx_text(ZF_UI, rw < room ? x + room - rw : x, y + zx_fh(ZF_SMALL), room, C(ZC_TEXT), (int)bg, tape[i].r);
        if (i) zt_fill(zx_win, x, y - U, room, 1, C(ZC_BORDER));
    }
}
static int tape_at(int x, int y)
{
    if (!tw || side || x < tx0) return -1;
    int eh = zx_fh(ZF_SMALL) + zx_fh(ZF_UI) + 2 * U, top = hh + zt_th.control + 3 * U, y0 = zx_H - 2 * U - eh;
    if (y < top) return -1;
    for (int i = ntape - 1; i >= 0 && y0 >= top; i--, y0 -= eh)
        if (y >= y0 - U && y < y0 + eh - U) return i;
    return -1;
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) {
        bar.x = 0; bar.y = hh; bar.w = zx_W - tw; bar.h = bar.kind ? zx_bar_h() : 0;
        zx_bar_draw(&bar);
    }
    if (d & D_DISP) draw_disp();
    if (d & D_KEYS) draw_keys();
    if ((d & D_TAPE) || (side && (d & D_DISP))) draw_tape();
}

/* ================================================================ keys and the mouse */
enum { A_NONE, A_EQUALS, A_CLEAR, A_COPY, A_PASTE, A_MODE, A_HEX, A_DEC, A_OCT, A_BIN, A_TAPE, A_CLEARTAPE, A_HELP,
       A_QUIT, A_N };
static const char *const actname[A_N] = { "none", "equals", "clear", "copy", "paste", "mode", "hex", "dec", "oct",
                                          "bin", "tape", "clear-tape", "help", "quit" };
static const char defaults[] =
    "# zenith-calc's keys (docs/man/zenith-calc.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Other keys type into the expression (the line editor's keys: Left, Right, Ctrl+A, Ctrl+E, Ctrl+U ...).\n[main]\n"
    "<Return> equals\n= equals\n<Esc> clear\n<C-c> copy\n<C-v> paste\n<C-p> mode\n"
    "<F5> hex\n<F6> dec\n<F7> oct\n<F8> bin\n<C-t> tape\n<C-l> clear-tape\n<F1> help\n<Help> help\n<C-q> quit\n<C-w> quit\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
static void act(int a)
{
    switch (a) {
    case A_EQUALS: equals(); break;
    case A_CLEAR: set_expr(""); fresh = 0; break;
    case A_COPY: {
        char r[80];
        if (!have) { zx_bar_set(&bar, ZXI_ERR, "Nothing to copy: the expression has no value yet"); break; }
        value_text(r);
        int e = zx_copy(r);
        if (e < 0) zx_bar_set(&bar, ZXI_ERR, "Not copied: %s", zstrerror(e) ? zstrerror(e) : "the clipboard refused");
        else zx_bar_set(&bar, ZXI_OK, "Copied %s", r);
        break;
    }
    case A_PASTE: zx_field_paste(&ex); fresh = 0; evaluate_live(); break;
    case A_MODE: set_mode(!M.prog); break;
    case A_HEX: set_base(16); break;
    case A_DEC: set_base(10); break;
    case A_OCT: set_base(8); break;
    case A_BIN: set_base(2); break;
    case A_TAPE:
        tape_on = !tape_on;
        zx_setting_set("tape", tape_on ? "yes" : "no");
        layout();
        zx_dirty = ZX_ALL;
        break;
    case A_CLEARTAPE: ntape = 0; zx_dirty |= D_TAPE; break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Return =, Esc clear, Ctrl+C copy, Ctrl+V paste, Ctrl+P mode, F5-F8 base, Ctrl+T tape");
        bar.until = sys_ticks() + 1200;
        break;
    case A_QUIT: zx_quit = 1; break;
    }
    if (a == A_COPY || a == A_HELP) { layout(); zx_dirty = ZX_ALL; }
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (!code) return;
    if (fresh && ((code >= '0' && code <= '9') || code == '.' || code == '(' ||
                  (M.prog && ((code >= 'a' && code <= 'f') || (code >= 'A' && code <= 'F')))))
        zx_field_set(&ex, "");
    if (code >= 32 && code < 127) fresh = 0;
    int r = zx_field_key(&ex, code);
    if (r == ZLED_DONE) { equals(); return; }
    if (r == ZLED_CANCEL) { set_expr(""); return; }
    if (code == 8 || code == 127) fresh = 0;
    evaluate_live();
}
static int key_at(int x, int y)
{
    int n;
    keys_now(&n);
    for (int i = 0; i < n; i++) {
        int kx, ky, w;
        key_rect(i, &kx, &ky, &w);
        if (x >= kx && x < kx + w && y >= ky && y < ky + kh) return i;
    }
    return -1;
}
static int hdr_at(int x, int y)
{
    int ch = zt_th.control, yy = (hh - ch) / 2;
    if (y >= yy && y < yy + ch) {
        if (zx_seg_at(&modeseg, x, y) >= 0) return 0;
        if (x >= tape_bx && x < tape_bx + tape_bw) return 1;
    }
    if (M.prog && y >= sign_y && y < sign_y + ch && x >= sign_bx && x < sign_bx + sign_bw) return 2;
    if (tw && !side && ntape && x >= clr_bx && x < clr_bx + clr_bw && y >= hh + U && y < hh + U + ch) return 3;
    return -1;
}
static int base_at(int x, int y)
{
    if (!M.prog || x < bx0 - U || x >= bx0 + bw + U || y < bases_y) return -1;
    int i = (y - bases_y) / base_h;
    if (i > 3) i = i < 3 + binl ? 3 : -1;
    return i;
}
static void button(const struct dpyev *e)
{
    int down = !(e->code & 0x80), x = e->x, y = e->y;
    if ((e->code & 0x7F) != 1) return;
    if (!down) {
        if (key_down >= 0) {
            int k = key_at(x, y), n;
            const struct key *ks = keys_now(&n);
            int was = key_down;
            key_down = -1;
            draw_key(was);
            if (k == was && key_ok(&ks[k])) key_act(&ks[k]);
        }
        return;
    }
    int b;
    if (bar.kind && (b = zx_bar_at(&bar, x, y)) >= 0) return;
    if ((b = key_at(x, y)) >= 0) { key_down = b; draw_key(b); return; }
    switch (hdr_at(x, y)) {
    case 0: set_mode(zx_seg_at(&modeseg, x, y)); return;
    case 1: act(A_TAPE); return;
    case 2: M.sign = !M.sign; zx_setting_set("signed", M.sign ? "yes" : "no"); evaluate_live(); return;
    case 3: act(A_CLEARTAPE); return;
    }
    if (M.prog && (b = zx_seg_at(&wordseg, x, y)) >= 0) { set_bits(b == 0 ? 8 : b == 1 ? 16 : b == 2 ? 32 : 64); return; }
    int bit = M.prog ? bit_at(x, y) : -1;
    if (bit >= 0) {                     /* a bit flipped */
        char t[80];
        cu64 v = (have ? val.i : 0) ^ (1ULL << bit);
        int_format(int_cut(v, &M), &M, M.base, t);
        set_expr(t);
        fresh = 1;
        return;
    }
    if ((b = base_at(x, y)) >= 0) { static const int bb[4] = { 16, 10, 8, 2 }; set_base(bb[b]); return; }
    if ((b = tape_at(x, y)) >= 0) {
        char r[80];
        snprintf(r, sizeof r, "%s", tape[b].r);
        char *sp = strchr(r, ' ');      /* (the programmer's "N (0xH)": its decimal is not the input base) */
        if (sp && M.prog) { *sp = 0; snprintf(r, sizeof r, "0x%s", strstr(tape[b].r, "0x") + 2); r[strlen(r) - 1] = 0; }
        insert(r);
    }
}
static void motion(const struct dpyev *e)
{
    int k = key_at(e->x, e->y);
    if (k != key_hot) {
        int o = key_hot;
        key_hot = k;
        draw_key(o);
        draw_key(k);
    }
    int h = hdr_at(e->x, e->y);
    int ms = h == 0 ? zx_seg_at(&modeseg, e->x, e->y) : -1, ws = M.prog ? zx_seg_at(&wordseg, e->x, e->y) : -1;
    if (h != hdr_hot || ms != modeseg.hot || ws != wordseg.hot) {
        hdr_hot = h;
        modeseg.hot = ms;
        wordseg.hot = ws;
        zx_dirty |= D_HEAD | D_DISP | D_TAPE;
    }
    int b = base_at(e->x, e->y);
    if (b != base_hot) { base_hot = b; zx_dirty |= D_DISP; }
}
static void menu(int m, int item)
{
    static const u8 map[3][5] = { { A_COPY, A_PASTE, A_CLEAR, A_QUIT }, { A_MODE, A_TAPE, A_CLEARTAPE },
                                  { A_HEX, A_DEC, A_OCT, A_BIN } };
    if (m >= 0 && m < 3 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static int lastbar;
static void idle(void)
{
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) {
        lastbar = bar.kind != 0;
        layout();
        zx_dirty = ZX_ALL;
    }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "mode")) M.prog = !strcmp(v, "programmer");
    else if (!strcmp(k, "word")) { int b = atoi(v); if (b == 8 || b == 16 || b == 32 || b == 64) M.bits = b; }
    else if (!strcmp(k, "signed")) M.sign = strcmp(v, "no") != 0;
    else if (!strcmp(k, "base")) { int b = atoi(v); if (b == 2 || b == 8 || b == 10 || b == 16) M.base = b; }
    else if (!strcmp(k, "tape")) tape_on = strcmp(v, "no") != 0;
}

static struct zx_app app = { "zenith-calc", "Calculator", 0, 0, 0, 0, layout, draw, key, button, motion, menu, 0,
                             idle, setting };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, prog = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-p")) prog = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1)
        zusage(USAGE);
    u32 t0 = sys_hrtime();
    zx_field_init(&ex, "", 0);
    app.w = 150 * 4;
    app.h = 124 * 4;
    app.minw = 60 * 4;
    app.minh = 60 * 4;
    if (prog >= 0) M.prog = prog;
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    if (prog >= 0) M.prog = prog;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Edit\tCopy result\tPaste\tClear\tQuit\nView\tStandard or programmer\tTape\tClear the tape\n"
                            "Base\tHexadecimal\tDecimal\tOctal\tBinary\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    layout();
    if (a < argc) { set_expr(argv[a]); }
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms (%dx%d, %s)", (sys_hrtime() - t0) / 709u, zx_W, zx_H, M.prog ? "programmer" : "standard");
    zx_run(0, 0, 50);
    zx_end();
    return 0;
}
