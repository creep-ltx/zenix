// SPDX-License-Identifier: GPL-2.0-only
#include "libz.h"
/* base64 [-d] [-w columns] [file]: encode to base64 (lines of 76 characters), or decode with -d */
static const char USAGE[] = "usage: base64 [-d] [-w columns] [file]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int dec = 0, wrap = 76, i = 1;
    for (; zisopt(argc, argv, &i, USAGE); i++) {
        if (!strcmp(argv[i], "-d") || !strcmp(argv[i], "--decode")) dec = 1;
        else if (!strncmp(argv[i], "-w", 2)) wrap = argv[i][2] ? atoi(argv[i] + 2) : (i + 1 < argc ? atoi(argv[++i]) : 76);
        else zbadopt(argv[i], USAGE);
    }
    int fd = 0;
    if (i < argc && strcmp(argv[i], "-")) { fd = sys_open(argv[i], O_RDONLY); if (fd < 0) { dprintf(2, "base64: %s: %s\n", argv[i], zwhy("cannot open")); return 1; } }
    struct rd r; rd_init(&r, fd);
    if (!dec) {
        int col = 0, c, n = 0; unsigned char b[3]; char q[5];
        do {
            c = rd_getc(&r);
            if (c >= 0) b[n++] = (unsigned char)c;
            if (n == 3 || (c < 0 && n)) {
                zb64enc(b, (unsigned)n, q);
                for (n = 0; n < 4; n++) { oputc(q[n]); if (wrap && ++col == wrap) { oputc('\n'); col = 0; } }
                n = 0;
            }
        } while (c >= 0);
        if (col) oputc('\n');
        return 0;
    }
    int c, acc = 0, bits = 0;
    while ((c = rd_getc(&r)) >= 0) {
        int v = zb64val(c);
        if (c == '=' ) break;
        if (v < 0) continue;                                     /* newlines and other characters are skipped */
        acc = acc << 6 | v; bits += 6;
        if (bits >= 8) { bits -= 8; oputc((acc >> bits) & 255); }
    }
    return 0;
}
