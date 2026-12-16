/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-irc's text runs (DESIGN D77 4, docs/d77-zenith-irc.md): a window's line (clean UTF-8 with mIRC's format codes
 * kept, net/irc/irc.h keepfmt) cut into runs of one style: the codes taken out, colours range-checked, links found.
 * No system calls: the PC's tests build it (tools/host/irc-test.sh "units"). */
#pragma once

#define ZF_DEF   255                    /* a run's colour: the line's own */
#define ZR_BOLD  1
#define ZR_ITAL  2
#define ZR_UNDER 4
#define ZR_REV   8
#define ZR_LINK  16
#define ZR_STRIKE 32
#define ZR_MONO  64

struct zrun {
    unsigned short off, len;            /* bytes of the cleaned text */
    unsigned char fg, bg, fl;           /* mIRC colours 0-15 or ZF_DEF; ZR_* */
};

/* in's n bytes: the text without codes into out (room cap, NUL-ended), its runs into r (at most max; past that the
 * rest keeps the last run's style) -> the runs' count */
int zfmt_runs(const char *in, int n, char *out, int cap, struct zrun *r, int max);
unsigned zfmt_hash(const char *s, int n);   /* a nick's colour: the same nick, the same hue */
