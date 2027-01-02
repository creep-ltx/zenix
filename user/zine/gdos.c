/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's dos (DESIGN D57, docs/d57-zine-guest.md 12.4): real Zenix files through Zenix descriptors (a
 * FileHandle's fh_Buf is the descriptor), Amiga names through the prefix's assigns, locks that hold a Zenix path (never
 * a descriptor: NFD is 16), processes made by CreateNewProc. Written from the AmigaDOS Manual and the RKRM's dos
 * autodocs (behaviour), the NDK's names and numbers. */
#include "guest.h"
#include "disks.h"
#include "zprefix.h"
#include "zpath.h"

/* dos's error codes (dos/dos.h) */
#define ERROR_NO_FREE_STORE 103
#define ERROR_OBJECT_IN_USE 202
#define ERROR_OBJECT_EXISTS 203
#define ERROR_DIR_NOT_FOUND 204
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_INVALID_COMPONENT_NAME 210
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_DIRECTORY_NOT_EMPTY 216
#define ERROR_SEEK_ERROR 219
#define ERROR_DISK_FULL 221
#define ERROR_WRITE_PROTECTED 223
#define ERROR_READ_PROTECTED 224
#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006
#define MODE_READWRITE 1004
#define SHARED_LOCK -2
#define EXCLUSIVE_LOCK -1
#define FH_FD ZO_FileHandle_fh_Buf      /* where a handle's descriptor is (a console window's number too) */
#define FH_OWN 1                        /* fh_Arg2: the runtime opened the descriptor (Close closes it) */
#define FH_CON 2                        /* fh_Arg2: a console window (19.4): fh_Args its number in zcon.library */

#define THIS ((u8 *)EXEC(ZO_ExecBase_ThisTask))
static int is_proc(const u8 *t) { return t && P8(t, ZO_Node_ln_Type) == NT_PROCESS; }

static void ioerr(u32 e)
{
    u8 *t = THIS;
    if (is_proc(t))
        P32(t, ZO_Process_pr_Result2) = e;
}
static u32 dos_err(int e)
{
    switch (e < 0 ? -e : e) {
    case ENOENT: return ERROR_OBJECT_NOT_FOUND;
    case ENOTDIR: return ERROR_DIR_NOT_FOUND;
    case EEXIST: return ERROR_OBJECT_EXISTS;
    case EACCES: case EPERM: return ERROR_WRITE_PROTECTED;
    case ENOSPC: return ERROR_DISK_FULL;
    case ENOMEM: return ERROR_NO_FREE_STORE;
    case EISDIR: return ERROR_OBJECT_WRONG_TYPE;
    case ENOTEMPTY: return ERROR_DIRECTORY_NOT_EMPTY;
    case EBUSY: return ERROR_OBJECT_IN_USE;
    default: return ERROR_INVALID_COMPONENT_NAME;
    }
}
u32 g_IoErr(void) { return is_proc(THIS) ? P32(THIS, ZO_Process_pr_Result2) : 0; }
u32 g_SetIoErr(u32 e)
{
    u32 o = g_IoErr();
    ioerr(e);
    return o;
}

/* ---- the assigns (12.4): NAME: -> up to NDIR Zenix folders ---- */
#define NASSIGN 48                      /* 19 of ZINE's own, 12 common, 12 of the program (27.2), some for itself */
#define PMAX 256
#define NDIR 12                         /* (LIBS: starts with four, and programs add theirs) */
static struct { char name[32]; u8 mine; char *dir[NDIR]; } as[NASSIGN];    /* dir: each its own block; 0: none. mine: made while a set of disks
                                         * runs, for the programs it starts too */
static const char *adir(int i, int k) { return as[i].dir[k] ? as[i].dir[k] : ""; }
static void adir_free(int i, int k)
{
    if (as[i].dir[k])
        zx_FreeMem((u32)as[i].dir[k], strlen(as[i].dir[k]) + 1);
    as[i].dir[k] = 0;
}
static int adir_set(int i, int k, const char *d)         /* (d may be this assign's own: copied before the old one goes) */
{
    char *c = (char *)gx_alloc(strlen(d) + 1, MEMF_PUBLIC);
    if (!c)
        return 0;
    strcpy(c, d);
    adir_free(i, k);
    as[i].dir[k] = c;
    return 1;
}
static void as_drop(int i)
{
    for (int k = 0; k < NDIR; k++)
        adir_free(i, k);
    as[i].name[0] = as[i].mine = 0;
}
static char prefix[PMAX], progdir[PMAX];
static char wbdir[PMAX];                /* the user's Workbench folder, PREFIX/Workbench (23); "": none */

int ieq(const char *a, const char *b, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        u8 x = (u8)a[i], y = (u8)b[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return 0;
    }
    return 1;
}

static void assign(const char *name, const char *d0, const char *d1)
{
    int k = -1;
    for (int i = 0; i < NASSIGN; i++) {
        if (as[i].name[0] && strlen(as[i].name) == strlen(name) && ieq(as[i].name, name, strlen(name))) {
            k = i;
            break;
        }
        if (k < 0 && !as[i].name[0])
            k = i;
    }
    if (k < 0 || strlen(name) >= sizeof as[0].name) {
        gx_say("assign %s: no room (at most %d assigns)", name, NASSIGN);
        return;
    }
    if (!adir_set(k, 0, d0)) {
        gx_say("assign %s: no memory", name);
        return;
    }
    for (int j = 1; j < NDIR; j++)
        adir_free(k, j);
    strcpy(as[k].name, name);
    if (d1)
        adir_set(k, 1, d1);
}

/* ---- a set of disks (docs/d138-adf.md 8.7): each disk a volume of its own, its root the set's folder NUMBER ---- */
static struct vol { char *root; char name[32]; u32 node; } *vols;       /* node: its entry in dos's list; 0: no set */
static int nvol;
/* the volume an absolute path lies on: its number, or -1 (Zenix's own tree) */
static int vol_of(const char *p)
{
    for (int i = 0; i < nvol; i++) {
        u32 l = strlen(vols[i].root);
        if (!strncmp(p, vols[i].root, l) && (!p[l] || p[l] == '/'))
            return i;
    }
    return -1;
}

static int as_find(const char *n);
static void workbench(void);
static int assign_add(int i, const char *dir)       /* one folder more, the last looked in: 1, or 0: no room */
{
    for (int k = 1; i >= 0 && k < NDIR; k++)
        if (!as[i].dir[k])
            return adir_set(i, k, dir);
    return 0;
}

/* NAME: FOLDER [FOLDER...] set: 1, or 0 when it is no such line (an empty one or a comment is fine). own: a program's
 * own (27.2): the folders of a name every program needs go in front of the standard ones, the others' are replaced */
static int assign_line(char *l, int own)
{
    static const char *const std[] = { "LIBS", "FONTS", "C", "DEVS", "LOCALE", "S", "L" };
    char *w[1 + NDIR];
    int k = 0, front = 0;
    for (char *q = l; *q && *q != '#' && k < 1 + NDIR;) {
        while (*q == ' ' || *q == '\t')
            q++;
        if (!*q || *q == '#')
            break;
        int quo = *q == '"';
        w[k++] = q += quo;
        while (*q && (quo ? *q != '"' : *q != ' ' && *q != '\t'))
            q++;
        if (*q)
            *q++ = 0;
    }
    u32 nl = k ? strlen(w[0]) : 0;
    if (!k)
        return 1;
    if (k < 2 || nl < 2 || w[0][nl - 1] != ':')
        return 0;
    w[0][nl - 1] = 0;
    if (own && (as_find(w[0]) == 0 || as_find(w[0]) == 1))      /* SYS:, PROGDIR: */
        return 0;
    for (u32 i = 0; own && i < sizeof std / sizeof std[0]; i++)
        front |= strlen(std[i]) == nl - 1 && ieq(std[i], w[0], nl);
    int i = as_find(w[0]);
    if (front && i >= 0) {
        for (int n = k - 1; n > 0; n--) {
            adir_free(i, NDIR - 1);
            memmove(&as[i].dir[1], &as[i].dir[0], (NDIR - 1) * sizeof as[i].dir[0]);
            as[i].dir[0] = 0;
            if (!adir_set(i, 0, w[n])) {        /* (no memory: as before) */
                memmove(&as[i].dir[0], &as[i].dir[1], (NDIR - 1) * sizeof as[i].dir[0]);
                as[i].dir[NDIR - 1] = 0;
            }
        }
        return 1;
    }
    assign(w[0], w[1], k > 2 ? w[2] : 0);
    for (int n = 3; n < k; n++)
        assign_add(as_find(w[0]), w[n]);
    return 1;
}
/* the prefix's assigns file: "NAME: FOLDER [FOLDER...]" lines, a folder with a blank or a # in "...", # comments */
static void read_assigns(void)
{
    char p[PMAX];
    snprintf(p, sizeof p, "%s/assigns", prefix);
    u32 n;
    char *buf = zslurp(p, 65536, &n);
    if (!buf) {
        if (zerrno != ENOENT)
            gx_say("%s: %s", p, zwhy("cannot be read"));
        return;
    }
    for (char *l = buf, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e)
            *e++ = 0;
        if (!assign_line(l, 0))
            gx_say("%s/assigns: a line that is not NAME: FOLDER", prefix);
    }
    free(buf);
}
static void nocase(char *path);
/* a set of disks (d138 8.7): path is a set's folder (2), or a program inside a set or one started by a set's (1); else 0.
 * Its disks are the volumes from now on: SYS: is disk 1, whose C, S, L, Libs, Fonts and Devs come before the usual ones; DF0: is
 * disk 1 and then the others (a name that is not on it is looked for on them), DF1: ... the others; a name of ZINE's own stays ZINE's */
int gx_set(const char *path, char *root, u32 max)
{
    static const char *const no[] = { "SYS", "PROGDIR", "C", "S", "L", "DEVS", "LIBS", "FONTS", "ENV", "ENVARC", "LOCALE", "T", "RAM", "CLIPS",
                                      "Zenix", "NIL", "CON", "RAW", 0 };
    static const char *const fr[][2] = { { "C", "C" }, { "S", "S" }, { "L", "L" }, { "LIBS", "Libs" }, { "FONTS", "Fonts" }, { "DEVS", "Devs" } };
    struct dk_set *ds = malloc(sizeof *ds);
    char *p = malloc(PMAX), *q = malloc(2 * PMAX);
    struct ustat st;
    int kind = 0;
    if (!ds || !p || !q)
        gx_die("starting", zwhy("out of memory"));
    if (zrealpath(path, p, PMAX) >= 0) {
        kind = dk_read(p, ds) ? 2 : 0;
        for (char *e = p + strlen(p); !kind && (e = strrchr(p, '/')) != 0 && e > p; ) {         /* ".../2/x": the folder before the number */
            *e = 0;
            char *b = strrchr(p, '/');
            int k = b && b > p ? atoi(b + 1) : 0;
            if (k < 1 || k > DK_MAX || (u32)snprintf(q, 8, "%d", k) != strlen(b + 1) || strcmp(q, b + 1))
                continue;
            *b = 0;
            if (dk_read(p, ds) && k <= ds->n)
                kind = 1;
            else
                *b = '/';
        }
    }
    const char *env = getenv("ZINE_SET");
    if (!kind && env && strlen(env) < PMAX && dk_read(env, ds))
        strcpy(p, env), kind = 1;
    if (!kind)
        goto out;
    if (kind == 2 && (ds->way == DK_WAY_DISK || !(ds->d[0].kind & DK_FILES)))
        gx_die(path, "its first disk starts itself, which needs the whole machine: zine -t");
    setenv("ZINE_SET", p, 1);
    vols = (struct vol *)gx_alloc((u32)ds->n * sizeof *vols, MEMF_PUBLIC | MEMF_CLEAR);
    if (!vols)
        gx_die("starting", zwhy("out of memory"));
    for (int i = 0; i < ds->n; i++) {
        char n[8];
        if ((u32)snprintf(q, PMAX, "%s/%d", p, i + 1) >= PMAX || !(vols[i].root = strdup(q)))
            gx_die(p, zwhy("name too long"));
        snprintf(n, sizeof n, "DF%d", i);
        if (sys_stat(q, &st) < 0)       /* (an image only: nothing to read as files) */
            sys_mkdir(q);
        assign(n, q, 0);
        const char *v = ds->d[i].vol;
        int own = !v[0] || strlen(v) >= sizeof vols[i].name;
        for (int k = 0; !own && no[k]; k++)
            own = strlen(no[k]) == strlen(v) && ieq(no[k], v, strlen(v));
        for (int k = 0; !own && k < i; k++)
            own = strlen(vols[k].name) == strlen(v) && ieq(vols[k].name, v, strlen(v));
        strcpy(vols[i].name, own ? n : v);
        if (!own)
            assign(v, q, 0);
        if (i)
            assign_add(as_find("DF0"), q);
    }
    nvol = ds->n;
    assign("SYS", vols[0].root, 0);
    for (u32 i = 0; i < sizeof fr / sizeof fr[0]; i++) {
        snprintf(q, PMAX, "%s/%s", vols[0].root, fr[i][1]);
        nocase(q);
        if (sys_stat(q, &st) < 0 || (st.mode & S_IFMT) != S_IFDIR)
            continue;
        char *l = malloc(strlen(q) + 16);
        if (l)
            sprintf(l, "%s: \"%s\"", fr[i][0], q), assign_line(l, 1);
        free(l);
    }
    for (char *a = getenv("ZINE_SETAS") ? strdup(getenv("ZINE_SETAS")) : 0, *l = a, *e; l && *l; l = e) {     /* the assigns the script made */
        if ((e = strchr(l, '\n')) != 0)
            *e++ = 0;
        char *c = strchr(l, ':');
        if (c && assign_line(l, 0) && (*c = 0, as_find(l)) >= 0)
            as[as_find(l)].mine = 1;
    }
    if (root)
        snprintf(root, max, "%s", vols[0].root);
out:
    free(ds), free(p), free(q);
    return kind;
}
/* an assign made by a command (gcmd.c), or taken away: the programs a set starts get it too (an assign is the whole system's on
 * an Amiga). In the environment, one line each as the assigns file's */
void gx_set_assign(const char *name)
{
    int i = nvol ? as_find(name) : -1;
    if (!nvol)
        return;
    if (i >= 0)
        as[i].mine = 1;
    u32 n = 1;
    for (i = 0; i < NASSIGN; i++)
        for (int k = 0; as[i].name[0] && as[i].mine && k < NDIR && as[i].dir[k]; k++)
            n += (k ? 0 : strlen(as[i].name) + 2) + strlen(as[i].dir[k]) + 3;
    char *o = malloc(n), *q = o;
    if (!o)
        return;
    *q = 0;
    for (i = 0; i < NASSIGN; i++) {
        if (!as[i].name[0] || !as[i].mine)
            continue;
        q += sprintf(q, "%s:", as[i].name);
        for (int k = 0; k < NDIR && as[i].dir[k]; k++)
            q += sprintf(q, " \"%s\"", as[i].dir[k]);
        *q++ = '\n', *q = 0;
    }
    setenv("ZINE_SETAS", o, 1);
    free(o);
}
/* the program's own settings (27.2): its section "[PATH]" of PREFIX/programs, after the section of the program that
 * started it (ZINE_PARENT: its assigns only) */
