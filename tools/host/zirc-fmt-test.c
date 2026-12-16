/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-irc's text runs (DESIGN D77 8, display/zirc/zfmt.c), on the PC under the sanitizers (tools/host/irc-test.sh
 * "units"): mIRC's codes read into runs, out-of-range colours refused, links found, the runs' room kept. */
#include <stdio.h>
#include <string.h>
#include "../../display/zirc/zfmt.h"

static int bad;
static void ck(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

int main(void)
{
    char o[1100];
    struct zrun r[64];
    const char *t = "a\x02" "b\x02" "c\x03" "4,1red\x03 x\x1d" "i\x0f" "z";
    int n = zfmt_runs(t, (int)strlen(t), o, sizeof o, r, 64);
    ck(!strcmp(o, "abcred xiz"), "zfmt: the codes taken out of the text");
    ck(n == 7 && r[1].fl == 1 && r[1].len == 1 && r[3].fg == 4 && r[3].bg == 1 && r[3].len == 3 &&
       r[4].fg == 255 && r[5].fl == 2 && r[6].fl == 0, "zfmt: bold, colour 4 on 1, reset by ^C, italic, ^O");
    t = "\x03" "99,42big\x03" "7";
    n = zfmt_runs(t, (int)strlen(t), o, sizeof o, r, 64);
    ck(!strcmp(o, "big") && n == 1 && r[0].fg == 255 && r[0].bg == 255, "zfmt: colours past 15 are the line's own; a lone ^C7 at the end");
    t = "see https://example.org/a?b=1, or www.zenix.test. nohttp://x";
    n = zfmt_runs(t, (int)strlen(t), o, sizeof o, r, 64);
    ck(n == 5 && (r[1].fl & 16) && r[1].off == 4 && r[1].len == 25 && (r[3].fl & 16) && r[3].len == 14 && !(r[4].fl & 16),
       "zfmt: links found, their trailing punctuation left out; none inside a word");
    char big[600];
    for (int i = 0; i < 300; i++) { big[2 * i] = 2; big[2 * i + 1] = 'x'; }
    n = zfmt_runs(big, 600, o, sizeof o, r, 8);
    ck(n == 8 && r[7].off + r[7].len == 300 && strlen(o) == 300, "zfmt: past the runs' room the rest keeps the last style");
    ck(zfmt_hash("Bob", 3) == zfmt_hash("bob", 3) && zfmt_hash("bob", 3) != zfmt_hash("alice", 5), "zfmt: a nick's hue ignores case");
    printf("%s\n", bad ? "zirc-fmt-test: FAILED" : "zirc-fmt-test: all passed");
    return bad != 0;
}
