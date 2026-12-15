/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/zdev-test.sh: libz's memcpy and memmove (the library's, DESIGN D74 2) checked at every alignment and length
 * against a byte copy, then timed against the copy libz had before D74 (bytes unless both ends were 4-aligned) */
#include "libz.h"

static void *old_memcpy(void *d, const void *s, size_t n)
{
    char *p = d; const char *q = s;
    if (n >= 8 && !(((unsigned long)p | (unsigned long)q) & 3)) {
        u32 *pl = (u32 *)p; const u32 *ql = (const u32 *)q;
        for (unsigned long k = n >> 2; k; k--) *pl++ = *ql++;
        p = (char *)pl; q = (const char *)ql; n &= 3;
    }
    while (n--) *p++ = *q++;
    return d;
}
static unsigned char a[4200], b[4200], c[4200];
int main(void)
{
    int bad = 0;
    for (int i = 0; i < 4200; i++) a[i] = (unsigned char)(i * 7 + 3);
    for (int so = 0; so < 4; so++)
        for (int dof = 0; dof < 4; dof++)
            for (int n = 0; n < 80; n++) {
                memset(b, 0xEE, 200); memset(c, 0xEE, 200);
                memcpy(b + dof, a + so, (size_t)n);
                for (int k = 0; k < n; k++) c[dof + k] = a[so + k];
                if (memcmp(b, c, 200)) bad++;
                /* memmove, both ways over one buffer */
                for (int k = 0; k < 200; k++) b[k] = c[k] = (unsigned char)k;
                memmove(b + dof + 5, b + so, (size_t)n);
                for (int k = n - 1; k >= 0; k--) c[dof + 5 + k] = c[so + k];
                if (memcmp(b, c, 200)) bad++;
                for (int k = 0; k < 200; k++) b[k] = c[k] = (unsigned char)k;
                memmove(b + dof, b + so + 5, (size_t)n);
                for (int k = 0; k < n; k++) c[dof + k] = c[so + 5 + k];
                if (memcmp(b, c, 200)) bad++;
            }
    dprintf(1, "membench: checks %s (%d wrong)\n", bad ? "FAILED" : "ok", bad);
    u32 t0 = sys_hrtime();
    for (int r = 0; r < 200; r++) old_memcpy(b + 1, a + 2, 4096);
    u32 t1 = sys_hrtime();
    for (int r = 0; r < 200; r++) memcpy(b + 1, a + 2, 4096);
    u32 t2 = sys_hrtime();
    for (int r = 0; r < 200; r++) old_memcpy(b, a, 4096);
    u32 t3 = sys_hrtime();
    for (int r = 0; r < 200; r++) memcpy(b, a, 4096);
    u32 t4 = sys_hrtime();
    dprintf(1, "membench: 800 KB unaligned old %u ms new %u ms; aligned old %u ms new %u ms\n", (t1 - t0) / 709,
            (t2 - t1) / 709, (t3 - t2) / 709, (t4 - t3) / 709);
    return bad != 0;
}
