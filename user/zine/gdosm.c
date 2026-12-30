/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's further dos calls (DESIGN D57, docs/d57-zine-guest.md 22.7): what ordinary Workbench programs use
 * beside gdos.c's: the standard handles chosen, a handle's name, dates as text, resident segments, packets (answered
 * at once: there are no handlers here), items of a line, a loaded program run on its own stack. Written from the
 * AmigaDOS Manual, the dos autodocs and the NDK's include files (names, numbers); never from AmigaOS code. */
#include "guest.h"

#define PMAX 256
#define THIS ((u8 *)EXEC(ZO_ExecBase_ThisTask))
#define DOSTRUE 0xFFFFFFFFu
static u8 *proc(void) { u8 *t = THIS; return P8(t, ZO_Node_ln_Type) == NT_PROCESS ? t : 0; }

u32 g_SetIoErr(u32 e);
u32 g_Input(void);
u32 g_Lock(const char *name, s32 mode);
u32 g_Open(const char *name, s32 mode);
void g_UnLock(u32 lk);
u32 g_ParentDir(u32 lk);
u32 g_NameFromLock(u32 lk, char *buf, u32 len);
u32 g_SetMode(u32 fh, s32 mode);
s32 g_Seek(u32 fh, s32 pos, s32 mode);
s32 g_FGetC(u32 fh);
s32 g_UnGetC(u32 fh, s32 c);
u32 gx_lock_path(const char *path);     /* gdos.c: a shared lock on a Zenix path */
const char *gx_lk_path(u32 lk);
u32 gx_open_path(const char *path);     /* ... a file opened by its Zenix path, IoErr set */
u32 gx_dos_fail(int r);                 /* ... IoErr from a Zenix error: 0 */

/* a word or a long of the process's exchanged: the old one */
static u32 swap(u32 off, u32 v)
{
    u8 *p = proc();
    if (!p)
        return 0;
    u32 o = P32(p, off);
    P32(p, off) = v;
    return o;
}
static u32 have(u32 off) { u8 *p = proc(); return p ? P32(p, off) : 0; }
u32 g_SelectInput(u32 fh) { return swap(ZO_Process_pr_CIS, fh); }
u32 g_SelectOutput(u32 fh) { return swap(ZO_Process_pr_COS, fh); }
u32 g_GetConsoleTask(void) { return have(ZO_Process_pr_ConsoleTask); }
u32 g_SetConsoleTask(u32 t) { return swap(ZO_Process_pr_ConsoleTask, t); }
u32 g_GetFileSysTask(void) { return have(ZO_Process_pr_FileSystemTask); }
u32 g_SetFileSysTask(u32 t) { return swap(ZO_Process_pr_FileSystemTask, t); }
u32 g_SetArgStr(u32 s) { return swap(ZO_Process_pr_Arguments, s); }
u32 g_IoErr(void);
u32 g_NoAction(void) { g_SetIoErr(209); return 0; }     /* ERROR_ACTION_NOT_KNOWN */
u32 g_FindVar(void) { g_SetIoErr(205); return 0; }      /* (the local variables are the runtime's own table) */
u32 g_ErrorReport(u32 code) { g_SetIoErr(code); return DOSTRUE; }      /* as when the user chose Cancel */
u32 g_CheckSignal(u32 mask) { return c_SetSignal(0, mask) & mask; }
u32 g_WriteChars(const char *b, s32 n) { return c_Write(c_Output(), b, n); }

