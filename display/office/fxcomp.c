/* SPDX-License-Identifier: GPL-2.0-only */
/* The formula engine's compiler (fx.h): a formula's text into byte code by an operator stack (no recursion: a depth
 * and a length limit, both said), the text made again from the code, references moved when cells are, and a code from
 * a file checked before it ever runs. */
#include "fx.h"

const char *fx_errtext = "";
int fx_errpos;
const char *const fx_errname[E_N] = { "", "#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A", "#CYCLE!", "#MEM!" };

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int isd(int c) { return c >= '0' && c <= '9'; }
static int isl(int c) { c = up(c); return c >= 'A' && c <= 'Z'; }

int fx_findfn(const char *s, int n)
{
    for (int i = 0; i < fx_nfn; i++) {
        const char *f = fx_fn[i].name;
        int k = 0;
        while (k < n && f[k] && up((u8)s[k]) == f[k]) k++;
        if (k == n && !f[k]) return i;
    }
    return -1;
}
int fx_colname(int c, char *o)
{
    char t[4];
    int n = 0, k = 0;
    for (c++; c > 0 && n < 4; c = (c - 1) / 26) t[n++] = (char)('A' + (c - 1) % 26);
    while (n) o[k++] = t[--n];
    o[k] = 0;
    return k;
}
static int putnum(char *o, int v)
{
    char t[12];
    int n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) o[k++] = t[--n];
    o[k] = 0;
    return k;
}
int fx_refname(int r, int c, char *o) { int n = fx_colname(c, o); return n + putnum(o + n, r + 1); }

/* one corner: a column's letters and/or a row's number, each with a $ before it -> its bytes; *has 1 col, 2 row */
FAST static int corner(const char *s, int n, unsigned *col, unsigned *row, int *has)
{
    int i = 0, c = 0, r = 0, k = 0;
    *col = *row = 0;
    *has = 0;
    int dollar = i < n && s[i] == '$';
    int j = i + dollar;
    while (j < n && isl((u8)s[j]) && k < 4) { c = c * 26 + up((u8)s[j]) - 'A' + 1; j++; k++; }
    if (k) {
        if (k > 3 || c > FX_COLS) return 0;
        *col = (unsigned)(c - 1) | (dollar ? FXR_CABS : 0);
        *has |= 1;
        i = j;
        dollar = i < n && s[i] == '$';
        j = i + dollar;
    }
    k = 0;
    while (j < n && isd((u8)s[j])) { if (r <= FX_ROWS) r = r * 10 + s[j] - '0'; j++; k++; }
    if (k) {
        if (!r || r > FX_ROWS) return 0;
        *row = (unsigned)(r - 1);
        if (dollar) *col |= FXR_RABS;
        *has |= 2;
        i = j;
    } else if (dollar && !*has) return 0;
    else if (dollar) return 0;
    return i;
}
/* a reference or an area at s -> its bytes (0: none); one[2] its corners as the code has them, *two: an area */
FAST static int refs(const char *s, int n, unsigned col[2], unsigned row[2], int *two)
{
    int h, h2, i = corner(s, n, &col[0], &row[0], &h);
    if (!i) return 0;
    *two = 0;
    if (i < n && s[i] == ':') {
        int j = corner(s + i + 1, n - i - 1, &col[1], &row[1], &h2);
        if (!j || h != h2) return h == 3 ? i : 0;       /* (B7: the rest is somebody else's) */
        i += 1 + j;
        *two = 1;
        if (h == 1) { row[0] = 0; row[1] = FX_ROWS - 1; }
        if (h == 2) { col[1] |= FX_COLS - 1; }
        unsigned a = col[0] & FXR_COL, b = col[1] & FXR_COL;
        if (a > b) {                    /* (the left, upper corner first, each with its own $) */
            unsigned fa = col[0] & FXR_CABS, fb = col[1] & FXR_CABS;
            col[0] = (col[0] & FXR_RABS) | b | fb;
            col[1] = (col[1] & FXR_RABS) | a | fa;
        }
        if (row[0] > row[1]) {
            unsigned t = row[0], fa = col[0] & FXR_RABS, fb = col[1] & FXR_RABS;
            row[0] = row[1];
            row[1] = t;
            col[0] = (col[0] & ~(unsigned)FXR_RABS) | fb;
            col[1] = (col[1] & ~(unsigned)FXR_RABS) | fa;
        }
    } else if (h != 3) return 0;
    if (i < n) {                        /* (a longer word is a name) */
        int c = (u8)s[i];
        if (isl(c) || isd(c) || c == '_' || c == '.' || c == '$' || c >= 0x80) return 0;
    }
    return i;
}
int fx_parse_area(const char *s, int n, struct area *a)
{
    unsigned c[2], r[2];
    int two, i = refs(s, n, c, r, &two);
    if (!i) return 0;
    a->sh = 0;
    a->c0 = (int)(c[0] & FXR_COL);
    a->r0 = (int)r[0];
    a->c1 = two ? (int)(c[1] & FXR_COL) : a->c0;
    a->r1 = two ? (int)r[1] : a->r0;
    return i;
}