u32 gx_own_stack;
void gx_own_settings(const char *path)
{
    char p[PMAX], me[PMAX];
    snprintf(p, sizeof p, "%s/programs", prefix);
    char *buf = zslurp(p, 65536, 0);
    if (!buf) {
        if (zerrno != ENOENT)
            gx_say("%s: %s", p, zwhy("cannot be read"));
        return;
    }
    const char *up = getenv("ZINE_PARENT");
    if (zrealpath(path, me, sizeof me) < 0)
        snprintf(me, sizeof me, "%s", path);
    if (up && !strcmp(up, me))
        up = 0;
    for (int own = !up, some = 0; own < 2; own++) {
        int in = 0;
        for (char *l = buf; *l;) {
            char *e = strchr(l, '\n'), *x = e ? e : l + strlen(l);
            *x = 0;
            if (*l == '[') {
                char *c = strrchr(l, ']');
                const char *w = own ? me : up;
                in = c && (u32)(c - l - 1) == strlen(w) && !memcmp(l + 1, w, (u32)(c - l - 1));
            } else if (in) {
                char *q = l;
                while (*q == ' ' || *q == '\t')
                    q++;
                char c = *q && strlen(q) < PMAX * NDIR ? *q : 0, *t = c == 'a' ? strdup(q) : 0;      /* (read twice) */
                if (t && !strncmp(t, "assign ", 7) && assign_line(t + 7, 1))
                    some |= own;
                else if (own && !strncmp(q, "stack ", 6))
                    gx_own_stack = (u32)atoi(q + 6);
                else if (own && *q && *q != '#')
                    gx_say("%s: not understood: %s", p, q);
                free(t);
            }
            if (!e)
                break;
            *e = '\n';
            l = e + 1;
        }
        if (own && some && !up)
            setenv("ZINE_PARENT", me, 1);
    }
    free(buf);
}

/* T: and RAM: a folder of this user's own (zprefix.c zp_tmp) */
static void tmpdir(char *out)
{
    if (zp_tmp(out, PMAX) < 0) {
        gx_say("%s is not this user's own folder: T: and RAM: point nowhere", out);
        snprintf(out, PMAX, "/nonexistent");
    }
}

static char tdir[PMAX];
const char *gx_prefix(void) { return prefix; }
const char *gx_tdir(void) { return tdir; }        /* T:'s folder, checked ("/nonexistent" when refused) */
static void nocase(char *path);
/* a whole font in the folder: NAME.font and the folder NAME beside it. Not a NAME.font alone (29.24): the program would take
 * for installed what it is about to install */
static int font_beside(const char *dir)
{
    int fd = sys_open(dir, O_RDONLY), found = 0;
    struct udirent d;
    struct ustat st;
    char p[PMAX];
    while (!found && fd >= 0 && sys_readdir(fd, &d) > 0) {
        u32 n = strlen(d.name);
        if (n < 6 || !ieq(d.name + n - 5, ".font", 5) || (u32)snprintf(p, sizeof p, "%s/%s", dir, d.name) >= sizeof p)
            continue;
        p[strlen(p) - 5] = 0;
        nocase(p);
        found = sys_stat(p, &st) >= 0 && (st.mode & S_IFMT) == S_IFDIR;
    }
    if (fd >= 0)
        sys_close(fd);
    return found;
}
/* the program's folder: PROGDIR:, and its Libs and Fonts as the last folders of LIBS: and FONTS: (23.26): an archive
 * brings there what its reader was to copy to the system's own */
void gx_progdir(const char *d)
{
    static const char *const own[][2] = { { "LIBS", "Libs" }, { "FONTS", "Fonts" } };
    struct ustat st;
    char p[PMAX], dir[PMAX];
    if (zrealpath(d, dir, sizeof dir) < 0)      /* ("./" and ".." say nothing in an Amiga path; 29.15) */
        snprintf(dir, sizeof dir, "%s", d);
    assign("PROGDIR", dir, 0);
    snprintf(progdir, sizeof progdir, "%s", dir);
    for (u32 i = 0; i < 2; i++) {
        if ((u32)snprintf(p, sizeof p, "%s/%s", dir, own[i][1]) >= sizeof p)
            continue;
        nocase(p);
        if (sys_stat(p, &st) >= 0 && (st.mode & S_IFMT) == S_IFDIR)
            assign_add(as_find(own[i][0]), p);
    }
    if (font_beside(dir))
        assign_add(as_find("FONTS"), dir);      /* (25.8: a font that lies beside the program, for its installer to copy) */
}

void gx_dos_init(void)
{
    const char *home = getenv("HOME");
    char p[PMAX], q[PMAX];
    if (zp_where(prefix, sizeof prefix) < 0)
        gx_die("the prefix", zwhy("name too long"));
    zp_make(prefix);
    snprintf(p, sizeof p, "%s/SYS", prefix);
    assign("SYS", p, 0);
    assign("PROGDIR", p, 0);            /* (its place, before the files fill the table: gx_progdir) */
    static const char *const sysa[][2] = { { "C", "C" }, { "S", "S" }, { "L", "L" },
                                           { "DEVS", "Devs" }, { "ENVARC", "Envarc" }, { "LOCALE", "Locale" } };
    for (u32 i = 0; i < sizeof sysa / sizeof sysa[0]; i++) {
        snprintf(q, sizeof q, "%s/SYS/%s", prefix, sysa[i][1]);
        /* (C:Installer, the package's: 26.1; DEVS: AHI's driver and the package's ahi.device, D141) */
        assign(sysa[i][0], q, !i ? "/lib/zine/installer" : i == 3 ? "/lib/zine/ahi" : 0);
    }
    snprintf(q, sizeof q, "%s/SYS/Libs", prefix);       /* LIBS: the prefix's (a user's own MUI first), then OpenMUI's
                                                         * package (16.3) */
    assign("LIBS", q, "/lib/zine/openmui/Libs");
    snprintf(q, sizeof q, "%s/SYS/Fonts", prefix);      /* FONTS: the prefix's, then the desktop's (15.2) */
    assign("FONTS", q, "/usr/share/fonts/amiga");
    snprintf(p, sizeof p, "%s/ENV", prefix);            /* ENV: then ENVARC: (15.14 review 12) */
    snprintf(q, sizeof q, "%s/SYS/Envarc", prefix);
    assign("ENV", p, q);
    snprintf(q, sizeof q, "%s/Work", prefix);
    assign("Work", q, 0);
    assign("Home", home && *home ? home : "/", 0);
    assign("Zenix", "/", 0);
    tmpdir(q);
    snprintf(tdir, sizeof tdir, "%s", q);
    assign("T", q, 0);
    assign("RAM", q, 0);
    if (strcmp(q, "/nonexistent")) {    /* CLIPS: clipboard.device's units (17.6), RAM:Clipboards as on AmigaOS */
        char c[PMAX];
        snprintf(c, sizeof c, "%s/Clipboards", q);
        sys_mkdir(c);
        assign("CLIPS", c, 0);
        char e[PMAX];                   /* RAM:Env, where ENV: is on an Amiga (Eddy writes "ram:env/...") */
        snprintf(c, sizeof c, "%s/Env", q);
        snprintf(e, sizeof e, "%s/ENV", prefix);
        if (sys_symlink(e, c) == -EEXIST && sys_unlink(c) >= 0)     /* (another prefix's, from an earlier run) */
            sys_symlink(e, c);
    }
    workbench();
    read_assigns();
    gx_port_init(gx_hport, 0, 0);
    gx_port_init(gx_cport, 0, 0);
    gx_port_init(gx_fport, 0, 0);
    gx_port_init(gx_vport, 0, 0);
    gx_hport[ZO_MsgPort_mp_Flags] = gx_cport[ZO_MsgPort_mp_Flags] = gx_vport[ZO_MsgPort_mp_Flags] = gx_fport[ZO_MsgPort_mp_Flags] = 2;     /* PA_IGNORE */
    G.in_fh = gx_fh_new(0, 0);
    G.out_fh = gx_fh_new(1, 0);
}

/* S:User-Startup (26.2): its Assign lines, and nothing else of it. A name that is there already stays (ADD adds to it), a
 * folder that is not there or lies on a volume nobody has is passed over, and four places stay free for the program */
void gx_user_startup(void)
{
    char p[PMAX];
    struct ustat st;
    snprintf(p, sizeof p, "%s/SYS/S", prefix);
    if ((strcat(p, "/User-Startup"), nocase(p), sys_stat(p, &st)) < 0)
        return;
    char *t = zslurp(p, 65536, 0);
    struct za_cmd *c = t ? malloc(sizeof *c) : 0;
    for (char *l = t; c && l && *l;) {
        char *e = strchr(l, '\n');
        if (za_parse(l, e ? (u32)(e - l) : strlen(l), c) > 0 && c->n && !c->remove) {
            int i = as_find(c->name), room = 0;
            for (int k = 0; k < NASSIGN; k++)
                room += !as[k].name[0];
            for (u32 k = 0; k < c->n && (i < 0 ? room > 4 : c->add || k); k++) {
                const char *v = strchr(c->dir[k], ':');
                char n[32];
                u32 nl = v ? (u32)(v - c->dir[k]) : 0;
                if (!nl || nl >= sizeof n)
                    continue;
                memcpy(n, c->dir[k], nl), n[nl] = 0;
                if (as_find(n) < 0 || gx_path(c->dir[k], p, sizeof p) < 0 || sys_stat(p, &st) < 0 || (st.mode & S_IFMT) != S_IFDIR)
                    continue;
                int have = 0;
                for (int j = 0; i >= 0 && j < NDIR; j++)
                    have |= as[i].dir[j] && !strcmp(as[i].dir[j], p);
                if (i < 0)
                    assign(c->name, p, 0), i = as_find(c->name), c->add = 1;
                else if (!have)
                    assign_add(i, p);
            }
        }
        l = e ? e + 1 : 0;
    }
    free(c), free(t);
}

/* rest (after NAME:) onto dir as a Zenix path: AmigaDOS's '/' at the start or after another '/' goes up one */
static int join(char *out, u32 max, const char *dir, const char *rest)
{
    u32 n = (u32)snprintf(out, max, "%s", dir);
    if (n >= max)
        return -ENAMETOOLONG;
    const char *r = rest;
    while (*r) {
        const char *e = strchr(r, '/');
        u32 l = e ? (u32)(e - r) : strlen(r);
        const char *part = l ? r : "..";
        u32 pl = l ? l : 2;
        char *up = !l && nvol ? strrchr(out, '/') : 0;
        if (up && up > out) {           /* (a set's disks: whole paths, so the place can be compared with the disk's root) */
            *up = 0, n = (u32)(up - out);
            if (!e)
                break;
            r = e + 1;
            continue;
        }
        if (n + 1 + pl >= max)
            return -ENAMETOOLONG;
        if (n && out[n - 1] != '/')
            out[n++] = '/';
        memcpy(out + n, part, pl);
        n += pl;
        out[n] = 0;
        if (!e)
            break;
        r = e + 1;
    }
    return 0;
}

/* the last part found without regard to case when the exact name is not there (AmigaDOS's names) */
/* one name in folder dir found without case: put in place of name (the same length) when there is one */
static int nocase1(const char *dir, char *name)
{
    int fd = sys_open(*dir ? dir : "/", O_RDONLY), found = 0;
    struct udirent d;
    u32 n = strlen(name);
    while (fd >= 0 && sys_readdir(fd, &d) > 0)
        if (strlen(d.name) == n && ieq(d.name, name, n)) {
            memcpy(name, d.name, n);
            found = 1;
            break;
        }
    if (fd >= 0)
        sys_close(fd);
    return found;
}
/* the path as AmigaDOS finds it, without case (18: every part of it, not only the last: "PROGDIR:Images/x" finds
 * "images/x"); a path that is there as written costs one lstat */
static void nocase(char *path)
{
    struct ustat st;
    if (sys_lstat(path, &st) >= 0)
        return;
    char *last = strrchr(path, '/');
    if (last && last > path) {          /* the usual case: the folder is there as written, only the last part not */
        *last = 0;
        int there = sys_lstat(path, &st) >= 0;
        if (there)
            nocase1(path, last + 1);
        *last = '/';
        if (there)
            return;
    }
    for (char *s = strchr(path + 1, '/'), *prev = path; ; s = strchr(s + 1, '/')) {
        if (s)
            *s = 0;
        int ok = sys_lstat(path, &st) >= 0;
        if (!ok) {                      /* this part: looked for in the folder before it */
            char *b = strrchr(path, '/');
            if (b && b >= prev) {
                *b = 0;
                ok = nocase1(path, b + 1);
                *b = '/';
            }
        }
        if (s)
            *s = '/';
        if (!ok || !s)
            return;                     /* (a part not there: the rest is a new name, as written) */
        prev = s;
    }
}

/* ---- the user's own Workbench (23, zine workbench FOLDER): PREFIX/Workbench, a link to a folder that holds its Libs,
 * Classes, Fonts, Locale, C and Devs, each the last folder its assign looks in: only what nothing before it has is
 * taken from there. Read only for the program, whatever the files' own bits say */
static void workbench(void)
{
    static const char *const d[][2] = { { "LIBS", "Libs" }, { "LIBS", "Classes" }, { "FONTS", "Fonts" },
                                        { "LOCALE", "Locale" }, { "C", "C" }, { "DEVS", "Devs" },
                                        { "KEYMAPS", "Devs/Keymaps" }, { "PRINTERS", "Devs/Printers" } };  /* (as its startup makes them) */
    struct ustat st;
    char p[PMAX];
    if ((u32)snprintf(wbdir, sizeof wbdir, "%s/Workbench", prefix) >= sizeof wbdir || sys_stat(wbdir, &st) < 0) {
        wbdir[0] = 0;
        return;
    }
    for (u32 i = 0; i < sizeof d / sizeof d[0]; i++) {
        if ((u32)snprintf(p, sizeof p, "%s/%s", wbdir, d[i][1]) >= sizeof p)
            continue;
        nocase(p);
        if (sys_stat(p, &st) >= 0 && (st.mode & S_IFMT) == S_IFDIR)
            i < 6 ? assign_add(as_find(d[i][0]), p) : assign(d[i][0], p, 0);
    }
    gx_v47();                           /* its programs ask for AmigaOS 3.2's libraries */
}
int gx_in_wb(const char *path)
{
    u32 n = strlen(wbdir);
    return n && !strncmp(path, wbdir, n) && (!path[n] || path[n] == '/');
}
/* a new name in a folder that only a later folder of its assign has (ENV:prog/x where ENVARC: alone has prog, LIBS: the
 * same): that folder is made in the first one, as AmigaOS's ENV: has a copy of all of ENVARC:. A file of ENV: that is
 * ENVARC:'s until now is written in ENV: too: ENVARC:'s stays what it was */
