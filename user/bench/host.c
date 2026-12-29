// SPDX-License-Identifier: GPL-2.0-only
/* On the PC: the answers bench's tests must give (tools/bench-host-test.sh writes and checks want-*.h with it) */
#include <stdio.h>
#include "bench.h"
#define WANT(k, v) u32 bk_##k(void);
#include "want-cpu.h"
#undef WANT
#define WANT(k, v) u32 fs_##k(void);
#include "want-flt.h"
#undef WANT
static void prep(struct btest *t, int n, const char *k) { for (int i = 0; i < n; i++) if (!strcmp(strchr(t[i].name, '.') + 1, k) && t[i].prep) t[i].prep(); }
int main(int argc, char **argv)
{
    (void)argv;
    if (argc == 1) {
#define WANT(k, v) prep(bench_cpu_t, bench_cpu_n, strcmp(#k, "lz") ? #k : "unpack"); printf("WANT(%s, 0x%08Xu)\n", #k, bk_##k());
#include "want-cpu.h"
#undef WANT
    } else {
#define WANT(k, v) prep(bench_soft_t, bench_soft_n, #k); printf("WANT(%s, 0x%08Xu)\n", #k, fs_##k());
#include "want-flt.h"
#undef WANT
    }
    return 0;
}