int fx_name_ok(const char *s, int n)
{
    struct area a;
    if (n < 1 || n > 31 || fx_parse_area(s, n, &a)) return 0;
    for (int i = 0; i < n; i++) {
        int c = (u8)s[i];
        if (!(isl(c) || c == '_' || c >= 0x80 || (i && (isd(c) || c == '.')))) return 0;
    }
    if (up(s[0]) == 'R' || up(s[0]) == 'C') {   /* (R, C, R1C1: Excel's other way to write a cell) */
        int i = 1;
        while (i < n && (isd((u8)s[i]) || up(s[i]) == 'C')) i++;
        if (i == n) return 0;
    }
    struct val v, t, f;
    v_str(&v, s, n);
    v_str(&t, "TRUE", 4);
    v_str(&f, "FALSE", 5);
    return fx_cmp(&v, &t) && fx_cmp(&v, &f);
}
int bk_name_find(const struct book *b, const char *s, int n)
{
    struct val x, y;
    v_str(&y, s, n);
    for (int i = 0; i < b->nnm; i++) {
        v_str(&x, b->nm[i].s, (int)strlen(b->nm[i].s));
        if (!fx_cmp(&x, &y)) return i;
    }
    return -1;
}
int bk_name_at(const struct book *b, const struct area *a)
{
    for (int i = 0; i < b->nnm; i++) {
        const struct area *k = &b->nm[i].a;
        if (k->sh == a->sh && k->r0 == a->r0 && k->c0 == a->c0 && k->r1 == a->r1 && k->c1 == a->c1) return i;
    }
    return -1;
}

/* ================================================================ text -> code */
struct opent {                          /* the operator stack's entries */
    u8 kind;                            /* 'o' an operator, '(' or 'F' an open function */
    u8 prec, op, argc;
    short fn;
    u16 arg;                            /* where the argument being read starts in the code */
    u16 j1, j2;                         /* IF's and IFERROR's jumps to fill in */
    u16 nm, nn;                         /* an unknown function's name in the text */
};
static struct opent os[FX_NEST * 4];
static int nos;
static u8 *C;
static int nc, ccap, depth, bad, insp;  /* insp: SUMPRODUCTs open */

static void fail(const char *why, int pos) { if (!bad) { bad = 1; fx_errtext = why; fx_errpos = pos; } }
static void emit(const u8 *p, int n)
{
    if (nc + n > ccap) { fail("The formula is too long", 0); return; }
    memcpy(C + nc, p, (size_t)n);
    nc += n;
}
static void push1(void) { if (++depth > FX_STACK - 4) fail("The formula has too many parts waiting", 0); }
static void emit_op(int op)
{
    u8 b[2] = { OP_LIFT, (u8)op };
    emit(b + !insp, 1 + !!insp);
    if (op < OP_NEG) depth--;
}
static int reduce(int prec)             /* operators of at least this precedence into the code */
{
    while (nos && os[nos - 1].kind == 'o' && os[nos - 1].prec >= prec) emit_op(os[--nos].op);
    return nos;
}
static int jump(int op, int kind)       /* -> where its target goes */
{
    u8 b[4] = { (u8)op };
    int n = 1;
    if (op == OP_JNE) b[n++] = (u8)kind;
    b[n] = b[n + 1] = 0;
    emit(b, n + 2);
    return nc - 2;
}
static void land(int at) { if (!bad && at) pu16(C + at, (unsigned)nc); }
static void arg_end(struct opent *f)    /* an argument is complete */
{
    if (bad) return;
    if (nc - f->arg == 7 && C[f->arg] == OP_REF && f->fn >= 0 && (fx_fn[f->fn].flags & FNF_REF)) C[f->arg] = OP_REFR;
    f->argc++;
    if (f->fn == FN_IF) {
        if (f->argc == 1) f->j1 = (u16)jump(OP_JZ, 0);
        else if (f->argc == 2) { f->j2 = (u16)jump(OP_JMP, 0); land(f->j1); }
    } else if ((f->fn == FN_IFERROR || f->fn == FN_IFNA) && f->argc == 1)
        f->j1 = (u16)jump(OP_JNE, f->fn == FN_IFERROR ? 1 : 2);
    f->arg = (u16)nc;
}
static void emit_ref(const unsigned col[2], const unsigned row[2], int two, int sheet)
{
    u8 b[13];
    b[0] = two ? OP_AREA : OP_REF;
    pu16(b + 1, col[0]);
    pu32(b + 3, (unsigned)sheet << 24 | row[0]);
    if (two) { pu16(b + 7, col[1]); pu32(b + 9, row[1]); }
    emit(b, two ? 13 : 7);
    push1();
}

