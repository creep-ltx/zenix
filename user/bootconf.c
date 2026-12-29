/* SPDX-License-Identifier: GPL-2.0-only */
/* bootconf: the boot menu's settings from Zenix (docs/man/bootconf.txt; the partner, 2026-12-29: "It should be possible to
 * configure in the settings"). The file is S/BootMenu.conf on the AmigaDOS boot partition, which Zenix does not mount:
 * it is read and written through the checked writer zpkg uses for a system update (zpkg/bootfs.c: the whole volume walked first, a
 * new file beside the old one, one block turned over; the old file or the new one after a power cut). Only the settings'
 * lines change; the entries, the comments and unknown lines stay as they are. */
#include "libz.h"
#include "zpkg/bootpart.h"

static const char USAGE[] = "usage: bootconf [-e | -u | SETTING VALUE...]\n"
                            "       settings: timeout, default, LMB, RMB, background, serial\n";
#define CONFMAX 4095                    /* what the menu reads of its file */
#define NEWMENU "/lib/zinstall/bootmenu"    /* the package zinstall's */

enum { S_TIMEOUT, S_DEFAULT, S_LMB, S_RMB, S_BACK, S_SERIAL, NSET };
static const struct { const char *name, *dflt, *ask; } set[NSET] = {
    { "timeout", "5", "Seconds before the default entry starts" },
    { "default", "1", "The default entry's number" },
    { "LMB", "amigaos", "Left mouse button held at power-on (amigaos, zenix, menu or a number)" },
    { "RMB", "zenix", "Right mouse button held at power-on (amigaos, zenix, menu or a number)" },
    { "background", "grey", "Background (grey or black)" },
    { "serial", "yes", "The menu on the serial port too (yes or no)" },
};
static char val[NSET][12], conf[CONFMAX + 1];
static char label[9][48];
static int nent;

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
/* the line at s begins with the word w (any case), then a blank or its end: where the rest begins, or 0 */
static char *word(char *s, const char *w)
{
    while (*s == ' ' || *s == '\t') s++;
    while (*w) if (low(*s++) != low(*w++)) return 0;
    if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r' && *s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    return s;
}
static int number(const char *v) { int n = 0; if (!*v) return -1; for (; *v; v++) { if (*v < '0' || *v > '9' || n > 99) return -1; n = n * 10 + *v - '0'; } return n; }

/* v is a value setting i takes: 0 and v in the file's spelling in out, or why not */
static const char *check(int i, const char *v, char out[12])
{
    int n = number(v);
    char t[12];
    u32 k = 0;
    for (; v[k] && k < sizeof t - 1; k++) t[k] = (char)low(v[k]);
    t[k] = 0;
    if (i == S_TIMEOUT) { if (n < 0 || n > 600) return "a number of seconds, 0 to 600"; }
    else if (i == S_BACK) { if (strcmp(t, "grey") && strcmp(t, "black")) return "grey or black"; }
    else if (i == S_SERIAL) { if (strcmp(t, "yes") && strcmp(t, "no")) return "yes or no"; }
    else if (n < 1 || n > nent) {
        if (i == S_DEFAULT) return "the number of an entry";
        if (strcmp(t, "amigaos") && strcmp(t, "zenix") && strcmp(t, "menu")) return "amigaos, zenix, menu or the number of an entry";
    }
    if (n >= 0) snprintf(out, 12, "%d", n); else strcpy(out, t);
    return 0;
}
/* the setting a line sets, by the menu's own rule (boot/bootmenu.c conf_line), its value at *v; -1: another line. An
 * entry's label may begin with serial, LMB or RMB: those are settings only with a value of theirs */
static int line_set(char *l, char **v)
{
    char w[12], o[12];
    for (int i = 0; i < NSET; i++) {
        if (!(*v = word(l, set[i].name))) continue;
        if (i == S_TIMEOUT || i == S_DEFAULT || i == S_BACK) return i;
        u32 k = 0;
        for (; k < sizeof w - 1 && (*v)[k] > ' '; k++) w[k] = (*v)[k];
        w[k] = 0;
        if (number(w) > 0 && i != S_SERIAL) return i;
        return check(i, w, o) ? -1 : i;
    }
    return -1;
}
static char *next_line(char *l) { while (*l && *l != '\n') l++; return *l ? l + 1 : l; }
static int is_entry(char *l) { while (*l == ' ' || *l == '\t') l++; if (*l == '#') return 0; for (; *l && *l != '\n'; l++) if (*l == '=') return 1; return 0; }

