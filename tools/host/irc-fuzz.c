/* SPDX-License-Identifier: GPL-2.0-only */
/* irc's core under libFuzzer (net/irc/irc.c: irc and zenith-irc; audit 2026-12-24 userland-14, whose auditor wrote
 * this harness): a hostile server's bytes, and typed lines. A line of the input that starts with 0x01 is typed
 * (irc_command); every other run of bytes goes to irc_input in pieces of at most 300.
 *   tools/host/irc-test.sh fuzz [SECONDS]      (seeds: tools/host/fuzz-seeds/irc) */
#include <stdint.h>
#include "irc.h"
static void snd(void *u, const char *l, int n) { (void)u; volatile char c = n ? l[n - 1] : 0; (void)c; }
static void shown(void *u, int w, const struct irc_line *l) { (void)u; (void)w; if (l) { volatile size_t k = strlen(l->text); (void)k; } }
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static struct irc s; char err[120];
    memset(&s, 0, sizeof s);
    char *cfg = strdup("server irc.example.org\nnick me\nuser me\nrealname Me\nautojoin #a #b\nhighlight word\nscrollback 50\nsasl me pw\n");
    if (irc_config(&s, cfg, err, sizeof err)) { irc_free(&s); return 0; }
    s.send = snd; s.shown = shown; s.now = 1798000000u;
    s.keepfmt = n & 1;
    irc_init(&s);
    irc_login(&s);
    size_t i = 0;
    while (i < n) {
        if (d[i] == 1) {
            char line[1024]; size_t k = 0; i++;
            while (i < n && d[i] != '\n' && k < sizeof line - 1) { if (d[i]) line[k++] = (char)d[i]; i++; }
            line[k] = 0; if (i < n) i++;
            irc_command(&s, line);
        } else {
            size_t j = i;
            while (j < n && d[j] != 1 && j - i < 300) j++;
            s.now += 3;
            irc_input(&s, (const char *)d + i, (int)(j - i));
            i = j;
        }
        if (s.want) s.want = 0;
    }
    irc_keepalive(&s);
    irc_lost(&s, "gone");
    irc_free(&s);
    return 0;
}
