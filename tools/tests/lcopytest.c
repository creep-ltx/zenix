/* SPDX-License-Identifier: GPL-2.0-only */
/* lcopytest: memcpy, memmove and memset (kernel/lcopy.h) against a byte loop: every length to 100 and a few bigger ones,
 * every alignment of both ends, overlaps both ways, nothing written before or after. Built twice, with libz's and with
 * the kernel's (KMAIN: cut from kernel/main.c by tools/lcopy-host-test.sh). */
#include "libz.h"
#ifdef KMAIN
typedef unsigned char u8;
#define memset k_memset
#define memcpy k_memcpy
#define memmove k_memmove
#include "../../kernel/lcopy.h"
#include KMAIN
#endif
static unsigned char a[4200], b[4200], c[4200];
static int bad, n_;
static void fill(void) { for (int i = 0; i < 4200; i++) a[i] = b[i] = c[i] = (unsigned char)(i * 7 + (i >> 8)); }
static void same(const char *w, int l, int x, int y)
{
    n_++;
    for (int i = 0; i < l + 90; i++) if (a[i] != b[i]) { if (bad++ < 5) dprintf(1, "lcopytest: %s n %d at %d %d: byte %d\n", w, l, x, y, i); return; }
}
int main(void)
{
    static const int big[] = { 127, 128, 129, 255, 256, 1023, 1024, 4001 };
    for (int i = 0; i < 109; i++) {
        int n = i <= 100 ? i : big[i - 101];
        for (int x = 0; x < 4; x++) for (int y = 0; y < 4; y++) {
            fill();
            if (memcpy(a + 16 + x, c + 40 + y, (size_t)n) != a + 16 + x) bad++;
            for (int k = 0; k < n; k++) b[16 + x + k] = c[40 + y + k];
            same("memcpy", n, x, y);
        }
        for (int x = 8; x < 12; x++) for (int y = 0; y < 48; y += n < 101 ? 1 : 7) {      /* over itself: down, up */
            fill();
            if (memmove(a + x, a + y, (size_t)n) != a + x) bad++;
            for (int k = 0; k < n; k++) b[x + k] = c[y + k];
            same("memmove", n, x, y);
        }
        for (int x = 0; x < 4; x++) {
            fill();
            if (memset(a + 16 + x, 0x1A5, (size_t)n) != a + 16 + x) bad++;
            for (int k = 0; k < n; k++) b[16 + x + k] = 0xA5;
            same("memset", n, x, 0);
        }
    }
    dprintf(1, "lcopytest: %d checks, %d wrong\n", n_, bad);
    return bad != 0;
}
