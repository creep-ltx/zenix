/* SPDX-License-Identifier: GPL-2.0-only */
/* How a program's own screens are shown (DESIGN D57, docs/d57-zine-guest.md 22.8): in a window or over the whole
 * display, from ZINE_SCREEN (window, full) or ~/.config/zine/screens:
 *     default window|full      every program without a line of its own
 *     key <RA-Return>          the key that switches while a program runs (none: no key)
 *     PROGRAM window|full      one program (its file's name; written here when the user switches)
 * Read at the program's first screen call only. */
#include "guest.h"
#include "../../display/keys.h"
#include "../../display/proto.h"
#include "../cfgfile.h"
#include "zscreen.h"

#define CONFMAX 4096                    /* (as cfg_set's) */
void gx_way_read(struct zs_rt *r);
void gx_way_keep(int way);

static char *conf(void)                 /* the file's path, malloc'd; 0 without a home */
{
    const char *h = getenv("HOME");
    if (!h || !*h)
        return 0;
    u32 n = strlen(h) + sizeof "/.config/zine/screens";
    char *p = malloc(n);
    if (p)
        snprintf(p, n, "%s/.config/zine/screens", h);
    return p;
}
static int way_of(const char *w) { return !strcmp(w, "window") ? ZSW_WINDOW : !strcmp(w, "full") ? ZSW_FULL : 0; }
static int key_of(const char *v, struct zs_rt *r)      /* "<RA-Return>" -> 1 taken; "none" */
{
    char base[16];
    if (!strcmp(v, "none")) {
        r->key = 0xFFFF;
        return 1;
    }
    int m = keys_mods(&v, base), k = m < 0 ? -1 : keys_raw(base);
    if (k < 0 || !m || *v)              /* (a key without a qualifier belongs to the program) */
        return 0;
    r->key = (u16)k;
    r->kmask = (u16)(GQ_LAMIGA | GQ_RAMIGA | GQ_CTRL);
    r->kqual = (u16)((m & KMOD_AMIGA ? GQ_LAMIGA : 0) | (m & KMOD_RAMIGA ? GQ_RAMIGA : 0) | (m & KMOD_CTRL ? GQ_CTRL : 0));
    r->kboth = (u16)((m & KMOD_SHIFT ? 1 : 0) | (m & KMOD_ALT ? 2 : 0));        /* (either Shift, either Alt) */
    return 1;
}
void gx_way_read(struct zs_rt *r)
{
    int def = 0, own = 0, line = 1;
    char *p = conf(), *t;
    u32 n;
    key_of("<RA-Return>", r);
    if (p && (t = zslurp(p, CONFMAX, &n))) {
        for (char *l = t, *e; *l; l = e, line++) {
            e = strchr(l, '\n');
            if (e)
                *e++ = 0;
            else
                e = l + strlen(l);
            while (*l == ' ' || *l == '\t')
                l++;
            char *q = l + strlen(l);
            while (q > l && (q[-1] == ' ' || q[-1] == '\t' || q[-1] == '\r'))
                *--q = 0;
            if (!*l || *l == '#')
                continue;
            char *v = q;                /* the last word is the value: a program's name may hold spaces */
            while (v > l && v[-1] != ' ' && v[-1] != '\t')
                v--;
            char *k = v;
            while (k > l && (k[-1] == ' ' || k[-1] == '\t'))
                k--;
            int w = way_of(v), ok = k > l;
            *k = ok ? 0 : *k;
            if (ok && !strcmp(l, "key"))
                ok = key_of(v, r);
            else if (ok && !strcmp(l, "default"))
                ok = (def = w) != 0;
            else if (ok) {
                ok = w != 0;
                if (!strcmp(l, G.name))
                    own = w;
            }
            if (!ok)
                gx_say("%s: line %d is not understood (default, key or a program's name, then window or full)", p, line);
        }
        free(t);
    } else if (p && zerrno != ENOENT)
        gx_say("%s: %s", p, zerrno == EFBIG ? "more than 4 KB: not read" : zwhy("cannot be read"));
    free(p);
    const char *env = getenv("ZINE_SCREEN");
    r->way = env && way_of(env) ? way_of(env) : own ? own : def;
}
/* the user switched: this program's line in the file (said once when it cannot be written) */
void gx_way_keep(int way)
{
    static u8 said;
    char *p = conf(), *l = malloc(strlen(G.name) + 8);
    if (p && l) {
        char *f = strrchr(p, '/');
        *f = 0;
        char *c = strrchr(p, '/');
        *c = 0;
        sys_mkdir(p);                   /* ~/.config */
        *c = '/';
        sys_mkdir(p);                   /* ~/.config/zine */
        *f = '/';
        snprintf(l, strlen(G.name) + 8, "%s %s", G.name, way == ZSW_FULL ? "full" : "window");
        const char *k = G.name, *ln = l;
        int r = cfg_set(p, &k, &ln, 1);
        if (r < 0 && !said++)
            gx_say("%s: %s", p, zstrerror(r) ? zstrerror(r) : "cannot be written");
    }
    free(p), free(l);
}
