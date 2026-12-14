/* SPDX-License-Identifier: GPL-2.0-only */
/* keymap: the keyboard's keymap and key repeat (DESIGN D70 stage 12, docs/d70-zenith.md 28.2; docs/man/keymap.txt).
 * The kernel keeps one keymap for every console and the desktop (CON_KEYMAP, kernel/keymapproto.h); this program
 * loads one from /usr/share/keymaps/NAME.keymap, sets the repeat, says what is in effect, lists the keymaps, and with
 * -s writes the choice into /etc/keymap, which init has it apply at every start (keymap -b). Cold code: -Os. */
#include "libz.h"
#include "cfgfile.h"
#include "../kernel/keymapproto.h"

#define KDIR "/usr/share/keymaps"
#define KCONF "/etc/keymap"
static const char USAGE[] =
    "usage: keymap [-l]\n"
    "       keymap [-s] NAME\n"
    "       keymap [-s] repeat DELAY RATE\n"
    "       keymap -b\n";

static int con_keymap(struct ukeymap *k, int op) { return sys3(89, CON_KEYMAP, (u32)k, (u32)op); }

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
/* the keymap file NAME into k (its title into title, 40 bytes) -> 0, or a reason */
static const char *km_read(const char *name, struct ukeymap *k, char *title)
{
    char path[64];
    u32 n = strlen(name);
    if (!n || n >= sizeof k->name)
        return "not a keymap's name (1-7 letters)";
    for (u32 i = 0; i < n; i++)
        if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '-' || name[i] == '_'))
            return "not a keymap's name (1-7 letters)";
    snprintf(path, sizeof path, KDIR "/%s.keymap", name);
    char *f = zslurp(path, 16384, 0);
    if (!f)
        return zerrno == ENOENT ? "no such keymap (keymap -l lists them)" : zwhy("cannot be read");
    memset(k, 0, sizeof *k);
    k->size = sizeof *k;
    k->flags = KMF_MAP;
    strcpy(k->name, name);
    if (title)
        strcpy(title, name);
    int got[5] = { 0, 0, 0, 0, 0 };     /* the bytes of each layer, the caps' */
    const char *why = 0;
    static const char *const lw[5] = { "plain", "shift", "alt", "shift-alt", "caps" };
    int last = -1;
    for (char *l = f, *e; l && *l && !why; l = e) {
        if ((e = strchr(l, '\n')))
            *e++ = 0;
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#')
            continue;
        char *w = l;
        while (*l && *l != ' ' && *l != '\t') l++;
        if (*l) *l++ = 0;
        int cont = w[0] && w[strlen(w) - 1] == '+', k2 = -1;
        if (cont)
            w[strlen(w) - 1] = 0;
        for (int i = 0; i < 5; i++)
            if (!strcmp(w, lw[i]))
                k2 = i;
        if (!strcmp(w, "name") || (!strcmp(w, "title") && !cont)) {
            if (!strcmp(w, "title") && title) {
                while (*l == ' ' || *l == '\t') l++;
                snprintf(title, 40, "%s", l);
            }
            continue;
        }
        if (k2 < 0 || (cont && k2 != last) || (!cont && got[k2])) {
            why = "a line not understood";
            break;
        }
        last = k2;
        for (;;) {
            while (*l == ' ' || *l == '\t') l++;
            if (!*l)
                break;
            int a = hexv(l[0]), b = hexv(l[1]);
            if (a < 0 || b < 0 || (l[2] && l[2] != ' ' && l[2] != '\t') || got[k2] >= (k2 == 4 ? 8 : 64)) {
                why = "a line not understood";
                break;
            }
            if (k2 == 4)
                k->caps[got[k2]++] = (unsigned char)(a << 4 | b);
            else
                k->map[k2][got[k2]++] = (unsigned char)(a << 4 | b);
            l += 2;
        }
    }
    free(f);
    for (int i = 0; i < 5 && !why; i++)
        if (got[i] != (i == 4 ? 8 : 64))
            why = "a layer is not complete";
    return why;
}
static int fail(const char *what, const char *why)
{
    dprintf(2, "keymap: %s: %s\n", what, why);
    return 1;
}
static int say_now(void)
{
    struct ukeymap k;
    memset(&k, 0, sizeof k);
    k.size = sizeof k;
    int r = con_keymap(&k, KMAP_GET);
    if (r < 0)
        return fail("the kernel", r == -EINVAL ? "this kernel has no loadable keymap" : zstrerror(r));
    struct ukeymap f;
    char title[40];
    k.name[sizeof k.name - 1] = 0;
    int same = !km_read(k.name, &f, title) && !memcmp(f.map, k.map, sizeof f.map) && !memcmp(f.caps, k.caps, 8);
    dprintf(1, "keymap %s (%s), repeat after %u ms, %u a second\n", k.name, same ? title : "the kernel's own",
            k.delay * 10u, (100u + k.rate / 2) / k.rate);
    return 0;
}
static int list(void)
{
    char **names;
    int n = dir_list(KDIR, &names);
    if (n < 0)
        return fail(KDIR, zwhy("cannot be read"));
    struct ukeymap k;
    memset(&k, 0, sizeof k);
    k.size = sizeof k;
    int have = con_keymap(&k, KMAP_GET) == 0;
    k.name[sizeof k.name - 1] = 0;
    for (int i = 0; i < n; i++) {       /* (dir_list's order: sorted by name) */
        u32 l = strlen(names[i]);
        if (l < 8 || strcmp(names[i] + l - 7, ".keymap"))
            continue;
        names[i][l - 7] = 0;
        struct ukeymap f;
        char title[40];
        const char *why = km_read(names[i], &f, title);
        dprintf(1, "%c %-8s %s\n", have && !strcmp(k.name, names[i]) ? '*' : ' ', names[i], why ? why : title);
    }
    dir_free(names, n);
    return 0;
}
/* /etc/keymap's lines keymap, repeat-delay, repeat-rate changed (the file's other lines kept) */
static int save(const char *name, int delay_ms, int rate)
{
    static const char *const keys[3] = { "keymap", "repeat-delay", "repeat-rate" };
    char l[3][40];
    const char *lines[3], *kk[3];
    int n = 0;
    if (name) {
        snprintf(l[n], sizeof l[n], "keymap %s", name);
        kk[n] = keys[0], lines[n] = l[n], n++;
    }
    if (delay_ms) {
        snprintf(l[n], sizeof l[n], "repeat-delay %d", delay_ms);
        kk[n] = keys[1], lines[n] = l[n], n++;
        snprintf(l[n], sizeof l[n], "repeat-rate %d", rate);
        kk[n] = keys[2], lines[n] = l[n], n++;
    }
    int r = cfg_set(KCONF, kk, lines, n);
    return r < 0 ? fail(KCONF, zstrerror(r) ? zstrerror(r) : "cannot be written") : 0;
}
static int load(const char *name, int quiet)
{
    struct ukeymap k;
    const char *why = km_read(name, &k, 0);
    if (why)
        return fail(name, why);
    int r = con_keymap(&k, KMAP_SET);
    if (r < 0)
        return fail(name, r == -EPERM ? "only root changes the keymap" : r == -EINVAL && k.size ? "this kernel has no loadable keymap" : zstrerror(r));
    if (!quiet)
        dprintf(1, "keymap: %s in effect\n", name);
    return 0;
}
/* the repeat: DELAY in milliseconds (50-2500), RATE repeats a second (2-100) */
static int repeat(int delay_ms, int rate, int quiet)
{
    if (delay_ms < 50 || delay_ms > 2500 || rate < 2 || rate > 100)
        return fail("repeat", "DELAY 50-2500 ms, RATE 2-100 a second");
    struct ukeymap k;
    memset(&k, 0, sizeof k);
    k.size = sizeof k;
    k.flags = KMF_REPEAT;
    k.delay = (unsigned short)((delay_ms + 5) / 10);
    int t = (100 + rate / 2) / rate;
    k.rate = (unsigned short)(t < 1 ? 1 : t > 50 ? 50 : t);
    int r = con_keymap(&k, KMAP_SET);
    if (r < 0)
        return fail("repeat", r == -EPERM ? "only root changes the key repeat" : zstrerror(r));
    if (!quiet)
        dprintf(1, "keymap: repeat after %d ms, %d a second\n", k.delay * 10, (100 + k.rate / 2) / k.rate);
    return 0;
}
/* at boot (init): /etc/keymap's keymap and repeat, each said only when it fails */
static int boot(void)
{
    char *f = zslurp(KCONF, 4096, 0);
    if (!f)
        return zerrno == ENOENT ? 0 : fail(KCONF, zwhy("cannot be read"));
    char name[16] = "";
    int delay = 0, rate = 0, bad = 0;
    for (char *l = f, *e; l && *l; l = e) {
        if ((e = strchr(l, '\n')))
            *e++ = 0;
        char *w[3];
        int n = 0;                      /* (its words, up to a # comment) */
        for (char *q = l; *q && n < 3;) {
            while (*q == ' ' || *q == '\t' || *q == '\r') q++;
            if (!*q || *q == '#') break;
            w[n++] = q;
            while (*q && *q != ' ' && *q != '\t' && *q != '\r') q++;
            if (*q) *q++ = 0;
        }
        if (n == 2 && !strcmp(w[0], "keymap") && strlen(w[1]) < sizeof name)
            strcpy(name, w[1]);
        else if (n == 2 && !strcmp(w[0], "repeat-delay"))
            delay = atoi(w[1]);
        else if (n == 2 && !strcmp(w[0], "repeat-rate"))
            rate = atoi(w[1]);
        else if (n)
            bad++;
    }
    free(f);
    if (bad)
        dprintf(2, "keymap: " KCONF ": %d line%s not understood\n", bad, bad > 1 ? "s" : "");
    int r = 0;
    if (name[0])
        r |= load(name, 1);
    if (delay || rate)
        r |= repeat(delay ? delay : 500, rate ? rate : 33, 1);
    return r;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int s = 0, a = 1;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-s")) s = 1;
        else if (!strcmp(argv[a], "-l") && argc == 2) return list();
        else if (!strcmp(argv[a], "-b") && argc == 2) return boot();
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a == argc && !s)
        return say_now();
    if (a + 1 == argc) {
        int r = load(argv[a], 0);
        return r ? r : s ? save(argv[a], 0, 0) : 0;
    }
    if (a + 3 == argc && !strcmp(argv[a], "repeat")) {
        char *e1, *e2;
        long d = strtol(argv[a + 1], &e1, 10), rt = strtol(argv[a + 2], &e2, 10);
        if (*e1 || *e2)
            zusage(USAGE);
        int r = repeat((int)d, (int)rt, 0);
        return r ? r : s ? save(0, (int)d, (int)rt) : 0;
    }
    zusage(USAGE);
}