static void in_front(const char *a, char *out)
{
    const char *c = strchr(a, ':');
    char n[32];
    struct ustat st;
    if (!c || c == a || c - a >= (int)sizeof n)
        return;
    memcpy(n, a, (u32)(c - a)), n[c - a] = 0;
    int i = as_find(n);
    u32 l = i >= 0 && as[i].dir[1] ? strlen(as[i].dir[0]) : 0, m = l && ieq(n, "ENV", 4) ? strlen(as[i].dir[1]) : 0;
    if (m && !strncmp(out, as[i].dir[1], m) && out[m] == '/' && l + strlen(out + m) < PMAX) {
        memmove(out + l, out + m, strlen(out + m) + 1);
        memcpy(out, as[i].dir[0], l);
    }
    char *e = l ? strrchr(out, '/') : 0;
    if (!e || e <= out + l || strncmp(out, as[i].dir[0], l) || out[l] != '/')
        return;
    *e = 0;
    for (int k = 1; sys_stat(out, &st) < 0 && k < NDIR && as[i].dir[k]; k++) {
        char q[PMAX];
        if ((u32)snprintf(q, sizeof q, "%s%s", as[i].dir[k], out + l) >= sizeof q || sys_stat(q, &st) < 0 || (st.mode & S_IFMT) != S_IFDIR)
            continue;
        for (char *s = out + l + 1;; s++)
            if (!*s || *s == '/') {
                char was = *s;
                *s = 0;
                if (sys_mkdir(out) >= 0)
                    gx_inst_note('+', out, 0);
                *s = was;
                if (!was)
                    break;
            }
    }
    *e = '/';
}
/* gx_path for a file that is to be written, made, renamed or deleted: -EACCES in the user's Workbench */
int gx_wpath(const char *a, char *out, u32 max)
{
    int r = gx_path(a, out, max);
    if (r >= 0 && (gx_in_wb(out) || gx_inst_out(out, 0) < 0))
        return -EACCES;
    if (r >= 0)
        in_front(a, out);
    return r;
}

/* an Amiga name as a Zenix path: "NAME:rest" through the assigns (each folder of NAME in turn, the first that holds
 * it), ":rest" on SYS:, a name without a volume relative to the current directory's lock (or Zenix's own) */
static const char *lk_abs(u32 lk, char *buf);
static int path2(const char *a, char *out, u32 max);
/* (23.28) a volume or assign nobody has: the program's own folder, when it has that name or holds what is asked for there,
 * from now on: the assign its installer was to make (the whole machine does so too). Else its name is kept for the last line */
char gx_vol_gone[32];
static int own_volume(const char *a, u32 nl, char *out, u32 max)
{
    char n[32];
    struct ustat st;
    if (nl >= sizeof n)
        return 0;
    memcpy(n, a, nl), n[nl] = 0;
    if (strchr(n, '/'))
        return 0;
    for (int i = 0; a[nl + 1] && i < nvol; i++) {       /* (d138 8.5: a disk of the set that has what is asked for) */
        if (join(out, max, vols[i].root, a + nl + 1))
            continue;
        nocase(out);
        if (sys_lstat(out, &st) < 0 || vol_of(out) != i)
            continue;
        gx_say("%s: is not among the disks: taken as %s:, which has %s", n, vols[i].name, a + nl + 1);
        assign(n, vols[i].root, 0);
        return as_find(n) >= 0;
    }
    const char *b = strrchr(progdir, '/');
    b = b ? b + 1 : progdir;
    int own = progdir[0] && strlen(b) == nl && ieq(b, a, nl);
    if (progdir[0] && !own && a[nl + 1] && !join(out, max, progdir, a + nl + 1)) {
        nocase(out);
        own = sys_lstat(out, &st) >= 0;
    }
    if (!own) {
        strcpy(gx_vol_gone, n);
        return 0;
    }
    gx_say("%s: is taken as the program's own folder (no such volume or assign)", n);
    assign(n, progdir, 0);
    return as_find(n) >= 0;
}
int gx_path(const char *a, char *out, u32 max)
{
    if (!a)
        return -EINVAL;
    char u[PMAX];                       /* AmigaDOS names are Latin-1, Zenix's UTF-8 (13.3) */
    u32 n = 0;
    for (const u8 *p = (const u8 *)a; *p; p++) {
        if (n + 3 >= sizeof u)
            return -ENAMETOOLONG;
        if (*p >= 0x80) {
            u[n++] = (char)(0xC0 | *p >> 6);
            u[n++] = (char)(0x80 | (*p & 0x3F));
        } else
            u[n++] = (char)*p;
    }
    u[n] = 0;
    return path2(u, out, max);
}
/* rest onto the folder base: -ENOENT when it climbs over the root of the disk base is on (a set's) */
static int under(char *out, u32 max, const char *base, const char *rest)
{
    int v = vol_of(base), r = join(out, max, base, rest);
    if (r)
        return r;
    if (v >= 0 && vol_of(out) != v)
        return -ENOENT;
    nocase(out);
    return 0;
}
static int path2(const char *a, char *out, u32 max)
{
    const char *c = strchr(a, ':');
    u32 nl = c ? (u32)(c - a) : 0;
    if (!nl) {
        u8 *t = THIS;
        u32 cd = is_proc(t) ? P32(t, ZO_Process_pr_CurrentDir) : 0;
        char *b = nvol ? malloc(PMAX) : 0;
        const char *base = b ? lk_abs(cd, b) : cd ? (const char *)((cd << 2) + ZO_FileLock_SIZEOF) : ".";
        if (c) {                        /* ":x": the root of the disk the current folder is on; else SYS: (as[0], set first) */
            int v = b ? vol_of(base) : -1;
            base = v >= 0 ? vols[v].root : adir(0, 0);
        }
        int r = under(out, max, base, c ? c + 1 : a);
        free(b);
        return r;
    }
    for (int i = 0; i < NASSIGN; i++) {
        if (!as[i].name[0] || strlen(as[i].name) != nl || !ieq(as[i].name, a, nl))
            continue;
        for (int k = 0; k < NDIR && as[i].dir[k]; k++) {   /* the first folder holding it; none: the first (a new
                                                             * file goes there, as AmigaDOS's multi-assigns) */
            int r = under(out, max, adir(i, k), c + 1);
            if (r)
                return r;
            struct ustat st;
            if (!as[i].dir[1] || sys_lstat(out, &st) >= 0)
                return 0;
        }
        return under(out, max, adir(i, 0), c + 1);
    }
    if (nl == 3 && ieq(a, "NIL", 3) && !c[1]) {
        snprintf(out, max, "/dev/null");
        return 0;
    }
    return own_volume(a, nl, out, max) ? path2(a, out, max) : -ENOENT;
}

/* ---- FileHandles and locks ---- */
u32 gx_fh_new(int fd, int own)
{
    u8 *fh = (u8 *)gx_alloc(ZO_FileHandle_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
    if (!fh)
        return 0;
    P32(fh, FH_FD) = P32(fh, ZO_FileHandle_fh_Args) = (u32)fd;
    P32(fh, ZO_FileHandle_fh_Arg2) = own ? FH_OWN : 0;
    if (!own && sys_isatty(fd))
        P32(fh, ZO_FileHandle_fh_Type) = (u32)gx_hport;     /* packets to the terminal (23.7) */
    if (own)                            /* a file's go to gx_fport, which knows the handle by its fh_Arg1 (25.3) */
        P32(fh, ZO_FileHandle_fh_Type) = (u32)gx_fport, P32(fh, ZO_FileHandle_fh_Args) = (u32)fh;
    P32(fh, ZO_FileHandle_fh_Pos) = 0xFFFFFFFFu;
    P32(fh, ZO_FileHandle_fh_End) = 0xFFFFFFFFu;
    return (u32)fh >> 2;
}
/* Files open at once (23.30): a process has NFD descriptors, an Amiga program as many files as it likes. NPLAIN of the
 * files opened by name hold a descriptor; past that the one used longest ago is parked: its descriptor closed, its
 * place kept, both back when it is used next. Private fields: fh_Link the next such handle, fh_Funcs the place of a
 * parked one, fh_Func2 when it was used, fh_Func3 its path (0: never parked), fh_Buf PARKED */
#define NPLAIN 8
#define PARKED -2
static u32 named, nplain, used;         /* (the first handle, an address) */
static void park(void)
{
    u32 best = 0;
    struct ustat st;
    for (u32 h = named; h; h = P32(h, ZO_FileHandle_fh_Link)) {
        int fd = (int)P32(h, FH_FD);
        if (fd >= 0 && P32(h, ZO_FileHandle_fh_Func3) && (!best || P32(h, ZO_FileHandle_fh_Func2) < P32(best, ZO_FileHandle_fh_Func2)) &&
            sys_fstat(fd, &st) == 0 && (st.mode & S_IFMT) == S_IFREG)
            best = h;
    }
    int fd = best ? (int)P32(best, FH_FD) : -1, at = fd >= 0 ? sys_lseek(fd, 0, 1) : -1;
    if (at < 0)
        return;
    P32(best, ZO_FileHandle_fh_Funcs) = (u32)at;
    P32(best, FH_FD) = (u32)PARKED;
    sys_close(fd);
    nplain--;
}
static int open_rw(const char *p)
{
    int fd = gx_in_wb(p) || gx_inst_ro(p) ? -EACCES : sys_open(p, O_RDWR);
    return fd < 0 && fd != -EISDIR ? sys_open(p, O_RDONLY) : fd;
}
static int fd_of(u32 fh)
{
    if (!fh)
        return -1;
    u8 *f = (u8 *)(fh << 2);
    if (P32(f, ZO_FileHandle_fh_Func2))
        P32(f, ZO_FileHandle_fh_Func2) = ++used;
    if ((int)P32(f, FH_FD) == PARKED) {
        int fd = open_rw((const char *)P32(f, ZO_FileHandle_fh_Func3));
        if (fd < 0)
            return -1;
        sys_lseek(fd, (s32)P32(f, ZO_FileHandle_fh_Funcs), 0);
        P32(f, FH_FD) = (u32)fd;
        if (++nplain > NPLAIN)
            park();
    }
    return (int)P32(f, FH_FD);
}
/* path p is renamed to q, or deleted (q 0): its open handles follow, a deleted one's descriptor stays open */
static void fh_moved(const char *p, const char *q)
{
    for (u32 h = named; h; h = P32(h, ZO_FileHandle_fh_Link)) {
        char *k = (char *)P32(h, ZO_FileHandle_fh_Func3);
        if (!k || strcmp(k, p))
            continue;
        char *n = q ? (char *)c_AllocVec(strlen(q) + 1, MEMF_PUBLIC) : 0;
        if (n)
            strcpy(n, q);
        else if (q)
            continue;
        else
            fd_of(h >> 2);
        P32(h, ZO_FileHandle_fh_Func3) = (u32)n;
        c_FreeVec((u32)k);
    }
}
static int win_of(u32 fh) { return fh && gx_zc && (P32(fh << 2, ZO_FileHandle_fh_Arg2) & FH_CON) ? fd_of(fh) : -1; }
/* the program's own terminal while its keys are raw goes through zcon.library too (23.7): the Amiga's key codes and
 * window bounds, Latin-1. ttycon its number there, -1 none yet */
static int ttycon = -1, ttyraw;
static int con_of(u32 fh)
{
    int w = win_of(fh);
    return w >= 0 || !ttyraw || !fh || P32(fh << 2, ZO_FileHandle_fh_Type) != (u32)gx_hport ? w : ttycon;
}
static u32 con_fh(int id)
{
    u32 fh = gx_fh_new(id, 0);
    if (fh)
        P32(fh << 2, ZO_FileHandle_fh_Arg2) = FH_CON, P32(fh << 2, ZO_FileHandle_fh_Type) = (u32)gx_cport;
    else
        gx_zc->close(id);
    return fh;
}
/* CON:x/y/w/h/title/options and RAW: (19.4): a terminal window of zcon.library's; 0 when there is none (the
 * library or the kernel's TTYC_MODE missing, all four in use: IoErr set) */
static int lastcon = -1;               /* the console window opened last, while its handle is open */
u32 gx_con_h(u32 id)                    /* a packet's handle: the console port's packets name the window, not a FileHandle */
{
    static u8 h[ZO_FileHandle_SIZEOF] __attribute__((aligned(4)));
    if (id == ~0u)
        id = (u32)lastcon;
    if (!gx_zc || id > 255)
        return 0;
    P32(h, FH_FD) = P32(h, ZO_FileHandle_fh_Args) = id, P32(h, ZO_FileHandle_fh_Arg2) = FH_CON;
    return (u32)h >> 2;
}
u32 gx_con_open(const char *spec)
{
    if (!gx_zcon())
        return 0;
    int id = gx_zc->open(spec, G.name);
    if (id < 0) {
        ioerr(id == -ENOTSUP ? ERROR_OBJECT_WRONG_TYPE : id == -ENOMEM ? ERROR_NO_FREE_STORE : ERROR_OBJECT_IN_USE);
        return 0;
    }
    lastcon = id;
    return con_fh(id);
}
/* a CLI guest started by the desktop (zdesk's Amiga menu sets ZINE_CONSOLE=window): no terminal, so Input() and
 * Output() are one console window, opened at the first read or write (the title: the program's name) */
void gx_con_std(void)
{
    const char *cw = getenv("ZINE_CONSOLE");
    u32 in = cw && !strcmp(cw, "window") ? gx_con_open("CON://///AUTO/CLOSE/WAIT") : 0;
    if (!in)
        return;
    gx_zc->ref(fd_of(in));
    u32 out = con_fh(fd_of(in));
    if (!out) {
        zx_FreeMem(in << 2, ZO_FileHandle_SIZEOF);
        gx_zc->close(fd_of(in));        /* (con_fh dropped the second reference) */
        return;
    }
    zx_FreeMem(G.in_fh << 2, ZO_FileHandle_SIZEOF);     /* the terminal's two, never handed out yet */
    zx_FreeMem(G.out_fh << 2, ZO_FileHandle_SIZEOF);
    G.in_fh = in, G.out_fh = out;
}

u32 g_Input(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_CIS) : G.in_fh; }
u32 c_Output(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_COS) : G.out_fh; }

/* a handle on fd (closed without memory for it) that knows its file's path, in fh_Func3: NameFromFH and its like
 * (gdosm.c, 22.7); without memory for the path the handle has none */
static u32 fh_named(int fd, const char *p)
{
    u32 fh = gx_fh_new(fd, 1), n = strlen(p) + 1;
    if (!fh) {
        sys_close(fd);
        ioerr(ERROR_NO_FREE_STORE);
        return 0;
    }
    if (!strcmp(p, "/dev/null"))
        P32(fh << 2, ZO_FileHandle_fh_Type) = 0;        /* (NIL: has no handler, and programs look) */
    char *k = (char *)c_AllocVec(n, MEMF_PUBLIC);
    if (k)
        memcpy(k, p, n);
    P32(fh << 2, ZO_FileHandle_fh_Func3) = (u32)k;
    P32(fh << 2, ZO_FileHandle_fh_Func2) = ++used;
    P32(fh << 2, ZO_FileHandle_fh_Link) = named;
    named = fh << 2;
    if (++nplain > NPLAIN)
        park();
    return fh;
}
u32 gx_open_path(const char *p)
{
    int fd = open_rw(p);
    if (fd < 0) {
        ioerr(dos_err(fd));
        return 0;
    }
    return fh_named(fd, p);
}

