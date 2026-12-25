/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calc's numbers and expressions (DESIGN D71 4.1; docs/d71-zenith-tools.md): decimal numbers of 18 digits and
 * a power of ten (0.1 + 0.2 is 0.3; display/lib/zdec.c, shared with the office programs since D127), and the programmer's 64-bit integers cut to a word; one parser for both. No
 * library: built for Zenix and, by tools/ztools-host-test.sh, on the PC against Python's decimal. */
#pragma once
#include "../lib/zdec.h"
typedef unsigned long long cu64;
typedef long long cs64;

enum { CE_OK, CE_SYNTAX, CE_DIV0, CE_RANGE, CE_DOMAIN, CE_EMPTY, CE_DEPTH };    /* (DEC_*'s numbers) */
#define CALC_DEPTH 10                   /* brackets and powers inside each other, at most */
#define CALC_SIGNS 16                   /* signs in a row in front of a value, at most */
extern const char *const calc_why[];    /* the errors' words, by CE_* */

/* the programmer's mode: the word (8, 16, 32, 64 bits), signed or not, the input base (2, 8, 10, 16) */
struct calc_mode { int prog, bits, sign, base; };
struct calc_val { struct dec d; cu64 i; };

/* the expression -> CE_*; the value in *v (prog: v->i cut to the word) */
int calc_eval(const char *s, const struct calc_mode *m, struct calc_val *v);
/* a decimal as text (16 significant digits, then E notation) into o (at least 40 bytes) */
void dec_format(const struct dec *d, char *o);
/* an integer of the mode as text in base b (2, 8, 10, 16; 10 signed when the mode is) into o (at least 72 bytes) */
void int_format(cu64 v, const struct calc_mode *m, int b, char *o);
cu64 int_cut(cu64 v, const struct calc_mode *m);    /* cut to the word (sign-extended when signed) */
