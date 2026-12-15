/* SPDX-License-Identifier: GPL-2.0-only */
/* The remembered network places (display/places.h; DESIGN D71 12.3): zenith-files and zenith-connect share them. */
#include "libz.h"
#include "../places.h"

static int path_of(char *out, int room)
{
    const char *h = getenv("HOME");
    int n = snprintf(out, (u32)room, "%s/.config/zenith-files/places", h && *h ? h : "");
    return n < room ? 0 : -ENAMETOOLONG;
}
static char *word(char **s)
{
    while (**s == ' ' || **s == '\t') (*s)++;
    char *w = *s;
    while (**s && **s != ' ' && **s != '\t') (*s)++;
    if (**s) *(*s)++ = 0;
    return w;
}
int places_valid(const char *kind, const char *name, const char *addr)
{
    if (strcmp(kind, "nfs") || !name[0] || strlen(name) >= PLACE_NAME || !addr[0] || strlen(addr) >= 96) return 0;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    for (const char *c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-'))
            return 0;
    const char *colon = strchr(addr, ':');
    if (!colon || colon == addr || colon[1] != '/') return 0;
    for (const char *c = addr; *c; c++) if ((unsigned char)*c <= ' ' || *c == '\'' || *c == '"') return 0;
    return 1;
}
int places_load(struct place *p, int max)
{
    char path[ZPATH_MAX];
    if (path_of(path, sizeof path)) return 0;
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) return 0;
    char *b = malloc(8192);
    int n = b ? sys_read(fd, b, 8191) : -1, k = 0;
    sys_close(fd);
    if (n <= 0) { free(b); return 0; }
    b[n] = 0;
    for (char *l = b, *e; *l && k < max; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *s = l, *kind = word(&s);
        if (!*kind || *kind == '#') continue;
        char *name = word(&s), *addr = word(&s), *opts = word(&s);
        if (!places_valid(kind, name, addr)) continue;      /* (a bad line is skipped, never half read) */
        memset(&p[k], 0, sizeof p[k]);
        snprintf(p[k].kind, sizeof p[k].kind, "%s", kind);
        snprintf(p[k].name, sizeof p[k].name, "%s", name);
        snprintf(p[k].addr, sizeof p[k].addr, "%s", addr);
        snprintf(p[k].opts, sizeof p[k].opts, "%s", opts);
        k++;
    }
    free(b);
    return k;
}
int places_save(const struct place *p, int n)
{
    char path[ZPATH_MAX], tmp[ZPATH_MAX + 8];
    if (path_of(path, sizeof path)) return -ENAMETOOLONG;
    char *s = strrchr(path, '/');               /* ~/.config/zenith-files made when missing */
    *s = 0;
    char *s2 = strrchr(path, '/');
    *s2 = 0;
    sys_mkdir(path);
    *s2 = '/';
    sys_mkdir(path);
    *s = '/';
    snprintf(tmp, sizeof tmp, "%s.new", path);
    char *b = malloc(16384);
    if (!b) return -ENOMEM;
    int o = 0, fd = sys_open(path, O_RDONLY);    /* the old file's comments first */
    if (fd >= 0) {
        char *old = malloc(8192);
        int r = old ? sys_read(fd, old, 8191) : 0;
        sys_close(fd);
        if (r > 0) {
            old[r] = 0;
            for (char *l = old, *e; *l; l = e) {
                e = strchr(l, '\n');
                if (e) *e++ = 0; else e = l + strlen(l);
                char *c = l;
                while (*c == ' ' || *c == '\t') c++;
                if ((*c == '#' || !*c) && o < 8000) o += snprintf(b + o, (u32)(16384 - o), "%s\n", l);
            }
        }
        free(old);
    } else
        o += snprintf(b + o, (u32)(16384 - o), "# network places (zenith-connect, docs/man/zenith-connect.txt): KIND NAME ADDRESS [OPTIONS]\n");
    for (int i = 0; i < n && o < 16000; i++)
        o += snprintf(b + o, (u32)(16384 - o), "%s %s %s%s%s\n", p[i].kind, p[i].name, p[i].addr, p[i].opts[0] ? " " : "", p[i].opts);
    sys_unlink(tmp);
    fd = sys_open(tmp, O_WRONLY | O_CREAT | O_EXCL);
    int r = fd < 0 ? fd : sys_write(fd, b, (u32)o) == o ? 0 : -EIO;
    if (fd >= 0) sys_close(fd);
    free(b);
    if (!r && sys_rename(tmp, path) < 0) r = -EIO;
    if (r) sys_unlink(tmp);
    return r;
}
int places_dir(const struct place *p, char *out, int room)
{
    const char *h = getenv("HOME");
    int n = snprintf(out, (u32)room, "%s/Network/%s", h && strcmp(h, "/") ? h : "", p->name);
    return n < room && n < 48 ? 0 : -ENAMETOOLONG;
}
int places_mounted(const struct place *p)
{
    char d[ZPATH_MAX];
    if (places_dir(p, d, sizeof d)) return 0;
    struct umountinfo mi;
    for (u32 i = 0; sys_mountinfo(i, &mi) == 0; i++)
        if (!strcmp(mi.path, d)) return 1;
    return 0;
}