/* a CLI's texts (BSTRs): kept here, the CLI pointing at them */
static u32 cli_text(u32 off, u8 *keep, const char *s)
{
    u32 cli = have(ZO_Process_pr_CLI) << 2, n = s ? strlen(s) : 0;
    if (!cli) {
        g_SetIoErr(212);
        return 0;
    }
    if (n > 100)
        n = 100;
    keep[0] = (u8)n;
    memcpy(keep + 1, s, n);
    P32(cli, off) = (u32)keep >> 2;
    return DOSTRUE;
}
static u8 t_name[104] __attribute__((aligned(4))), t_prompt[104] __attribute__((aligned(4)));
u32 g_SetProgramName(const char *s) { return cli_text(ZO_CommandLineInterface_cli_CommandName, t_name, s); }
u32 g_SetPrompt(const char *s) { return cli_text(ZO_CommandLineInterface_cli_Prompt, t_prompt, s); }
u32 g_GetPrompt(char *b, s32 len)
{
    if (!b || len <= 0)
        return 0;
    u32 n = t_prompt[0];
    if (n > (u32)len - 1)
        n = (u32)len - 1;
    memcpy(b, t_prompt + 1, n);
    b[n] = 0;
    return DOSTRUE;
}

/* ---- a handle's name: gdos.c keeps the Zenix path of a file it opened by name in fh_Func3 (a private field) ---- */
static const char *fh_path(u32 fh)
{
    const char *p = fh ? (const char *)P32(fh << 2, ZO_FileHandle_fh_Func3) : 0;
    if (!p)
        g_SetIoErr(212);
    return p;
}
u32 g_DupLockFromFH(u32 fh) { const char *p = fh_path(fh); return p ? gx_lock_path(p) : 0; }
u32 g_ParentOfFH(u32 fh)
{
    u32 l = g_DupLockFromFH(fh), p = l ? g_ParentDir(l) : 0;
    if (l)
        g_UnLock(l);
    return p;
}
u32 g_NameFromFH(u32 fh, char *b, u32 len)
{
    u32 l = g_DupLockFromFH(fh), r = l ? g_NameFromLock(l, b, len) : 0;
    if (l)
        g_UnLock(l);
    return r;
}
u32 g_OpenFromLock(u32 lk)              /* (the lock becomes the handle's when it opens) */
{
    u32 fh = lk ? gx_open_path(gx_lk_path(lk)) : 0;
    if (fh)
        g_UnLock(lk);
    return fh;
}
u32 g_SetFileDate(const char *name, const u32 *ds)
{
    char p[PMAX];
    int r = ds ? gx_wpath(name, p, sizeof p) : -EINVAL;
    if (r >= 0)
        r = sys_utimes(p, zutc(252460800u + ds[0] * 86400u + ds[1] * 60u + ds[2] / 50u));
    return r < 0 ? gx_dos_fail(r) : DOSTRUE;
}
/* SetFileSize(fh d1, offset d2, mode d3) (-456): made longer with zeros; Zenix has no call to cut an open file, so a
 * shorter one is refused */
s32 g_SetFileSize(u32 fh, s32 pos, s32 mode)
{
    struct ustat st;
    int fd = gx_fh_fd(fh), at = sys_lseek(fd, 0, 1);
    if (fd < 0 || at < 0 || sys_fstat(fd, &st) < 0) {
        g_SetIoErr(212);
        return -1;
    }
    s32 want = pos + (mode < 0 ? 0 : mode ? (s32)st.size : at);
    if (want < (s32)st.size) {
        g_SetIoErr(209);
        return -1;
    }
    char z[64];
    memset(z, 0, sizeof z);
    sys_lseek(fd, 0, 2);
    for (s32 n = want - (s32)st.size; n > 0; ) {
        int w = sys_write(fd, z, n < 64 ? (u32)n : 64);
        if (w <= 0) {
            gx_dos_fail(w);
            want = -1;
            break;
        }
        n -= w;
    }
    sys_lseek(fd, at, 0);
    return want;
}
/* SplitName(name d1, separator d2, buf d3, oldpos d4, size d5) (-414): the part from oldpos to the separator into buf;
 * the next part's place, -1 after the last */