static void parse(void)
{
    char *v;
    nent = 0;
    for (int i = 0; i < NSET; i++) strcpy(val[i], set[i].dflt);
    for (char *l = conf; *l; l = next_line(l)) {
        int i = line_set(l, &v);
        if (i >= 0) {
            u32 k = 0;
            for (; k < 11 && v[k] > ' '; k++) val[i][k] = (char)low(v[k]);
            val[i][k] = 0;
            if (i == S_BACK) strcpy(val[i], val[i][0] == 'b' ? "black" : "grey");
        } else if (is_entry(l) && nent < 9) {
            u32 k = 0;
            while (*l == ' ' || *l == '\t') l++;
            for (; k < sizeof label[0] - 1 && l[k] != '='; k++) label[nent][k] = l[k];
            while (k && (label[nent][k - 1] == ' ' || label[nent][k - 1] == '\t')) k--;
            label[nent++][k] = 0;
        }
    }
}
/* setting i's line in conf made "NAME v": the last such line (the one the menu goes by), or a new one before the first entry */
static int put(int i, const char *v)
{
    char *at = 0, *e, *w, nl[32];
    for (char *l = conf; *l; l = next_line(l)) if (line_set(l, &w) == i) at = l;
    if (at) e = next_line(at);
    else { for (at = conf; *at && !is_entry(at); at = next_line(at)) ; e = at; }
    int k = snprintf(nl, sizeof nl, "%s %s\n", set[i].name, v);
    u32 rest = (u32)strlen(e) + 1;
    if ((u32)(at - conf) + (u32)k + rest > sizeof conf) return -1;
    memmove(at + k, e, rest);
    memcpy(at, nl, (u32)k);
    return 0;
}

/* "$VER: bootmenu X.Y[.Z][bN]" in the n bytes at p: a number to compare (a beta below its release), the text in out; 0: none */
static u32 version(const unsigned char *p, u32 n, char out[16])
{
    static const char tag[] = "$VER: bootmenu ";
    u32 a[4] = { 0, 0, 0, 255 }, f = 0, k = 0;
    out[0] = 0;
    for (u32 i = 0; i + sizeof tag + 16 < n; i++) {
        if (p[i] != '$' || memcmp(p + i, tag, sizeof tag - 1)) continue;
        for (p += i + sizeof tag - 1; k < 15 && *p > ' '; p++) {
            out[k++] = (char)*p;
            if (*p >= '0' && *p <= '9') { if (a[f] == 255 && f == 3) a[3] = 0; a[f] = a[f] * 10 + *p - '0'; }
            else if (*p == '.' && f < 2) f++;
            else if (*p == 'b') f = 3;
        }
        out[k] = 0;
        return a[0] << 24 | (a[1] & 255) << 16 | (a[2] & 255) << 8 | (a[3] & 255);
    }
    return 0;
}
#define V_BUTTONS (1u << 16 | 11)       /* 0.1b11: LMB and RMB */

static struct zp_bootpart bp;
static struct zp_bootvol vol;
static const char *why = "";
static int fail(const char *what, const char *reason) { dprintf(2, "bootconf: %s: %s\n", what, reason); return 1; }

