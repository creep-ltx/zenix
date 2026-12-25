/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
static const char USAGE[] = "usage: cmp file1 file2\n";
/* cmp file1 file2: the first byte where they differ. Both are read in blocks and the blocks compared with memcmp; only
 * a block that differs is walked byte by byte (two function calls a byte made 100 KB take 3.3 s on a stock A1200,
 * audit 2026-12-24 userland-12) */
static char ba[4096], bb[4096];
static int fill(int fd, char *b, int have, int *eof)     /* up to a full block, as far as the file gives (a pipe: in pieces) */
{
    while (!*eof && have < (int)sizeof ba) {
        int r = sys_read(fd, b + have, sizeof ba - (u32)have);
        if (r <= 0) *eof = 1; else have += r;
    }
    return have;
}
int main(int argc, char **argv)
{
    zoperands(&argc, &argv, USAGE);
    if (argc < 3) zusage(USAGE);
    int a = !strcmp(argv[1], "-") ? 0 : sys_open(argv[1], O_RDONLY), b = !strcmp(argv[2], "-") ? 0 : sys_open(argv[2], O_RDONLY);
    if (a < 0 || b < 0) { dprintf(2, "cmp: cannot open %s\n", a < 0 ? argv[1] : argv[2]); return 2; }
    u32 byte = 1, line = 1;
    int na = 0, nb = 0, ea = 0, eb = 0;
    for (;;) {
        na = fill(a, ba, na, &ea); nb = fill(b, bb, nb, &eb);
        int n = na < nb ? na : nb;
        if (!n) {
            if (!na && !nb) return 0;
            dprintf(1, "cmp: EOF on %s after byte %u\n", na ? argv[2] : argv[1], byte - 1);
            return 1;
        }
        if (memcmp(ba, bb, (u32)n)) {
            for (int i = 0; i < n; i++) {
                if (ba[i] != bb[i]) { dprintf(1, "%s %s differ: byte %u, line %u\n", argv[1], argv[2], byte + (u32)i, line); return 1; }
                if (ba[i] == '\n') line++;
            }
        }
        for (const char *p = ba, *e = ba + n; p < e; p++) line += *p == '\n';
        byte += (u32)n;
        memmove(ba, ba + n, (u32)(na - n)); na -= n;
        memmove(bb, bb + n, (u32)(nb - n)); nb -= n;
    }
}