/* a text, an error or a number (without a sign) at s[i] into the code -> what follows it; i: none there */
static int literal(const struct book *b, const char *s, int n, int i)
{
    int c = i < n ? (u8)s[i] : 0, k, e;
    if (c == '"') {
        u8 t[260];
        int m = 0;
        for (k = i + 1;; k++) {
            if (k >= n) { fail("The closing \" is missing", i); break; }
            if (s[k] == '"' && s[k + 1] == '"') k++;
            else if (s[k] == '"') break;
            if (m == 255) { fail("A text in a formula can be 255 bytes at most", i); break; }
            t[2 + m++] = (u8)s[k];
        }
        t[0] = OP_STR;
        t[1] = (u8)m;
        emit(t, m + 2);
        return k + 1;
    }
    if (c == '#') {
        for (e = 1, k = 0; e < E_N; e++) {
            k = (int)strlen(fx_errname[e]);
            int j = 0;
            while (j < k && up((u8)s[i + j]) == fx_errname[e][j]) j++;
            if (j == k) break;
        }
        if (e == E_N) { fail("Not an error's name", i); return i; }
        emit((const u8[]){ OP_ERR, (u8)e }, 2);
        return i + k;
    }
    if (isd(c) || (c && c == b->point)) {
        struct dec d;
        k = dec_parse(s + i, n - i, b->point, &d, &e);
        if (!k || e) { fail(e ? "A number is too large" : "Not a number", i); return i; }
        dec_strip(&d);
        if (d.m < 65536 && d.e >= 0 && d.e < 5) while (d.e && d.m < 6554) { d.m *= 10; d.e--; }
        u8 t[11];
        if (!d.e && d.m < 65536) { t[0] = OP_INT; pu16(t + 1, (unsigned)d.m); emit(t, 3); }
        else {
            t[0] = OP_NUM;
            pu32(t + 1, (unsigned)(d.m >> 32));
            pu32(t + 5, (unsigned)d.m);
            pu16(t + 9, (unsigned)d.e);
            emit(t, 11);
        }
        return i + k;
    }
    return i;
}
static int yesno(const char *s, int k)  /* the word of k letters: 1 TRUE, 0 FALSE, -1 another */
{
    const char *w = k == 4 ? "TRUE" : "FALSE";
    if (k != 4 && k != 5) return -1;
    for (int i = 0; i < k; i++) if (up((u8)s[i]) != w[i]) return -1;
    return k == 4;
}
/* {1,2;3,4} at s[i]: , and ; as Excel's; where , is the decimal point \ stands between a row's values -> what follows */
static int list(const struct book *b, const char *s, int n, int i)
{
    int at = nc, cols = 0, k = 0, from = i++;
    emit((const u8[]){ OP_LIST, 0, 0 }, 3);
    while (!bad) {
        while (i < n && s[i] == ' ') i++;
        int neg = i < n && s[i] == '-', a = i, j;
        if (neg || (i < n && s[i] == '+')) i++;
        if (neg) emit((const u8[]){ OP_NEG }, 1);
        for (j = i; j < n && isl((u8)s[j]); j++) ;
        int w = yesno(s + i, j - i);
        if (w >= 0 && a == i) { emit((const u8[]){ OP_BOOL, (u8)w }, 2); i = j; }
        else if (a != i && i < n && !isd((u8)s[i]) && s[i] != b->point) j = -1;
        else if ((j = literal(b, s, n, i)) == i) j = -1;
        else i = j;
        if (j < 0) { fail("A list in { } has numbers, texts, TRUE and FALSE only", i); break; }
        k++;
        while (i < n && s[i] == ' ') i++;
        int c = i < n ? s[i++] : 0;
        if (c == (b->point == ',' ? '\\' : ',')) continue;
        if (c != ';' && c != '}') { fail(c ? "An operator is missing here" : "A } is missing", c ? i - 1 : from); break; }
        if (cols && k != cols) { fail("The rows of a list in { } have to be as long as each other", i - 1); break; }
        if (k > 255 || nc - at - 2 > 255) { fail("The list in { } is too long", from); break; }
        cols = k;
        k = 0;
        if (c == '}') break;
    }
    if (bad) return i;
    C[at + 1] = (u8)(nc - at - 2);
    C[at + 2] = (u8)cols;
    return i;
}

