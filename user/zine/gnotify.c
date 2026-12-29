/* SPDX-License-Identifier: GPL-2.0-only */
/* dos's StartNotify and EndNotify in the guest runtime (DESIGN D57, docs/d57-zine-guest.md 23.44): a file or a folder watched
 * for changes, told by a message or a signal. Zenix has no call that watches a file, so its date, size and number are
 * looked at twice a second while every task of the program waits; a change is told when it has stopped changing (AmigaOS
 * tells when the file is closed). Written from the AmigaDOS Manual, the Guru Book and the NDK's dos/notify.h (names and
 * numbers); never from AmigaOS code. */
#include "guest.h"

#define NR_NAME 0                       /* struct NotifyRequest */
#define NR_FLAGS 12
#define NR_PORT 16                      /* nr_Port, or nr_Task */
#define NR_SIGNUM 20
#define NR_MSGCOUNT 40
#define NR_HANDLER 44
#define NRF_SEND_MESSAGE 1
#define NRF_SEND_SIGNAL 2
#define NRF_WAIT_REPLY 8
#define NRF_NOTIFY_INITIAL 16
#define NM_CLASS 20                     /* struct NotifyMessage */
#define NM_CODE 24
#define NM_NREQ 26
#define NM_SIZE 38
#define EVERY 50                        /* ticks between two looks */

struct mark { u32 ino, size, mtime, names; };      /* names: a folder's list of names, summed */
static struct watch {
    struct watch *next;
    u8 *nr;
    struct mark told, seen;             /* what the program knows; what the last look found */
    u32 listed;                         /* when the folder's names were read last */
    u8 looks, due;                      /* looks since it changed; changed, not told yet (WAIT_REPLY) */
    char path[];
} *ws;
static struct sent { struct sent *next; u8 *nr; u8 m[NM_SIZE] __attribute__((aligned(4))); } *out;    /* messages not replied yet */

u32 g_SetIoErr(u32 e);
u32 gx_dos_fail(int r);

