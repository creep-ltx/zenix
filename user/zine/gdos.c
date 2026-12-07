/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's dos (DESIGN D57, docs/d57-zine-guest.md 12.4): real Zenix files through Zenix descriptors (a
 * FileHandle's fh_Args is the descriptor), Amiga names through the prefix's assigns, locks that hold a Zenix path (never
 * a descriptor: NFD is 16), processes made by CreateNewProc. Written from the AmigaDOS Manual and the RKRM's dos
 * autodocs (behaviour), the NDK's names and numbers. */
#include "guest.h"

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
#define FH_OWN 1                        /* fh_Arg2: the runtime opened the descriptor (Close closes it) */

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

/* ---- the assigns (12.4): NAME: -> up to three Zenix folders ---- */
#define NASSIGN 32
#define PMAX 256
static struct { char name[32]; char dir[3][PMAX]; } as[NASSIGN];
static char prefix[PMAX], progdir[PMAX];

static int ieq(const char *a, const char *b, u32 n)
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
    memset(&as[k], 0, sizeof as[k]);
    strcpy(as[k].name, name);
    snprintf(as[k].dir[0], PMAX, "%s", d0);
    if (d1)
        snprintf(as[k].dir[1], PMAX, "%s", d1);
}

static void mkdirs(const char *base, const char *const *sub, int n)
{
    char p[PMAX];
    sys_mkdir(base);
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%s/%s", base, sub[i]);
        sys_mkdir(p);
    }
}

/* the prefix's assigns file: "NAME: FOLDER [FOLDER...]" lines, # comments */
static void read_assigns(void)
{
    char p[PMAX];
    snprintf(p, sizeof p, "%s/assigns", prefix);
    int fd = sys_open(p, O_RDONLY);
    if (fd < 0) {
        fd = sys_open(p, O_WRONLY | O_CREAT);
        if (fd >= 0) {
            static const char t[] = "# guest mode's assigns (zine -g): NAME: FOLDER [FOLDER...] lines\n";
            sys_write(fd, t, sizeof t - 1);
            sys_close(fd);
        }
        return;
    }
    static char buf[2048];
    int n = sys_read(fd, buf, sizeof buf - 1);
    sys_close(fd);
    if (n <= 0)
        return;
    buf[n] = 0;
    for (char *l = buf, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e)
            *e++ = 0;
        char *w[4];
        int k = 0;
        for (char *q = l; *q && *q != '#' && k < 4;) {
            while (*q == ' ' || *q == '\t')
                q++;
            if (!*q || *q == '#')
                break;
            w[k++] = q;
            while (*q && *q != ' ' && *q != '\t')
                q++;
            if (*q)
                *q++ = 0;
        }
        u32 nl = k ? strlen(w[0]) : 0;
        if (k < 2 || nl < 2 || w[0][nl - 1] != ':') {
            if (k)
                gx_say("%s/assigns: a line that is not NAME: FOLDER", prefix);
            continue;
        }
        w[0][nl - 1] = 0;
        assign(w[0], w[1], k > 2 ? w[2] : 0);
    }
}

/* T: and RAM: a folder of this user's own in /tmp (made 700; refused when it is not the user's or is a link) */
static void tmpdir(char *out)
{
    u32 uid = (u32)sys_getuid();
    snprintf(out, PMAX, "/tmp/zine-%u", uid);
    sys_mkdir(out);
    sys_chmod(out, 0700);
    struct ustat st;
    if (sys_lstat(out, &st) < 0 || (st.mode & S_IFMT) != S_IFDIR || st.uid != uid) {
        gx_say("%s is not this user's own folder: T: and RAM: point nowhere", out);
        snprintf(out, PMAX, "/nonexistent");
    }
}

void gx_progdir(const char *dir) { assign("PROGDIR", dir, 0); snprintf(progdir, sizeof progdir, "%s", dir); }