u32 g_Open(const char *name, s32 mode)
{
    char p[PMAX];
    if (!name)
        return 0;
    if (ieq(name, "KCON:", 5) || ieq(name, "KRAW:", 5)) /* KingCON's names for the same windows */
        name++;
    int kon = ieq(name, "KON:", 4);     /* (zcon.library reads from the fifth character) */
    if (kon || ieq(name, "CON:", 4) || ieq(name, "RAW:", 4)) {    /* a window (19.4); without zcon.library the terminal */
        u32 fh = gx_con_open(name);
        if (fh || gx_zc)
            return fh;
    }
    if (!strcmp(name, "*") || ieq(name, "CONSOLE:", 9) || kon || ieq(name, "CON:", 4) || ieq(name, "RAW:", 4)) {
        int id = win_of(c_Output());    /* the program's console is a window (the desktop's start): that one */
        /* started as the Workbench does (no CLI): the window it opened itself and made its console (SAS/C's start:
         * CON:, pr_ConsoleTask, then "*" for its error output), or its messages were lost (23.26) */
        if (id < 0 && is_proc(THIS) && !P32(THIS, ZO_Process_pr_CLI) && P32(THIS, ZO_Process_pr_ConsoleTask))
            id = lastcon;
        if (id >= 0) {
            gx_zc->ref(id);
            return con_fh(id);
        }
        return mode == MODE_OLDFILE ? gx_fh_new(0, 0) : gx_fh_new(1, 0);    /* the guest's terminal (13.3) */
    }
    int r = gx_path(name, p, sizeof p);
    if (r < 0) {
        ioerr(r == -ENOENT ? ERROR_DIR_NOT_FOUND : ERROR_INVALID_COMPONENT_NAME);
        return 0;
    }
    int make = mode == MODE_NEWFILE || mode == MODE_READWRITE, no = make && (gx_in_wb(p) || gx_inst_out(p, 1) < 0);
    if (make && !no && (mode == MODE_NEWFILE || sys_stat(p, &(struct ustat){ 0 }) < 0))
        in_front(name, p);
    int was = make ? gx_inst_was(p) : -1;
    int fd = !make ? open_rw(p) :  /* (never a folder: AS-Quadrille opens "") */
             no ? -EACCES : sys_open(p, mode == MODE_NEWFILE ? O_RDWR | O_CREAT | O_TRUNC : O_RDWR | O_CREAT);
    if (fd < 0) {
        u32 l = strlen(name);
        if (fd == -ENOENT && l > 11 && ieq(name, "FONTS:", 6) && ieq(name + l - 5, ".font", 5) && !strchr(name, '/'))
            gx_miss(name + 6);      /* (24) a font it asked for */
        ioerr(dos_err(fd));
        return 0;
    }
    if (was >= 0)
        gx_inst_note(was ? '=' : '+', p, 0);
    return fh_named(fd, p);
}

u32 g_Close(u32 fh)
{
    if (!fh)
        return 1;
    u8 *f = (u8 *)(fh << 2);
    if (win_of(fh) >= 0) {
        if (win_of(fh) == lastcon)
            lastcon = -1;
        gx_reads_end((u32)win_of(fh));
        gx_zc->close(win_of(fh));
    } else if (P32(f, ZO_FileHandle_fh_Arg2) & FH_OWN)
        sys_close((int)P32(f, FH_FD));      /* (a parked one's: no descriptor, nothing) */
    for (u32 *l = &named; *l; l = &P32(*l, ZO_FileHandle_fh_Link))
        if (*l == (u32)f) {
            nplain -= (int)P32(f, FH_FD) >= 0;
            *l = P32(f, ZO_FileHandle_fh_Link);
            break;
        }
    if (P32(f, ZO_FileHandle_fh_Func3))
        c_FreeVec(P32(f, ZO_FileHandle_fh_Func3));
    zx_FreeMem((u32)f, ZO_FileHandle_SIZEOF);
    return 1;
}

s32 g_Read(u32 fh, char *buf, s32 n)
{
    if (n < 0)
        return -1;
    gx_flush_all();                     /* (a program that asks for input has drawn what it means to show) */
    if (con_of(fh) >= 0)
        return gx_zc->read(con_of(fh), buf, n);
    int r = sys_read(fd_of(fh), buf, (u32)n);
    if (r == -EFAULT) {                 /* (more asked for than the buffer holds, at a file's end: AmigaDOS writes only the
                                         * bytes that are left, the kernel checks the whole length first) */
        struct ustat st;
        int fd = fd_of(fh), at = sys_lseek(fd, 0, 1);
        if (at >= 0 && sys_fstat(fd, &st) == 0 && (st.mode & S_IFMT) == S_IFREG && (u32)at < st.size && st.size - (u32)at < (u32)n)
            r = sys_read(fd, buf, st.size - (u32)at);
        else if (at >= 0 && (st.mode & S_IFMT) == S_IFREG && (u32)at >= st.size)
            r = 0;
    }
    if (r < 0) {
        ioerr(dos_err(r));
        return -1;
    }
    return r;
}

u32 c_Write(u32 fh, const char *buf, s32 n)
{
    if (n < 0)
        return (u32)-1;
    int id = win_of(fh);
    if (id < 0 && ttycon >= 0 && fh && P32(fh << 2, ZO_FileHandle_fh_Type) == (u32)gx_hport)
        id = ttycon;                    /* (cooked again too: a program turns the cursor on last) */
    if (id >= 0)
        return (u32)gx_zc->write(id, buf, n);
    int r = n ? sys_write(fd_of(fh), buf, (u32)n) : 0;
    if (r < 0) {
        ioerr(dos_err(r));
        return (u32)-1;
    }
    return (u32)r;
}

s32 g_Seek(u32 fh, s32 pos, s32 mode)      /* OFFSET_BEGINNING -1, CURRENT 0, END 1 */
{
    int fd = con_of(fh) >= 0 ? -1 : fd_of(fh);
    int old = sys_lseek(fd, 0, 1);
    if (old < 0)
        goto bad;
    if (!mode && !pos)                  /* only asked where it is */
        return old;
    s32 end = mode > 0 || pos > (mode ? old : 0) ? sys_lseek(fd, 0, 2) : old;
    s32 to = pos + (mode < 0 ? 0 : mode ? end : old);
    if (to < 0 || to > end) {           /* past the end is an error here, and the place stays (Blitz Basic's Eof asks so) */
        sys_lseek(fd, old, 0);
        goto bad;
    }
    if (sys_lseek(fd, to, 0) >= 0)
        return old;
bad:
    ioerr(ERROR_SEEK_ERROR);
    return -1;
}

/* a file of ENV: that only ENVARC: has, to be deleted: said to be done, ENVARC:'s stays (p: where ENV:'s would be) */
static int behind(const char *name, const char *p)
{
    char q[PMAX];
    struct ustat st;
    return ieq(name, "ENV:", 4) && sys_lstat(p, &st) < 0 && gx_path(name, q, sizeof q) >= 0 && sys_lstat(q, &st) >= 0;
}
u32 g_DeleteFile(const char *name)
{
    char p[PMAX];
    int r = gx_wpath(name, p, sizeof p);
    if (r >= 0 && behind(name, p))
        return 1;
    if (r >= 0)
        fh_moved(p, 0);
    if (r >= 0 && (r = sys_unlink(p)) < 0)
        r = sys_rmdir(p);
    if (r < 0) {
        ioerr(dos_err(r));
        return 0;
    }
    gx_inst_note('=', p, 0);
    return 1;
}

static u32 gx_vol;                      /* the volume Zenix:'s entry in dos's list: one, as every lock points at it */
static u32 lock_new(const char *path, s32 mode)
{
    u32 n = strlen(path) + 1;
    u8 *l = (u8 *)gx_alloc(ZO_FileLock_SIZEOF + n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!l) {
        ioerr(ERROR_NO_FREE_STORE);
        return 0;
    }
    P32(l, ZO_FileLock_fl_Access) = (u32)mode;
    P32(l, ZO_FileLock_fl_Key) = n;
    P32(l, ZO_FileLock_fl_Task) = (u32)gx_vport;
    int v = nvol && path[0] == '/' ? vol_of(path) : -1;
    P32(l, ZO_FileLock_fl_Volume) = (v >= 0 ? vols[v].node : gx_vol) >> 2;      /* (FileMaster reads its volume's name through it, 23.19) */
    memcpy(l + ZO_FileLock_SIZEOF, path, n);
    return (u32)l >> 2;
}

u32 g_Lock(const char *name, s32 mode)
{
    char p[PMAX];
    struct ustat st;
    int r = gx_path(name, p, sizeof p);
    if (r >= 0)
        r = sys_stat(p, &st);
    if (r < 0) {
        ioerr(dos_err(r));
        return 0;
    }
    return lock_new(p, mode);
}

/* GetDeviceProc(name d1, dp d2) (-642, 17.3): a DevProc (dvp_Port, dvp_Lock, dvp_Flags, dvp_DevNode; then ours: the
 * folder's index) for NAME's device; given the previous one (freed here), the next folder of a multi-folder assign,
 * as programs walk LIBS: (OpenMUI's preferences editor). dvp_Port is the process's own port (no packets in guest
 * mode), dvp_Lock a lock on the folder (DVPF_UNLOCK: FreeDeviceProc frees it), DVPF_ASSIGN for an assign's folders */
#define DVP_SIZE 20
void g_UnLock(u32 lk);
void g_FreeDeviceProc(u8 *dp)
{
    if (!dp)
        return;
    if (P32(dp, 8) & 1)
        g_UnLock(P32(dp, 4));
    zx_FreeMem((u32)dp, DVP_SIZE);
}
u32 g_GetDeviceProc(const char *name, u8 *dp)
{
    u32 idx = dp ? P32(dp, 16) + 1 : 0;
    g_FreeDeviceProc(dp);
    const char *c = name ? strchr(name, ':') : 0;
    u32 n = c ? (u32)(c - name) : 0, lock = 0, flags = 1;
    int k = -1;
    for (int i = 0; c && n && i < NASSIGN; i++)
        if (as[i].name[0] && strlen(as[i].name) == n && ieq(as[i].name, name, n))
            k = i;
    if (k >= 0) {                       /* an assign: its next folder that exists */
        int nd = 0;
        for (int j = 0; j < NDIR; j++)
            nd += as[k].dir[j] != 0;
        for (; idx < NDIR && !lock; idx++) {
            char p[PMAX];
            struct ustat st;
            const char *d = adir(k, (int)idx);
            if (!d[0] || (strchr(d, ':') ? gx_path(d, p, sizeof p) : snprintf(p, sizeof p, "%s", d)) < 0 ||
                sys_stat(p, &st) < 0)
                continue;
            lock = lock_new(p, SHARED_LOCK);
            break;
        }
        flags |= nd > 1 ? 2 : 0;
    } else if (!idx) {                  /* a volume (its root), or a name in the current folder */
        char v[64];
        snprintf(v, sizeof v, "%.*s:", (int)(n < 60 ? n : 60), name);
        lock = g_Lock(c ? v : name, SHARED_LOCK);
    }
    if (!lock) {
        if (k >= 0 || idx)
            ioerr(232);                 /* ERROR_NO_MORE_ENTRIES: after the last folder */
        return 0;
    }
    u8 *d = (u8 *)gx_alloc(DVP_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!d) {
        g_UnLock(lock);
        ioerr(ERROR_NO_FREE_STORE);
        return 0;
    }
    P32(d, 0) = (u32)c_FindTask(0) + ZO_Process_pr_MsgPort;
    P32(d, 4) = lock, P32(d, 8) = flags, P32(d, 16) = idx;
    return (u32)d;
}

static void exl_unlock(u32 lk);
static u32 pd;                          /* PROGDIR:'s lock (GetProgramDir) */
void g_UnLock(u32 lk)
{
    if (lk && lk == pd)                 /* the program's own folder's, which it was told to leave alone (Flashcards unlocks
                                         * it, twice) */
        return;
    u8 *l = (u8 *)(lk << 2);
    if (lk && P32(l, ZO_FileLock_fl_Task) != (u32)gx_vport) {   /* given back before (nVmDIZ does it twice) or never a lock: left alone (23.48) */
        if (getenv("ZINE_GDEBUG"))
            gx_say("UnLock of %x, which is no lock", lk);
        return;
    }
    exl_unlock(lk);
    if (lk) {
        P32(l, ZO_FileLock_fl_Task) = 0;
        zx_FreeMem((u32)l, ZO_FileLock_SIZEOF + P32(l, ZO_FileLock_fl_Key));
    }
}

u32 g_DupLock(u32 lk)
{
    return lock_new(lk ? (const char *)((lk << 2) + ZO_FileLock_SIZEOF) : ".", SHARED_LOCK);
}

u32 g_CurrentDir(u32 lk)
{
    u8 *t = THIS;
    if (!is_proc(t))
        return 0;
    u32 o = P32(t, ZO_Process_pr_CurrentDir);
    P32(t, ZO_Process_pr_CurrentDir) = lk;
    return o;
}

static void datestamp(u32 *ds, u32 t)
{
    t = t > 252460800u ? t - 252460800u : 0;            /* 1978-01-01 */
    ds[0] = t / 86400, ds[1] = t % 86400 / 60, ds[2] = t % 60 * 50;
}
u32 g_DateStamp(u32 *ds)
{
    if (ds) {                           /* (the timer's clock: its fiftieths, and it runs when the date is before 1978) */
        u32 tv[2];
        gx_systime(tv);
        ds[0] = tv[0] / 86400, ds[1] = tv[0] % 86400 / 60, ds[2] = tv[0] % 60 * 50 + tv[1] / 20000;
    }
    return (u32)ds;
}

