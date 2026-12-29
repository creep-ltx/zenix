/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/zine/need (DESIGN D57, docs/d57-zine-guest.md 24): the window that asks for the library or font an AmigaOS program
 * did not find. The guest runtime starts it in its own place (need RC NAME PROGRAM [FILE...]) when a program that the
 * desktop started closed without a window. The file chosen goes through `zine add` (the prefix tool), then the program is
 * started again as before. Cancelled, or no desktop: it ends with RC, the program's own status. */
#include "../libz.h"
#include "../../display/zt/zt.h"
#include "../../display/ztools/zrun.h"

static struct zt_win *win, *chooser;
static struct zt_w *bar;
static const char *name;                /* the file wanted, without a folder */
static int quit, added;

static const char *last_part(const char *p)
{
    for (const char *q = p; *q; q++)
        if (*q == '/' || *q == ':')
            p = q + 1;
    return p;
}
static int same(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
        a++, b++;
    return !*a && !*b;
}
static void bad(const char *fmt, const char *a, const char *b)
{
    static char m[240];
    snprintf(m, sizeof m, fmt, a, b);
    zt_info(bar, ZTI_ERROR, m, 0, 0, 0);
}
static void chosen(const char *path)
{
    chooser = 0;
    if (!path)
        return;
    if (!same(last_part(path), name)) {
        bad("That is %.60s, not %.60s", last_part(path), name);
        return;
    }
    char out[300], *av[] = { "/lib/zine/prefix", "add", (char *)path, 0 };
    u32 n = 0;
    int st = 0, r = zrun_readinto(av, out, sizeof out - 1, &n, &st);
    if (r < 0 || st) {
        out[r < 0 ? 0 : n] = 0;
        while (n && out[n - 1] == '\n')
            out[--n] = 0;
        bad("%s%s", *out ? out : zwhy("cannot be read"), "");
        return;
    }
    added = quit = 1;
}
static void b_choose(struct zt_w *w)
{
    (void)w;
    const char *h = getenv("HOME");
    char t[96];
    if (chooser)
        return;
    snprintf(t, sizeof t, "Choose %.64s", name);
    chooser = zt_choose(t, h && *h ? h : "/", 0, 0, chosen);
}
static void b_close(struct zt_w *w) { (void)w; quit = 1; }
static void closed(struct zt_win *z) { (void)z; win = 0; quit = 1; }
static void key(struct zt_win *z, int k) { (void)z; if (k == 27) quit = 1; }

int main(int argc, char **argv)
{
    if (argc < 4)
        zusage("usage: /lib/zine/need STATUS NAME PROGRAM [FILE...] (run by ZINE)\n");
    int rc = atoi(argv[1]);
    name = last_part(argv[2]);
    if (zt_open("zine-need") < 0)
        return rc;
    char head[96], l1[200], l2[160];
    const char *prog = last_part(argv[3]);
    snprintf(head, sizeof head, "%.40s needs %.40s", prog, name);
    snprintf(l1, sizeof l1, "%.40s closed at once. The last file it asked for, %.40s, was not found.", prog, name);
    if (same(name, "muimaster.library"))
        snprintf(l2, sizeof l2, "OpenMUI has it: install the package openmui (zpkg -S openmui), then start %.40s again.", prog);
    else
        snprintf(l2, sizeof l2, "If you have it, choose it here: ZINE keeps a copy and starts %.40s again.", prog);
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head(head));
    zt_add(box, zt_label(l1));
    bar = zt_add(box, zt_infobar());
    zt_info(bar, ZTI_INFO, l2, 0, 0, 0);        /* (an error takes its place: the window keeps its size) */
    struct zt_w *row = zt_add(box, zt_hbox());
    if (row) {
        row->flags |= ZWF_FILL;
        zt_add(row, zt_space());
        zt_add(row, zt_button("Close", b_close));
        struct zt_w *g = zt_add(row, zt_button("Choose the file...", b_choose));
        if (g)
            g->flags |= ZWF_DEFAULT;
    }
    win = row ? zt_window("ZINE", box, 0, 0) : 0;
    if (!win) {
        zt_end();
        return rc;
    }
    win->close = closed;
    win->key = key;
    while (!quit && zt_step(-1) >= 0)
        ;
    zt_end();
    if (!added)
        return rc;
    char *av[64] = { "zine", "-w" };
    int n = 2;
    for (int i = 3; i < argc && n < 63; i++)
        av[n++] = argv[i];
    av[n] = 0;
    dprintf(2, "zine: %s: added, %s started again\n", name, prog);
    int pid = sys_spawn("/bin/zine", av, 0);
    if (pid < 0) {
        dprintf(2, "zine: /bin/zine: %s\n", zwhy("cannot be run"));
        return 1;
    }
    sys_exit_handing(ST_HANDED | pid, pid);
}
