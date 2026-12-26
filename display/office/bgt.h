/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget's document (DESIGN D127 6.2, docs/d127-office.md 17-18): a household's accounts, categories,
 * transactions, budgets, recurring items and the rules that give a bank's lines a category. Everything in memory,
 * amounts as whole numbers of the smallest unit (öre), dates as days in Sheet's count (1900 system).
 *   bgt.c      the document, undo, the sums, recurring items, rules, typed amounts and dates, the file (FORM ZBGT)
 *   bgtcsv.c   a bank's statement read (CSV), the transactions written as CSV
 * No kit, no formula engine: built on the PC too (tools/budget-host-test.sh). Nothing calls itself. */
#pragma once
#include "libz.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef long long s64;

#define BG_ACCTS 64                     /* accounts: numbers 1-63 (0: none) */
#define BG_CATS 512                     /* categories: numbers 1-511 (0: none) */
#define BG_NAME 40                      /* a name's bytes with its NUL */
#define BG_NOTE 200                     /* a note's longest text, bytes */
#define BG_TXNS 1000000
#define BG_AMAX 1000000000000000LL      /* an amount is smaller than this either way */
#define BG_DAY0 367                     /* 1901-01-01 .. 9999-12-31: the days a document may hold */
#define BG_DAY1 2958465
#define BG_DUE 60                       /* a recurring item enters at most this many at once */

enum { BA_BANK, BA_CASH, BA_SAVINGS, BA_CARD, BA_N };   /* an account's kind (a file's numbers: frozen) */
enum { BC_EXPENSE, BC_INCOME };
enum { BU_WEEK = 1, BU_MONTH, BU_YEAR };
#define BT_BANK 1                       /* a transaction read from a bank's file */
#define BT_AUTO 2                       /* entered by a recurring item */
#define BT_PART 4                       /* one more part of the payment in the line before it (a split) */
#define BT_TMP 128                      /* (while a file is read; never kept) */
extern const char *const bg_kind[BA_N];

struct bg_acct { char name[BG_NAME]; u8 used, kind; s64 open; };
struct bg_cat { char name[BG_NAME]; u8 used, kind; u16 of; u8 open; s64 budget; };   /* budget: a month's (0: none); of: the
                                         * category this one is an item of (0: none; one level); open: its items are shown */
struct bg_bud { u16 cat, ym; s64 amt; };                /* one month's own budget; ym: year * 12 + month - 1 */
struct bg_txn { int day; s64 amt; unsigned note; u16 cat; u8 acct, to, flags; };       /* to: a transfer's other account
                                         * (amt leaves acct when negative and arrives there) */
struct bg_rec { int start, end; unsigned n; s64 amt; unsigned note; u16 cat; u8 acct, to, unit, every; };  /* n: how
                                         * many were entered; end 0: for ever */
struct bg_rule { char text[BG_NAME]; u16 cat; };
struct bg_bank { unsigned hash; u8 acct; };             /* a bank's file, by its headings: where it goes */
struct bg_goal { char name[BG_NAME]; s64 want; int by; u8 acct; };      /* a savings goal: want on acct (by a day, 0 none) */
enum { BO_TXN, BO_ACCT, BO_CAT, BO_BUD, BO_REC, BO_RULE, BO_BANK, BO_GOAL, BO_N };
struct bg_arr { void *p; int n, cap; };