s32 g_SplitName(const char *s, u8 sep, char *b, s16 at, s32 size)
{
    s32 n = 0;
    for (; s[at] && (u8)s[at] != (u8)sep; at++)
        if (n < size - 1)
            b[n++] = s[at];
    if (size > 0)
        b[n] = 0;
    return s[at] ? at + 1 : -1;
}
/* ReadLink(port d1, lock d2, path d3, buffer d4, size d5) (-438): a soft link's text; its length, -1 */
s32 g_ReadLink(u32 port, u32 lk, const char *path, char *b, u32 size)
{
    char p[PMAX];
    (void)port, (void)lk;
    int r = b && size ? gx_path(path, p, sizeof p) : -EINVAL;
    if (r >= 0)
        r = sys_readlink(p, b, size - 1);
    if (r < 0) {
        gx_dos_fail(r);
        return -1;
    }
    b[r] = 0;
    return r;
}
/* MakeLink(name d1, dest d2, soft d3) (-444): dest a name (soft) or a lock (hard) */
u32 g_MakeLink(const char *name, u32 dest, s32 soft)
{
    char p[PMAX], q[PMAX];
    int r = gx_wpath(name, p, sizeof p);
    if (r >= 0 && soft)
        r = gx_path((const char *)dest, q, sizeof q);
    if (r >= 0)
        r = soft ? sys_symlink(q, p) : !dest ? -EINVAL : gx_inst_out(gx_lk_path(dest), 1) < 0 ? -EACCES : sys_link(gx_lk_path(dest), p);
    if (r >= 0)
        gx_inst_note('+', p, 0);
    return r < 0 ? gx_dos_fail(r) : DOSTRUE;
}

/* ---- packets: no handler processes here; the few a program sends to its console are done, the rest refused ---- */
#define PKT_Link 0
#define PKT_Port 4
#define PKT_Type 8
#define PKT_Res1 12
#define PKT_Res2 16
#define PKT_Arg1 20
static u32 my_port(void) { return (u32)THIS + ZO_Process_pr_MsgPort; }
u32 g_DeviceProc(const char *name)      /* (-174): a port to send packets to: the process's own (IoErr 0: no lock) */
{
    u32 l = name ? g_Lock(name, -2) : 0;
    if (l)
        g_UnLock(l);
    if (l || (name && (name[0] == '*' || !strncmp(name, "CON", 3) || !strncmp(name, "RAW", 3)))) {
        g_SetIoErr(0);
        return my_port();
    }
    return 0;
}
/* the console's port (23.7): fh_Type of a handle on a terminal and pr_ConsoleTask. A packet put on it (exec's PutMsg:
 * AmigaOS 3.2's More) is answered at once, as in take-over mode */
u8 gx_hport[ZO_MsgPort_SIZEOF] __attribute__((aligned(4)));
u8 gx_cport[ZO_MsgPort_SIZEOF] __attribute__((aligned(4)));     /* the console windows' (23.44): a packet names its window */
u8 gx_fport[ZO_MsgPort_SIZEOF] __attribute__((aligned(4)));     /* every open file's (25.3): a packet names its handle */
u8 gx_vport[ZO_MsgPort_SIZEOF] __attribute__((aligned(4)));     /* the volume Zenix:'s (23.9), answered the same way */
u32 g_Info(u32 lk, u32 *id), g_IsInteractive(u32 fh), c_Output(void), g_WaitForChar(u32 fh, u32 usec);           /* gdos.c */
/* what a program asks the volume itself (23.9): is it a file system, its size, its root (a lock 0 and an empty name) or
 * something under a lock */