/* DIR/NAME into malloc'd memory, or 0 with why */
static unsigned char *get(const char *dir, const char *name, u32 max, u32 *len)
{
    struct zp_bootfile bf;
    unsigned char *p = 0;
    if (zp_boot_cd(&vol, dir, &why) || zp_boot_find(&vol, name, &bf, &why)) return 0;
    if (bf.size > max) why = "too big";
    else if (!(p = malloc(bf.size + 1))) why = "out of memory";
    else if (zp_boot_read(&vol, &bf, 0, p, bf.size)) { free(p); p = 0; why = "a read error"; }
    else { p[bf.size] = 0; *len = bf.size; }
    zp_boot_file_free(&bf);
    return p;
}
/* DIR/NAME written, then read back through a new walk of the volume: 0, or 1 (said) */
static int write_back(const char *dir, const char *name, void *data, u32 n)
{
    zp_u32 date[3];
    char what[64];
    u32 got = 0;
    snprintf(what, sizeof what, "%s: %s%s%s", bp.name, dir, *dir ? "/" : "", name);
    zp_boot_date(date);
    zp_boot_close(&vol);
    int r = zp_bootpart_rw(&bp);
    if (r < 0) return fail(bp.name, r == -EBUSY ? "something has it mounted: nothing written (umount it first)" : zstrerror(r));
    if (zp_boot_open(&bp.f, "Zenix", &vol, &why)) return fail(bp.name, why);
    if (zp_boot_cd(&vol, dir, &why) || zp_boot_replace(&vol, name, n, zp_mem_src, data, date, &why)) return fail(what, why);
    zp_boot_close(&vol);
    bp.f.write = 0;
    if (zp_boot_open(&bp.f, "Zenix", &vol, &why)) return fail(bp.name, why);
    unsigned char *b = get(dir, name, n, &got);
    r = b && got == n && !memcmp(b, data, n);
    free(b);
    return r ? 0 : fail(what, "it does not read back as it was written");
}

static void show(const char *ver, u32 vn)
{
    oprintf("The boot menu on %s (bootmenu %s)\n", bp.name, *ver ? ver : "of an unknown version");
    for (int i = 0; i < NSET; i++) {
        int n = i == S_TIMEOUT ? 0 : number(val[i]);
        oprintf("  %-11s %s%s%s\n", set[i].name, val[i], n > 0 && n <= nent ? "   " : i == S_TIMEOUT ? " s" : "", n > 0 && n <= nent ? label[n - 1] : "");
    }
    oprintf("The entries\n");
    for (int i = 0; i < nent; i++) oprintf("  %d  %s\n", i + 1, label[i]);
    if (vn < V_BUTTONS) oprintf("The menu program there is older than LMB and RMB: \"bootconf -u\" brings the new one.\n");
}

/* a line typed: 0, or -1 at the end of the input */
static int ask(char *b, u32 max)
{
    u32 n = 0;
    char c;
    for (;;) {
        if (sys_read(0, &c, 1) != 1) return -1;
        if (c == '\n' || c == '\r') break;
        if (n < max - 1) b[n++] = c;
    }
    while (n && b[n - 1] == ' ') n--;
    b[n] = 0;
    return 0;
}

