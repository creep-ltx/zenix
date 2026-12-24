/* SPDX-License-Identifier: GPL-2.0-only */
/* The office core on the PC (DESIGN D127, tools/office-host-test.sh): lines on stdin, answers on stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx.h"
#include "iff.h"

static struct dec num(const char *s)
{
    struct dec d;
    int e, neg = *s == '-';
    d.t = 0;
    if (!dec_parse(s + neg, (int)strlen(s + neg), '.', &d, &e) || e) { d.m = 0; d.e = 0; d.neg = 0; return d; }
    if (d.m) d.neg = (unsigned char)neg;
    return d;
}
static int run_dec(void)                /* "OP A B" -> the answer at 18 digits, or "err N" */
{
    char line[400], op[16], a[128], b[128], o[64];
    while (fgets(line, sizeof line, stdin)) {
        b[0] = 0;
        if (sscanf(line, "%15s %127s %127s", op, a, b) < 2) continue;
        struct dec x = num(a), y = num(b);
        int e = 0;
        if (!strcmp(op, "add")) e = dec_add(&x, &y);
        else if (!strcmp(op, "sub")) e = dec_sub(&x, &y);
        else if (!strcmp(op, "mul")) e = dec_mul(&x, &y);
        else if (!strcmp(op, "div")) e = dec_div(&x, &y);
        else if (!strcmp(op, "pow")) e = dec_pow(&x, &y);
        else if (!strcmp(op, "sqrt")) e = dec_sqrt(&x);
        else if (!strcmp(op, "exp")) e = dec_exp(&x);
        else if (!strcmp(op, "ln")) e = dec_ln(&x);
        else if (!strcmp(op, "sin")) e = dec_sin(&x);
        else if (!strcmp(op, "cos")) e = dec_cos(&x);
        else if (!strcmp(op, "atan")) e = dec_atan(&x);
        else if (!strcmp(op, "round")) e = dec_round(&x, atoi(b), 0);
        else if (!strcmp(op, "down")) e = dec_round(&x, atoi(b), 1);
        else if (!strcmp(op, "up")) e = dec_round(&x, atoi(b), 2);
        else if (!strcmp(op, "floor")) e = dec_round(&x, atoi(b), 3);
        else if (!strcmp(op, "ceil")) e = dec_round(&x, atoi(b), 4);
        else if (!strcmp(op, "cmp")) { printf("%d\n", dec_cmp(&x, &y)); continue; }
        if (x.m >= 1000000000000000000ULL) { puts("TOO LONG"); continue; }
        if (e) printf("err %d\n", e);
        else { dec_text(&x, 18, '.', o); puts(o); }
    }
    return 0;
}
static struct book *B;
static int touched;
static void touch(struct book *b, int sh, int r, int c) { (void)b; (void)sh; (void)r; (void)c; touched++; }
static int now(int *d, int *s) { *d = 46380; *s = 45000; return 0; }    /* 2026-12-24 12:30 */
static void hold(struct book *b) { B = b; if (b) { b->touch = touch; b->now = now; } }
static int area(const char *s, struct area *a)  /* [N!]B7[:C9], N the sheet's number */
{
    int sh = 0;
    if (strchr(s, '!')) { sh = atoi(s); s = strchr(s, '!') + 1; }
    int k = fx_parse_area(s, (int)strlen(s), a);
    a->sh = sh;
    return k && !s[k];
}
static char *slurp(const char *p, unsigned *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) { *n = 0; return 0; }
    fseek(f, 0, SEEK_END);
    long z = ftell(f);
    rewind(f);
    char *t = malloc((size_t)z + 1);
    *n = (unsigned)fread(t, 1, (size_t)z, f);
    t[*n] = 0;
    fclose(f);
    return t;
}
static void all(void)                   /* every filled cell: its place, its text to edit, as shown */
{
    static char e[BK_EDITMAX], v[BK_EDITMAX];
    char nm[16];
    for (int s = 0; s < B->nsh; s++) {
        int rows, cols;
        bk_extent(B, s, &rows, &cols);
        printf("sheet %s %d %d\n", B->sh[s]->name, rows, cols);
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                const struct cell *k = bk_cell(B, s, r, c);
                if (!k || (k->v.t == VT_EMPTY && !k->f && !k->style)) continue;
                bk_edit_text(B, k, e, sizeof e);
                bk_shown(B, k, v, sizeof v, 0);
                fx_refname(r, c, nm);
                printf("%s|%s|%s|%d\n", nm, e, v, k->style);
            }
    }
}
static int run_sheet(void)              /* commands, one a line: a small Sheet without a window */
{
    static char line[70000], t[BK_EDITMAX];
    hold(bk_new());
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char op[16] = "", a1[512] = "", a2[512] = "";
        struct area a = { 0, 0, 0, 0, 0 }, d = a;
        int used = 0, r = 0;
        if (sscanf(line, "%15s %n", op, &used) < 1) continue;
        char *rest = line + used;
        sscanf(rest, "%511s %511s", a1, a2);
        static const char *const names[] = { "rows", "cols", "clear", "copy", "move", "addsheet", "delsheet", "rename", "fmt" };
        const char *name = op;
        for (int i = 0; i < 9; i++) if (!strcmp(op, names[i])) name = names[i];
        if (!strcmp(op, "set")) {       /* set A1 text */
            char *txt = strchr(rest, ' ');
            if (!area(a1, &a)) { puts("bad place"); continue; }
            bk_begin(B, "typing");
            r = bk_input(B, a.sh, a.r0, a.c0, txt ? txt + 1 : "");
            int r2 = bk_end(B);
            if (r) printf("error %d %s at %d\n", r, fx_errtext, fx_errpos);
            else if (r2) printf("error %d\n", r2);
        } else if (!strcmp(op, "show")) { area(a1, &a); bk_shown(B, bk_cell(B, a.sh, a.r0, a.c0), t, sizeof t, 0); puts(t); }
        else if (!strcmp(op, "edit")) { area(a1, &a); bk_edit_text(B, bk_cell(B, a.sh, a.r0, a.c0), t, sizeof t); puts(t); }
        else if (!strcmp(op, "undo")) { const char *w = bk_undo(B); puts(w ? w : "nothing"); }
        else if (!strcmp(op, "redo")) { const char *w = bk_redo(B); puts(w ? w : "nothing"); }
        else if (!strcmp(op, "rows") || !strcmp(op, "cols")) {
            bk_begin(B, name);
            bk_lines(B, 0, op[0] == 'c', atoi(a1), atoi(a2));
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "clear")) { area(a1, &a); bk_begin(B, name); bk_clear(B, &a); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "copy") || !strcmp(op, "move")) {
            area(a1, &a);
            area(a2, &d);
            bk_begin(B, name);
            if (op[0] == 'c') bk_copy(B, B, &a, d.sh, d.r0, d.c0, d.r1 - d.r0 + 1, d.c1 - d.c0 + 1);
            else bk_move(B, &a, d.sh, d.r0, d.c0);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "addsheet")) { bk_begin(B, name); bk_sheet_add(B, a1, a2[0] ? atoi(a2) : -1); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "delsheet")) { bk_begin(B, name); bk_sheet_del(B, atoi(a1)); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "rename")) { bk_begin(B, name); bk_rename(B, atoi(a1), a2); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "point")) B->point = a1[0];
        else if (!strcmp(op, "fmt")) {  /* fmt A1 CODE */
            area(a1, &a);
            struct style s = { 0, 0, 0, 0, 0 };
            s.fmt = (u16)bk_mkfmt(B, strchr(rest, ' ') + 1);
            bk_begin(B, name);
            bk_style(B, a.sh, a.r0, a.c0, bk_mkstyle(B, &s));
            bk_end(B);
        } else if (!strcmp(op, "look")) {       /* look A1:B2 FLAGS ALIGN FG BG FORMAT: the cells' looks */
            unsigned fl, al, fg, bg;
            char code[100] = "General";
            sscanf(rest, "%511s %u %u %x %x %99[^\n]", a1, &fl, &al, &fg, &bg, code);
            area(a1, &a);
            struct style s = { (u16)bk_mkfmt(B, code), (u8)al, (u8)fl, fg, bg };
            int n = bk_mkstyle(B, &s);
            bk_begin(B, op);
            for (int c = a.c0; c <= a.c1; c++) for (int q = a.r0; q <= a.r1; q++) bk_style(B, a.sh, q, c, n);
            bk_end(B);
        } else if (!strcmp(op, "width")) { bk_begin(B, op); bk_colw(B, 0, atoi(a1), atoi(a2)); bk_end(B); }
        else if (!strcmp(op, "all")) all();
        else if (!strcmp(op, "evals")) { printf("%u %d\n", B->evals, touched); B->evals = 0; touched = 0; }
        else if (!strcmp(op, "recalc")) { bk_recalc_all(B, 0); }
        else if (!strcmp(op, "save")) { u8 *p; int n = bk_pack(B, &p); r = n < 0 ? n : iff_save(a1, p, (unsigned)n); if (r) printf("error %d\n", r); else free(p); }
        else if (!strcmp(op, "load")) {
            unsigned n;
            char *p = slurp(a1, &n);
            struct book *b = bk_unpack((u8 *)p, n);
            free(p);
            if (b) { bk_free(B); hold(b); } else puts(bk_why);
        } else if (!strcmp(op, "csv")) {
            unsigned n;
            char *p = slurp(a1, &n);
            bk_free(B);
            hold(bk_new());
            r = csv_read(B, 0, p, n, (char)csv_guess(p, n));
            printf("csv %d\n", r);
            free(p);
        } else if (!strcmp(op, "csvout")) { char *p; int n = csv_write(B, 0, a1[0] ? a1[0] : ',', &p); if (n >= 0) fwrite(p, 1, (size_t)n, stdout); free(p); }
        else if (!strcmp(op, "tsv")) { area(a1, &a); char *p; int n = bk_tsv(B, &a, &p); if (n >= 0) { fwrite(p, 1, (size_t)n, stdout); puts(""); } free(p); }
        else printf("what? %s\n", op);
    }
    bk_free(B);
    return 0;
}
static int run_check(const char *f)     /* damaged documents: read, computed, written again; none may crash */
{
    unsigned n;
    char *p = slurp(f, &n);
    struct book *b = p ? bk_unpack((u8 *)p, n) : 0;
    free(p);
    if (!b) { puts(bk_why); return 0; }
    hold(b);
    bk_recalc_all(b, 0);
    u8 *q;
    if (bk_pack(b, &q) >= 0) free(q);
    bk_free(b);
    puts("read");
    return 0;
}
static unsigned rs = 1;
static unsigned rn(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int run_fuzz(const char *f, int rounds, int seed)        /* mutated copies of a document, in one process */
{
    unsigned n;
    char *p = slurp(f, &n), *m = malloc(n);
    int ok = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    if (!p || !n) return 1;
    for (int i = 0; i < rounds; i++) {
        memcpy(m, p, n);
        unsigned len = n;
        for (unsigned k = 1 + rn() % 6; k; k--) {
            unsigned at = rn() % n;
            switch (rn() % 4) {
            case 0: m[at] = (char)rn(); break;
            case 1: m[at] ^= (char)(1u << (rn() & 7)); break;
            case 2: m[at] = (char)(rn() & 1 ? 0xFF : 0); break;
            case 3: if (!(rn() & 7)) len = at; break;
            }
        }
        struct book *b = bk_unpack((u8 *)m, len);
        if (!b) continue;
        ok++;
        hold(b);
        bk_recalc_all(b, 0);
        bk_begin(b, "x");
        bk_lines(b, 0, (int)(rn() & 1), (int)(rn() % 20), (int)(rn() % 7) - 3);
        bk_end(b);
        bk_undo(b);
        bk_free(b);
    }
    printf("%d of %d read\n", ok, rounds);
    free(p);
    free(m);
    return 0;
}
static int run_formulas(int rounds, int seed)   /* random formula texts: compiled, their text compiled again: the same code */
{
    static const char *const bits[] = { "SUM(", "IF(", "IFERROR(", "ROUND(", "A1", "$B$2", "C3:D9", "A:A", "2:4", "1", "2.5", "0.125", "1E5", "\"x\"",
        "\"a\"\"b\"", "+", "-", "*", "/", "^", "&", "=", "<>", "<=", ">", "%", "(", ")", ")", ")", ",", ",", ";", "TRUE", "#N/A", "Sheet1!A1",
        "'My sheet'!B2:C3", "NOFUN(", "name", " ", "$A1", "B$7", "MAX(", "LEFT(", "NOW()", "#REF!", "!", "$", "{", "1:", "'" };
    static u8 c1[FX_CODE], c2[FX_CODE];
    static char t[40000], u[40000];
    int good = 0, wrong = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    hold(bk_new());
    bk_sheet_add(B, "My sheet", -1);
    for (int i = 0; i < rounds; i++) {
        int k = 0, vol;
        t[0] = 0;
        for (int j = 1 + (int)(rn() % 14); j; j--) k += sprintf(t + k, "%s", bits[rn() % (sizeof bits / sizeof *bits)]);
        int n = fx_compile(B, t, c1, sizeof c1, &vol);
        if (n < 0) continue;
        good++;
        if (fx_check(c1, n, B->nsh)) { printf("check refuses %s\n", t); wrong++; continue; }
        if (fx_text(B, c1, n, u, sizeof u) < 0) { printf("no text for %s\n", t); wrong++; continue; }
        int m = fx_compile(B, u, c2, sizeof c2, &vol);
        if (m != n || memcmp(c1, c2, (size_t)n)) { printf("not the same: %s -> %s\n", t, u); wrong++; }
        bk_begin(B, "x");
        bk_set(B, 0, 20 + (int)(rn() % 5), (int)(rn() % 5), 0, c1, n, 0);
        bk_end(B);
    }
    /* any bytes at all: refused, or run without harm */
    int ran = 0;
    for (int i = 0; i < rounds * 4; i++) {
        int n = 1 + (int)(rn() % 40);
        for (int j = 0; j < n; j++) c1[j] = (u8)(rn() % 3 ? rn() % 40 : rn());
        if (fx_check(c1, n, B->nsh)) continue;
        ran++;
        struct fxctx x = { B, 0, 5, 5, 0, 0, -1, 0, 0 };
        struct val v;
        fx_eval(&x, c1, n, &v);
        fx_text(B, c1, n, u, sizeof u);
        fx_tmp_reset(B);
    }
    printf("%d formulas, %d wrong; %d random codes run\n", good, wrong, ran);
    bk_free(B);
    return 0;
}
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "dec")) return run_dec();
    if (argc > 1 && !strcmp(argv[1], "sheet")) return run_sheet();
    if (argc > 2 && !strcmp(argv[1], "check")) return run_check(argv[2]);
    if (argc > 4 && !strcmp(argv[1], "fuzz")) return run_fuzz(argv[2], atoi(argv[3]), atoi(argv[4]));
    if (argc > 3 && !strcmp(argv[1], "formulas")) return run_formulas(atoi(argv[2]), atoi(argv[3]));
    return 2;
}