static u32 volume(u32 action, u32 a1, u32 a2)
{
    char p[PMAX];
    switch (action) {
    case 1027:                          /* ACTION_IS_FILESYSTEM */
        return DOSTRUE;
    case 25:                            /* ACTION_DISK_INFO */
        return g_Info(0, (u32 *)(a1 << 2));
    case 26:                            /* ACTION_INFO */
        return g_Info(a1, (u32 *)(a2 << 2));
    case 15:                            /* ACTION_FREE_LOCK */
        g_UnLock(a1);
        return DOSTRUE;
    case 8: {                           /* ACTION_LOCATE_OBJECT (lock, BSTR name, mode): to be read, as Lock's own */
        const u8 *n = (const u8 *)(a2 << 2);
        const char *d = a1 ? gx_lk_path(a1) : "/", *c = (const char *)n + 1;
        int l = n ? n[0] : 0;
        for (int i = 0; i < l; i++)
            if (c[i] == ':')            /* (a name with its volume starts at the root) */
                c += i + 1, l -= i + 1, i = -1, d = "/";
        if ((u32)snprintf(p, sizeof p, "Zenix:%s%s%.*s", d + 1, d[1] && l ? "/" : "", l, c) < sizeof p)
            return g_Lock(p, -2);
        return gx_dos_fail(-ENAMETOOLONG);
    }
    }
    return g_NoAction();
}
s32 g_Read(u32 fh, char *buf, s32 n);
u32 c_Write(u32 fh, const char *buf, s32 n);
#define ACT_READ 82                     /* 'R', 'W': the handle's fh_Arg1, the buffer, the length */
#define ACT_WRITE 87
#define RW(a) ((a) == ACT_READ || (a) == ACT_WRITE)
/* the handle a packet to port is about: a console window's (fh_Arg1's, or the one opened last), else the program's own */
static u32 pkt_fh(u32 port, u32 action, u32 a1)
{
    u32 h = port == (u32)gx_cport ? gx_con_h(RW(action) ? a1 : ~0u) : 0;
    return h ? h : action == ACT_WRITE ? c_Output() : g_Input();
}
u32 g_ExamineFH(u32 fh, u8 *fib);
/* a packet to an open file, a1 its handle's fh_Arg1 (25.3): a program that reads ahead sends its reads itself. Done at
 * once; the rest is the volume's */
#define ACT_SEEK 1008
static u32 file_pkt(u32 action, u32 a1, u32 a2, u32 a3)
{
    u32 fh = !(a1 & 3) && c_TypeOfMem(a1) && P32(a1, ZO_FileHandle_fh_Args) == a1 && P32(a1, ZO_FileHandle_fh_Type) == (u32)gx_fport ? a1 >> 2 : 0;
    if (fh)
        switch (action) {
        case ACT_READ:
            return (u32)g_Read(fh, (char *)a2, (s32)a3);
        case ACT_WRITE:
            return c_Write(fh, (const char *)a2, (s32)a3);
        case ACT_SEEK:
            return (u32)g_Seek(fh, (s32)a2, (s32)a3);
        case 1007:                      /* ACTION_END: dos's Close, which sent it, takes the handle away */
            return DOSTRUE;
        case 1022:                      /* ACTION_SET_FILE_SIZE */
            return (u32)g_SetFileSize(fh, (s32)a2, (s32)a3);
        case 1030:                      /* ACTION_COPY_DIR_FH */
            return g_DupLockFromFH(fh);
        case 1031:                      /* ACTION_PARENT_FH */
            return g_ParentOfFH(fh);
        case 1034:                      /* ACTION_EXAMINE_FH */
            return g_ExamineFH(fh, (u8 *)(a2 << 2));
        }
    if (action == 27)                   /* ACTION_FLUSH: nothing is kept back */
        return DOSTRUE;
    return volume(action, a1, a2);
}
u32 g_DoPkt(u32 port, u32 action, u32 a1, u32 a2, u32 a3)
{
    if (port == (u32)gx_fport)
        return file_pkt(action, a1, a2, a3);
    if (port == (u32)gx_vport)
        return volume(action, a1, a2);
    if (action == 994)                  /* ACTION_SCREEN_MODE: raw or cooked keys */
        return g_SetMode(pkt_fh(port, action, 0), (s32)a1);
    if (action == 20)                   /* ACTION_WAIT_CHAR */
        return g_WaitForChar(pkt_fh(port, action, 0), a1);
    if (RW(action) && (port == (u32)gx_hport || port == (u32)gx_cport)) {
        u32 fh = pkt_fh(port, action, a1);
        return action == ACT_WRITE ? c_Write(fh, (const char *)a2, (s32)a3) : (u32)g_Read(fh, (char *)a2, (s32)a3);
    }
    if (action == 25 && a1 && g_IsInteractive(c_Output())) {    /* ACTION_DISK_INFO: a console with no window, as AUX: */
        u32 *id = (u32 *)(a1 << 2);
        memset(id, 0, 36);
        id[6] = 0x434F4E00;             /* id_DiskType 'CON\0'; id_VolumeNode (the window) 0 */
        return DOSTRUE;
    }
    if (getenv("ZINE_GDEBUG"))
        gx_say("packet %u is not done here", action);
    return g_NoAction();
}
static void pkt_done(u8 *p, u32 *pk, u32 *m, u8 *reply, u32 r)
{
    int bad = !r || ((RW(P32(pk, PKT_Type)) || P32(pk, PKT_Type) == ACT_SEEK) && r == ~0u);
    P32(pk, PKT_Res2) = bad ? g_IoErr() : 0;
    P32(pk, PKT_Res1) = r;
    P32(pk, PKT_Port) = (u32)p;
    if (m && reply && reply != gx_hport && reply != gx_cport && reply != gx_vport && reply != gx_fport)
        c_PutMsg(reply, (u8 *)m);
}
/* a read by packet is answered when there is something to read (23.44): a program that waits for its keys and for other
 * things at once sends one and goes on. Looked at when every task waits (gx_idle) */
