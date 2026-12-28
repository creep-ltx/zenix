/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calc: Zenith's calculator (DESIGN D71 4.1, docs/d71-zenith-tools.md; docs/man/zenith-calc.txt). One window:
 * the header (Standard / Programmer, the tape shown or not), the expression as typed with its result below it as it
 * is typed, in the programmer's mode the four bases and the word, the keypad, and the tape of past results at the
 * right. Numbers and the parser are calcnum.c's.
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (segments, a check box, the expression's field,
 * the result's heading, labels for the bases, rows of buttons for the keypads, the tape's list); only the binary row,
 * whose bits are clicked, is drawn here, inside its canvas. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "calcnum.h"
#include <stdarg.h>

typedef unsigned char u8;
static const char USAGE[] = "usage: zenith-calc [-v] [-p] [-at X Y] [-size W H] [EXPRESSION]\n"
                            "       zenith-calc -K\n";
#define ME "zenith-calc"
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h);
void zx_setting_set(const char *key, const char *value);
void zx_size_save(const char *prog, int w, int h);
int zx_copy(const char *text);
int zx_paste(char *buf, unsigned room);
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

/* ================================================================ the state */
static struct calc_mode M = { 0, 32, 1, 10 };
static char exbuf[256], seen[256] = "\x01";     /* the expression (the kit's field holds it) */
static char res[80], restext[96];       /* the live result's text ("" none) */
static int res_err, fresh, have, tape_on = 1;
static struct calc_val val;
#define NTAPE 64
static struct { char ex[96], r[72], line[180]; } tape[NTAPE];
static int ntape;

static struct zt_win *win;
static struct zt_w *mode_seg, *tape_c, *bar, *ex_f, *res_l, *progbox, *base_seg, *val_l[3], *bits, *word_seg, *sign_c,
                   *pad[2], *tapebox, *tape_l;
static char val_t[3][80];
static const char *const modes[] = { "Standard", "Programmer" };
static const char *const words[] = { "8", "16", "32", "64" };
static const char *const basen[] = { "HEX", "DEC", "OCT", "BIN" };
static const int baseof[4] = { 16, 10, 8, 2 };
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", msg);
}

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
    { "rol", " rol ", 0 }, { "ror", " ror ", 0 }, { "Clear", 0, 'C' }, { "Del", 0, 'D' }, { "=", 0, '=' },
};
#define NSTD (int)(sizeof std_keys / sizeof *std_keys)
#define NPROG (int)(sizeof prog_keys / sizeof *prog_keys)
static struct zt_w *pbtn[NPROG];