/* a Zenix name (UTF-8) into a FileInfoBlock as Latin-1, 0-ended (a character Latin-1 lacks: '?') */
static void fib_name(u8 *fib, const char *b)
{
    u8 *o = fib + ZO_FileInfoBlock_fib_FileName;      /* a 0-ended name (the NDK's fib_FileName) */
    u32 n = 0;
    for (const u8 *q = (const u8 *)b; *q && n < 106; q++) {
        u32 c = *q;
        if ((c & 0xE0) == 0xC0 && (q[1] & 0xC0) == 0x80) {
            c = (c & 0x1F) << 6 | (q[1] & 0x3F);
            q++;
        } else if (c >= 0x80) {
            while ((q[1] & 0xC0) == 0x80)
                q++;
            c = '?';
        }
        o[n++] = (u8)(c > 0xFF ? '?' : c);
    }
    o[n] = 0;
}
static void fib_fill(u8 *fib, const struct ustat *st)
{
    int dir = (st->mode & S_IFMT) == S_IFDIR;
    P32(fib, ZO_FileInfoBlock_fib_DirEntryType) = dir ? 2 : (u32)-3;
    P32(fib, ZO_FileInfoBlock_fib_EntryType) = dir ? 2 : (u32)-3;
    u32 prot = (st->mode & 0400 ? 0 : 8) | (st->mode & 0200 ? 0 : 5) | (st->mode & 0100 || !dir ? 0 : 2);
    P32(fib, ZO_FileInfoBlock_fib_Protection) = prot;
    P32(fib, ZO_FileInfoBlock_fib_Size) = st->size;
    P32(fib, ZO_FileInfoBlock_fib_NumBlocks) = (st->size + 511) / 512;
    datestamp((u32 *)(fib + ZO_FileInfoBlock_fib_Date), zlocal(st->mtime));
    P8(fib, ZO_FileInfoBlock_fib_Comment) = 0;
}
static const char *lk_abs(u32 lk, char *buf);
u32 g_Examine(u32 lk, u8 *fib)
{
    const char *p = lk ? (const char *)((lk << 2) + ZO_FileLock_SIZEOF) : ".";
    struct ustat st;
    if (!fib || sys_stat(p, &st) < 0) {
        ioerr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }
    zmemset(fib, 0, ZO_FileInfoBlock_SIZEOF);
    int dir = (st.mode & S_IFMT) == S_IFDIR;
    P32(fib, ZO_FileInfoBlock_fib_DiskKey) = 0;       /* (ExNext's place in the directory: its private field) */
    P32(fib, ZO_FileInfoBlock_fib_DirEntryType) = dir ? 2 : (u32)-3;
    P32(fib, ZO_FileInfoBlock_fib_EntryType) = dir ? 2 : (u32)-3;
    char abs[PMAX];
    const char *z = lk_abs(lk, abs), *b = strrchr(z, '/') + 1;
    if (!*b)                            /* the top: the volume's name, ST_ROOT (23.23) */
        b = "Zenix", P32(fib, ZO_FileInfoBlock_fib_DirEntryType) = P32(fib, ZO_FileInfoBlock_fib_EntryType) = 1;
    int v = vol_of(z);
    if (v >= 0 && !z[strlen(vols[v].root)])
        b = vols[v].name, P32(fib, ZO_FileInfoBlock_fib_DirEntryType) = P32(fib, ZO_FileInfoBlock_fib_EntryType) = 1;
    fib_name(fib, b);
    /* the RWED bits are set when NOT allowed (AmigaOS's protection), from the owner's Unix bits */
    u32 prot = (st.mode & 0400 ? 0 : 8) | (st.mode & 0200 ? 0 : 5) | (st.mode & 0100 || !dir ? 0 : 2);
    P32(fib, ZO_FileInfoBlock_fib_Protection) = prot;
    P32(fib, ZO_FileInfoBlock_fib_Size) = st.size;
    P32(fib, ZO_FileInfoBlock_fib_NumBlocks) = (st.size + 511) / 512;
    datestamp((u32 *)(fib + ZO_FileInfoBlock_fib_Date), zlocal(st.mtime));
    return 1;
}

/* (some C start-ups ask about a handle that is none, and AmigaOS answers from whatever is there: no) */
u32 g_IsInteractive(u32 fh)
{
    if (!fh || !c_TypeOfMem(fh << 2))
        return 0;
    return con_of(fh) >= 0 || sys_isatty(fd_of(fh)) ? 0xFFFFFFFFu : 0;
}
/* WaitForChar(fh d1, timeout d2 in microseconds) (-204): DOSTRUE when a read would not wait (19.4) */
#define FH_UNGET 0x10000u                /* fh_Arg2: a character UnGetC put back, + 1, in the bits above */
u32 g_WaitForChar(u32 fh, u32 usec)
{
    gx_flush_all();
    if (fh && P32(fh << 2, ZO_FileHandle_fh_Arg2) >= FH_UNGET)
        return 0xFFFFFFFFu;             /* the character UnGetC put back */
    if (con_of(fh) >= 0)
        return (u32)gx_zc->wait(con_of(fh), usec);
    struct pollfd p = { fd_of(fh), POLLIN, 0 };
    if (p.fd < 0)
        return 0;
    return sys_evwait(&p, 1, (int)(usec / 10000)) > 0 && (p.revents & (POLLIN | POLLHUP)) ? 0xFFFFFFFFu : 0;
}
int gx_con_poll(u32 fh)
{
    int id = con_of(fh);
    return id >= 0 ? (int)gx_zc->wait(id, 0xFFFFFFFFu) : g_WaitForChar(fh, 0) != 0;
}
/* SetMode(fh d1, mode d2) (-426): 1 raw, 0 cooked: a console window's own line editing, the guest's terminal by
 * SYS_ttymode (the kernel puts it back at the guest's end); a file: DOSFALSE */
u32 g_SetMode(u32 fh, s32 mode)
{
    if (win_of(fh) >= 0)
        return (u32)gx_zc->setmode(win_of(fh), mode);
    if (!sys_isatty(fd_of(fh)))
        return 0;
    if (mode && ttycon < 0 && sys_isatty(0) && sys_isatty(1) && gx_zcon())
        ttycon = gx_zc->open("\1", G.name);
    if (ttycon >= 0) {
        ttyraw = mode != 0;
        return (u32)gx_zc->setmode(ttycon, mode);
    }
    if (sys_ttyctl(fd_of(fh), TTYC_MODE, mode ? TTY_RAW : 0) < 0)   /* a pty's slave: that one (19.2) */
        sys_ttymode(mode ? TTY_RAW : 0);        /* a console: the controlling tty, the guest's own */
    return 0xFFFFFFFFu;
}
u32 g_Cli(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_CLI) << 2 : 0; }
u32 g_GetArgStr(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_Arguments) : 0; }

void c_Delay(u32 ticks)
{
    if (!ticks)
        return;
    u8 *t = THIS;
    P32(t, ZO_Task_tc_SigRecvd) &= ~SIGF_SINGLE;
    gx_sleeper(t, gx_now() + 2 * ticks);
    c_Wait(SIGF_SINGLE);
}

/* ---- text output ---- */
u32 g_FPuts(u32 fh, const char *s)
{
    u32 n = s ? strlen(s) : 0;
    return c_Write(fh, s, (s32)n) == n ? 0 : (u32)-1;
}
u32 g_PutStr(const char *s) { return g_FPuts(c_Output(), s); }
u32 g_FPutC(u32 fh, u32 c)
{
    char ch = (char)c;
    return c_Write(fh, &ch, 1) == 1 ? (c & 0xFF) : (u32)-1;
}
s32 g_FGetC(u32 fh)
{
    u8 ch;
    if (fh && (P32(fh << 2, ZO_FileHandle_fh_Arg2) & ~0xFFFFu)) {
        u32 a = P32(fh << 2, ZO_FileHandle_fh_Arg2);
        P32(fh << 2, ZO_FileHandle_fh_Arg2) = a & 0xFFFFu;
        return (s32)(a >> 16) - 1;
    }
    return g_Read(fh, (char *)&ch, 1) == 1 ? ch : -1;
}
/* UnGetC(fh d1, character d2) (-318): one character back (-1: the last one read again: not kept, refused) */
s32 g_UnGetC(u32 fh, s32 c)
{
    if (!fh || c < 0)
        return 0;
    P32(fh << 2, ZO_FileHandle_fh_Arg2) = (P32(fh << 2, ZO_FileHandle_fh_Arg2) & 0xFFFFu) | ((u32)(c & 0xFF) + 1) << 16;
    return c ? c : 1;
}
/* FGets(fh d1, buf d2, len d3) (-336): a line (its newline kept), 0 at the end */
u32 g_FGets(u32 fh, char *b, u32 len)
{
    u32 n = 0;
    if (!b || len < 2)
        return 0;
    while (n + 1 < len) {
        s32 c = g_FGetC(fh);
        if (c < 0)
            break;
        b[n++] = (char)c;
        if (c == '\n')
            break;
    }
    b[n] = 0;
    return n ? (u32)b : 0;
}
/* FRead(fh d1, block d2, blocklen d3, number d4) (-324), FWrite (-330): whole blocks */
u32 g_FRead(u32 fh, char *b, u32 bl, u32 n)
{
    if (!bl)
        return 0;
    s32 r = g_Read(fh, b, (s32)(bl * n));
    return r < 0 ? 0 : (u32)r / bl;
}
u32 g_FWrite(u32 fh, const char *b, u32 bl, u32 n)
{
    if (!bl)
        return 0;
    u32 r = c_Write(fh, b, (s32)(bl * n));
    return r == (u32)-1 ? 0 : r / bl;
}
u32 g_Flush(u32 fh) { (void)fh; return 1; }

struct pbuf { char b[256]; u32 n, total; u32 fh; };
static void pb_put(void *u, zu32 c)
{
    struct pbuf *p = u;
    p->b[p->n++] = (char)c;
    p->total++;
    if (p->n == sizeof p->b) {
        c_Write(p->fh, p->b, (s32)p->n);
        p->n = 0;
    }
}
s32 g_VFPrintf(u32 fh, const char *f, const u8 *argv)
{
    struct pbuf p;
    p.n = 0, p.total = 0, p.fh = fh;
    if (!f)
        return -1;
    zl_fmt(f, argv, pb_put, &p);
    if (p.n)
        c_Write(fh, p.b, (s32)p.n);
    return (s32)p.total;
}
s32 g_VPrintf(const char *f, const u8 *argv) { return g_VFPrintf(c_Output(), f, argv); }

/* FilePart, PathPart, AddPart (V36) */
u32 g_FilePart(const char *p)
{
    if (!p)
        return 0;
    const char *r = p;
    for (const char *q = p; *q; q++)
        if (*q == '/' || *q == ':')
            r = q + 1;
    return (u32)r;
}
u32 g_PathPart(const char *p)
{
    if (!p)
        return 0;
    const char *f = (const char *)g_FilePart(p);
    if (f > p && f[-1] == '/' && f - 1 > p && f[-2] != '/' && f[-2] != ':')
        f--;
    return (u32)f;
}
u32 g_AddPart(char *dir, const char *file, u32 size)
{
    if (!dir || !file)
        return 0;
    if (strchr(file, ':')) {
        if (strlen(file) + 1 > size)
            return 0;
        strcpy(dir, file);
        return 1;
    }
    u32 n = strlen(dir);
    int sep = n && dir[n - 1] != ':' && dir[n - 1] != '/';
    if (n + sep + strlen(file) + 1 > size)
        return 0;
    if (sep)
        dir[n++] = '/';
    strcpy(dir + n, file);
    return 1;
}

/* ---- CreateNewProc(tags d1) (V36): NP_Entry or NP_Seglist, NP_StackSize, NP_Name, NP_Priority, NP_Input,
 * NP_Output, NP_Arguments; the process starts when its creator waits (or at once, when its priority is higher) ---- */
#define NP(n) (0x800003E8u + (n))
u32 g_CreateNewProc(const u32 *tags)
{
    u32 entry = 0, seg = 0, stack = 4096, in = 0, out = 0, args = 0;
    s32 pri = 0;
    const char *name = "New Process";
    for (const u32 *t = tags; t; t += 2) {
        u32 tag = t[0], d = t[1];
        if (tag == 0)
            break;
        if (tag == 1)
            continue;
        if (tag == 2) {
            t = (const u32 *)d - 2;
            if (!d)
                break;
            continue;
        }
        if (tag == 3) {
            t += 2 * d;
            continue;
        }
        if (tag == NP(1)) seg = d;
        else if (tag == NP(3)) entry = d;
        else if (tag == NP(4)) in = d;
        else if (tag == NP(5)) out = d;
        else if (tag == NP(11)) stack = d;
        else if (tag == NP(12)) name = (const char *)d;
        else if (tag == NP(13)) pri = (s32)d;
        else if (tag == NP(21)) args = d;
    }
    if (seg)
        entry = (seg << 2) + 4;
    if (!entry)
        return 0;
    if (stack < 4096)
        stack = 4096;
    u32 nl = strlen(name) + 1, al = args ? strlen((const char *)args) : 0;
    char *nm = (char *)gx_alloc(nl + (args ? al + 1 : 0), MEMF_PUBLIC);   /* (and a copy of the arguments: the autodoc) */
    if (!nm)
        return 0;
    memcpy(nm, name, nl);
    if (args)
        args = (u32)memcpy(nm + nl, (const void *)args, al + 1);
    u8 *pr = gx_task_new(ZO_Process_SIZEOF + PROC_SEGS, nm, pri, (stack + 7) & ~7u, entry, 0, NT_PROCESS);
    if (!pr)
        return 0;
    gx_port_init(pr + ZO_Process_pr_MsgPort, pr, 8);
    P32(pr, ZO_Process_pr_StackSize) = stack;
    P32(pr, ZO_Process_pr_CIS) = in ? in : g_Input();
    P32(pr, ZO_Process_pr_COS) = out ? out : c_Output();
    P32(pr, ZO_Process_pr_ConsoleTask) = is_proc(THIS) ? P32(THIS, ZO_Process_pr_ConsoleTask) : 0;
    P32(pr, ZO_Process_pr_WindowPtr) = 0;
    P32(pr, ZO_Process_pr_Arguments) = args;
    gx_task_args(pr, args, al);         /* a0 and d0 */
    z_segarray(pr, seg);
    gx_resched();
    return (u32)pr;
}

/* ---- the rest of dos (13.3) ---- */
static const char *lk_path(u32 lk) { return lk ? (const char *)((lk << 2) + ZO_FileLock_SIZEOF) : "."; }

/* ExNext(lock d1, fib d2) (-108): the directory's names read once, at the first ExNext after Examine, into a list
 * of the runtime's that the fib's private DiskKey names (14.5, 13.11 finding 29: no rescan per entry); the list goes
 * at its end, at UnLock, or when a seventeenth is made (the oldest); an unknown key says there are no more */