int fx_compile(const struct book *b, const char *s, u8 *code, int cap, int *vol)
{
    int n = (int)strlen(s), i = 0, want = 1, nest = 0;
    C = code;
    ccap = cap > FX_CODE ? FX_CODE : cap;
    nc = nos = depth = bad = insp = 0;
    fx_errtext = "";
    fx_errpos = 0;
    *vol = 0;
    if (n > FX_TEXT) { fail("The formula is too long (8192 characters at most)", FX_TEXT); return -EINVAL; }
    while (!bad) {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
        if (i >= n) break;
        int c = (u8)s[i];
        if (nos >= FX_NEST * 4 - 2) { fail("The formula is nested too deeply", i); break; }
        if (want) {                     /* ---- a value */
            unsigned col[2], row[2];
            int two, k;
            if (c == '-' || c == '+') {
                os[nos++] = (struct opent){ .kind = 'o', .prec = 6, .op = c == '-' ? OP_NEG : OP_PLUS };
                i++;
                continue;
            }
            if (c == '(') {
                if (++nest > FX_NEST) { fail("The formula is nested too deeply", i); break; }
                os[nos++] = (struct opent){ .kind = '(' };
                i++;
                continue;
            }
            if (c == ',' || c == ';' || c == ')') {     /* an argument left out */
                if (!nos) { fail("A value is missing", i); break; }
                struct opent *f = &os[nos - 1];
                if (f->kind != 'F') { fail("A value is missing", i); break; }
                if (c == ')' && !f->argc) { want = 0; continue; }       /* F() */
                emit((const u8[]){ OP_MISS }, 1);
                push1();
                want = 0;
                continue;
            }
            if (c == '{') { i = list(b, s, n, i); push1(); want = 0; continue; }
            if (c == '"' || c == '#') { i = literal(b, s, n, i); push1(); want = 0; continue; }
            if (isd(c) || c == b->point || (c == '$' || isl(c))) {
                if ((k = refs(s + i, n - i, col, row, &two)) && s[i + k] != '(' && s[i + k] != '!') {
                    emit_ref(col, row, two, FXS_OWN);
                    i += k;
                    want = 0;
                    continue;
                }
            }
            if (isd(c) || c == b->point) { i = literal(b, s, n, i); push1(); want = 0; continue; }
            /* a word: another sheet's cell, a function, TRUE, a name; or 'a sheet''s name'! */
            int a = i, sheet = -1;
            char nm[40];
            int nn = 0;
            if (c == '\'') {
                for (k = i + 1;; k++) {
                    if (k >= n) { fail("The closing ' is missing", i); break; }
                    if (s[k] == '\'' && s[k + 1] == '\'') k++;
                    else if (s[k] == '\'') break;
                    if (nn < (int)sizeof nm - 1) nm[nn++] = s[k];
                }
                if (bad) break;
                k++;
                if (k >= n || s[k] != '!') { fail("A sheet's name is followed by !", k); break; }
            } else {
                for (k = i; k < n && (isl((u8)s[k]) || isd((u8)s[k]) || s[k] == '_' || s[k] == '.' || (u8)s[k] >= 0x80); k++)
                    if (nn < (int)sizeof nm - 1) nm[nn++] = s[k];
                if (k == i) { fail("Not understood here", i); break; }
            }
            nm[nn] = 0;
            if (k < n && s[k] == '!') {
                sheet = bk_sheet_find(b, nm, nn);
                if (sheet < 0) { fail("There is no sheet of that name", i); break; }
                i = k + 1;
                if (!strncmp(s + i, "#REF!", 5)) {
                    emit((const u8[]){ OP_ERR, E_REF }, 2);
                    push1();
                    i += 5;
                    want = 0;
                    continue;
                }
                if (!(k = refs(s + i, n - i, col, row, &two))) { fail("A cell is missing after the sheet's name", i); break; }
                emit_ref(col, row, two, sheet + 1);
                i += k;
                want = 0;
                continue;
            }
            int j = k;
            while (j < n && s[j] == ' ') j++;
            if (j < n && s[j] == '(') {
                if (++nest > FX_NEST) { fail("The formula is nested too deeply", i); break; }
                int fn = fx_findfn(s + a, k - a);
                if (fn < 0 && k - a > 255) { fail("A function's name is too long", i); break; }
                if (fn >= 0 && (fx_fn[fn].flags & FNF_VOL)) *vol = 1;
                insp += fn == FN_SUMPRODUCT;
                os[nos++] = (struct opent){ .kind = 'F', .fn = (short)fn, .arg = (u16)nc, .nm = (u16)a, .nn = (u16)(k - a) };
                i = j + 1;
                continue;
            }
            int w = yesno(s + a, k - a);
            if (w >= 0) emit((const u8[]){ OP_BOOL, (u8)w }, 2);
            else {
                if (k - a > 255) { fail("A name is too long", i); break; }
                int at = b->nnm ? bk_name_find(b, s + a, k - a) : -1;
                if (at >= 0) {
                    const struct area *q = &b->nm[at].a;
                    col[0] = (unsigned)q->c0 | FXR_CABS | FXR_RABS;
                    col[1] = (unsigned)q->c1 | FXR_CABS | FXR_RABS;
                    row[0] = (unsigned)q->r0;
                    row[1] = (unsigned)q->r1;
                    emit_ref(col, row, q->r0 != q->r1 || q->c0 != q->c1, q->sh + 1);
                    i = k;
                    want = 0;
                    continue;
                }
                emit((const u8[]){ OP_NAME, (u8)(k - a) }, 2);
                emit((const u8 *)s + a, k - a);
            }
            push1();
            i = k;
            want = 0;
            continue;
        }
        /* ---- after a value */
        if (c == '%') { reduce(7); emit_op(OP_PCT); i++; continue; }
        int op = 0, prec = 0, len = 1;
        switch (c) {
        case '+': op = OP_ADD; prec = 3; break;
        case '-': op = OP_SUB; prec = 3; break;
        case '*': op = OP_MUL; prec = 4; break;
        case '/': op = OP_DIV; prec = 4; break;
        case '^': op = OP_POW; prec = 5; break;
        case '&': op = OP_CAT; prec = 2; break;
        case '=': op = OP_EQ; prec = 1; break;
        case '<': op = s[i + 1] == '>' ? OP_NE : s[i + 1] == '=' ? OP_LE : OP_LT; prec = 1; len = op == OP_LT ? 1 : 2; break;
        case '>': op = s[i + 1] == '=' ? OP_GE : OP_GT; prec = 1; len = op == OP_GT ? 1 : 2; break;
        }
        if (op) {
            reduce(prec);
            os[nos++] = (struct opent){ .kind = 'o', .prec = (u8)prec, .op = (u8)op };
            i += len;
            want = 1;
            continue;
        }
        if (c == ',' || c == ';') {
            reduce(0);
            if (!nos || os[nos - 1].kind != 'F') { fail("A , only stands between a function's arguments", i); break; }
            struct opent *f = &os[nos - 1];
            arg_end(f);
            if (f->argc == 255) { fail("A function takes 255 arguments at most", i); break; }
            i++;
            want = 1;
            continue;
        }
        if (c == ')') {
            reduce(0);
            if (!nos) { fail("A ( is missing", i); break; }
            struct opent f = os[nos - 1];
            nest--;
            i++;
            if (f.kind == '(') { nos--; emit((const u8[]){ OP_PAREN }, 1); continue; }
            if (nc > f.arg || f.argc) arg_end(&f);
            nos--;
            if (f.fn < 0) {
                emit((const u8[]){ OP_XFN, f.argc, (u8)f.nn }, 3);
                emit((const u8 *)s + f.nm, f.nn);
            } else {
                const struct fndef *d = &fx_fn[f.fn];
                if (f.argc < d->min) { fail("The function has too few arguments", i - 1); break; }
                if (f.argc > d->max) { fail("The function has too many arguments", i - 1); break; }
                insp -= f.fn == FN_SUMPRODUCT;
                if (insp && f.fn > FN_IFNA) emit((const u8[]){ OP_LIFT }, 1);
                emit((const u8[]){ OP_FN, (u8)f.fn, f.argc }, 3);
                land(f.fn == FN_IF ? f.j2 : f.fn == FN_IFERROR || f.fn == FN_IFNA ? f.j1 : 0);
            }
            depth -= f.argc;
            push1();
            continue;
        }
        fail(c == ':' ? "Not a cell or an area" : "An operator is missing here", i);
    }
    if (!bad && want) fail(n ? "The formula is not complete" : "The formula is empty", n);
    if (!bad) {
        reduce(0);
        if (nos) fail("A ) is missing", n);
    }
    if (bad) return -EINVAL;
    return nc;
}