/* ================================================================ the expression and its value */
static void field_set(const char *s)    /* the field's text, the cursor at its end */
{
    snprintf(exbuf, sizeof exbuf, "%s", s);
    ex_f->len = ex_f->cur = (unsigned short)strlen(exbuf);
    ex_f->top = 0;
    zt_draw(ex_f);
}
static void field_insert(const char *s) /* at the cursor */
{
    u32 n = strlen(s), len = ex_f->len, cur = ex_f->cur > len ? len : ex_f->cur;
    if (len + n + 1 > sizeof exbuf) return;
    memmove(exbuf + cur + n, exbuf + cur, len - cur + 1);
    memcpy(exbuf + cur, s, n);
    ex_f->len = (unsigned short)(len + n);
    ex_f->cur = (unsigned short)(cur + n);
    zt_draw(ex_f);
}
static void show_result(void)
{
    snprintf(restext, sizeof restext, "%s%s", res[0] && !res_err && !fresh ? "= " : "", res);
    zt_settext(res_l, restext);
    if (M.prog) {
        for (int i = 0; i < 3; i++) {
            val_t[i][0] = 0;
            if (have) int_format(val.i, &M, baseof[i], val_t[i]);
            zt_settext(val_l[i], val_t[i]);
        }
        zt_draw(bits);
    }
}
static void evaluate_live(void)
{
    struct calc_val v;
    int e = calc_eval(exbuf, &M, &v);
    have = !e;
    res_err = 0;
    if (have) {
        val = v;
        if (M.prog) int_format(v.i, &M, M.base, res);
        else dec_format(&v.d, res);
    } else
        res[0] = 0;
    snprintf(seen, sizeof seen, "%s", exbuf);
    show_result();
}
static void set_expr(const char *s) { field_set(s); evaluate_live(); }
static void value_text(char *o)         /* the value in the input base, as the expression takes it */
{
    if (M.prog) int_format(val.i, &M, M.base, o);
    else dec_format(&val.d, o);
}
static void equals(void)
{
    struct calc_val v;
    int e = calc_eval(exbuf, &M, &v);
    if (e == CE_EMPTY)
        return;
    if (e) {
        snprintf(res, sizeof res, "%s", calc_why[e]);
        res_err = 1;
        have = 0;
        show_result();
        say("= %s -> error %s", exbuf, calc_why[e]);
        return;
    }
    val = v;
    have = 1;
    char r[80];
    value_text(r);
    if (ntape == NTAPE) { memmove(&tape[0], &tape[1], sizeof tape[0] * (NTAPE - 1)); ntape--; }
    snprintf(tape[ntape].ex, sizeof tape[0].ex, "%s", exbuf);
    if (M.prog) {
        char d[72], h[72];
        struct calc_mode m10 = M;
        int_format(v.i, &m10, 10, d);
        int_format(v.i, &m10, 16, h);
        snprintf(tape[ntape].r, sizeof tape[0].r, "%s (0x%s)", d, h);
    } else
        snprintf(tape[ntape].r, sizeof tape[0].r, "%s", r);
    snprintf(tape[ntape].line, sizeof tape[0].line, "%s = %s", tape[ntape].ex, tape[ntape].r);
    ntape++;
    say("= %s -> %s", exbuf, tape[ntape - 1].r);
    fresh = 1;
    set_expr(r);
    zt_setcount(tape_l, ntape);
    zt_set(tape_l, ntape - 1);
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
static void wrap_expr(const char *pre, const char *post)
{
    char b[300];
    if (!exbuf[0]) return;
    if (plain_number(exbuf) && !strcmp(pre, "(")) snprintf(b, sizeof b, "%s%s", exbuf, post);
    else snprintf(b, sizeof b, "%s%s%s", pre, exbuf, post);
    if (strlen(b) < sizeof exbuf) set_expr(b);
    fresh = 0;
}
static int digitish(const char *s)
{
    return (s[0] >= '0' && s[0] <= '9') || s[0] == '.' || (M.prog && s[0] >= 'A' && s[0] <= 'F' && !s[1]) ||
           !strcmp(s, "sqrt(") || !strcmp(s, "(") || !strcmp(s, "not ");
}
static void insert(const char *s)
{
    if (fresh && digitish(s))
        field_set("");
    fresh = 0;
    field_insert(s);
    evaluate_live();
}
static void key_act(const struct key *k)
{
    switch (k->act) {
    case 0: insert(k->ins); break;
    case 'C': fresh = 0; set_expr(""); break;
    case 'D':
        if (ex_f->cur > 0) {
            u32 c = ex_f->cur, s = c - 1;
            while (s > 0 && ((u8)exbuf[s] & 0xC0) == 0x80) s--;
            memmove(exbuf + s, exbuf + c, ex_f->len - c + 1);
            ex_f->len = (unsigned short)(ex_f->len - (c - s));
            ex_f->cur = (unsigned short)s;
            zt_draw(ex_f);
        }
        fresh = 0;
        evaluate_live();
        break;
    case '=': equals(); break;
    case 'N':
        if (!exbuf[0]) insert("-");
        else if (exbuf[0] == '-' && plain_number(exbuf)) { char b[256]; snprintf(b, sizeof b, "%s", exbuf + 1); set_expr(b); }
        else if (plain_number(exbuf)) { char b[260]; snprintf(b, sizeof b, "-%s", exbuf); set_expr(b); }
        else wrap_expr("-(", ")");
        break;
    case 'I': wrap_expr("1/(", ")"); break;
    case 'S': wrap_expr("(", "^2"); break;
    }
    win->focus = ex_f;
}
static void key_ok_all(void)            /* the programmer's digits its input base has */
{
    for (int i = 0; i < NPROG; i++) {
        const struct key *k = &prog_keys[i];
        int ok = 1;
        if (!k->act && k->ins && !k->ins[1]) {
            int c = k->ins[0], d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            ok = d < 0 || d < M.base;
        }
        zt_enable(pbtn[i], ok);
    }
}
static void set_base(int b)
{
    if (!M.prog || b == M.base) return;
    char t[80];
    int plain = have && plain_number(exbuf);
    M.base = b;
    for (int i = 0; i < 4; i++) if (baseof[i] == b) zt_set(base_seg, i);
    if (plain) { int_format(val.i, &M, b, t); set_expr(t); }
    else evaluate_live();
    char v[8];
    snprintf(v, sizeof v, "%d", b);
    zx_setting_set("base", v);
    key_ok_all();
}
static void show_mode(void)
{
    progbox->flags = (u8)(M.prog ? progbox->flags & ~ZWF_HIDE : progbox->flags | ZWF_HIDE);
    pad[0]->flags = (u8)(M.prog ? pad[0]->flags | ZWF_HIDE : pad[0]->flags & ~ZWF_HIDE);
    pad[1]->flags = (u8)(M.prog ? pad[1]->flags & ~ZWF_HIDE : pad[1]->flags | ZWF_HIDE);
    zt_set(mode_seg, M.prog);
    if (win) zt_relayout(win);
    key_ok_all();
}
static void set_mode(int prog)
{
    if (prog == M.prog) return;
    M.prog = prog;
    fresh = 0;
    set_expr("");
    zx_setting_set("mode", prog ? "programmer" : "standard");
    show_mode();
}
static void set_bits(int nb)
{
    M.bits = nb;
    char v[8];
    snprintf(v, sizeof v, "%d", nb);
    zx_setting_set("word", v);
    if (have && plain_number(exbuf)) { char t[80]; int_format(int_cut(val.i, &M), &M, M.base, t); set_expr(t); }
    else evaluate_live();
}

/* ---- the binary row: inside its canvas (the bits, each clicked to flip it) ---- */
static int binper(struct zt_w *w)
{
    int cw = zt_textw(ZF_MONO, "0", 1), per = 39 * cw <= w->w ? 32 : 19 * cw <= w->w ? 16 : 8;
    return per > M.bits ? M.bits : per;
}
static void paint_bits(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_WINDOW];
    int id = w->win->id, cw = zt_textw(ZF_MONO, "0", 1), lh = zt_font[ZF_MONO].height, per = binper(w);
    zt_fill(id, x0, y0, ww, hh, bg);
    cu64 u = M.bits >= 64 ? val.i : val.i & ((1ULL << M.bits) - 1);
    for (int line = 0; line < M.bits / per; line++) {
        char b[72];
        int k = 0, hi = M.bits - 1 - line * per;
        for (int i = 0; i < per; i++) {
            int bit = hi - i;
            b[k++] = have && (u >> bit & 1) ? '1' : '0';
            if (bit % 4 == 0 && i < per - 1) b[k++] = ' ';
        }
        zt_text(id, ZF_MONO, w->x + w->w - k * cw, w->y + line * lh, M.base == 2 ? zt_th.col[ZC_TEXT] : zt_th.col[ZC_DIM],
                (int)bg, b, k);
    }
}
static int bits_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) return 0;
    int cw = zt_textw(ZF_MONO, "0", 1), lh = zt_font[ZF_MONO].height, per = binper(w);
    int line = (e->y - w->y) / lh, chars = per + (per / 4 - 1), x0 = w->x + w->w - chars * cw;
    if (line < 0 || line >= M.bits / per || e->x < x0) return 1;
    int c = (e->x - x0) / cw;
    if ((c + 1) % 5 == 0) return 1;
    int i = c - c / 5, bit = M.bits - 1 - line * per - i;
    if (i >= per || bit < 0) return 1;
    char t[80];                         /* a bit flipped */
    cu64 v = (have ? val.i : 0) ^ (1ULL << bit);
    int_format(int_cut(v, &M), &M, M.base, t);
    set_expr(t);
    fresh = 1;
    return 1;
}