#define NEXL 16
static struct exl { u32 id, lock, n, at, bytes, pos; char *names; } exl[NEXL];
static u32 exl_ids;
static void exl_free(struct exl *x)
{
    if (x->names)
        zx_FreeMem((u32)x->names, x->bytes);
    memset(x, 0, sizeof *x);
}
u32 g_MatchPatternNoCase(const char *pat, const char *s);
static struct exl *exl_read(u32 lk, const char *dir)
{
    int fd = sys_open(dir, O_RDONLY);
    if (fd < 0)
        return 0;
    struct udirent d;
    u32 n = 0, bytes = 0;
    while (sys_readdir(fd, &d) > 0)
        if (strcmp(d.name, ".") && strcmp(d.name, ".."))
            n++, bytes += strlen(d.name) + 1;
    struct exl *x = &exl[0];
    for (int i = 0; i < NEXL; i++)      /* a free slot, else the oldest */
        if (!exl[i].id || exl[i].id < x->id)
            x = &exl[i];
    if (x->id)
        exl_free(x);
    char *b = (char *)gx_alloc(bytes + 1, MEMF_PUBLIC);
    sys_close(fd);
    fd = b ? sys_open(dir, O_RDONLY) : -1;     /* (read again from its start) */
    if (fd < 0) {
        if (b)
            zx_FreeMem((u32)b, bytes + 1);
        return 0;
    }
    u32 k = 0, m = 0;
    while (sys_readdir(fd, &d) > 0 && m < n)
        if (strcmp(d.name, ".") && strcmp(d.name, "..")) {
            u32 l = strlen(d.name) + 1;
            if (k + l > bytes)
                break;                  /* (the folder grew meanwhile: the names it had) */
            memcpy(b + k, d.name, l);
            k += l, m++;
        }
    sys_close(fd);
    *x = (struct exl){ ++exl_ids, lk, m, 0, bytes + 1, 0, b };
    return x;
}
static void exl_unlock(u32 lk)
{
    for (int i = 0; i < NEXL; i++)
        if (exl[i].id && exl[i].lock == lk)
            exl_free(&exl[i]);
}
u32 g_ExNext(u32 lk, u8 *fib)
{
    const char *dir = lk_path(lk);
    if (!fib) {
        ioerr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }
    u32 key = P32(fib, ZO_FileInfoBlock_fib_DiskKey);
    struct exl *x = 0;
    for (int i = 0; key && i < NEXL && !x; i++)
        if (exl[i].id == key && exl[i].lock == lk)
            x = &exl[i];
    if (!key && !(x = exl_read(lk, dir))) {
        ioerr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    if (!x || x->at >= x->n) {
        if (x)
            exl_free(x);
        P32(fib, ZO_FileInfoBlock_fib_DiskKey) = 0xFFFFFFFFu;     /* (another ExNext: no more, not a new reading) */
        ioerr(232);                     /* ERROR_NO_MORE_ENTRIES */
        return 0;
    }
    const char *nm = x->names + x->pos;
    x->pos += strlen(nm) + 1;
    x->at++;
    P32(fib, ZO_FileInfoBlock_fib_DiskKey) = x->id;
    char p[PMAX];
    struct ustat st;
    snprintf(p, sizeof p, "%s/%s", dir, nm);
    if (sys_lstat(p, &st) < 0)
        memset(&st, 0, sizeof st);
    fib_fill(fib, &st);
    fib_name(fib, nm);
    return 1;
}
/* ExAll(lock d1, buffer d2, size d3, type d4, control d5) (-432), ExAllEnd (-990): as many of the folder's entries as
 * the buffer holds, a chain of struct ExAllData {ed_Next 0, ed_Name 4, ed_Type 8, ed_Size 12, ed_Prot 16, ed_Days 20,
 * ed_Mins 24, ed_Ticks 28, ed_Comment 32, ed_OwnerUID 36}, the fields up to the type asked for (ED_NAME 1 .. ED_OWNER
 * 7), the names after them. The control {eac_Entries 0, eac_LastKey 4, eac_MatchString 8, eac_MatchFunc 12}: LastKey
 * our list's number. DOSTRUE while there is more, 0 with ERROR_NO_MORE_ENTRIES at the end (its entries count too) */
extern u32 gx_hook(u32 hook, const void *obj, const void *msg);        /* gmore.S */
static struct exl *exl_of(u32 key, u32 lk)
{
    for (int i = 0; key && i < NEXL; i++)
        if (exl[i].id == key && exl[i].lock == lk)
            return &exl[i];
    return 0;
}
u32 g_ExAll(u32 lk, u8 *buf, u32 size, u32 type, u32 *ctl)
{
    static const u8 need[] = { 0, 8, 12, 16, 20, 32, 36, 40 };
    if (!buf || !ctl || !type || type > 7) {
        ioerr(type > 7 ? 115 : ERROR_OBJECT_WRONG_TYPE);        /* ERROR_BAD_NUMBER: a type not known */
        return 0;
    }
    u32 fibm[(ZO_FileInfoBlock_SIZEOF + 3) / 4];
    u8 *fib = (u8 *)fibm, *prev = 0;
    u32 at = 0;
    memset(fib, 0, sizeof fibm);
    P32(fib, ZO_FileInfoBlock_fib_DiskKey) = ctl[1];
    ctl[0] = 0;
    for (;;) {
        struct exl *x = exl_of(ctl[1], lk);
        u32 pos = x ? x->pos : 0, n = x ? x->at : 0;
        if (!g_ExNext(lk, fib)) {       /* (IoErr: no more, or why the folder cannot be read) */
            ctl[1] = 0xFFFFFFFFu;
            return 0;
        }
        ctl[1] = P32(fib, ZO_FileInfoBlock_fib_DiskKey);
        const char *nm = (const char *)fib + ZO_FileInfoBlock_fib_FileName;
        if (ctl[2] && !g_MatchPatternNoCase((const char *)ctl[2], nm))
            continue;
        u32 nl = strlen(nm) + 1, h = need[type], l = (h + nl + (type >= 6) + 3) & ~3u;
        u8 *e = buf + at;
        if (at + l > size) {            /* no room: this one again at the next call */
            if ((x = exl_of(ctl[1], lk)))
                x->pos = pos, x->at = n;
            if (!prev)
                ioerr(303);             /* ERROR_BUFFER_OVERFLOW: not even one */
            return prev ? 0xFFFFFFFFu : 0;
        }
        memset(e, 0, l);
        memcpy(e + h, nm, nl);
        P32(e, 4) = (u32)(e + h);
        if (type >= 2) P32(e, 8) = P32(fib, ZO_FileInfoBlock_fib_DirEntryType);
        if (type >= 3) P32(e, 12) = P32(fib, ZO_FileInfoBlock_fib_Size);
        if (type >= 4) P32(e, 16) = P32(fib, ZO_FileInfoBlock_fib_Protection);
        if (type >= 5) memcpy(e + 20, fib + ZO_FileInfoBlock_fib_Date, 12);
        if (type >= 6) P32(e, 32) = (u32)(e + h + nl);          /* (no comments here: an empty one) */
        if (ctl[3] && !gx_hook(ctl[3], &type, e))
            continue;
        if (prev)
            P32(prev, 0) = (u32)e;
        prev = e, at += l, ctl[0]++;
    }
}
void g_ExAllEnd(u32 lk, u8 *buf, u32 size, u32 type, u32 *ctl)
{
    (void)buf, (void)size, (void)type;
    struct exl *x = ctl ? exl_of(ctl[1], lk) : 0;
    if (x)
        exl_free(x);
}
/* ExamineFH(fh d1, fib d2) (-390) */
u32 g_ExamineFH(u32 fh, u8 *fib)
{
    struct ustat st;
    if (!fh || !fib || con_of(fh) >= 0 || sys_fstat(fd_of(fh), &st) < 0) {    /* (a console window: no file) */
        ioerr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }
    zmemset(fib, 0, ZO_FileInfoBlock_SIZEOF);
    fib_fill(fib, &st);
    fib_name(fib, "");
    return 1;
}
/* a lock's place from the top: its path, or (one relative to where the program was started) that folder's and it, in buf */
static const char *lk_abs(u32 lk, char *buf)
{
    const char *z = lk_path(lk);
    if (z[0] == '/')
        return z;
    if (sys_getcwd(buf, PMAX) < 0)
        strcpy(buf, "/");
    u32 n = strlen(buf);
    if (strcmp(z, ".") && n + 1 + strlen(z) < PMAX)
        snprintf(buf + n, PMAX - n, "%s%s", n > 1 ? "/" : "", z);
    return buf;
}
/* ParentDir(lock d1) (-210): the folder above, 0 at the top (from the top always, 23.23: ".." has no end) */
u32 g_ParentDir(u32 lk)
{
    char b[PMAX], p[PMAX];
    snprintf(p, sizeof p, "%s", lk_abs(lk, b));
    char *s = strrchr(p, '/');
    int v = vol_of(p);
    if (!s || !strcmp(p, "/") || (v >= 0 && !p[strlen(vols[v].root)]))
        return 0;
    s[s == p] = 0;
    return lock_new(p, SHARED_LOCK);
}
/* NameFromLock(lock d1, buffer d2, len d3) (-402): the Amiga name: an assign's when the path is under one */
u32 g_NameFromLock(u32 lk, char *buf, u32 len)
{
    char abs[PMAX];
    const char *z = lk_abs(lk, abs);
    const char *best = "Zenix", *rest = z + 1;
    for (int i = 0; i < NASSIGN; i++) { /* a volume and the whole way, never an assign (29.19); RAM: is a volume too */
        if (strcmp(as[i].name, "RAM"))
            continue;
        u32 l = strlen(adir(i, 0));
        if (l > 1 && !strncmp(z, adir(i, 0), l) && (z[l] == 0 || z[l] == '/'))
            best = "RAM", rest = z + l + (z[l] == '/');
    }
    int v = vol_of(z);
    if (v >= 0) {
        u32 l = strlen(vols[v].root);
        best = vols[v].name, rest = z + l + (z[l] == '/');
    }
    if (!buf || (u32)snprintf(buf, len, "%s:%s", best, rest) >= len) {
        ioerr(212);
        return 0;
    }
    gx_latin1(buf);
    return (u32)-1;
}
/* Zenix's UTF-8 back to AmigaDOS's Latin-1 (in place: it only shrinks) */
void gx_latin1(char *buf)
{
    u8 *o = (u8 *)buf;
    for (const u8 *q = (const u8 *)buf; *q; q++) {
        u32 c = *q;
        if ((c & 0xE0) == 0xC0 && (q[1] & 0xC0) == 0x80) {
            c = (c & 0x1F) << 6 | (q[1] & 0x3F);
            q++;
        } else if (c >= 0x80) {
            while ((q[1] & 0xC0) == 0x80)
                q++;
            c = '?';
        }
        *o++ = (u8)(c > 0xFF ? '?' : c);
    }
    *o = 0;
}
static u32 fail(int r) { ioerr(dos_err(r)); return 0; }
u32 gx_dos_fail(int r) { return fail(r); }                      /* (gdosm.c's) */
u32 gx_lock_path(const char *p) { return lock_new(p, SHARED_LOCK); }
const char *gx_lk_path(u32 lk) { return lk_path(lk); }
/* CreateDir(name d1) (-120): an exclusive lock on the new folder */
u32 g_CreateDir(const char *name)
{
    char p[PMAX];
    int r = gx_wpath(name, p, sizeof p);
    if (r < 0 || (r = sys_mkdir(p)) < 0)
        return fail(r);
    gx_inst_note('+', p, 0);
    return lock_new(p, EXCLUSIVE_LOCK);
}
/* Rename(old d1, new d2) (-78) */
u32 g_Rename(const char *a, const char *b)
{
    char p[PMAX], q[PMAX];
    int r = gx_wpath(a, p, sizeof p);
    if (r >= 0)
        r = gx_wpath(b, q, sizeof q);
    struct ustat st;
    if (r >= 0 && strcmp(p, q) && sys_lstat(q, &st) >= 0)       /* (AmigaDOS never renames over a file; Zenix's rename would) */
        r = -EEXIST;
    int was = r >= 0 ? gx_inst_was(q) : 0;
    if (r >= 0 && (r = sys_rename(p, q)) >= 0) {
        fh_moved(p, q);
        if (was > 0)
            gx_inst_note('=', q, 0);
        gx_inst_note('>', p, q);
    }
    return r < 0 ? fail(r) : (u32)-1;
}
/* SetProtection(name d1, mask d2) (-186): the owner's read, write and execute from RWED (set: not allowed) */
u32 g_SetProtection(const char *name, u32 m)
{
    char p[PMAX];
    struct ustat st;
    int r = gx_wpath(name, p, sizeof p);
    if (r >= 0)
        r = sys_stat(p, &st);
    if (r >= 0) {
        int dir = (st.mode & S_IFMT) == S_IFDIR;   /* (Examine says E for every file: a file's x bit is kept) */
        u32 mode = st.mode & 07777 & ~(dir ? 0700u : 0600u);
        mode |= (m & 8 ? 0 : 0400) | (m & 4 ? 0 : 0200) | (dir ? (m & 2 ? 0 : 0100) : 0);
        r = sys_chmod(p, mode);
    }
    return r < 0 ? fail(r) : (u32)-1;
}
/* SetComment(name d1, comment d2) (-180): accepted, kept nowhere in this step (13.3) */
u32 g_SetComment(const char *name, const char *c) { (void)name, (void)c; return (u32)-1; }
/* Info(lock d1, infodata d2) (-114): InfoData {NumSoftErrors 0, UnitNumber 4, DiskState 8, NumBlocks 12,
 * NumBlocksUsed 16, BytesPerBlock 20, DiskType 24, VolumeNode 28, InUse 32} */
u32 g_Info(u32 lk, u32 *id)
{
    struct ustatfs f;
    char b[PMAX];
    int v = nvol ? vol_of(lk_abs(lk, b)) : -1;
    if (!id || sys_statfs(&f) < 0)
        return 0;
    zmemset(id, 0, 36);
    id[2] = 82;                         /* ID_VALIDATED */
    id[3] = f.blocks, id[4] = f.blocks - f.bfree, id[5] = f.bsize;
    id[6] = 0x444F5301;                 /* "DOS\1" */
    if (v >= 0)
        id[1] = (u32)v, id[7] = vols[v].node >> 2;
    return (u32)-1;
}
u32 g_IsFileSystem(const char *n) { char p[PMAX]; return gx_path(n, p, sizeof p) >= 0 ? (u32)-1 : 0; }
/* GetProgramDir (-600): a lock on PROGDIR: (the guest keeps it: never UnLock it, as the autodoc says) */
u32 g_GetProgramDir(void)
{
    if (!pd)
        pd = lock_new(progdir, SHARED_LOCK);
    return pd;
}
u32 g_SetProgramDir(u32 lk) { u32 o = g_GetProgramDir(); pd = lk; return o; }       /* (-594) */
/* AllocDosObject(type d1, tags d2) (-228): the NDK's types (dos/dos.h) DOS_FILEHANDLE 0 (44 bytes), DOS_EXALLCONTROL 1
 * (16), DOS_FIB 2 (260), DOS_STDPKT 3 (a StandardPacket, 68: its Message's mn_Node.ln_Name pointing at its DosPacket, and
 * the packet's dp_Link back at the Message; the packet's address is the answer, as the autodoc says), DOS_CLI 4 (64), DOS_RDARGS 5 (32), cleared;
 * FreeDosObject(type d1, ptr d2) (-234) */
u32 g_AllocDosObject(u32 type, u32 *tags)
{
    (void)tags;
    static const u16 size[] = { 44, 16, 260, 68, 64, 32 };
    if (type >= sizeof size / 2 || !size[type])
        return 0;
    u32 m = c_AllocVec(size[type], MEMF_PUBLIC | MEMF_CLEAR);
    if (m && !type)
        P32(m, ZO_FileHandle_fh_Pos) = P32(m, ZO_FileHandle_fh_End) = 0xFFFFFFFFu;
    if (m && type == 3)
        P32(m, 10) = m + 20, P32(m, 20) = m, m += 20;     /* the Message (20 bytes), then the DosPacket, which is the answer (25.3) */
    return m;
}
void g_FreeDosObject(u32 type, u32 p) { if (p) c_FreeVec(type == 3 ? p - 20 : p); }
/* CompareDates(date1 d1, date2 d2) (-738): <0 when date1 is later, 0 the same, >0 when date2 is later */
s32 g_CompareDates(const s32 *a, const s32 *b)
{
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i] ? -1 : 1;
    return 0;
}
/* SameLock(lock1 d1, lock2 d2) (-420): LOCK_SAME 0 (the same Zenix path), LOCK_SAME_VOLUME 1, LOCK_DIFFERENT -1 */
s32 g_SameLock(u32 l1, u32 l2)
{
    if (!l1 || !l2)
        return -1;
    const char *a = (const char *)((l1 << 2) + ZO_FileLock_SIZEOF), *b = (const char *)((l2 << 2) + ZO_FileLock_SIZEOF);
    char x[PMAX], y[PMAX];
    return !strcmp(a, b) ? 0 : nvol && vol_of(lk_abs(l1, x)) != vol_of(lk_abs(l2, y)) ? -1 : 1;      /* (else one volume: Zenix's single tree) */
}
/* GetProgramName(buf d1, len d2) (-576): the CLI's cli_CommandName (a BSTR), as take-over's c_GetProgramName; cut:
 * DOSFALSE and ERROR_LINE_TOO_LONG; without a CLI ERROR_OBJECT_WRONG_TYPE */