/* ================================================================ code -> text */
/* a token's length by its first byte; 0x80 + k: k bytes and as many as its byte k - 1 says */
const u8 fx_len[OP_END] = {
    [0] = 1, [OP_NUM] = 11, [OP_INT] = 3, [OP_STR] = 0x82, [OP_BOOL] = 2, [OP_ERR] = 2, [OP_MISS] = 1, [OP_PAREN] = 1, [OP_REF] = 7,
    [OP_REFR] = 7, [OP_AREA] = 13, [OP_NAME] = 0x82, [12 ... 31] = 1, [OP_FN] = 3, [OP_XFN] = 0x83, [OP_JZ] = 3, [OP_JMP] = 3, [OP_JNE] = 4,
    [OP_LIST] = 0x82, [OP_LIFT] = 1,
};
static char *O;
static int no, ocap;
static void ins(int at, const char *t, int n)
{
    if (no + n >= ocap) { ocap = 0; return; }
    memmove(O + at + n, O + at, (size_t)(no - at));
    memcpy(O + at, t, (size_t)n);
    no += n;
}
static void app(const char *t) { ins(no, t, (int)strlen(t)); }
static void sheetname(const struct book *b, int sh)
{
    if (sh >= b->nsh) { app("#REF!"); return; }
    const char *s = b->sh[sh]->name;
    int q = !isl((u8)s[0]);
    for (const char *p = s; *p; p++) if (!isl((u8)*p) && !isd((u8)*p) && *p != '_') q = 1;
    unsigned c[2], r[2];
    int two;
    if (refs(s, (int)strlen(s), c, r, &two)) q = 1;    /* (a sheet called B7) */
    if (q) {
        app("'");
        for (const char *p = s; *p; p++) { char t[3] = { *p, *p == '\'' ? '\'' : 0, 0 }; app(t); }
        app("'!");
    } else { app(s); app("!"); }
}
static void corner_text(unsigned col, unsigned row, int what)
{
    char t[16];
    if (what & 1) { if (col & FXR_CABS) app("$"); fx_colname((int)(col & FXR_COL), t); app(t); }
    if (what & 2) { if (col & FXR_RABS) app("$"); putnum(t, (int)row + 1); app(t); }
}
static void lit_text(const struct book *b, const u8 *p)
{
    char t[48];
    switch (p[0]) {
    case OP_INT: putnum(t, (int)gu16(p + 1)); app(t); break;
    case OP_NUM: {
        struct dec d;
        d.m = (u64)gu32(p + 1) << 32 | gu32(p + 5);
        d.e = (short)gu16(p + 9);
        d.neg = d.t = 0;
        dec_text(&d, 18, b->point, t);
        app(t);
        break;
    }
    case OP_STR:
        app("\"");
        for (int k = 0; k < p[1]; k++) { if (p[2 + k] == '"') app("\""); ins(no, (const char *)p + 2 + k, 1); }
        app("\"");
        break;
    case OP_BOOL: app(p[1] ? "TRUE" : "FALSE"); break;
    case OP_ERR: app(fx_errname[p[1]]); break;
    }
}
int fx_text(const struct book *b, const u8 *code, int len, char *o, int cap)
{
    static const char *const opn[] = { "+", "-", "*", "/", "^", "&", "=", "<>", "<", ">", "<=", ">=" };
    static u16 at[FX_STACK];            /* where each waiting value's text starts */
    int sp = 0;
    O = o;
    no = 0;
    ocap = cap;
    for (int i = 0; i < len && ocap; i += fx_toklen(code + i)) {
        const u8 *p = code + i;
        int op = p[0];
        if (op >= OP_ADD && op <= OP_GE) {
            sp--;
            ins(at[sp], opn[op - OP_ADD], (int)strlen(opn[op - OP_ADD]));
        } else if (op == OP_NEG || op == OP_PLUS) ins(at[sp - 1], op == OP_NEG ? "-" : "+", 1);
        else if (op == OP_PCT) app("%");
        else if (op == OP_PAREN) { ins(at[sp - 1], "(", 1); app(")"); }
        else if (op == OP_FN || op == OP_XFN) {
            int argc = op == OP_FN ? p[2] : p[1];
            if (!argc) at[sp++] = (u16)no;
            else {
                for (int k = argc - 1; k > 0; k--) ins(at[sp - argc + k], b->point == ',' ? ";" : ",", 1);
                sp -= argc - 1;
            }
            ins(at[sp - 1], "(", 1);
            if (op == OP_FN) ins(at[sp - 1], fx_fn[p[1]].name, (int)strlen(fx_fn[p[1]].name));
            else ins(at[sp - 1], (const char *)p + 3, p[2]);
            app(")");
        } else if (op == OP_JZ || op == OP_JMP || op == OP_JNE || op == OP_LIFT) ;
        else {
            at[sp++] = (u16)no;
            switch (op) {
            case OP_LIST:
                app("{");
                for (int q = 3, k = 0; q < 2 + p[1]; k++) {
                    if (k) app(k % p[2] ? b->point == ',' ? "\\" : "," : ";");
                    if (p[q] == OP_NEG) { app("-"); q++; }
                    lit_text(b, p + q);
                    q += fx_toklen(p + q);
                }
                app("}");
                break;
            case OP_NAME: ins(no, (const char *)p + 2, p[1]); break;
            case OP_REF: case OP_REFR: case OP_AREA: {
                unsigned c0 = gu16(p + 1), r0 = gu32(p + 3);
                int sh = (int)(r0 >> 24), what = 3;
                r0 &= 0xFFFFFF;
                if (sh == FXS_GONE) { app("#REF!"); break; }
                if (b->nnm && sh && !(~c0 & (FXR_CABS | FXR_RABS))) {
                    struct area a = { sh - 1, (int)r0, (int)(c0 & FXR_COL), (int)r0, (int)(c0 & FXR_COL) };
                    int k = -1;
                    if (op == OP_AREA) { a.r1 = (int)gu32(p + 9); a.c1 = (int)(gu16(p + 7) & FXR_COL); }
                    if (op != OP_AREA || !(~gu16(p + 7) & (FXR_CABS | FXR_RABS))) k = bk_name_at(b, &a);
                    if (k >= 0) { app(b->nm[k].s); break; }
                }
                if (sh) sheetname(b, sh - 1);
                if (op == OP_AREA) {
                    unsigned c1 = gu16(p + 7), r1 = gu32(p + 9);
                    if (!r0 && r1 == FX_ROWS - 1) what = 1;
                    else if (!(c0 & FXR_COL) && (c1 & FXR_COL) == FX_COLS - 1) what = 2;
                    corner_text(c0, r0, what);
                    app(":");
                    corner_text(c1, r1, what);
                } else corner_text(c0, r0, 3);
                break;
            }
            default: lit_text(b, p);
            }
        }
    }
    if (!ocap) { if (cap) o[0] = 0; return -1; }
    o[no] = 0;
    return no;
}