/* ================================================================ keys, buttons, the menu */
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
static void show_tape(int on)
{
    tape_on = on;
    zt_set(tape_c, on);
    tapebox->flags = (u8)(on ? tapebox->flags & ~ZWF_HIDE : tapebox->flags | ZWF_HIDE);
    if (win) zt_relayout(win);
}
static void act(int a)
{
    switch (a) {
    case A_EQUALS: equals(); break;
    case A_CLEAR: fresh = 0; set_expr(""); break;
    case A_COPY: {
        char r[80];
        if (!have) { info(ZTI_ERROR, 0, "Nothing to copy: the expression has no value yet"); break; }
        value_text(r);
        int e = zx_copy(r);
        if (e < 0) info(ZTI_ERROR, 0, "Not copied: %s", zstrerror(e) ? zstrerror(e) : "the clipboard refused");
        else info(ZTI_OK, 600, "Copied %s", r);
        break;
    }
    case A_PASTE: {
        char b[256];
        int n = zx_paste(b, sizeof b - 1);
        if (n > 0) { b[n] = 0; char *nl = strchr(b, '\n'); if (nl) *nl = 0; fresh = 0; field_insert(b); evaluate_live(); }
        break;
    }
    case A_MODE: set_mode(!M.prog); break;
    case A_HEX: set_base(16); break;
    case A_DEC: set_base(10); break;
    case A_OCT: set_base(8); break;
    case A_BIN: set_base(2); break;
    case A_TAPE: show_tape(!tape_on); zx_setting_set("tape", tape_on ? "yes" : "no"); break;
    case A_CLEARTAPE: ntape = 0; zt_setcount(tape_l, 0); break;
    case A_HELP: info(ZTI_INFO, 1200, "Return =, Esc clear, Ctrl+C copy, Ctrl+V paste, Ctrl+P mode, F5-F8 base, Ctrl+T tape"); break;
    case A_QUIT: quit = 1; break;
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    if (win->focus == bar) return 0;
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (win->focus != ex_f) { win->focus = ex_f; zt_draw(ex_f); }   /* (every other key types into the expression) */
    if (fresh && ((k >= '0' && k <= '9') || k == '.' || k == '(' ||
                  (M.prog && ((k >= 'a' && k <= 'f') || (k >= 'A' && k <= 'F')))))
        field_set("");
    if ((k >= 32 && k < 127) || k == 8 || k == 127) fresh = 0;
    return 0;                           /* (the field takes it; the value follows in idle) */
}
static void mode_changed(struct zt_w *w) { set_mode(w->value); }
static void tape_toggled(struct zt_w *w) { if (w->value != tape_on) act(A_TAPE); }
static void base_changed(struct zt_w *w) { set_base(baseof[w->value & 3]); }
static void word_changed(struct zt_w *w) { static const int wb[4] = { 8, 16, 32, 64 }; set_bits(wb[w->value & 3]); }
static void sign_toggled(struct zt_w *w) { M.sign = w->value != 0; zx_setting_set("signed", M.sign ? "yes" : "no"); evaluate_live(); }
static void b_clear_tape(struct zt_w *w) { (void)w; act(A_CLEARTAPE); }
static void pad_pressed(struct zt_w *w) { key_act((const struct key *)w->user); }
static void tape_chosen(struct zt_w *w)   /* a past result used again */
{
    if (w->value < 0 || w->value >= ntape) return;
    char r[80];
    snprintf(r, sizeof r, "%s", tape[w->value].r);
    char *sp = strchr(r, ' ');          /* (the programmer's "N (0xH)": its decimal is not the input base) */
    if (sp && M.prog) { *sp = 0; snprintf(r, sizeof r, "0x%s", strstr(tape[w->value].r, "0x") + 2); r[strlen(r) - 1] = 0; }
    insert(r);
    win->focus = ex_f;
}
static const char *tape_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < ntape ? tape[i].line : 0; }
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[3][5] = { { A_COPY, A_PASTE, A_CLEAR, A_QUIT }, { A_MODE, A_TAPE, A_CLEARTAPE },
                                  { A_HEX, A_DEC, A_OCT, A_BIN } };
    if (m >= 0 && m < 3 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "mode")) M.prog = !strcmp(v, "programmer");
    else if (!strcmp(k, "word")) { int b = atoi(v); if (b == 8 || b == 16 || b == 32 || b == 64) M.bits = b; }
    else if (!strcmp(k, "signed")) M.sign = strcmp(v, "no") != 0;
    else if (!strcmp(k, "base")) { int b = atoi(v); if (b == 2 || b == 8 || b == 10 || b == 16) M.base = b; }
    else if (!strcmp(k, "tape")) tape_on = strcmp(v, "no") != 0;
}
static struct zt_w *keypad(struct zt_w *box, const struct key *ks, int n, int cols, struct zt_w **out)
{
    struct zt_w *p = zt_add(box, zt_vbox()), *row = 0;
    p->flags |= ZWF_GROW | ZWF_FILL;
    for (int i = 0; i < n; i++) {
        if (i % cols == 0) { row = zt_add(p, zt_hbox()); row->flags |= ZWF_GROW | ZWF_FILL; row->xflags |= ZWX_EVEN; }
        struct zt_w *b = zt_add(row, zt_button(ks[i].label, pad_pressed));
        b->user = (void *)&ks[i];
        b->flags |= ZWF_GROW | ZWF_FILL;
        if (ks[i].act == '=') b->flags |= ZWF_DEFAULT;
        if (out) out[i] = b;
    }
    return p;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, prog = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-p")) prog = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = 150 * u, sh = 124 * u;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (prog >= 0) M.prog = prog;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    mode_seg = zt_add(head, zt_segment(modes, 2, M.prog, mode_changed));
    zt_add(head, zt_space());
    tape_c = zt_add(head, zt_check("Tape", tape_on, tape_toggled));
    bar = zt_add(root, zt_infobar());
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *main_ = zt_add(body, zt_vbox());
    main_->flags |= ZWF_GROW | ZWF_FILL;
    ex_f = zt_add(main_, zt_field(exbuf, sizeof exbuf, 0));
    ex_f->flags |= ZWF_FILL;
    res_l = zt_add(main_, zt_head(""));
    res_l->flags |= ZWF_RIGHT | ZWF_FILL;
    progbox = zt_add(main_, zt_vbox());
    progbox->flags |= ZWF_FILL;
    base_seg = zt_add(progbox, zt_segment(basen, 4, M.base == 16 ? 0 : M.base == 10 ? 1 : M.base == 8 ? 2 : 3, base_changed));
    for (int i = 0; i < 3; i++) {
        struct zt_w *r = zt_add(progbox, zt_hbox());
        r->flags |= ZWF_FILL;
        struct zt_w *l = zt_add(r, zt_label(basen[i]));
        l->flags |= ZWF_SMALL | ZWF_DIM;
        val_l[i] = zt_add(r, zt_label(""));
        val_l[i]->flags |= ZWF_RIGHT | ZWF_GROW;
    }
    bits = zt_add(progbox, zt_canvas(0, 2 * zt_font[ZF_MONO].height, paint_bits, bits_input));
    bits->flags = ZWF_FILL;
    struct zt_w *wr = zt_add(progbox, zt_hbox());
    word_seg = zt_add(wr, zt_segment(words, 4, M.bits == 8 ? 0 : M.bits == 16 ? 1 : M.bits == 32 ? 2 : 3, word_changed));
    struct zt_w *bl = zt_add(wr, zt_label("bits"));
    bl->flags |= ZWF_SMALL | ZWF_DIM;
    zt_add(wr, zt_space());
    sign_c = zt_add(wr, zt_check("Signed", M.sign, sign_toggled));
    pad[0] = keypad(main_, std_keys, NSTD, 5, 0);
    pad[1] = keypad(main_, prog_keys, NPROG, 6, pbtn);
    tapebox = zt_add(body, zt_vbox());
    tapebox->flags |= ZWF_FILL;
    struct zt_w *th = zt_add(tapebox, zt_hbox());
    th->flags |= ZWF_FILL;
    struct zt_w *tl = zt_add(th, zt_label("Tape"));
    tl->flags |= ZWF_GROW;
    zt_add(th, zt_button("Clear", b_clear_tape));
    tape_l = zt_add(tapebox, zt_list(0, tape_item, tape_chosen));
    tape_l->flags |= ZWF_GROW | ZWF_FILL;
    tape_l->sw = (short)(ww >= 170 * u ? 48 * u : 40 * u);
    if (ww < 120 * u) tape_on = 0;
    show_mode();
    show_tape(tape_on);

    win = zt_window_at("Calculator", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = ex_f;
    zt_event_hook = keyhook;
    zt_menu(win, "Edit\tCopy result\tPaste\tClear\tQuit\nView\tStandard or programmer\tTape\tClear the tape\n"
                 "Base\tHexadecimal\tDecimal\tOctal\tBinary\n");
    if (a < argc) set_expr(argv[a]);
    else evaluate_live();
    zt_step(0);
    say("shown in %u ms (%dx%d, %s)", (sys_hrtime() - t0) / 709u, win->w, win->h, M.prog ? "programmer" : "standard");
    while (!quit && zt_step(-1) > 0)    /* (nothing of its own happens by the clock: asleep until an event) */
        if (strcmp(exbuf, seen)) evaluate_live();     /* (typed into the field: the value as it is typed) */
    zx_size_save(ME, win->w, win->h);
    zt_end();
    return 0;
}