u32 g_GetProgramName(char *buf, s32 len)
{
    if (len <= 0)
        return 0;
    u32 cli = P32(THIS, ZO_Process_pr_CLI) << 2;
    const u8 *b = cli ? (const u8 *)(P32(cli, ZO_CommandLineInterface_cli_CommandName) << 2) : 0;
    u32 n = b ? b[0] : 0, k = n < (u32)len - 1 ? n : (u32)len - 1;
    if (b)
        memcpy(buf, b + 1, k);
    buf[k] = 0;
    if (!cli || k < n) {
        ioerr(cli ? 120 : 212);
        return 0;
    }
    return (u32)-1;
}
u32 g_GetCurrentDirName(char *buf, s32 len) { return g_NameFromLock(P32(THIS, ZO_Process_pr_CurrentDir), buf, (u32)len); }
u32 g_SetCurrentDirName(const char *n) { (void)n; return (u32)-1; }

/* ---- variables (13.3): ENV: files, and GVF_LOCAL_ONLY ones in memory ---- */
#define GVF_LOCAL_ONLY 0x200
#define GVF_GLOBAL_ONLY 0x100
#define NLVAR 16
static struct { char name[32]; char *val; u32 len; } lvar[NLVAR];
static int lvar_at(const char *n)
{
    for (int i = 0; i < NLVAR; i++)
        if (lvar[i].val && strlen(lvar[i].name) == strlen(n) && ieq(lvar[i].name, n, strlen(n)))
            return i;
    return -1;
}
/* GetVar(name d1, buffer d2, size d3, flags d4) (-906): the length, -1 when there is none */
/* GetVar(name d1, buffer d2, size d3, flags d4) (-906): the autodoc's rule (14.5, 13.11 finding 11): the value up to
 * its first newline (all of it with GVF_BINARY_VAR), cut to the buffer, 0-ended (not with GVF_DONT_NULL_TERM); the
 * answer the characters put in the buffer, IoErr the variable's whole size; -1 and ERROR_OBJECT_NOT_FOUND (205) when
 * there is none, ERROR_BAD_NUMBER (115) for a size of 0 */
static s32 var_out(const char *v, u32 len, char *buf, s32 size, u32 fl)
{
    u32 n = 0;
    while (n < len && (n < (u32)size - 1 || ((fl & 0x800) && n < (u32)size)) && ((fl & 0x400) || v[n] != '\n'))
        n++;
    memcpy(buf, v, n);
    if (!(fl & 0x800))
        buf[n] = 0;
    ioerr(len);
    return (s32)n;
}
s32 g_GetVar(const char *name, char *buf, s32 size, u32 fl)
{
    if (!name || !buf || size < 1) {
        ioerr(name && buf ? 115 : 205);
        return -1;
    }
    int i = (fl & GVF_GLOBAL_ONLY) ? -1 : lvar_at(name);
    if (i >= 0)
        return var_out(lvar[i].val, lvar[i].len, buf, size, fl);
    if (fl & GVF_LOCAL_ONLY) {
        ioerr(205);
        return -1;
    }
    char p[PMAX], a[PMAX];
    snprintf(a, sizeof a, "ENV:%s", name);
    int fd = gx_path(a, p, sizeof p) >= 0 ? sys_open(p, O_RDONLY) : -1;
    struct ustat st;
    if (fd < 0 || sys_fstat(fd, &st) < 0) {
        if (fd >= 0)
            sys_close(fd);
        ioerr(205);
        return -1;
    }
    u32 len = st.size > 65536 ? 65536 : st.size;
    char *v = (char *)gx_alloc(len + 1, MEMF_PUBLIC);
    int r = v ? sys_read(fd, v, len) : -1;
    sys_close(fd);
    if (r < 0) {
        if (v)
            zx_FreeMem((u32)v, len + 1);
        ioerr(v ? 205 : 103);
        return -1;
    }
    s32 n = var_out(v, (u32)r, buf, size, fl);
    zx_FreeMem((u32)v, len + 1);
    return n;
}
/* SetVar(name d1, buffer d2, size d3, flags d4) (-900): a local one in memory, else ENV:'s file */
u32 g_SetVar(const char *name, const char *buf, s32 size, u32 fl)
{
    if (!name || !buf)
        return 0;
    u32 n = size < 0 ? strlen(buf) : (u32)size;
    if (!(fl & GVF_GLOBAL_ONLY)) {      /* the default is a local variable (the autodoc); ENV: only for GLOBAL_ONLY */
        int i = lvar_at(name);
        for (int k = 0; i < 0 && k < NLVAR; k++)
            if (!lvar[k].val)
                i = k;
        if (i < 0 || strlen(name) >= 32) {
            static u8 said;
            if (!said++)
                gx_say("more than %d local variables, or a name of 32 bytes or more", NLVAR);
            ioerr(ERROR_NO_FREE_STORE);
            return 0;
        }
        char *v = (char *)gx_alloc(n + 1, MEMF_PUBLIC);
        if (!v)
            return 0;
        if (lvar[i].val)
            zx_FreeMem((u32)lvar[i].val, lvar[i].len + 1);
        memcpy(v, buf, n);
        v[n] = 0;
        strcpy(lvar[i].name, name);
        lvar[i].val = v, lvar[i].len = n;
        return (u32)-1;
    }
    char p[PMAX], a[PMAX];
    snprintf(a, sizeof a, "ENV:%s", name);
    int r = gx_wpath(a, p, sizeof p), was = r >= 0 ? gx_inst_was(p) : 0, fd = r >= 0 ? sys_open(p, O_WRONLY | O_CREAT | O_TRUNC) : r;
    if (fd < 0)
        return fail(fd);
    gx_inst_note(was ? '=' : '+', p, 0);
    r = sys_write(fd, buf, n);
    sys_close(fd);
    return r == (int)n ? (u32)-1 : 0;
}
u32 g_DeleteVar(const char *name, u32 fl)
{
    if (!name)
        return 0;
    int i = lvar_at(name);
    if (i >= 0 && !(fl & GVF_GLOBAL_ONLY)) {
        zx_FreeMem((u32)lvar[i].val, lvar[i].len + 1);
        lvar[i].val = 0;
        return (u32)-1;
    }
    char p[PMAX], a[PMAX];
    snprintf(a, sizeof a, "ENV:%s", name);
    if (gx_wpath(a, p, sizeof p) < 0)
        return 0;
    if (behind(a, p))
        return (u32)-1;
    if (sys_unlink(p) < 0)
        return 0;
    gx_inst_note('=', p, 0);
    return (u32)-1;
}

/* ---- patterns (13.3): ParsePattern keeps the pattern as it is (a leading 0 byte says "has wildcards");
 * MatchPattern matches #? ? #x (a|b) ~x [a-z] % ' directly ---- */
static u32 fold(u32 c, int nc) { return nc ? zu_up1(c) : c; }
/* one item at p: whether it matches the one character c; *len its bytes in the pattern */
static int item1(const u8 *p, u32 c, int nc, int *len)
{
    if (*p == '?') { *len = 1; return 1; }
    if (*p == '\'' && p[1]) { *len = 2; return fold(p[1], nc) == fold(c, nc); }
    if (*p == '[') {
        const u8 *q = p + 1;
        int neg = *q == '~', ok = 0;
        if (neg) q++;
        for (; *q && *q != ']'; q++) {
            if (q[1] == '-' && q[2] && q[2] != ']') {
                if (fold(c, nc) >= fold(q[0], nc) && fold(c, nc) <= fold(q[2], nc)) ok = 1;
                q += 2;
            } else if (fold(*q, nc) == fold(c, nc))
                ok = 1;
        }
        *len = (int)(q - p) + (*q == ']');
        return ok != neg;
    }
    *len = 1;
    return fold(*p, nc) == fold(c, nc);
}
static const u8 *group_end(const u8 *p, const u8 *pe)  /* the ')' closing the '(' at p, or pe */
{
    int d = 0;
    for (; p < pe; p++) {
        if (*p == '\'' && p + 1 < pe) { p++; continue; }
        if (*p == '(') d++;
        else if (*p == ')' && --d == 0) return p;
    }
    return pe;
}
static int pm(const u8 *p, const u8 *pe, const u8 *s, const u8 *se, int nc, int depth);
/* [s, se) is zero or more matches of the item [q, qe) */
static int rep(const u8 *q, const u8 *qe, const u8 *s, const u8 *se, int nc, int depth)
{
    if (s == se)
        return 1;
    for (const u8 *k = s + 1; k <= se; k++)
        if (pm(q, qe, s, k, nc, depth + 1) && rep(q, qe, k, se, nc, depth))  /* (the depth counts nesting, not length) */
            return 1;
    return 0;
}
/* the pattern [p, pe) matches the whole string [s, se): #? ? #x (a|b) ~x [a-z] % 'x (the AmigaDOS manual's tokens) */
static int pm(const u8 *p, const u8 *pe, const u8 *s, const u8 *se, int nc, int depth)
{
    if (depth > 64)
        return 0;
    while (p < pe) {
        if (*p == '%') { p++; continue; }
        if (*p == '~')
            return !pm(p + 1, pe, s, se, nc, depth + 1);
        if (*p == '(') {
            const u8 *e = group_end(p, pe), *rest = e < pe ? e + 1 : pe, *a = p + 1;
            for (;;) {
                const u8 *ae = a;
                int d = 0;
                for (; ae < e && !(d == 0 && *ae == '|'); ae++) {
                    if (*ae == '\'' && ae + 1 < e) { ae++; continue; }
                    if (*ae == '(') d++;
                    if (*ae == ')') d--;
                }
                for (const u8 *k = s; k <= se; k++)
                    if (pm(a, ae, s, k, nc, depth + 1) && pm(rest, pe, k, se, nc, depth + 1))
                        return 1;
                if (ae >= e)
                    return 0;
                a = ae + 1;
            }
        }
        if (*p == '#' && p + 1 < pe) {
            const u8 *q = p + 1, *qe;
            if (*q == '(') {
                qe = group_end(q, pe);
                qe = qe < pe ? qe + 1 : pe;
            } else {
                int len;
                item1(q, 'a', nc, &len);
                qe = q + len;
            }
            for (const u8 *k = s; k <= se; k++)
                if (rep(q, qe, s, k, nc, depth + 1) && pm(qe, pe, k, se, nc, depth + 1))
                    return 1;
            return 0;
        }
        int len;
        if (s >= se || !item1(p, *s, nc, &len))
            return 0;
        p += len, s++;
    }
    return s == se;
}
static s32 parse(const char *pat, char *buf, s32 len)
{
    if (!pat || !buf || len < 2)
        return -1;
    u32 n = strlen(pat);
    if ((s32)n + 2 > len)
        return -1;
    int wild = 0;
    for (const char *q = pat; *q; q++)
        if (strchr("#?()|~[%", *q))
            wild = 1;
    buf[0] = (char)(wild ? 1 : 2);      /* (a byte of ours first: the program never reads the token) */
    memcpy(buf + 1, pat, n + 1);
    return wild;
}
s32 g_ParsePattern(const char *p, char *b, s32 l) { return parse(p, b, l); }
s32 g_ParsePatternNoCase(const char *p, char *b, s32 l) { return parse(p, b, l); }
u32 g_MatchPattern(const char *pat, const char *s)
{
    if (!pat || !s)
        return 0;
    return pm((const u8 *)pat + 1, (const u8 *)pat + 1 + strlen(pat + 1), (const u8 *)s, (const u8 *)s + strlen(s), 0, 0) ? (u32)-1 : 0;
}
u32 g_MatchPatternNoCase(const char *pat, const char *s)
{
    if (!pat || !s)
        return 0;
    return pm((const u8 *)pat + 1, (const u8 *)pat + 1 + strlen(pat + 1), (const u8 *)s, (const u8 *)s + strlen(s), 1, 0) ? (u32)-1 : 0;
}


/* MatchFirst(pat d1, AnchorPath d2) (-822), MatchNext(ap d1) (-828), MatchEnd(ap d1) (-834) (17.3): the names in one
 * folder matching the pattern of the path's last part (no recursion into folders: APF_DODIR is not followed), each
 * in ap_Info, its whole path in ap_Buf when ap_Strlen gives room, the folder's lock in ap_Current's an_Lock (an AChain:
 * an_Child, an_Parent, an_Lock, an_Info, an_Flags; then ours: the parsed pattern). 0, or the error (ERROR_NO_MORE_ENTRIES
 * after the last) */
