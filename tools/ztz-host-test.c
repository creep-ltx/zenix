/* SPDX-License-Identifier: GPL-2.0-only */
/* user/ztz.c on the PC (tools/ztz-host-test.sh; docs/d128-local-time.md 7): commands on the standard input, one a line:
 *   w WHO                  ztz_who: 0 the user's, 1 without TZ, 2 the greeter's, 3 /etc/clock's
 *   e NAME VALUE|-         an environment variable set, or taken out
 *   t UTC OFFSET NAME      zlocal, zc_offset and zlzone at that second
 *   u LOCAL UTC            zutc and zc_toutc of a typed time
 *   n NAME                 the zone found has this name
 *   g 0|1                  ztz_gen the same as at the last g (0) or another (1)
 *   s N                    N seconds later
 * Every answer is compared; a last line says how many. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../user/ztz.h"

int main(void)
{
    char l[512], a[256], b[256];
    long n = 0, bad = 0;
    unsigned gen = 0;
    while (fgets(l, sizeof l, stdin)) {
        long long x = 0, y = 0;
        int ok = 1;
        l[strcspn(l, "\n")] = 0;
        if (l[0] == 'w') ztz_who(atoi(l + 2));
        else if (l[0] == 's') sleep((unsigned)atoi(l + 2));
        else if (sscanf(l, "e %255s %255s", a, b) == 2) { if (strcmp(b, "-")) setenv(a, b, 1); else unsetenv(a); }
        else if (sscanf(l, "t %lld %lld %255s", &x, &y, a) == 3) {
            unsigned t = (unsigned)x;
            ok = (long long)zlocal(t) - x == y && zc_offset(&ztz_now()->tz, x) == y && !strcmp(zlzone(t), a);
            if (!ok) snprintf(b, sizeof b, "%lld %ld %s", (long long)zlocal(t) - x, zc_offset(&ztz_now()->tz, x), zlzone(t));
        } else if (sscanf(l, "u %lld %lld", &x, &y) == 2) {
            ok = zutc((unsigned)x) == (unsigned)y && zc_toutc(&ztz_now()->tz, x) == y;
            if (!ok) snprintf(b, sizeof b, "%u %lld", zutc((unsigned)x), zc_toutc(&ztz_now()->tz, x));
        } else if (l[0] == 'n') { snprintf(b, sizeof b, "%s", ztz_now()->name); ok = !strcmp(b, l + 2); }
        else if (l[0] == 'g') { unsigned g = ztz_gen(); ok = (g != gen) == (l[2] == '1'); snprintf(b, sizeof b, "%u after %u", g, gen); gen = g; }
        else { ok = 0; strcpy(b, "?"); }
        if (strchr("tung", l[0])) n++;
        if (!ok && ++bad <= 10) printf("FAIL %s (got %s)\n", l, b);
    }
    printf("%s %ld of %ld\n", bad ? "FAIL" : "PASS", n - bad, n);
    return bad != 0;
}