/* ================================================================ a code from a file */
int fx_volatile;
static int lit_ok(const u8 *p, int left)        /* a value written out: a whole token of it -> its length, 0 */
{
    int n;
    if (left < 2 || (n = fx_toklen(p)) > left) return 0;
    if (p[0] == OP_NUM) {
        u64 m = (u64)gu32(p + 1) << 32 | gu32(p + 5);
        int e = (short)gu16(p + 9);
        return !m || m >= 1000000000000000000ULL || e > DEC_EMAX || e < -DEC_EMAX - 18 ? 0 : n;
    }
    if (p[0] == OP_BOOL) return p[1] > 1 ? 0 : n;
    if (p[0] == OP_ERR) return !p[1] || p[1] >= E_N ? 0 : n;
    return p[0] == OP_INT || p[0] == OP_STR ? n : 0;
}
static int list_ok(const u8 *p)
{
    int k = 0, end = 2 + p[1], n;
    for (int q = 3; q < end; q += n, k++) {
        int neg = p[q] == OP_NEG;
        q += neg;
        if (q >= end || !(n = lit_ok(p + q, end - q)) || (neg && p[q] > OP_INT)) return 0;
    }
    return k && p[2] && !(k % p[2]);
}
FAST int fx_check(const u8 *c, int len, int nsheets)
{
    struct { u16 to, d; u8 kind, st; } op[FX_NEST];     /* IFs and IFERRORs begun: where they jump, the values below */
    int no_ = 0, d = 0, floor = 0, i = 0;
    fx_volatile = 0;
    if (len <= 0 || len > FX_CODE) return -EINVAL;
    while (i < len) {
        const u8 *p = c + i;
        int left = len - i, o = p[0], n;
        if ((o == OP_STR || o == OP_NAME || o == OP_LIST) && left < 2) return -EINVAL;
        if (o == OP_XFN && left < 3) return -EINVAL;
        if (o == OP_JNE && left < 4) return -EINVAL;
        n = fx_toklen(p);
        if (n > left) return -EINVAL;
        i += n;
        int in = 0, out = 1;
        switch (o) {
        case OP_NUM: case OP_INT: case OP_STR: case OP_BOOL: case OP_ERR: if (!lit_ok(p, left)) return -EINVAL; break;
        case OP_NAME: case OP_MISS: break;
        case OP_LIST: if (!list_ok(p)) return -EINVAL; break;
        case OP_LIFT:
            if (i >= len || !((c[i] >= OP_ADD && c[i] <= OP_PCT) || (c[i] == OP_FN && i + 1 < len && c[i + 1] > FN_IFNA))) return -EINVAL;
            continue;
        case OP_PAREN: case OP_NEG: case OP_PLUS: case OP_PCT: in = 1; break;
        case OP_AREA:
            if (gu32(p + 9) >= FX_ROWS || gu32(p + 9) < (gu32(p + 3) & 0xFFFFFF) ||
                (gu16(p + 7) & FXR_COL) < (gu16(p + 1) & FXR_COL)) return -EINVAL;
            /* fallthrough */
        case OP_REF: case OP_REFR: {
            unsigned r = gu32(p + 3), s = r >> 24;
            if ((r & 0xFFFFFF) >= FX_ROWS || (s != FXS_GONE && (int)s > nsheets)) return -EINVAL;
            break;
        }
        case OP_FN: {
            if (p[1] >= fx_nfn || p[2] < fx_fn[p[1]].min || p[2] > fx_fn[p[1]].max) return -EINVAL;
            in = p[2];
            fx_volatile |= fx_fn[p[1]].flags & FNF_VOL;
            if (p[1] <= FN_IFNA) {      /* it closes the jumps of its arguments */
                if (!no_) return -EINVAL;
                no_--;
                if (op[no_].kind != p[1] || op[no_].to != i || d - in + 1 != op[no_].d) return -EINVAL;
                if (p[1] == FN_IF && (op[no_].st != 1 || in != d - op[no_].d + 1)) return -EINVAL;
                floor = no_ ? op[no_ - 1].d + op[no_ - 1].st : 0;
            }
            break;
        }
        case OP_XFN: in = p[1]; break;
        case OP_JZ: case OP_JNE:
            if (d - 1 < floor || no_ == FX_NEST) return -EINVAL;
            if (o == OP_JNE && (p[1] < 1 || p[1] > 2)) return -EINVAL;
            op[no_].kind = (u8)(o == OP_JZ ? FN_IF : p[1] == 1 ? FN_IFERROR : FN_IFNA);
            op[no_].to = (u16)gu16(p + (o == OP_JZ ? 1 : 2));
            op[no_].d = (u16)d;
            op[no_].st = 0;
            floor = d;
            no_++;
            continue;
        case OP_JMP:
            if (!no_ || op[no_ - 1].kind != FN_IF || op[no_ - 1].st || op[no_ - 1].to != i || d != op[no_ - 1].d + 1) return -EINVAL;
            op[no_ - 1].st = 1;
            op[no_ - 1].to = (u16)gu16(p + 1);
            floor = d;
            continue;
        default:
            if (o < OP_ADD || o > OP_GE) return -EINVAL;
            in = 2;
        }
        if (o != OP_FN || p[1] > FN_IFNA) { if (d - in < floor) return -EINVAL; }
        d += out - in;
        if (d > FX_STACK - 4) return -EINVAL;
    }
    return d == 1 && !no_ ? 0 : -EINVAL;
}