/* a folder's date goes by whole seconds, so its names are compared too; read again only while its date is this second's */
static u32 names(const char *p)
{
    struct udirent d;
    u32 h = 1;
    int fd = sys_open(p, O_RDONLY);
    while (fd >= 0 && sys_readdir(fd, &d) > 0) {
        h = h * 33 + d.ino;
        for (const char *c = d.name; *c; c++)
            h = h * 33 + (u8)*c;
    }
    if (fd >= 0)
        sys_close(fd);
    return h;
}
static struct mark look(struct watch *w)
{
    struct ustat st;
    if (sys_stat(w->path, &st) < 0)
        return (struct mark){ 0, 0, 0, 0 };
    struct mark m = { st.ino + 1, st.size, st.mtime, 0 };
    if ((st.mode & S_IFMT) == S_IFDIR) {
        m.names = w->seen.names;
        if (m.ino != w->seen.ino || m.mtime != w->seen.mtime || w->listed <= m.mtime)
            w->listed = sys_time(), m.names = names(w->path);
    }
    return m;
}
static int same(const struct mark *a, const struct mark *b)
{
    return a->ino == b->ino && a->size == b->size && a->mtime == b->mtime && a->names == b->names;
}
static void reap(void)                  /* replied messages (no reply port: NT_FREEMSG) given back */
{
    for (struct sent **l = &out; *l; ) {
        struct sent *s = *l;
        if (P8(s->m, ZO_Node_ln_Type) != NT_FREEMSG) {
            l = &s->next;
            continue;
        }
        *l = s->next;
        if (s->nr && P32(s->nr, NR_MSGCOUNT))
            P32(s->nr, NR_MSGCOUNT)--;
        c_FreeVec((u32)s);
    }
}
static void tell(struct watch *w)
{
    u8 *nr = w->nr;
    u32 fl = P32(nr, NR_FLAGS);
    w->due = 0;
    if (fl & NRF_SEND_SIGNAL) {
        if (P32(nr, NR_PORT))
            c_Signal((u8 *)P32(nr, NR_PORT), 1u << (P8(nr, NR_SIGNUM) & 31));
        return;
    }
    if ((fl & NRF_WAIT_REPLY) && P32(nr, NR_MSGCOUNT)) {
        w->due = 1;                     /* (told again when that one has been replied) */
        return;
    }
    struct sent *s = (struct sent *)c_AllocVec(sizeof *s, MEMF_PUBLIC | MEMF_CLEAR);
    if (!s) {
        w->due = 1;
        return;
    }
    s->nr = nr, s->next = out, out = s;
    P16(s->m, ZO_Message_mn_Length) = NM_SIZE;
    P32(s->m, NM_CLASS) = 0x40000000u;  /* NOTIFY_CLASS, NOTIFY_CODE */
    P16(s->m, NM_CODE) = 0x1234;
    P32(s->m, NM_NREQ) = (u32)nr;
    P32(nr, NR_MSGCOUNT)++;
    c_PutMsg((u8 *)P32(nr, NR_PORT), s->m);
}
void gx_notify_due(u32 now)
{
    static u32 last;
    if (!ws || now - last < EVERY)
        return;
    last = now;
    reap();
    for (struct watch *w = ws; w; w = w->next) {
        struct mark m = look(w);
        int still = same(&m, &w->seen);
        w->seen = m;
        if (same(&m, &w->told)) {
            w->looks = 0;
            if (w->due)
                tell(w);
        } else if (!still)
            w->looks = 1;
        else if (++w->looks > 4 || m.mtime != sys_time())     /* (written this second: another write of it would not show) */
            w->told = m, w->looks = 0, tell(w);
    }
}
/* StartNotify(notify d1) (-888) */
u32 g_StartNotify(u8 *nr)
{
    char p[256];
    u32 fl = nr ? P32(nr, NR_FLAGS) : 0;
    int r = nr && P32(nr, NR_NAME) && ((fl & NRF_SEND_SIGNAL) || ((fl & NRF_SEND_MESSAGE) && P32(nr, NR_PORT))) ?
            gx_path((const char *)P32(nr, NR_NAME), p, sizeof p) : -EINVAL;
    if (r < 0)
        return gx_dos_fail(r);
    u32 n = strlen(p) + 1;
    struct watch *w = (struct watch *)c_AllocVec(sizeof *w + n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!w) {
        g_SetIoErr(103);                /* ERROR_NO_FREE_STORE */
        return 0;
    }
    memcpy(w->path, p, n);
    w->nr = nr, w->told = w->seen = look(w);
    P32(nr, NR_MSGCOUNT) = 0, P32(nr, NR_HANDLER) = (u32)gx_vport;
    w->next = ws, ws = w;
    if ((fl & NRF_NOTIFY_INITIAL) && w->told.ino)
        tell(w);
    return 0xFFFFFFFFu;
}
/* EndNotify(notify d1) (-894): its messages still on the port are taken back */
void g_EndNotify(u8 *nr)
{
    struct watch **l = &ws;
    while (*l && (*l)->nr != nr)
        l = &(*l)->next;
    if (!nr || !*l)
        return;
    struct watch *w = *l;
    *l = w->next;
    c_FreeVec((u32)w);
    reap();
    for (struct sent *s = out; s; s = s->next) {
        if (s->nr != nr)
            continue;
        s->nr = 0;
        struct zlist *q = (struct zlist *)(P32(nr, NR_PORT) + ZO_MsgPort_mp_MsgList);
        for (struct znode *k = q->head; k && k->succ; k = k->succ)
            if ((u8 *)k == s->m) {
                k->pred->succ = k->succ, k->succ->pred = k->pred;
                P8(s->m, ZO_Node_ln_Type) = NT_FREEMSG;
                break;
            }
    }
    reap();
    P32(nr, NR_MSGCOUNT) = 0, P32(nr, NR_HANDLER) = 0;
}