static struct prd { u32 *pk, *m; u8 *p, *reply; u32 fh; } prd[8];
static int nprd;
static u32 rd_fh(const struct prd *q) { return q->p == gx_cport ? gx_con_h(P32(q->pk, PKT_Arg1)) : q->fh; }
static void rd_end(int i, int read)
{
    struct prd q = prd[i];
    nprd--;
    for (int k = i; k < nprd; k++)
        prd[k] = prd[k + 1];
    u32 r = 0, was = g_SetIoErr(0);     /* (no process's own: every task waits) */
    if (read)
        r = (u32)g_Read(rd_fh(&q), (char *)P32(q.pk, PKT_Arg1 + 4), (s32)P32(q.pk, PKT_Arg1 + 8));
    pkt_done(q.p, q.pk, q.m, q.reply, r);
    g_SetIoErr(was);
}
void gx_reads_due(void)
{
    for (int i = 0; i < nprd; i++) {
        int first = 1;                  /* (one window's reads are answered in the order they came) */
        for (int j = 0; j < i; j++)
            first &= prd[j].p != prd[i].p || P32(prd[j].pk, PKT_Arg1) != P32(prd[i].pk, PKT_Arg1);
        int r = first ? gx_con_poll(rd_fh(&prd[i])) : 0;
        if (r)
            rd_end(i--, r == 1);
    }
}
void gx_reads_end(u32 id)
{
    for (int i = 0; i < nprd; i++)
        if (prd[i].p == gx_cport && P32(prd[i].pk, PKT_Arg1) == id)
            rd_end(i--, 0);
}
static void pkt_do(u8 *p, u32 *pk, u32 *m, u8 *reply)
{
    u32 a = P32(pk, PKT_Type), a1 = P32(pk, PKT_Arg1);
    if (a == ACT_READ && m && (p == gx_hport || p == gx_cport)) {
        u32 fh = pkt_fh((u32)p, a, a1);
        int r = nprd ? 0 : gx_con_poll(fh);
        if (r == 2) {
            g_SetIoErr(0);
            pkt_done(p, pk, m, reply, 0);
            return;
        }
        if (!r && nprd < 8) {
            prd[nprd++] = (struct prd){ pk, m, p, reply, fh };
            return;
        }
    }
    pkt_done(p, pk, m, reply, g_DoPkt((u32)p, a, a1, P32(pk, PKT_Arg1 + 4), P32(pk, PKT_Arg1 + 8)));
}
void gx_packet(u8 *p, u8 *m)            /* a message put on gx_hport, gx_cport, gx_vport or gx_fport: its ln_Name is the DosPacket */
{
    u32 *pk = (u32 *)P32(m, ZO_Node_ln_Name);
    if (!pk || ((u32)pk & 1))
        return;
    pkt_do(p, pk, (u32 *)m, (u8 *)P32(pk, PKT_Port));
}
void g_SendPkt(u32 *pk, u32 port, u8 *reply)
{
    if (!pk || !reply)
        return;
    pkt_do((u8 *)port, pk, (u32 *)P32(pk, PKT_Link), reply);
}
u32 g_WaitPkt(void)
{
    u8 *port = (u8 *)my_port();
    u8 *m;
    while (!(m = (u8 *)c_GetMsg(port)))
        c_WaitPort(port);
    return P32(m, ZO_Node_ln_Name);
}
void g_ReplyPkt(u32 *pk, u32 r1, u32 r2)
{
    if (!pk)
        return;
    u8 *to = (u8 *)P32(pk, PKT_Port), *m = (u8 *)P32(pk, PKT_Link);
    P32(pk, PKT_Res1) = r1, P32(pk, PKT_Res2) = r2, P32(pk, PKT_Port) = my_port();
    if (to && m)
        c_PutMsg(to, m);
}

