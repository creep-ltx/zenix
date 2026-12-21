/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-options' view of the browser's keys (DESIGN D120): zenith-web's actions and built-in keys (zwebkeys.h,
 * the browser's own table) with the user's ~/.config/zenith-web/keys over them, read with the one keys parser
 * (display/keys.h), so the Scripts tab names the keys that really do it. A file of its own: zoptions.c has its own
 * actions with the same names. */
#include "libz.h"
#include "keys.h"
#include "zset.h"
#include "zwebkeys.h"

/* (D120) the browser's keys for JavaScript as its keys file binds them (~/.config/zenith-web/keys over the browser's
 * defaults), named in the Scripts tab's line: the keys are the user's, never wired in here */
void zweb_js_keys(char *out, int room);
void zweb_js_keys(char *out, int room)
{
    struct kbind b[64];
    struct keyset ks = { actname, A_N, b, 0, 64, "" };
    keys_text(&ks, defkeys, 0);
    char p[ZSET_STRMAX + 64];
    u32 len;
    char *t = zset_path("keys", p, sizeof p, 0) == 0 ? zslurp(p, 16384, &len) : 0;
    if (t) {
        keys_text(&ks, t, 1);
        free(t);
    }
    char k[2][40] = { "", "" };
    for (int i = 0; i < ks.n; i++)
        if ((ks.b[i].act == A_JSRELOAD || ks.b[i].act == A_JSSET) && !ks.b[i].k2) {
            char nm[16];
            keys_name(ks.b[i].k1, nm);
            char *q = nm + (nm[0] == '<');      /* (<F6> shown as F6, <S-F6> as S-F6) */
            size_t ql = strlen(q);
            if (nm[0] == '<' && ql && q[ql - 1] == '>') q[ql - 1] = 0;
            char *d = k[ks.b[i].act == A_JSSET];
            size_t n = strlen(d);
            if (n + strlen(q) + 5 < sizeof k[0])
                snprintf(d + n, sizeof k[0] - n, "%s%s", n ? " or " : "", q);
        }
    snprintf(out, (size_t)room, "%s: this site, %s: always",
             k[0][0] ? k[0] : "none", k[1][0] ? k[1] : "none");
}