struct bg_op;
struct bg_step;
struct budget {
    struct bg_arr a[BO_N];              /* accounts and categories: [0] is nobody, a number never moves */
    char *notes;                        /* the notes' texts, one after the other; [0] is "" */
    unsigned nnotes, cnotes;
    u8 decimals;                        /* an amount's digits after the point (0-3) */
    char point;                         /* '.' or ',' as amounts are shown and written */
    char currency[8];
    unsigned gen;                       /* counts every change: who keeps sums asks again */
    /* undo */
    struct bg_op *op; unsigned nop, cop;
    u8 *blob; unsigned nblob, cblob;
    struct bg_step *step; int nstep, tstep, cstep;      /* done; with the ones undone */
    int in;                             /* inside a step */
    unsigned serial, state, saved;      /* the last step done; as the file has it */
    int err;                            /* -ENOMEM inside a step: said at its end */
};
#define BG_TXN(b) ((struct bg_txn *)(b)->a[BO_TXN].p)
#define BG_ACCT(b) ((struct bg_acct *)(b)->a[BO_ACCT].p)
#define BG_CAT(b) ((struct bg_cat *)(b)->a[BO_CAT].p)
#define BG_BUD(b) ((struct bg_bud *)(b)->a[BO_BUD].p)
#define BG_REC(b) ((struct bg_rec *)(b)->a[BO_REC].p)
#define BG_RULE(b) ((struct bg_rule *)(b)->a[BO_RULE].p)
#define BG_BANK(b) ((struct bg_bank *)(b)->a[BO_BANK].p)
#define BG_GOAL(b) ((struct bg_goal *)(b)->a[BO_GOAL].p)
#define BG_N(b, o) ((b)->a[o].n)
static inline const char *bg_note(const struct budget *b, unsigned at) { return b->notes + (at < b->nnotes ? at : 0); }
static inline int bg_acct_ok(const struct budget *b, int id) { return id > 0 && id < BG_N(b, BO_ACCT) && BG_ACCT(b)[id].used; }
static inline int bg_cat_ok(const struct budget *b, int id) { return id > 0 && id < BG_N(b, BO_CAT) && BG_CAT(b)[id].used; }

struct budget *bg_new(int usual);       /* usual: with the accounts and categories of a household; 0: no memory */
void bg_free(struct budget *b);
/* a step that is undone whole: every change between the two */
void bg_begin(struct budget *b, const char *what);
int bg_end(struct budget *b);           /* 0, -ENOMEM (what was done stays; the steps before it are forgotten) */
const char *bg_undo(struct budget *b);  /* -> what was undone (0: nothing left) */
const char *bg_redo(struct budget *b);
static inline int bg_changed(const struct budget *b) { return b->state != b->saved; }

/* -> the number, -ENOSPC (no room), -EEXIST (the name is another's), -EINVAL (no name) */
int bg_acct_add(struct budget *b, const char *name, int kind, s64 open);
int bg_acct_set(struct budget *b, int id, const char *name, int kind, s64 open);
int bg_acct_del(struct budget *b, int id);      /* -EBUSY: transactions or recurring items are on it */
int bg_acct_find(const struct budget *b, const char *name, int n);     /* by its name, or the one name beginning so: 0 none */
int bg_cat_add(struct budget *b, const char *name, int kind, s64 budget);
int bg_cat_set(struct budget *b, int id, const char *name, int kind, s64 budget);
int bg_cat_del(struct budget *b, int id);       /* its transactions and recurring items have none after; its rules go */
int bg_cat_find(const struct budget *b, const char *name, int n);      /* (an item as CATEGORY/ITEM too) */
int bg_cat_may(const struct budget *b, int id, int of);         /* id (0: a new one) may be an item of `of` -> 0, -errno */
int bg_cat_put(struct budget *b, int id, int of);       /* an item of `of` from now on, of its kind; 0: a category of its own */
int bg_cat_items(const struct budget *b, int id);       /* how many items it has */
s64 bg_cat_total(const struct budget *b, const s64 *sums, int id);     /* bg_sums' sum of a category with its items' */
int bg_bud_set(struct budget *b, int cat, int ym, s64 amt, int on);     /* a month's own budget; on 0: the usual one again */
s64 bg_budget(const struct budget *b, int cat, int ym);         /* its own, else its items' together */
s64 bg_bud_typed(const struct budget *b, int cat, int ym);      /* its own alone (0: none) */
int bg_bud_own(const struct budget *b, int cat, int ym);        /* the month has its own */
/* t->note is not read: the note's text is given (0: "") -> where it is now (the lines are kept by their days), -errno */
int bg_txn_add(struct budget *b, const struct bg_txn *t, const char *note);
int bg_txn_set(struct budget *b, int i, const struct bg_txn *t, const char *note);
int bg_txn_del(struct budget *b, int i);
int bg_first(const struct budget *b, int day);  /* the first line on or after a day */
int bg_rec_add(struct budget *b, const struct bg_rec *r, const char *note);
int bg_rec_set(struct budget *b, int i, const struct bg_rec *r, const char *note);
int bg_rec_del(struct budget *b, int i);
int bg_occ(const struct bg_rec *r, unsigned k); /* the day of its k-th time (0 the first); 0: never */
int bg_due(struct budget *b, int today);        /* what is due entered -> how many */
int bg_rule_add(struct budget *b, const char *text, int cat);   /* (a text there already: its category changed) */
int bg_rule_set(struct budget *b, int i, const char *text, int cat);
int bg_rule_del(struct budget *b, int i);
int bg_rule_for(const struct budget *b, const char *note);      /* -> the category, 0 */
int bg_rule_key(const char *note, char key[BG_NAME]);   /* the words a rule is made of -> their length (0: none) */
/* line i gets a category by hand: when it came from a bank, its note's words are a rule from now on and the bank's
 * other lines without a category that have them get it too -> how many others; key: the rule's text ("": none) */
