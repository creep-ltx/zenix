/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget's document on the PC (DESIGN D127, tools/budget-host-test.sh): lines on stdin (fields with tabs
 * between), answers on stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bgt.h"
#include "iff.h"
#include "bgtout.h"
#include "fx.h"
#include "print.h"
#include "zdoc.h"
#include "../display/lib/zpart.h"

/* the part that makes sheets, and the parts it loads, are in this program: the loader hands their entries out */
const unsigned long filesimp_n, filesimp_hash, pdfimp_n, pdfimp_hash;
char *const filesimp_tab[1], *const pdfimp_tab[1];
pdf_fn office_pdf_start(void);
file_fn office_files_start(void);
bgout_fn office_budget_start(void);
static int loads, unloads;
void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why)
{
    (void)imp; (void)why;
    loads++;
    return strstr(path, "/pdf") ? (void *)office_pdf_start : (void *)office_files_start;
}
void zpart_unload(void *entry) { (void)entry; unloads++; }

static struct budget *B;
static char *slurp(const char *p, unsigned *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    char *d = malloc((size_t)len + 1);
    *n = (unsigned)fread(d, 1, (size_t)len, f);
    d[*n] = 0;
    fclose(f);
    return d;
}
static void money(s64 a) { char t[40]; bg_money(a, B->decimals, '.', 0, t); fputs(t, stdout); }
static void dump(FILE *f)
{
    char t[40], d[12], buf[1024];
    FILE *o = f == stdout ? tmpfile() : f;
    fprintf(o, "head %d %c %s\n", B->decimals, B->point, B->currency);
    for (int i = 1; i < BG_N(B, BO_ACCT); i++) if (BG_ACCT(B)[i].used) { bg_money(BG_ACCT(B)[i].open, B->decimals, '.', 0, t); fprintf(o, "acct %d %s|%d|%s\n", i, BG_ACCT(B)[i].name, BG_ACCT(B)[i].kind, t); }
    for (int i = 1; i < BG_N(B, BO_CAT); i++) if (BG_CAT(B)[i].used) { bg_money(BG_CAT(B)[i].budget, B->decimals, '.', 0, t); fprintf(o, "cat %d %s|%d|%s", i, BG_CAT(B)[i].name, BG_CAT(B)[i].kind, t); if (BG_CAT(B)[i].of || BG_CAT(B)[i].open) fprintf(o, "|of %d open %d", BG_CAT(B)[i].of, BG_CAT(B)[i].open); fputc('\n', o); }
    for (int i = 0; i < BG_N(B, BO_BUD); i++) { bg_money(BG_BUD(B)[i].amt, B->decimals, '.', 0, t); fprintf(o, "bud %d %d %s\n", BG_BUD(B)[i].cat, BG_BUD(B)[i].ym, t); }
    for (int i = 0; i < BG_N(B, BO_TXN); i++) {
        const struct bg_txn *x = &BG_TXN(B)[i];
        bg_money(x->amt, B->decimals, '.', 0, t);
        bg_datetext(x->day, d);
        fprintf(o, "txn %s %s %d %d %d %d %s\n", d, t, x->cat, x->acct, x->to, x->flags, bg_note(B, x->note));
    }
    for (int i = 0; i < BG_N(B, BO_REC); i++) {
        const struct bg_rec *r = &BG_REC(B)[i];
        bg_money(r->amt, B->decimals, '.', 0, t);
        fprintf(o, "rec %d %d %u %s %d %d %d %d %d %s\n", r->start, r->end, r->n, t, r->cat, r->acct, r->to, r->unit, r->every, bg_note(B, r->note));
    }
    for (int i = 0; i < BG_N(B, BO_RULE); i++) fprintf(o, "rule %d %s\n", BG_RULE(B)[i].cat, BG_RULE(B)[i].text);
    for (int i = 0; i < BG_N(B, BO_BANK); i++) fprintf(o, "bank %08x %d\n", BG_BANK(B)[i].hash, BG_BANK(B)[i].acct);
    for (int i = 0; i < BG_N(B, BO_GOAL); i++) { bg_money(BG_GOAL(B)[i].want, B->decimals, '.', 0, t); fprintf(o, "goal %s|%s|%d|%d\n", BG_GOAL(B)[i].name, t, BG_GOAL(B)[i].by, BG_GOAL(B)[i].acct); }
    if (o == f) return;
    rewind(o);                          /* (on the output each line is marked: an answer may look like one) */
    while (fgets(buf, sizeof buf, o)) printf("=%s", buf);
    fclose(o);
}
static s64 amt(const char *s) { s64 v = 0; if (!bg_amount(s, (int)strlen(s), B ? B->decimals : 2, '.', &v, 0)) printf("bad amount %s\n", s); return v; }
static unsigned rnd_s = 1;
static unsigned rnd(void) { rnd_s = rnd_s * 1103515245u + 12345u; return rnd_s >> 8; }
/* a document used after it was read: everything walked, changed a little, written and read again */
static void use(struct budget *b)
{
    s64 tot[2], bal[BG_ACCTS], *c = malloc((size_t)(BG_N(b, BO_CAT) + 1) * sizeof *c);
    u8 *p;
    char *t;
    bg_sums(b, BG_DAY0, BG_DAY1, c, tot);
    bg_balances(b, BG_DAY1, bal);
    free(c);
    bg_begin(b, "x");
    bg_due(b, 46400);
    bg_apply_rules(b);
    if (BG_N(b, BO_CAT) > 1) { bg_cat_put(b, 1, 2); bg_cat_del(b, 1); bg_cat_del(b, 6); }
    for (int i = 1; i < BG_N(b, BO_CAT); i++) bg_budget(b, i, 2026 * 12);
    if (BG_N(b, BO_TXN)) { char k[BG_NAME]; bg_learn(b, 0, 2, k); bg_txn_del(b, BG_N(b, BO_TXN) - 1); }
    bg_end(b);
    bg_undo(b);
    bg_redo(b);
    bg_undo(b);
    int n = bg_export(b, 0, 0, ';', &t);
    if (n >= 0) free(t);
    n = bg_pack(b, &p);
    if (n < 0) return;
    struct budget *x = bg_unpack(p, (unsigned)n);
    if (!x) { printf("FAIL a document it wrote itself is not read: %s\n", bg_why); exit(1); }
    bg_free(x);
    free(p);
}
int main(void)
{
    static char line[70000];
    char *a[12];
    B = bg_new(0);
    while (fgets(line, sizeof line, stdin)) {
        int n = 0;
        line[strcspn(line, "\n")] = 0;
        for (char *p = line; n < 12; ) { a[n++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
        for (int i = n; i < 12; i++) a[i] = "";
        const char *c = a[0];
        if (!strcmp(c, "new")) { bg_free(B); B = bg_new(atoi(a[1])); }
        else if (!strcmp(c, "begin")) bg_begin(B, "step");
        else if (!strcmp(c, "end")) printf("end %d\n", bg_end(B));
        else if (!strcmp(c, "acct")) printf("acct %d\n", bg_acct_add(B, a[1], atoi(a[2]), amt(a[3])));
        else if (!strcmp(c, "acctset")) printf("acctset %d\n", bg_acct_set(B, atoi(a[1]), a[2], atoi(a[3]), amt(a[4])));
        else if (!strcmp(c, "acctdel")) printf("acctdel %d\n", bg_acct_del(B, atoi(a[1])));
        else if (!strcmp(c, "cat")) printf("cat %d\n", bg_cat_add(B, a[1], atoi(a[2]), amt(a[3])));
        else if (!strcmp(c, "catset")) printf("catset %d\n", bg_cat_set(B, atoi(a[1]), a[2], atoi(a[3]), amt(a[4])));
        else if (!strcmp(c, "catdel")) printf("catdel %d\n", bg_cat_del(B, atoi(a[1])));
        else if (!strcmp(c, "item")) printf("item %d\n", bg_cat_put(B, atoi(a[1]), atoi(a[2])));
        else if (!strcmp(c, "open")) BG_CAT(B)[atoi(a[1])].open = 1;
        else if (!strcmp(c, "total")) {         /* category day0 day1: with its items, how many */
            s64 tot[2], *s = calloc((size_t)BG_N(B, BO_CAT) + 1, sizeof *s);
            bg_sums(B, atoi(a[2]), atoi(a[3]), s, tot);
            printf("total "); money(bg_cat_total(B, s, atoi(a[1]))); printf(" %d\n", bg_cat_items(B, atoi(a[1])));
            free(s);
        }
        else if (!strcmp(c, "find")) printf("find %d %d\n", bg_cat_find(B, a[1], (int)strlen(a[1])), bg_acct_find(B, a[1], (int)strlen(a[1])));
        else if (!strcmp(c, "bud")) printf("bud %d\n", bg_bud_set(B, atoi(a[1]), atoi(a[2]), amt(a[3]), atoi(a[4])));
        else if (!strcmp(c, "budget")) { printf("budget "); money(bg_budget(B, atoi(a[1]), atoi(a[2]))); printf(" %d\n", bg_bud_own(B, atoi(a[1]), atoi(a[2]))); }
        else if (!strcmp(c, "txn") || !strcmp(c, "txnset")) {       /* [i] day amount cat acct to flags note */
            int s = c[3] != 0;
            struct bg_txn t = { atoi(a[1 + s]), amt(a[2 + s]), 0, (u16)atoi(a[3 + s]), (u8)atoi(a[4 + s]), (u8)atoi(a[5 + s]), (u8)atoi(a[6 + s]) };
            printf("%s %d\n", c, s ? bg_txn_set(B, atoi(a[1]), &t, a[8]) : bg_txn_add(B, &t, a[7]));
        }
        else if (!strcmp(c, "txndel")) printf("txndel %d\n", bg_txn_del(B, atoi(a[1])));
        else if (!strcmp(c, "rec")) {   /* start end unit every amount cat acct to note */
            struct bg_rec r = { atoi(a[1]), atoi(a[2]), 0, amt(a[5]), 0, (u16)atoi(a[6]), (u8)atoi(a[7]), (u8)atoi(a[8]), (u8)atoi(a[3]), (u8)atoi(a[4]) };
            printf("rec %d\n", bg_rec_add(B, &r, a[9]));
        }
        else if (!strcmp(c, "recdel")) printf("recdel %d\n", bg_rec_del(B, atoi(a[1])));
        else if (!strcmp(c, "occ")) { struct bg_rec r = { atoi(a[1]), 0, 0, 0, 0, 0, 0, 0, (u8)atoi(a[2]), (u8)atoi(a[3]) }; printf("occ %d\n", bg_occ(&r, (unsigned)atoi(a[4]))); }
        else if (!strcmp(c, "due")) printf("due %d\n", bg_due(B, atoi(a[1])));
        else if (!strcmp(c, "rule")) printf("rule %d\n", bg_rule_add(B, a[1], atoi(a[2])));
        else if (!strcmp(c, "ruledel")) printf("ruledel %d\n", bg_rule_del(B, atoi(a[1])));
        else if (!strcmp(c, "rulefor")) printf("rulefor %d\n", bg_rule_for(B, a[1]));
        else if (!strcmp(c, "key")) { char k[BG_NAME]; int r = bg_rule_key(a[1], k); printf("key %d %s\n", r, k); }
        else if (!strcmp(c, "learn")) { char k[BG_NAME]; int r = bg_learn(B, atoi(a[1]), atoi(a[2]), k); printf("learn %d %s\n", r, k); }
        else if (!strcmp(c, "apply")) printf("apply %d\n", bg_apply_rules(B));
        else if (!strcmp(c, "goal")) { struct bg_goal g; memset(&g, 0, sizeof g); snprintf(g.name, sizeof g.name, "%s", a[1]); g.want = amt(a[2]); g.by = atoi(a[3]); g.acct = (u8)atoi(a[4]); printf("goal %d\n", bg_goal_add(B, &g)); }
        else if (!strcmp(c, "undo")) { const char *w = bg_undo(B); printf("undo %s\n", w ? w : "-"); }
        else if (!strcmp(c, "redo")) { const char *w = bg_redo(B); printf("redo %s\n", w ? w : "-"); }
        else if (!strcmp(c, "changed")) printf("changed %d\n", bg_changed(B));
        else if (!strcmp(c, "sums")) {
            s64 tot[2], *s = calloc((size_t)BG_N(B, BO_CAT) + 1, sizeof *s);
            bg_sums(B, atoi(a[1]), atoi(a[2]), s, tot);
            printf("sums");
            for (int i = 0; i < BG_N(B, BO_CAT); i++) { putchar(' '); money(s[i]); }
            printf(" | "); money(tot[0]); putchar(' '); money(tot[1]); putchar('\n');
            free(s);
        }
        else if (!strcmp(c, "bal")) {
            s64 s[BG_ACCTS];
            bg_balances(B, atoi(a[1]), s);
            printf("bal");
            for (int i = 1; i < BG_N(B, BO_ACCT); i++) { putchar(' '); money(s[i]); }
            putchar('\n');
        }
        else if (!strcmp(c, "day")) { int y, m, d; bg_ymd(atoi(a[1]), &y, &m, &d); printf("day %d-%d-%d %d\n", y, m, d, bg_day(y, m, d)); }
        else if (!strcmp(c, "date")) { int d = 0, r = bg_date(a[1], (int)strlen(a[1]), atoi(a[2]), &d); char t[12] = "-"; if (r) bg_datetext(d, t); printf("date %s\n", t); }
        else if (!strcmp(c, "filedate")) { int d = 0, r = bg_filedate(a[1], (int)strlen(a[1]), atoi(a[2]), &d); char t[12] = "-"; if (r) bg_datetext(d, t); printf("filedate %s\n", t); }
        else if (!strcmp(c, "amount")) {        /* text decimals point */
            s64 v = 0;
            int sg = 0, r = bg_amount(a[1], (int)strlen(a[1]), atoi(a[2]), a[3][0], &v, &sg);
            char t[40];
            bg_money(v, atoi(a[2]), '.', 0, t);
            printf("amount %s %d\n", r ? t : "-", sg);
        }
        else if (!strcmp(c, "money")) { char t[40]; bg_money(atoll(a[1]), atoi(a[2]), a[3][0], atoi(a[4]), t); printf("money %s\n", t); }
        else if (!strcmp(c, "has")) printf("has %d\n", bg_has(a[1], a[2]));
        else if (!strcmp(c, "import")) {        /* file acct def */
            unsigned len;
            char *d = slurp(a[1], &len);
            struct bg_imp r;
            if (!d) { printf("import no file\n"); continue; }
            bg_begin(B, "Import");
            int e = bg_import(B, d, len, atoi(a[2]), atoi(a[3]), &r);
            bg_end(B);
            char t1[12], t2[12];
            bg_datetext(r.first, t1);
            bg_datetext(r.last, t2);
            if (e) printf("import %d %s\n", e, r.why);
            else printf("import 0 rows %d added %d dup %d bad %d ruled %d acct %d %s %s\n", r.rows, r.added, r.dup, r.bad, r.ruled, r.acct, r.added ? t1 : "-", r.added ? t2 : "-");
            free(d);
        }
        else if (!strcmp(c, "export")) {
            char *t;
            int len = bg_export(B, 0, 0, a[2][0] ? a[2][0] : ';', &t);
            FILE *f = fopen(a[1], "wb");
            fwrite(t, 1, (size_t)len, f);
            fclose(f);
            free(t);
            printf("export %d\n", len);
        }
        else if (!strcmp(c, "save")) {
            u8 *p;
            int len = bg_pack(B, &p);
            int r = len < 0 ? len : iff_save(a[1], p, (unsigned)len);
            if (len >= 0) free(p);
            printf("save %d\n", r);
            if (!r) B->saved = B->state;
        }
        else if (!strcmp(c, "load")) {
            unsigned len;
            char *d = slurp(a[1], &len);
            struct budget *b = d ? bg_unpack((u8 *)d, len) : 0;
            free(d);
            if (b) { bg_free(B); B = b; printf("load 0\n"); }
            else printf("load -1 %s\n", bg_why);
        }
        else if (!strcmp(c, "report")) {        /* file kind year month today */
            struct bgjob j;
            memset(&j, 0, sizeof j);
            j.b = B;
            j.path = a[1];
            j.kind = atoi(a[2]);
            j.year = atoi(a[3]);
            j.month = atoi(a[4]);
            j.today = atoi(a[5]);
            int r = office_budget_start()(&j);
            printf("report %d %d %s|%d\n", r, j.pages, j.why, loads - unloads);
        }
        else if (!strcmp(c, "dump")) { FILE *f = a[1][0] ? fopen(a[1], "w") : stdout; dump(f); if (f != stdout) fclose(f); else puts("."); }
        else if (!strcmp(c, "count")) printf("count %d %d %d %d %d\n", BG_N(B, BO_TXN), BG_N(B, BO_ACCT), BG_N(B, BO_CAT), BG_N(B, BO_REC), BG_N(B, BO_RULE));
        else if (!strcmp(c, "cut")) {   /* file: every beginning of it read */
            unsigned len;
            char *d = slurp(a[1], &len);
            int ok = 0;
            for (unsigned k = 0; k < len; k++) {
                u8 *q = malloc(k ? k : 1);      /* (its own piece: a read past it is seen) */
                memcpy(q, d, k);
                struct budget *b = bg_unpack(q, k);
                if (b) { ok++; use(b); bg_free(b); }
                free(q);
            }
            printf("cut %u %d\n", len, ok);
            free(d);
        }
        else if (!strcmp(c, "fuzz") || !strcmp(c, "fuzzcsv")) {     /* file copies seed: damaged copies read */
            unsigned len;
            char *d = slurp(a[1], &len);
            int ok = 0, csv = c[4] != 0;
            rnd_s = (unsigned)atoi(a[3]);
            for (int k = 0; k < atoi(a[2]); k++) {
                unsigned m = len;
                if (rnd() % 4 == 0) m = rnd() % (len + 1);
                char *q = malloc(m + 1);
                memcpy(q, d, m);
                for (int j = (int)(rnd() % 6) + 1; j > 0 && m; j--) {
                    unsigned at = rnd() % m;
                    switch (rnd() % 5) {
                    case 0: q[at] = (char)rnd(); break;
                    case 1: q[at] ^= (char)(1 << rnd() % 8); break;
                    case 2: q[at] = (char)(rnd() % 3 ? 0xFF : 0); break;
                    case 3: if (at + 4 <= m) memset(q + at, (int)(rnd() % 2 ? 0xFF : 0x7F), 4); break;
                    default: { unsigned from = rnd() % m, l = rnd() % 16; if (from + l <= m && at + l <= m) memmove(q + at, q + from, l); }
                    }
                }
                if (csv) {
                    struct budget *b = bg_new(1);
                    struct bg_imp r;
                    bg_begin(b, "i");
                    if (!bg_import(b, q, m, 0, 1, &r)) ok++;
                    bg_end(b);
                    use(b);
                    bg_free(b);
                } else {
                    char *z = malloc(m ? m : 1);
                    memcpy(z, q, m);
                    struct budget *b = bg_unpack((u8 *)z, m);
                    if (b) { ok++; use(b); bg_free(b); }
                    free(z);
                }
                free(q);
            }
            printf("%s %d\n", c, ok);
            free(d);
        }
        else if (c[0]) printf("? %s\n", c);
        fflush(stdout);
    }
    bg_free(B);
    return 0;
}