/* ================================================================ references moved */
static int isref(int op) { return op == OP_REF || op == OP_REFR || op == OP_AREA; }
static void setcorner(u8 *p, int r, int c, int keep)    /* (keep: the sheet byte) */
{
    pu16(p, (gu16(p) & ~(unsigned)FXR_COL) | (unsigned)c);
    pu32(p + 2, (unsigned)r | (keep ? gu32(p + 2) & 0xFF000000u : 0));
}
static void gone(u8 *tok) { tok[3] = FXS_GONE; }
void fx_offset(u8 *code, int len, int dr, int dc)
{
    for (int i = 0; i < len; i += fx_toklen(code + i)) {
        u8 *t = code + i;
        if (!isref(t[0]) || t[3] == FXS_GONE) continue;
        int two = t[0] == OP_AREA, wholer = 0, wholec = 0, r[2], c[2], bad_ = 0;
        for (int k = 0; k <= two; k++) {
            u8 *p = t + 1 + 6 * k;
            r[k] = (int)(gu32(p + 2) & 0xFFFFFF);
            c[k] = (int)(gu16(p) & FXR_COL);
        }
        if (two) { wholer = !r[0] && r[1] == FX_ROWS - 1; wholec = !c[0] && c[1] == FX_COLS - 1; }
        for (int k = 0; k <= two; k++) {
            unsigned f = gu16(t + 1 + 6 * k);
            int nr = r[k], ncol = c[k];     /* (tested in registers: gcc 16.1's m68k reads r[k] by half and steps by 2) */
            if (!(f & FXR_RABS) && !wholer) nr += dr;
            if (!(f & FXR_CABS) && !wholec) ncol += dc;
            if (nr < 0 || nr >= FX_ROWS || ncol < 0 || ncol >= FX_COLS) bad_ = 1;
            r[k] = nr;
            c[k] = ncol;
        }
        if (bad_) { gone(t); continue; }
        if (two && (r[0] > r[1] || c[0] > c[1])) {      /* ($ and not: the corners passed each other) */
            unsigned f0 = gu16(t + 1), f1 = gu16(t + 7);
            if (r[0] > r[1]) { int x = r[0]; r[0] = r[1]; r[1] = x; unsigned a = f0 & FXR_RABS, b = f1 & FXR_RABS;
                               f0 = (f0 & ~(unsigned)FXR_RABS) | b; f1 = (f1 & ~(unsigned)FXR_RABS) | a; }
            if (c[0] > c[1]) { int x = c[0]; c[0] = c[1]; c[1] = x; unsigned a = f0 & FXR_CABS, b = f1 & FXR_CABS;
                               f0 = (f0 & ~(unsigned)FXR_CABS) | b; f1 = (f1 & ~(unsigned)FXR_CABS) | a; }
            pu16(t + 1, f0);
            pu16(t + 7, f1);
        }
        for (int k = 0; k <= two; k++) setcorner(t + 1 + 6 * k, r[k], c[k], !k);
    }
}
int fx_lines(u8 *code, int len, int own, int sh, int col, int at, int n)
{
    int ch = 0, max = col ? FX_COLS : FX_ROWS, k = n < 0 ? -n : n;
    for (int i = 0; i < len; i += fx_toklen(code + i)) {
        u8 *t = code + i;
        struct area a;
        if (!isref(t[0]) || !fx_area(t, own, &a) || a.sh != sh) continue;
        int x0 = col ? a.c0 : a.r0, x1 = col ? a.c1 : a.r1, y0 = x0, y1 = x1;
        if (t[0] == OP_AREA && !x0 && x1 == max - 1) continue;          /* (whole columns stay whole) */
        if (n > 0) {
            if (x0 >= at) y0 += n;
            if (x1 >= at) y1 += n;
            if (y0 >= max) { gone(t); ch = 1; continue; }
            if (y1 >= max) y1 = max - 1;
        } else {
            if (x0 >= at) y0 = x0 < at + k ? at : x0 - k;
            if (x1 >= at) y1 = x1 < at + k ? at - 1 : x1 - k;
            if (y1 < y0) { gone(t); ch = 1; continue; }
        }
        if (y0 == x0 && y1 == x1) continue;
        ch = 1;
        setcorner(t + 1, col ? a.r0 : y0, col ? y0 : a.c0, 1);
        if (t[0] == OP_AREA) setcorner(t + 7, col ? a.r1 : y1, col ? y1 : a.c1, 0);
    }
    return ch;
}
int fx_moved(u8 *code, int len, int own, const struct area *f, int sh, int dr, int dc)
{
    int ch = 0;
    for (int i = 0; i < len; i += fx_toklen(code + i)) {
        u8 *t = code + i;
        struct area a;
        if (!isref(t[0]) || !fx_area(t, own, &a) || a.sh != f->sh) continue;
        if (a.r0 < f->r0 || a.r1 > f->r1 || a.c0 < f->c0 || a.c1 > f->c1) continue;
        setcorner(t + 1, a.r0 + dr, a.c0 + dc, 1);
        if (t[0] == OP_AREA) setcorner(t + 7, a.r1 + dr, a.c1 + dc, 0);
        if (sh != f->sh) t[3] = (u8)(sh + 1);
        ch = 1;
    }
    return ch;
}
int fx_sheets(u8 *code, int len, int at, int n)
{
    int ch = 0;
    for (int i = 0; i < len; i += fx_toklen(code + i)) {
        u8 *t = code + i;
        if (!isref(t[0]) || t[3] == FXS_OWN || t[3] == FXS_GONE) continue;
        int s = t[3] - 1;
        if (n > 0 && s >= at) { t[3]++; ch = 1; }
        else if (n < 0 && s == at) { gone(t); ch = 1; }
        else if (n < 0 && s > at) { t[3]--; ch = 1; }
    }
    return ch;
}
