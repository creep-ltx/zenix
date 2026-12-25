/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-edit's text and syntax on the PC (tools/edit-host-test.sh, docs/d70-zenith.md 30): buf.c's gap buffer and
 * line table against a plain model through thousands of random edits, undo to the start and redo to the end, a
 * large text's lines; syn.c's colours for known lines of each shipped language. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../display/edit/edit.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

char *zslurp(const char *path, unsigned max, unsigned *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char *b = malloc(max + 1);
    size_t n = fread(b, 1, max, f);
    fclose(f);
    b[n] = 0;
    if (len) *len = (unsigned)n;
    return b;
}
static char *model;
static unsigned mlen;
static unsigned seed = 12345;
static unsigned rnd(unsigned n) { seed = seed * 1103515245 + 12345; return (seed >> 8) % (n ? n : 1); }
static int same(struct ebuf *b, const char *what)
{
    unsigned n = eb_len(b);
    if (n != mlen) { printf("FAIL %s: length %u, the model %u\n", what, n, mlen); fails++; return 0; }
    char *t = malloc(n + 1);
    eb_copy(b, 0, n, t);
    int ok = !memcmp(t, model, n);
    unsigned lines = 1;
    for (unsigned i = 0; i < n; i++) lines += model[i] == '\n';
    if (ok && eb_lines(b) != lines) ok = 0;
    for (unsigned l = 0, p = 0; ok && l < lines; l++) {     /* every line's start and end, and line_of */
        if (eb_start(b, l) != p) { ok = 0; break; }
        unsigned e = p;
        while (e < n && model[e] != '\n') e++;
        if (eb_end(b, l) != e || eb_line(b, p) != l || eb_line(b, e) != l) { ok = 0; break; }
        p = e + 1;
    }
    free(t);
    if (!ok) { printf("FAIL %s: the text or its lines differ from the model\n", what); fails++; }
    return ok;
}
static void minsert(unsigned p, const char *s, unsigned n)
{
    model = realloc(model, mlen + n + 1);
    memmove(model + p + n, model + p, mlen - p);
    memcpy(model + p, s, n);
    mlen += n;
}
static void mdelete(unsigned p, unsigned n)
{
    memmove(model + p, model + p + n, mlen - p - n);
    mlen -= n;
}
static void t_buf(void)
{
    struct ebuf b;
    const char *start = "first line\nsecond\n\nfourth with more\nlast";
    char *t = malloc(4096);
    strcpy(t, start);
    eb_take(&b, t, (unsigned)strlen(start), 4096, 0);
    model = malloc(64);
    mlen = (unsigned)strlen(start);
    memcpy(model, start, mlen);
    same(&b, "taken");
    char *orig = malloc(mlen + 1);
    memcpy(orig, model, mlen);
    unsigned olen = mlen;
    char **hist = calloc(4001, sizeof *hist);
    unsigned *hlen = calloc(4001, sizeof *hlen);
    hist[0] = malloc(mlen + 1); memcpy(hist[0], model, mlen); hlen[0] = mlen;
    int steps = 0;
    for (int i = 0; i < 4000; i++) {
        unsigned n = eb_len(&b);
        if (rnd(3) || !n) {
            char s[24];
            unsigned k = 1 + rnd(rnd(4) ? 2 : 20);
            for (unsigned j = 0; j < k; j++) s[j] = rnd(5) ? (char)('a' + rnd(26)) : '\n';
            unsigned p = rnd(n + 1);
            eb_insert(&b, p, s, k, p, 0);   /* (not typed: one step each, so undo walks the history) */
            minsert(p, s, k);
        } else {
            unsigned p = rnd(n), k = 1 + rnd(n - p < 30 ? n - p : 30);
            eb_delete(&b, p, k, p);
            mdelete(p, k);
        }
        steps++;
        hist[steps] = malloc(mlen + 1); memcpy(hist[steps], model, mlen); hlen[steps] = mlen;
        if (i % 97 == 0 && !same(&b, "random edits")) break;
    }
    same(&b, "after 4,000 edits");
    unsigned cur;
    int ok = 1;
    for (int s = steps; s > 0 && ok; s--) {      /* undo, step by step, against the history */
        ok = eb_undo(&b, &cur);
        free(model); model = malloc(hlen[s - 1] + 1); memcpy(model, hist[s - 1], hlen[s - 1]); mlen = hlen[s - 1];
        if (s % 211 == 0 || s == 1) ok = ok && same(&b, "undo");
    }
    CHECK(ok && eb_len(&b) == olen, "undo of 4,000 edits back to the start");
    CHECK(!eb_undo(&b, &cur), "nothing more to undo");
    for (int s = 1; s <= steps && ok; s++) {
        ok = eb_redo(&b, &cur);
        free(model); model = malloc(hlen[s] + 1); memcpy(model, hist[s], hlen[s]); mlen = hlen[s];
        if (s % 211 == 0 || s == steps) ok = ok && same(&b, "redo");
    }
    CHECK(ok, "redo of 4,000 edits to the end");
    CHECK(!eb_redo(&b, &cur), "nothing more to redo");
    /* typed letters: one step */
    eb_insert(&b, 0, "a", 1, 0, 1);
    eb_insert(&b, 1, "b", 1, 1, 1);
    eb_insert(&b, 2, "c", 1, 2, 1);
    unsigned before = eb_len(&b);
    eb_undo(&b, &cur);
    CHECK(eb_len(&b) == before - 3 && cur == 0, "three typed letters undone as one step");
    /* a joined step (a replace): undone together */
    eb_delete(&b, 0, 2, 0);
    eb_join(&b);
    eb_insert(&b, 0, "XYZ", 3, 0, 0);
    eb_undo(&b, &cur);
    before = eb_len(&b);
    eb_redo(&b, &cur);
    CHECK(eb_len(&b) == before + 1, "a replace's two halves undone and redone together");
    for (int s = 0; s <= steps; s++) free(hist[s]);
    free(hist); free(hlen); free(orig);
    eb_free(&b);
    /* a large text: 2 MB, 60,000 lines; an edit in the middle; line_of at both ends */
    unsigned big = 2u << 20, nl = 0;
    char *g = malloc(big + 65536);
    for (unsigned i = 0; i < big; i++) { g[i] = i % 35 == 34 ? '\n' : (char)('a' + i % 26); nl += g[i] == '\n'; }
    int fl = -1;
    eb_take(&b, g, big, big + 65536, &fl);
    CHECK(fl == 0, "2 MB of ASCII: nothing to decode (%d)", fl);
    CHECK(eb_lines(&b) == nl + 1, "2 MB: %u lines (%u)", eb_lines(&b), nl + 1);
    unsigned mid = eb_start(&b, nl / 2);
    eb_insert(&b, mid, "new\nline\n", 9, mid, 0);
    CHECK(eb_lines(&b) == nl + 3 && eb_start(&b, nl / 2 + 2) == mid + 9 && eb_line(&b, eb_len(&b)) == nl + 2,
          "2 MB: an insert in the middle keeps every line's start");
    eb_free(&b);
    free(model);
}
/* syntax: the style of each byte of a line, as a string of digits */
static void sy(const char *path, const char *first, const char *line, const char *want, int *state)
{
    struct syn *y = syn_for(path, first, (int)strlen(first));
    int n = (int)strlen(line);
    unsigned char st[256];
    char got[257];
    int s = syn_line(y, line, n, state ? *state : 0, st);
    if (state) *state = s;
    for (int i = 0; i < n; i++) got[i] = (char)('0' + st[i]);
    got[n] = 0;
    CHECK(!strcmp(got, want), "%s (%s): \"%s\"\n      got  %s\n      want %s", path, syn_name(y), line, got, want);
    syn_free(y);
}
static void t_syn(void)
{
    /* 0 text 1 keyword 2 type 3 comment 4 string 5 number 6 preproc 7 special 8 add 9 delete */
    sy("/x/a.c", "", "int x = 42; /* hi */", "22200000550033333333", 0);
    sy("/x/a.c", "", "#include <stdio.h>", "666666666666666666", 0);
    sy("/x/a.c", "", "return \"a\\\"b\"; // c", "1111110444444003333", 0);
    int st = 0;
    sy("/x/a.c", "", "a /* open", "003333333", &st);
    CHECK(st == 1, "a C comment over lines: the state after it (%d)", st);
    sy("/x/a.c", "", "still */ if", "33333333011", &st);
    sy("/x/Makefile", "", "all: x.o", "77700000", 0);
    sy("/x/run", "#!/bin/sh", "if [ $x ]; then # c", "1100000000011110333", 0);
    sy("/x/a.s", "", "loop: move.l d0,(a1) ; c", "777700111111077007700333", 0);
    sy("/x/a.py", "", "def f(): return None", "11100000011111107777", 0);
    sy("/x/a.lua", "", "local x = nil -- c", "111110000077703333", 0);
    sy("/x/a.diff", "", "+added", "888888", 0);
    sy("/x/a.diff", "", "-gone", "99999", 0);
    sy("/x/README.md", "", "# Title", "7777777", 0);
    sy("/etc/screen", "", "desktop-card 800x600x16 # c", "111111111111055555555550333", 0);
    sy("/x/notes.txt", "", "plain text", "0000000000", 0);
    /* a user's rule file whose title is longer than its 24 bytes (audit 2026-12-24, the userland-14 trap: the sum of
     * snprintf's results ran past the field and the next word was written far behind it): cut, nothing past it */
    const char *h = getenv("HOME");
    char p[300];
    snprintf(p, sizeof p, "%s/.config", h); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.config/zenith-edit", h); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.config/zenith-edit/syntax", h); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.config/zenith-edit/syntax/index", h);
    FILE *f = fopen(p, "w");
    if (f) { fputs("long .long\n", f); fclose(f); }
    snprintf(p, sizeof p, "%s/.config/zenith-edit/syntax/long", h);
    f = fopen(p, "w");
    if (f) {
        fputs("title A title of many words that is much longer than the field it is kept in", f);
        for (int i = 0; i < 40; i++) fputs(" and-another-long-word-after-it", f);
        fputs("\nkeywords if\n", f);
        fclose(f);
    }
    struct syn *y = syn_for("/x/a.long", "", 0);
    CHECK(y && !strncmp(syn_title(y), "A title of many words", 21) && strlen(syn_title(y)) < 24, "a title longer than its field: cut (\"%s\")",
          y ? syn_title(y) : "no rules");
    syn_free(y);
    sy("/x/a.long", "", "if x", "1100", 0);
    remove(p);
    snprintf(p, sizeof p, "%s/.config/zenith-edit/syntax/index", h);
    remove(p);
}
int main(void)
{
    t_buf();
    t_syn();
    printf("edit-host-test: %s (%d failed)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