#define AP_Base 0
#define AP_Last 4
#define AP_Strlen 18
#define AP_Info 20
#define AP_Buf 280
#define AN_Lock 8
#define AN_Info 12
#define AN_Pat 276                      /* (ours: the parsed pattern, then the folder's name as given) */
#define AN_SIZE (AN_Pat + 2 * PMAX)
static s32 match_on(u8 *ap)
{
    u8 *an = (u8 *)P32(ap, AP_Base);
    if (!an) {
        ioerr(232);
        return 232;
    }
    u32 lk = P32(an, AN_Lock);
    u8 *fib = an + AN_Info;
    while (g_ExNext(lk, fib)) {
        const char *nm = (const char *)fib + ZO_FileInfoBlock_fib_FileName;
        if (!g_MatchPatternNoCase((const char *)an + AN_Pat, nm))
            continue;
        memcpy(ap + AP_Info, fib, ZO_FileInfoBlock_SIZEOF);
        s32 room = (s16)P16(ap, AP_Strlen);
        if (room > 0) {
            const char *d = (const char *)an + AN_Pat + PMAX;
            snprintf((char *)ap + AP_Buf, (u32)room, "%s%s%s", d, *d && d[strlen(d) - 1] != ':' ? "/" : "", nm);
        }
        return 0;
    }
    s32 e = (s32)g_IoErr();
    return e ? e : 232;
}
s32 g_MatchFirst(const char *pat, u8 *ap)
{
    if (!pat || !ap)
        return ERROR_OBJECT_NOT_FOUND;
    u8 *an = (u8 *)gx_alloc(AN_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!an) {
        ioerr(ERROR_NO_FREE_STORE);
        return ERROR_NO_FREE_STORE;
    }
    const char *last = pat;
    for (const char *q = pat; *q; q++)
        if (*q == '/' || *q == ':')
            last = q + 1;
    char *dir = (char *)an + AN_Pat + PMAX;
    u32 dn = (u32)(last - pat);
    if (dn >= PMAX)
        dn = PMAX - 1;
    memcpy(dir, pat, dn);
    dir[dn] = 0;
    if (dn && dir[dn - 1] == '/' && (dn < 2 || dir[dn - 2] != '/'))
        dir[dn - 1] = 0;                /* "a/b/#?": the folder a/b ("a//" keeps its "up" slash) */
    u32 lk = g_Lock(dir, SHARED_LOCK);
    if (!lk || parse(last, (char *)an + AN_Pat, PMAX) < 0 || !g_Examine(lk, an + AN_Info)) {
        s32 e = lk ? ERROR_OBJECT_WRONG_TYPE : (s32)g_IoErr();
        if (lk)
            g_UnLock(lk);
        zx_FreeMem((u32)an, AN_SIZE);
        ioerr((u32)e);
        return e;
    }
    P32(an, AN_Lock) = lk;
    P32(ap, AP_Base) = P32(ap, AP_Last) = (u32)an;
    return match_on(ap);
}
s32 g_MatchNext(u8 *ap) { return ap ? match_on(ap) : ERROR_OBJECT_NOT_FOUND; }
void g_MatchEnd(u8 *ap)
{
    u8 *an = ap ? (u8 *)P32(ap, AP_Base) : 0;
    if (!an)
        return;
    g_UnLock(P32(an, AN_Lock));
    zx_FreeMem((u32)an, AN_SIZE);
    P32(ap, AP_Base) = P32(ap, AP_Last) = 0;
}

/* ---- ReadArgs and friends (bargs.c, shared with take-over): IoErr and the arguments of the running process ---- */
void zs_ioerr(zu32 e) { ioerr((u32)e); }
const zu8 *zs_args(void) { u8 *t = THIS; return (const zu8 *)(is_proc(t) ? P32(t, ZO_Process_pr_Arguments) : 0); }
/* FindArg(template d1, keyword d2) (-804): the item's number, -1 */
s32 g_FindArg(const char *tmpl, const char *kw)
{
    s32 k = 0;
    u32 kl = kw ? strlen(kw) : 0;
    for (const char *t = tmpl; t && *t; k++) {
        for (;;) {
            const char *e = t;
            while (*e && *e != '=' && *e != '/' && *e != ',')
                e++;
            if ((u32)(e - t) == kl && ieq(t, kw, kl))
                return k;
            t = e;
            if (*t != '=')
                break;
            t++;
        }
        while (*t && *t != ',')
            t++;
        if (*t == ',')
            t++;
    }
    return -1;
}
/* StrToLong(string d1, value d2) (-816): the characters used, -1 if none */
s32 g_StrToLong(const char *s, s32 *v)
{
    const char *p = s;
    while (p && (*p == ' ' || *p == '\t'))
        p++;
    if (!p)
        return -1;
    int neg = *p == '-';
    if (*p == '-' || *p == '+')
        p++;
    if (*p < '0' || *p > '9')
        return -1;
    s32 x = 0;
    while (*p >= '0' && *p <= '9')
        x = x * 10 + (*p++ - '0');
    if (v)
        *v = neg ? -x : x;
    return (s32)(p - s);
}

/* CreateProc(name d1, pri d2, seglist d3, stack d4) (-138): a process running the segment list (its first segment's
 * code), as CreateNewProc; the answer is its MsgPort (the autodoc), 0 when it cannot be made */
u32 g_CreateProc(const char *name, s32 pri, u32 seg, u32 stack)
{
    u32 tags[] = { 0x800003E8u + 1, seg, 0x800003E8u + 12, (u32)(name ? name : "New Process"), 0x800003E8u + 13,
                   (u32)pri, 0x800003E8u + 11, stack, 0 };
    u32 pr = g_CreateNewProc(tags);
    return pr ? pr + ZO_Process_pr_MsgPort : 0;
}

/* ---- Assign (14.5): AssignLock (-612), AssignLate (-618), AssignPath (-624), AssignAdd (-630), RemAssignList (-636):
 * the guest's assign table, for this run only; a lock given becomes the assign's (it is unlocked here: the assign
 * holds the path); a path is taken as it is now (no late binding: names are paths here) ---- */
static int as_name(const char *in, char *out)
{
    u32 n = in ? strlen(in) : 0;
    if (n && in[n - 1] == ':')
        n--;
    if (!n || n >= 32) {
        ioerr(ERROR_OBJECT_NOT_FOUND);
        return -1;
    }
    memcpy(out, in, n);
    out[n] = 0;
    return 0;
}
static int as_find(const char *name);
/* for gcmd.c (22.5): an assign taken away; a handle's descriptor (-1: none, a console window); the current folder */
void gx_assign_drop(const char *name)
{
    int i = as_find(name);
    if (i > 0)                          /* (SYS: stays) */
        as_drop(i);
}
int gx_fh_fd(u32 fh) { return con_of(fh) >= 0 ? -1 : fd_of(fh); }
const char *gx_cwd(void) { u8 *t = THIS; return lk_path(is_proc(t) ? P32(t, ZO_Process_pr_CurrentDir) : 0); }
static int as_find(const char *name)
{
    for (int i = 0; i < NASSIGN; i++)
        if (as[i].name[0] && strlen(as[i].name) == strlen(name) && ieq(as[i].name, name, strlen(name)))
            return i;
    return -1;
}
u32 g_AssignLock(const char *name, u32 lk)
{
    char n[32];
    if (as_name(name, n) < 0)
        return 0;
    if (!lk) {                          /* the assign removed */
        int i = as_find(n);
        if (i >= 0)
            as_drop(i);
        return 1;
    }
    assign(n, lk_path(lk), 0);
    if (as_find(n) < 0)
        return 0;                       /* (no room: the lock stays the caller's) */
    g_UnLock(lk);
    return 1;
}
u32 g_AssignPath(const char *name, const char *path)
{
    char n[32], p[PMAX];
    if (as_name(name, n) < 0 || !path || gx_path(path, p, sizeof p) < 0)
        return 0;
    assign(n, p, 0);
    return as_find(n) >= 0;
}
u32 g_AssignAdd(const char *name, u32 lk)
{
    char n[32];
    int i;
    if (as_name(name, n) < 0 || !lk || (i = as_find(n)) < 0)
        return 0;
    if (assign_add(i, lk_path(lk))) {
        g_UnLock(lk);
        return 1;
    }
    gx_say("assign %s: at most %d folders", n, NDIR);
    return 0;
}
u32 g_RemAssignList(const char *name, u32 lk)
{
    char n[32];
    int i;
    if (as_name(name, n) < 0 || !lk || (i = as_find(n)) < 0)
        return 0;
    for (int k = 0; k < NDIR; k++)
        if (as[i].dir[k] && !strcmp(as[i].dir[k], lk_path(lk))) {
            adir_free(i, k);
            for (int j = k; j < NDIR - 1; j++)
                as[i].dir[j] = as[i].dir[j + 1];
            as[i].dir[NDIR - 1] = 0;
            if (!as[i].dir[0])
                as_drop(i);
            return 1;
        }
    return 0;
}

/* ---- dos's list (15.4): LockDosList, NextDosEntry, FindDosEntry, UnLockDosList over the assign table. Every assign
 * is a DLT_DIRECTORY entry and Zenix: (the whole file system) a DLT_VOLUME; dol_Lock is 0 (the name is what programs
 * use: a requester's "Volumes", Assign's listing). The volume has a dol_Task, gx_vport, or it counts as not in its
 * drive (AmigaOS 3.2's Find passes it by, 23.9). The entries are made again at each LockDosList, all but the
 * volume's (gx_vol): every lock's fl_Volume points at that one. ---- */
#define DOL_Next 0
#define DOL_Type 4
#define DOL_DiskType 32
#define DOL_Name 40
#define DOL_SIZEOF 44
#define DLT_DIRECTORY 1
#define DLT_VOLUME 2
#define LDF_DEVICES 4                   /* dos/dosextens.h: LDF_READ 1, LDF_WRITE 2 */
#define DLT_DEVICE 0
#define LDF_VOLUMES 8
#define LDF_ASSIGNS 16
static u8 *dl_mem;
static u32 dl_size;
static u32 dl_type_ok(u32 t, u32 fl)
{
    return (t == DLT_DEVICE && (fl & LDF_DEVICES)) || (t == DLT_DIRECTORY && (fl & LDF_ASSIGNS)) || (t == DLT_VOLUME && (fl & LDF_VOLUMES));
}
static u8 *dosinfo;                     /* the RootNode's: programs older than LockDosList walk the list from there */
static int dl_locks;                    /* the list is made again only when no LockDosList holds it */
u32 g_LockDosList(u32 fl)
{
    (void)fl;
    if (dl_locks++ && dl_mem)
        return (u32)dl_mem;
    if (dl_mem)
        zx_FreeMem((u32)dl_mem, dl_size), dl_mem = 0;
    u32 n = 1;
    for (int i = 0; i < NASSIGN; i++)
        n += as[i].name[0] != 0;
    dl_size = n * (DOL_SIZEOF + 36);
    dl_mem = (u8 *)gx_alloc(dl_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!dl_mem) {
        dl_locks--;
        return 0;
    }
    u8 *head = dl_mem, *prev = head;    /* the handle: an entry of no type, the list's start */
    u32 k = 1;
    for (int i = 0; i < NASSIGN; i++) {
        if (!as[i].name[0] || !strcmp(as[i].name, "PROGDIR"))
            continue;
        u8 *e = (u8 *)gx_vol;
        for (int v = 0; v < nvol; v++)  /* (a disk of the set) */
            if (!strcmp(as[i].name, vols[v].name) && !strcmp(adir(i, 0), vols[v].root))
                e = (u8 *)vols[v].node;
        if (!e || (e == (u8 *)gx_vol && strcmp(as[i].name, "Zenix"))) {
            e = dl_mem + k++ * (DOL_SIZEOF + 36);
            u8 *bs = e + DOL_SIZEOF;
            u32 l = strlen(as[i].name);
            bs[0] = (u8)l;
            memcpy(bs + 1, as[i].name, l);
            P32(e, DOL_Type) = DLT_DIRECTORY;
            if (nvol && l > 2 && l < 5 && ieq(as[i].name, "DF", 2) && as[i].name[2] <= '9')     /* the drives */
                P32(e, DOL_Type) = DLT_DEVICE, P32(e, ZO_DosList_dol_Task) = (u32)gx_vport;
            P32(e, DOL_Name) = (u32)bs >> 2;
        }
        P32(e, DOL_Next) = 0;
        P32(prev, DOL_Next) = (u32)e >> 2;
        prev = e;
    }
    P32(head, DOL_Type) = 0xFFFFFFFFu;
    if (dosinfo)
        P32(P32(dosinfo, ZO_DosInfo_di_DevInfo) << 2, DOL_Next) = P32(head, DOL_Next);
    return (u32)head;
}
void g_UnLockDosList(u32 fl) { (void)fl; if (dl_locks) dl_locks--; }
/* DosBase's dl_Root and its DosInfo (22.11): the list as it is at the start, or after the last LockDosList; no
 * CLI table and no segments. One device is before it: an Amiga always has one, and SysInfo ends in a crash without. It
 * is called Zenix, which is a path too; its exec device cannot be opened, and its port is the process's own */
void gx_dos_root(u8 *port)
{
    u8 *rn = (u8 *)gx_alloc(ZO_RootNode_SIZEOF + 160 + 44 + 16 + 68 + 24 + DOL_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);   /* (v36's DosInfo has 158 bytes) */
    if (!rn)
        gx_die("starting", zwhy("out of memory"));
    dosinfo = rn + ZO_RootNode_SIZEOF;
    P32(rn, ZO_RootNode_rn_Info) = (u32)dosinfo >> 2;
    zl_new((struct zlist *)(rn + ZO_RootNode_rn_CliList), 0);
    P32(G.dos, ZO_DosLibrary_dl_Root) = (u32)rn;
    u8 *dn = dosinfo + 160, *fs = dn + 44, *en = fs + 16, *s = en + 68;   /* DeviceNode, FileSysStartupMsg, DosEnvec */
    P32(dosinfo, ZO_DosInfo_di_DevInfo) = (u32)dn >> 2;
    P32(dn, 8) = (u32)port;      /* dn_Task */
    P32(dn, 28) = (u32)fs >> 2, P32(dn, DOL_Name) = (u32)s >> 2;
    P32(fs, 4) = (u32)(s + 8) >> 2, P32(fs, 8) = (u32)en >> 2;
    static const u8 env[] = { 16, 128, 0, 1, 1, 32 };       /* de_TableSize... de_BlocksPerTrack: blocks of 512 bytes */
    for (u32 i = 0; i < sizeof env; i++)
        P32(en, 4 * i) = env[i];
    memcpy(s, "\5Zenix", 7), memcpy(s + 8, "\14zenix.device", 14);
    u8 *v = s + 24;
    P32(v, DOL_Type) = DLT_VOLUME, P32(v, DOL_DiskType) = 0x444F5301;   /* as Info's */
    P32(v, ZO_DosList_dol_Task) = (u32)gx_vport, P32(v, DOL_Name) = (u32)s >> 2;
    gx_vol = (u32)v;
    for (int i = 0; i < nvol; i++) {
        u8 *e = (u8 *)gx_alloc(DOL_SIZEOF + 36, MEMF_PUBLIC | MEMF_CLEAR);
        if (!e)
            gx_die("starting", zwhy("out of memory"));
        strcpy((char *)e + DOL_SIZEOF + 1, vols[i].name);
        gx_latin1((char *)e + DOL_SIZEOF + 1);
        e[DOL_SIZEOF] = (u8)strlen((char *)e + DOL_SIZEOF + 1);
        P32(e, DOL_Type) = DLT_VOLUME, P32(e, DOL_DiskType) = 0x444F5301;
        P32(e, ZO_DosList_dol_Task) = (u32)gx_vport, P32(e, DOL_Name) = (u32)(e + DOL_SIZEOF) >> 2;
        vols[i].node = (u32)e;
    }
    g_LockDosList(0), g_UnLockDosList(0);
}
u32 g_NextDosEntry(u32 dl, u32 fl)
{
    for (u8 *e = dl ? (u8 *)(P32(dl, DOL_Next) << 2) : 0; e; e = (u8 *)(P32(e, DOL_Next) << 2))
        if (dl_type_ok(P32(e, DOL_Type), fl))
            return (u32)e;
    return 0;
}
u32 g_FindDosEntry(u32 dl, const char *name, u32 fl)
{
    char n[32];
    if (!name || as_name(name, n) < 0)
        return 0;
    for (u32 e = dl; (e = g_NextDosEntry(e, fl)) != 0;) {
        const u8 *bs = (const u8 *)(P32(e, DOL_Name) << 2);
        if (bs[0] == strlen(n) && ieq((const char *)bs + 1, n, bs[0]))
            return e;
    }
    return 0;
}
