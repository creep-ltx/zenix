/* SPDX-License-Identifier: GPL-2.0-only */
/* Inside the part `functions` (docs/d127-office.md 24): sums of decimals written as such, `ad(a, mu(b, c))`. A value is a V,
 * a pointer: to a number of the caller's, or to one of a ring of 256 that hold what the operations answer (numbers handed
 * over whole, twelve bytes for each argument, made the part twice as large). So:
 *   - 256 operations later an answer is written over. A function that counts in a loop says LOOP before it: what was
 *     answered until then is kept, the ring goes on behind it. It gives its answer by END, which opens the ring again
 *   - in a loop, what every round does not make anew is a struct dec of its own
 * An operation that fails is remembered (fxm_bad: the first one's DEC_*); GIVE makes it the function's error. */
#pragma once
#include "fxin.h"

typedef const struct dec *V;
#undef FN
#define FN(name) void name(struct fxctx *x, struct val *a, int n, struct val *out)
extern int fxm_bad;
#define LOOP int base_ = fxm_loop()
#define LOCK ((void)fxm_loop())          /* (LOOP in a function of the table: it ends by GIVE) */
#define END(v) return fxm_end(base_, v)
#define GIVE(v) do { fxm_give(out, v); return; } while (0)
#define K(m, e) ({ static const struct dec k_ = { m, e, 0, 0 }; &k_; })
#define D(k) ((V)&a[k].d)
/* argument k, or dflt when it is not given: a V v */
#define OPD(k, v, dflt) V v = dflt; if (n > (k) && a[k].t != VT_MISS) { NUM(k); v = &a[k].d; }
int fxm_loop(void);
V fxm_end(int base, V v);
void fxm_give(struct val *out, V v);
V N(int i);
V ad(V a, V b);
V su(V a, V b);
V mu(V a, V b);
V dv(V a, V b);
V pw(V a, V b);
V sq(V a);                              /* its square root */
V xp(V a);
V lg(V a);
V ng(V a);
V ab(V a);
V fl(V a);                              /* down to a whole number (0.99...9 of 18 nines is 1) */
V rd(V a, int places, int mode);        /* dec_round, after such nines */
V half(V a);
int lt(V a, V b);
int same(V a, V b);
static inline int sg(V a) { return a->m ? (a->neg ? -1 : 1) : 0; }
extern const struct dec fxm_one;
#define ONE (&fxm_one)
/* the number r near guess, above -1, with f(r) 0 -> 1 */
int fxm_solve(V (*f)(const void *c, V r), const void *c, V guess, struct dec *r);
/* two areas of one size: the places where both have numbers, in the formula's memory -> how many, -E_* */
int fxm_pairs(struct fxctx *x, struct val *a, struct dec **p, struct dec **q);
V fxm_bell(V z);                        /* e^(-z*z/2) / sqrt(2 pi) */
V fxm_mid(V z);                         /* the normal curve's area from 0 to z >= 0 */
V fxm_tail(V z);                        /* and beyond z >= 0 */
#define F(name, min, max, flags, fn) FN(fn);
#include "fxmore.def"
#undef F