/* ---- dates as text: struct DateTime {DateStamp 0, dat_Format 12, dat_Flags 13, dat_StrDay 14, dat_StrDate 18,
 * dat_StrTime 22}; the formats DOS "27-Dec-26", INT "26-12-27", USA "12-27-26", CDN "27-12-26" ---- */
void c_Amiga2Date(u32 s, u16 *cd);      /* butil.c: {sec, min, hour, mday, month, year, wday} */
u32 c_Date2Amiga(const u16 *cd);
static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
static const char *const day[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
u32 g_DateToStr(u8 *dt)
{
    u32 *ds = (u32 *)dt;
    if (!dt || ds[0] > 49000 || ds[1] >= 1440 || ds[2] >= 3000)
        return 0;
    u16 d[7];
    c_Amiga2Date(ds[0] * 86400u, d);
    char *sd = (char *)P32(dt, 14), *sx = (char *)P32(dt, 18), *st = (char *)P32(dt, 22);
    if (!c_TypeOfMem((u32)sd))          /* (a field TMD never set: on an Amiga the text goes to where nothing is) */
        sd = 0;
    if (!c_TypeOfMem((u32)sx))
        sx = 0;
    if (!c_TypeOfMem((u32)st))
        st = 0;
    if (sd)
        strcpy(sd, day[d[6] % 7]);
    if (sx) {
        u32 now[3], y = d[5] % 100;
        u32 g_DateStamp(u32 *ds);
        g_DateStamp(now);
        s32 ago = (s32)(now[0] - ds[0]);
        if ((dt[13] & 1) && ago >= -1 && ago < 7)       /* DTF_SUBST: Today, Yesterday, Tomorrow, a weekday */
            strcpy(sx, ago < 0 ? "Tomorrow" : !ago ? "Today" : ago == 1 ? "Yesterday" : day[d[6] % 7]);
        else if (dt[12] == 1)
            snprintf(sx, 16, "%02u-%02u-%02u", y, d[4], d[3]);
        else if (dt[12] == 2)
            snprintf(sx, 16, "%02u-%02u-%02u", d[4], d[3], y);
        else if (dt[12] == 3)
            snprintf(sx, 16, "%02u-%02u-%02u", d[3], d[4], y);
        else
            snprintf(sx, 16, "%02u-%.3s-%02u", d[3], mon + 3 * ((d[4] + 11) % 12), y);
    }
    if (st)
        snprintf(st, 16, "%02u:%02u:%02u", ds[1] / 60, ds[1] % 60, ds[2] / 50);
    return DOSTRUE;
}
static int same(const char *a, const char *b, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if (zu_up1((u8)a[i]) != zu_up1((u8)b[i]))
            return 0;
    return 1;
}
static const char *num2(const char *s, u32 *v)
{
    if (*s < '0' || *s > '9')
        return 0;
    for (*v = 0; *s >= '0' && *s <= '9' && *v < 10000; s++)
        *v = *v * 10 + (u32)(*s - '0');
    return s;
}
u32 g_StrToDate(u8 *dt)
{
    if (!dt)
        return 0;
    u32 *ds = (u32 *)dt;
    const char *s = (const char *)P32(dt, 18), *t = (const char *)P32(dt, 22);
    u32 now[3], v[3];
    u32 g_DateStamp(u32 *ds);
    g_DateStamp(now);
    if (s) {
        u16 d[7];
        c_Amiga2Date(now[0] * 86400u, d);
        if (same(s, "Today", 6))
            ds[0] = now[0];
        else if (same(s, "Yesterday", 10))
            ds[0] = now[0] - 1;
        else if (same(s, "Tomorrow", 9))
            ds[0] = now[0] + 1;
        else if (*s < '0' || *s > '9') {        /* a weekday: the last one (the next with DTF_FUTURE, 2) */
            u32 k = 0;
            while (k < 7 && !same(s, day[k], strlen(day[k]) + 1))
                k++;
            if (k == 7)
                return 0;
            ds[0] = dt[13] & 2 ? now[0] + (k + 6 - d[6]) % 7 + 1 : now[0] - ((u32)d[6] + 6 - k) % 7 - 1;
        } else {
            int f = dt[12] & 3;
            for (int i = 0; i < 3; i++) {
                if (i && *s++ != '-')
                    return 0;
                if (i == 1 && !f) {     /* DOS: the month's name */
                    for (v[1] = 1; v[1] <= 12 && !same(s, mon + 3 * (v[1] - 1), 3); v[1]++) ;
                    if (v[1] > 12)
                        return 0;
                    s += 3;
                } else if (!(s = num2(s, &v[i])))
                    return 0;
            }
            u32 y = v[f == 1 ? 0 : 2];
            u16 c[7] = { 0, 0, 0, (u16)v[f == 1 ? 2 : f == 2 ? 1 : 0], (u16)v[f == 2 ? 0 : 1],
                         (u16)(y < 78 ? y + 2000 : y < 100 ? y + 1900 : y), 0 };
            u32 sec = c_Date2Amiga(c);
            if (!sec && !(c[3] == 1 && c[4] == 1 && c[5] == 1978))
                return 0;
            ds[0] = sec / 86400u;
        }
    }
    if (t) {
        v[2] = 0;
        if (!(t = num2(t, &v[0])) || *t++ != ':' || !(t = num2(t, &v[1])) || (*t == ':' && !(t = num2(t + 1, &v[2]))) ||
            v[0] > 23 || v[1] > 59 || v[2] > 59)
            return 0;
        ds[1] = v[0] * 60 + v[1], ds[2] = v[2] * 50;
    }
    return DOSTRUE;
}

/* ---- resident segments: struct Segment {seg_Next 0 (BPTR), seg_UC 4, seg_Seg 8 (BPTR), seg_Name 12 (BSTR)} ---- */
static u32 segs;                        /* the newest's BPTR */
u32 g_AddSegment(const char *name, u32 seg, s32 uc)
{
    u32 n = name ? strlen(name) : 0;
    u8 *s = n && n < 256 ? (u8 *)c_AllocVec(14 + n, MEMF_PUBLIC | MEMF_CLEAR) : 0;
    if (!s)
        return 0;
    P32(s, 0) = segs, P32(s, 4) = (u32)uc, P32(s, 8) = seg, P8(s, 12) = (u8)n;
    memcpy(s + 13, name, n);
    segs = (u32)s >> 2;
    return DOSTRUE;
}
u32 g_FindSegment(const char *name, u8 *from, s32 sys)
{
    u32 n = name ? strlen(name) : 0;
    for (u8 *s = (u8 *)((from ? P32(from, 0) : segs) << 2); s; s = (u8 *)(P32(s, 0) << 2))
        if (P8(s, 12) == n && same((const char *)s + 13, name, n) && (sys ? (s32)P32(s, 4) < 0 : (s32)P32(s, 4) >= 0))
            return (u32)s;
    return 0;
}
u32 g_RemSegment(u8 *seg)
{
    for (u32 *l = &segs; *l; l = (u32 *)(*l << 2))
        if (*l << 2 == (u32)seg && !P32(seg, 4)) {
            *l = P32(seg, 0);
            c_FreeVec((u32)seg);
            return DOSTRUE;
        }
    return 0;
}

/* RunCommand(seg d1, stack d2, args d3, len d4) (-504): the program on a stack of its own, in this process, as a CLI
 * runs it; its return code, -1 without memory for the stack */
u32 gx_runcmd(u32 pc, u32 sp, const char *args, u32 len);      /* gmore.S */
s32 g_RunCommand(u32 seg, u32 stack, const char *args, u32 len)
{
    if (stack < 4096)
        stack = 4096;
    stack = (stack + 7) & ~7u;
    u32 st = seg ? gx_alloc(stack, MEMF_PUBLIC) : 0;
    if (!st) {
        g_SetIoErr(103);
        return -1;
    }
    u8 *t = THIS;
    u32 lo = P32(t, 58), up = P32(t, 62), old = g_SetArgStr((u32)args);        /* tc_SPLower, tc_SPUpper */
    P32(t, 58) = st, P32(t, 62) = st + stack;
    P32(st + stack, -4) = stack;        /* (a CLI's program finds its stack's size above its return address) */
    s32 r = (s32)gx_runcmd((seg << 2) + 4, st + stack - 8, args, len);
    P32(t, 58) = lo, P32(t, 62) = up;
    g_SetArgStr(old);
    zx_FreeMem(st, stack);
    return r;
}

/* ReadItem(buffer d1, max d2, cSource d3) (-810): the next item of a CSource {CS_Buffer 0, CS_Length 4, CS_CurChr 8} or
 * of the standard input: ITEM_EQUAL -2, ITEM_ERROR -1, ITEM_NOTHING 0, ITEM_UNQUOTED 1, ITEM_QUOTED 2 */
static s32 rget(u8 *cs)
{
    if (!cs)
        return g_FGetC(g_Input());
    u32 at = P32(cs, 8);
    if (at >= P32(cs, 4))
        return -1;
    P32(cs, 8) = at + 1;
    return ((const u8 *)P32(cs, 0))[at];
}
static void rback(u8 *cs, s32 c)
{
    if (c < 0)
        return;
    if (cs)
        P32(cs, 8)--;
    else
        g_UnGetC(g_Input(), c);
}
s32 g_ReadItem(char *b, s32 max, u8 *cs)
{
    s32 n = 0, c;
    do c = rget(cs); while (c == ' ' || c == '\t');
    if (max > 0)
        b[0] = 0;
    if (c == '=')
        return -2;
    if (c < 0 || !c || c == '\n' || c == ';') {
        rback(cs, c);
        return 0;
    }
    int q = c == '"';
    if (q)
        c = rget(cs);
    for (;; c = rget(cs)) {
        if (q && c == '"')
            break;
        if (c < 0 || !c || c == '\n' || (!q && (c == ' ' || c == '\t' || c == '='))) {
            rback(cs, c);
            if (q)
                return -1;              /* (a quote never closed) */
            break;
        }
        if (q && c == '*') {            /* AmigaDOS's escape: *N a newline, *E an escape, else the character */
            c = rget(cs);
            c = c == 'n' || c == 'N' ? '\n' : c == 'e' || c == 'E' ? 27 : c;
            if (c < 0)
                return -1;
        }
        if (n >= max - 1)
            return -1;
        b[n++] = (char)c;
        b[n] = 0;
    }
    return q ? 2 : 1;
}
