/* SPDX-License-Identifier: GPL-2.0-only */
/* The office core on the PC (DESIGN D127, tools/office-host-test.sh): lines on stdin, answers on stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../display/lib/zdec.h"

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
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "dec")) return run_dec();
    return 2;
}