int bg_learn(struct budget *b, int i, int cat, char key[BG_NAME]);
int bg_apply_rules(struct budget *b);           /* every line without a category -> how many got one */
int bg_goal_add(struct budget *b, const struct bg_goal *g);
int bg_goal_set(struct budget *b, int i, const struct bg_goal *g);
int bg_goal_del(struct budget *b, int i);

/* the sums of the days day0 .. day1 by category (BG_N(b, BO_CAT) of them; [0]: without one), transfers left out;
 * tot[0] what came in, tot[1] what went out (both as they are: out is negative) */
void bg_sums(const struct budget *b, int day0, int day1, s64 *cat, s64 tot[2]);
void bg_balances(const struct budget *b, int upto, s64 *acct);  /* each account at the end of a day (BG_ACCTS) */

/* ---- days, amounts, text ---- */
int bg_day(int y, int m, int d);        /* months and days past their end count on */
void bg_ymd(int day, int *y, int *m, int *d);
int bg_mdays(int y, int m);
static inline int bg_ym(int day) { int y, m, d; bg_ymd(day, &y, &m, &d); return y * 12 + m - 1; }
int bg_datetext(int day, char o[12]);   /* 2026-12-24 -> 10 */
/* a typed day: 2026-12-24, 20261224, 261224, 24/12, 24.12.2026, 24 (of today's month), "" (today) -> 1 */
int bg_date(const char *s, int n, int today, int *day);
/* a file's day in the order `order` (0 year first, 1 day first, 2 month first) -> 1 */
int bg_dateparts(const char *s, int n, int v[3], int len[3], char *sep);       /* (bgtcsv.c's) up to three numbers with one sign between */
void bg_bank_put(struct budget *b, int i, const struct bg_bank *k);
int bg_filedate(const char *s, int n, int order, int *day);
/* an amount's text: spaces, a currency's name, a minus of any kind; point: the decimal sign when one sign alone
 * could be either -> 1, 0 not an amount. *sign: 1 it had a plus, -1 a minus, 0 none */
int bg_amount(const char *s, int n, int decimals, char point, s64 *out, int *sign);
int bg_money(s64 a, int decimals, char point, int thousands, char o[40]);       /* "-1 234,50" -> its length */
int bg_fold(const u8 *s, int *step);    /* a character without its case (ASCII and Latin-1's letters); *step its bytes */
int bg_has(const char *text, const char *what);         /* text has what in it, without case */
unsigned bg_put_note(struct budget *b, const char *s);  /* (the file readers') -> where, 0: "" or no memory (b->err) */

/* ---- the file (FORM ZBGT) ---- */
int bg_pack(const struct budget *b, u8 **out);  /* malloc's -> its length, -ENOMEM */
struct budget *bg_unpack(const u8 *p, unsigned n);      /* 0: bg_why */
extern const char *bg_why;

/* ---- CSV (bgtcsv.c) ---- */
struct bg_imp {
    int rows, added, dup, bad, ruled;   /* lines with a day and an amount; new; there already; not understood; given a category */
    int acct;                           /* where they went */
    int first, last;                    /* the days they span */
    char why[120];                      /* refused: why */
};
/* a bank's statement (the bytes are changed). acct: where to (0: where this bank's files went before, else def)
 * -> 0, -EINVAL (r->why), -ENOMEM. One step for the caller's bg_begin */
int bg_import(struct budget *b, char *p, unsigned n, int acct, int def, struct bg_imp *r);
/* the lines idx[0..n) (idx 0: all) -> the text's length (malloc's), -ENOMEM */
int bg_export(const struct budget *b, const int *idx, int n, char sep, char **out);