void gx_dos_init(void)
{
    const char *home = getenv("HOME");
    const char *pf = getenv("ZINE_PREFIX");
    char p[PMAX], q[PMAX];
    if (pf && *pf)
        snprintf(prefix, sizeof prefix, "%s", pf);
    else {
        snprintf(p, sizeof p, "%s/.zine", home && *home ? home : "/tmp");
        sys_mkdir(p);
        snprintf(prefix, sizeof prefix, "%s/default", p);
    }
    static const char *const top[] = { "SYS", "ENV", "Work" };
    static const char *const sys[] = { "C", "S", "L", "Libs", "Devs", "Fonts", "Prefs", "Envarc" };
    mkdirs(prefix, top, 3);
    snprintf(p, sizeof p, "%s/SYS", prefix);
    mkdirs(p, sys, 8);
    assign("SYS", p, 0);
    static const char *const sysa[][2] = { { "C", "C" }, { "S", "S" }, { "L", "L" }, { "LIBS", "Libs" },
                                           { "DEVS", "Devs" }, { "FONTS", "Fonts" }, { "ENVARC", "Envarc" } };
    for (u32 i = 0; i < sizeof sysa / sizeof sysa[0]; i++) {
        snprintf(q, sizeof q, "%s/SYS/%s", prefix, sysa[i][1]);
        assign(sysa[i][0], q, 0);
    }
    snprintf(q, sizeof q, "%s/ENV", prefix);
    assign("ENV", q, 0);
    snprintf(q, sizeof q, "%s/Work", prefix);
    assign("Work", q, 0);
    assign("Home", home && *home ? home : "/", 0);
    assign("Zenix", "/", 0);
    tmpdir(q);
    assign("T", q, 0);
    assign("RAM", q, 0);
    read_assigns();
    G.in_fh = gx_fh_new(0, 0);
    G.out_fh = gx_fh_new(1, 0);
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
static void nocase(char *path)
{
    struct ustat st;
    if (sys_lstat(path, &st) >= 0)
        return;
    char *s = strrchr(path, '/');
    if (!s)
        return;
    *s = 0;
    const char *dir = *path ? path : "/";
    int fd = sys_open(dir, O_RDONLY);
    struct udirent d;
    int found = 0;
    while (fd >= 0 && sys_readdir(fd, &d) > 0)
        if (strlen(d.name) == strlen(s + 1) && ieq(d.name, s + 1, strlen(d.name))) {
            strcpy(s + 1, d.name);
            found = 1;
            break;
        }
    if (fd >= 0)
        sys_close(fd);
    *s = '/';
    (void)found;
}

/* an Amiga name as a Zenix path: "NAME:rest" through the assigns (each folder of NAME in turn, the first that holds
 * it), ":rest" on SYS:, a name without a volume relative to the current directory's lock (or Zenix's own) */
int gx_path(const char *a, char *out, u32 max)
{
    if (!a)
        return -EINVAL;
    const char *c = strchr(a, ':');
    if (!c) {
        u8 *t = THIS;
        u32 cd = is_proc(t) ? P32(t, ZO_Process_pr_CurrentDir) : 0;
        const char *base = cd ? (const char *)((cd << 2) + ZO_FileLock_SIZEOF) : ".";
        int r = join(out, max, base, a);
        if (!r)
            nocase(out);
        return r;
    }
    u32 nl = (u32)(c - a);
    if (!nl) {
        int r = join(out, max, as[0].dir[0], c + 1);   /* (as[0] is SYS:, set first) */
        if (!r)
            nocase(out);
        return r;
    }
    for (int i = 0; i < NASSIGN; i++) {
        if (!as[i].name[0] || strlen(as[i].name) != nl || !ieq(as[i].name, a, nl))
            continue;
        for (int k = 0; k < 3 && as[i].dir[k][0]; k++) {
            int r = join(out, max, as[i].dir[k], c + 1);
            if (r)
                return r;
            nocase(out);
            struct ustat st;
            if (k == 2 || !as[i].dir[k + 1][0] || sys_lstat(out, &st) >= 0)
                return 0;
        }
    }
    if (nl == 3 && ieq(a, "NIL", 3) && !c[1]) {
        snprintf(out, max, "/dev/null");
        return 0;
    }
    return -ENOENT;
}

/* ---- FileHandles and locks ---- */
u32 gx_fh_new(int fd, int own)
{
    u8 *fh = (u8 *)gx_alloc(ZO_FileHandle_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
    if (!fh)
        return 0;
    P32(fh, ZO_FileHandle_fh_Args) = (u32)fd;
    P32(fh, ZO_FileHandle_fh_Arg2) = own ? FH_OWN : 0;
    P32(fh, ZO_FileHandle_fh_Pos) = 0xFFFFFFFFu;
    P32(fh, ZO_FileHandle_fh_End) = 0xFFFFFFFFu;
    return (u32)fh >> 2;
}
static int fd_of(u32 fh) { return fh ? (int)P32(fh << 2, ZO_FileHandle_fh_Args) : -1; }

u32 g_Input(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_CIS) : G.in_fh; }
u32 c_Output(void) { u8 *t = THIS; return is_proc(t) ? P32(t, ZO_Process_pr_COS) : G.out_fh; }

u32 g_Open(const char *name, s32 mode)
{
    char p[PMAX];
    if (!name)
        return 0;
    if (!strcmp(name, "*") || ieq(name, "CONSOLE:", 9))
        return mode == MODE_OLDFILE ? gx_fh_new(0, 0) : gx_fh_new(1, 0);
    int r = gx_path(name, p, sizeof p);
    if (r < 0) {
        ioerr(r == -ENOENT ? ERROR_DIR_NOT_FOUND : ERROR_INVALID_COMPONENT_NAME);
        return 0;
    }
    int fl = mode == MODE_NEWFILE ? O_RDWR | O_CREAT | O_TRUNC : mode == MODE_READWRITE ? O_RDWR | O_CREAT : O_RDWR;
    int fd = sys_open(p, fl);
    if (fd < 0 && mode == MODE_OLDFILE)
        fd = sys_open(p, O_RDONLY);     /* a file the user may only read */
    if (fd < 0) {
        ioerr(dos_err(fd));
        return 0;
    }
    u32 fh = gx_fh_new(fd, 1);
    if (!fh) {
        sys_close(fd);
        ioerr(ERROR_NO_FREE_STORE);
    }
    return fh;
}

u32 g_Close(u32 fh)
{
    if (!fh)
        return 1;
    u8 *f = (u8 *)(fh << 2);
    if (P32(f, ZO_FileHandle_fh_Arg2) & FH_OWN)
        sys_close((int)P32(f, ZO_FileHandle_fh_Args));
    zx_FreeMem((u32)f, ZO_FileHandle_SIZEOF);
    return 1;
}

s32 g_Read(u32 fh, char *buf, s32 n)
{
    if (n < 0)
        return -1;
    gx_flush_all();                     /* (a program that asks for input has drawn what it means to show) */
    int r = sys_read(fd_of(fh), buf, (u32)n);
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
    int r = n ? sys_write(fd_of(fh), buf, (u32)n) : 0;
    if (r < 0) {
        ioerr(dos_err(r));
        return (u32)-1;
    }
    return (u32)r;
}

s32 g_Seek(u32 fh, s32 pos, s32 mode)
{
    int fd = fd_of(fh);
    int old = sys_lseek(fd, 0, 1);
    int r = sys_lseek(fd, pos, mode + 1);       /* OFFSET_BEGINNING -1, CURRENT 0, END 1 */
    if (old < 0 || r < 0) {
        ioerr(ERROR_SEEK_ERROR);
        return -1;
    }
    return old;
}

u32 g_DeleteFile(const char *name)
{
    char p[PMAX];
    int r = gx_path(name, p, sizeof p);
    if (r >= 0 && (r = sys_unlink(p)) < 0)
        r = sys_rmdir(p);
    if (r < 0) {
        ioerr(dos_err(r));
        return 0;
    }
    return 1;
}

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

void g_UnLock(u32 lk)
{
    if (lk) {
        u8 *l = (u8 *)(lk << 2);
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
    if (ds)
        datestamp(ds, sys_time());
    return (u32)ds;
}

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
    P32(fib, ZO_FileInfoBlock_fib_DiskKey) = st.ino;
    P32(fib, ZO_FileInfoBlock_fib_DirEntryType) = dir ? 2 : (u32)-3;
    P32(fib, ZO_FileInfoBlock_fib_EntryType) = dir ? 2 : (u32)-3;
    const char *b = strrchr(p, '/') ? strrchr(p, '/') + 1 : p;
    u32 n = strlen(b) < 106 ? strlen(b) : 106;
    P8(fib, ZO_FileInfoBlock_fib_FileName) = (u8)n;     /* a BSTR-like name and a 0 after it, as dos fills it */
    memcpy(fib + ZO_FileInfoBlock_fib_FileName + 1, b, n);
    /* the RWED bits are set when NOT allowed (AmigaOS's protection), from the owner's Unix bits */
    u32 prot = (st.mode & 0400 ? 0 : 8) | (st.mode & 0200 ? 0 : 5) | (st.mode & 0100 || !dir ? 0 : 2);
    P32(fib, ZO_FileInfoBlock_fib_Protection) = prot;
    P32(fib, ZO_FileInfoBlock_fib_Size) = st.size;
    P32(fib, ZO_FileInfoBlock_fib_NumBlocks) = (st.size + 511) / 512;
    datestamp((u32 *)(fib + ZO_FileInfoBlock_fib_Date), st.mtime);
    return 1;
}

u32 g_IsInteractive(u32 fh) { return sys_isatty(fd_of(fh)) ? 0xFFFFFFFFu : 0; }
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
    return g_Read(fh, (char *)&ch, 1) == 1 ? ch : -1;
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
    u32 nl = strlen(name) + 1;
    char *nm = (char *)gx_alloc(nl, MEMF_PUBLIC);
    if (!nm)
        return 0;
    memcpy(nm, name, nl);
    u8 *pr = gx_task_new(ZO_Process_SIZEOF, nm, pri, (stack + 7) & ~7u, entry, 0, NT_PROCESS);
    if (!pr)
        return 0;
    gx_port_init(pr + ZO_Process_pr_MsgPort, pr, 8);
    P32(pr, ZO_Process_pr_StackSize) = stack;
    P32(pr, ZO_Process_pr_CIS) = in ? in : g_Input();
    P32(pr, ZO_Process_pr_COS) = out ? out : c_Output();
    P32(pr, ZO_Process_pr_WindowPtr) = 0;
    P32(pr, ZO_Process_pr_Arguments) = args;
    P32(pr, ZO_Process_pr_SegList) = seg;
    extern void gx_resched(void);
    gx_resched();
    return (u32)pr;
}