/* the menu program of the package zinstall in the place of the partition's: bootmenu, and its copies under the other names */
static int update_menu(u32 vn)
{
    static const char *const nm[] = { "bootmenu", "bootzenix", "bootamigaos" };
    u32 n = 0, old = 0;
    char nv[16], ov[16];
    unsigned char *p = (unsigned char *)zslurp(NEWMENU, 1u << 18, &n);
    if (!p) return fail(NEWMENU, "not there (zpkg -S zinstall brings it)");
    u32 v = version(p, n, nv);
    if (!v) return fail(NEWMENU, "not the boot menu");
    if (vn > v) { oprintf("The menu there is newer than %s (%s): nothing written.\n", NEWMENU, nv); return 0; }
    for (int i = 0; i < 3; i++) {
        unsigned char *o = get("", nm[i], 1u << 18, &old);
        if (!o) {                       /* (no such copy: none is made) */
            if (i == 0) return fail("bootmenu", why);
            continue;
        }
        int ours = version(o, old, ov) != 0, same = old == n && !memcmp(o, p, n);
        free(o);
        if (!ours) { oprintf("%s: not the boot menu: left alone\n", nm[i]); continue; }
        if (same) { oprintf("%s: %s already\n", nm[i], nv); continue; }
        if (write_back("", nm[i], p, n)) return 1;
        oprintf("%s: %s -> %s\n", nm[i], ov, nv);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int c, edit = 0, upd = 0, changed = 0, ch[NSET] = { 0 };
    char w[240], ver[16] = "", nv[12];
    u32 n = 0, vn = 0;
    zopt(argc, argv, USAGE);
    while ((c = zoptget(argc, argv, "eu", USAGE)) != -1) { if (c == 'e') edit = 1; else upd = 1; }
    argc -= zoptnext; argv += zoptnext;
    if ((edit && upd) || ((edit || upd) && argc) || argc % 2) zusage(USAGE);
    for (int a = 0; a < argc; a += 2) {
        int i = 0;
        for (; i < NSET && (!(word(argv[a], set[i].name)) || *word(argv[a], set[i].name)); i++) ;
        if (i == NSET) { dprintf(2, "bootconf: %s: no such setting\n", argv[a]); zusage(USAGE); }
    }
    if (sys_getuid()) return fail("the boot partition", "only root reads and writes it (sudo bootconf)");
    int r = zp_bootpart_find(&bp, w, sizeof w);
    if (r == -EEXIST) return fail("two AmigaDOS partitions with a Zenix folder", w);
    if (r == -EINVAL) return fail("no usable boot partition", w);
    if (r == -ENOENT) return fail("the boot partition", "none found: Zenix was not started by zenixboot from a disk (man zenixboot)");
    if (r) return fail("the disks", zstrerror(r));
    if (zp_boot_open(&bp.f, "Zenix", &vol, &why)) return fail(bp.name, why);
    unsigned char *p = get("", "bootmenu", 1u << 18, &n);
    if (p) { vn = version(p, n, ver); free(p); }
    if (upd) return update_menu(vn);
    if (!(p = get("S", "BootMenu.conf", CONFMAX, &n))) return fail("S/BootMenu.conf", why);
    if (strlen((char *)p) != n) return fail("S/BootMenu.conf", "not a text file");
    memcpy(conf, p, n + 1);
    if (n && conf[n - 1] != '\n' && n < CONFMAX) { conf[n] = '\n'; conf[n + 1] = 0; }
    parse();
    if (!nent) return fail("S/BootMenu.conf", "no entries in it");
    if (!argc) show(ver, vn);
    for (int a = 0; a < argc; a += 2)
        for (int i = 0; i < NSET; i++) {
            const char *s = word(argv[a], set[i].name);
            if (!s || *s) continue;
            if ((s = check(i, argv[a + 1], nv))) { dprintf(2, "bootconf: %s %s: %s\n", set[i].name, argv[a + 1], s); return 2; }
            if (strcmp(nv, val[i])) { strcpy(val[i], nv); ch[i] = changed = 1; }
        }
    if (edit) {
        oprintf("\nReturn keeps what is in brackets; Ctrl-C leaves everything as it was.\n");
        for (int i = 0; i < NSET; i++)
            for (;;) {
                char b[40];
                const char *s;
                oprintf("%s [%s]: ", set[i].ask, val[i]);
                oflush();
                if (ask(b, sizeof b)) { oprintf("\nNothing changed.\n"); return 1; }
                if (!b[0]) break;
                if ((s = check(i, b, nv))) { oprintf("  %s, please.\n", s); continue; }
                if (strcmp(nv, val[i])) { strcpy(val[i], nv); ch[i] = changed = 1; }
                break;
            }
    }
    if (!argc && !edit) return 0;
    if (!changed) { oprintf("Nothing changed.\n"); return 0; }
    for (int i = 0; i < NSET; i++) if (ch[i] && put(i, val[i])) return fail("S/BootMenu.conf", "it would be longer than the menu reads (4095 bytes)");
    if (write_back("S", "BootMenu.conf", conf, (u32)strlen(conf))) return 1;
    for (int i = 0; i < NSET; i++) if (ch[i]) oprintf("%s %s\n", set[i].name, val[i]);
    oprintf("Saved: it counts from the next start.\n");
    if (vn < V_BUTTONS && (ch[S_LMB] || ch[S_RMB])) oprintf("The menu program there is older than LMB and RMB: \"bootconf -u\" brings the new one.\n");
    return 0;
}
