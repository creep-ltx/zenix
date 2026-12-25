// SPDX-License-Identifier: GPL-2.0-only
/* stale: is memory given to a program cleared? (audit 2026-12-24 K2-01, the auditor's program; tools/kern-test.sh
 * part stale040: with protection on "look" must find no marker word and no non-zero word)
 * stale fill   takes 4 regions of 256 KB, fills them with a marker word, says where, ends (its memory is freed)
 * stale look   takes regions until 8 MB are held, counts the marker words it finds in them, and how many of the
 *              bytes it was given are not zero */
#include "libz.h"
#define MARK 0x5EC2E7A5u
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "fill")) {
        for (int i = 0; i < 4; i++) {
            u32 *p = (u32 *)sys3(18, 256u << 10, 0, 0);
            if (!p) { dprintf(1, "stale: fill: no memory\n"); return 1; }
            for (u32 o = 0; o < (256u << 10) / 4; o++) p[o] = MARK;
            dprintf(1, "stale: filled %p\n", p);
        }
        return 0;
    }
    u32 marks = 0, nonzero = 0, total = 0;
    for (int i = 0; i < 14 && total < (8u << 20); i++) {
        u32 sz = 1u << 20;
        u32 *p = 0;
        while (sz >= 4096 && !(p = (u32 *)sys3(18, sz, 0, 0)))
            sz /= 2;
        if (!p)
            break;
        for (u32 o = 0; o < sz / 4; o++) {
            if (p[o] == MARK) marks++;
            if (p[o]) nonzero++;
        }
        total += sz;
    }
    dprintf(1, "stale: uid %d looked at %u bytes of fresh regions: %u marker words, %u non-zero words\n",
            sys_getuid(), total, marks, nonzero);
    dprintf(1, "stale fresh memory: %s (nothing of an earlier program in it)\n", !marks && !nonzero && total ? "PASS" : "FAIL");
    return 0;
}
