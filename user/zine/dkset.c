/* SPDX-License-Identifier: GPL-2.0-only */
/* The text file of a set of disks (disks.h; docs/d138-adf.md 8.2): written by the prefix tool, read by it, zine and the
 * guest runtime. A line is "disk NUMBER KINDS VOLUME" or "start files|disk"; "#" lines and words not known are skipped. */
#include "libz.h"
#include "disks.h"

static int is(const char **l, const char *w)
{
    u32 n = strlen(w);
    if (strncmp(*l, w, n) || (*l)[n] != ' ')
        return 0;
    *l += n + 1;
    return 1;
}

int dk_read(const char *folder, struct dk_set *s)
{
    static struct dk_set own;
    char *p = path_join(folder, DK_SET), *t = p ? zslurp(p, 4096, 0) : 0;
    int ok = 0;
    free(p);
    if (!s)
        s = &own;
    memset(s, 0, sizeof *s);
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e)
            *e = 0;
        const char *q = l;
        if (is(&q, "disk")) {
            int k = atoi(q), kind = 0;
            while (*q >= '0' && *q <= '9')
                q++;
            if (*q == ' ')
                q++;
            u32 w = 0;
            while (q[w] && q[w] != ' ')
                w++;
            if (w == 5 && !strncmp(q, "files", w)) kind = DK_FILES;
            else if (w == 3 && !strncmp(q, "adf", w)) kind = DK_ADF;
            else if (w == 9 && !strncmp(q, "files,adf", w)) kind = DK_FILES | DK_ADF;
            q += w + (q[w] == ' ');
            if (k != s->n + 1 || k > DK_MAX || !kind || strlen(q) >= DK_VOL) {
                ok = 0;                 /* (not in order, or not one of ours: no half set) */
                break;
            }
            s->d[k - 1].kind = kind;
            strcpy(s->d[k - 1].vol, strcmp(q, "-") ? q : "");
            s->n = k, ok = 1;
        } else if (is(&q, "start"))
            s->way = !strcmp(q, "disk") ? DK_WAY_DISK : 0;
        l = e ? e + 1 : 0;
    }
    free(t);
    return ok;
}

int dk_write(const char *folder, const struct dk_set *s)
{
    char *p = path_join(folder, DK_SET);
    int fd = p ? sys_open(p, O_WRONLY | O_CREAT | O_TRUNC) : -ENOMEM, r = fd < 0 ? fd : 0;
    free(p);
    if (r)
        return r;
    if (dprintf(fd, "# a set of Amiga disks (zine install): disk NUMBER KINDS VOLUME\n") < 0)
        r = -ENOSPC;
    for (int i = 0; i < s->n && !r; i++)
        if (dprintf(fd, "disk %d %s %s\n", i + 1, s->d[i].kind == DK_FILES ? "files" : s->d[i].kind == DK_ADF ? "adf" : "files,adf",
                    s->d[i].vol[0] ? s->d[i].vol : "-") < 0)
            r = -ENOSPC;
    if (s->way && !r && dprintf(fd, "start disk\n") < 0)
        r = -ENOSPC;
    sys_close(fd);
    return r;
}
