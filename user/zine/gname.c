/* SPDX-License-Identifier: GPL-2.0-only */
/* utility.library's named objects (V39) and the calls AmigaOS 3.2 added (V47: VSNPrintf, Strncpy, Strncat; the 64-bit
 * divides are in gstub.S), for the guest runtime only (DESIGN D57, docs/d57-zine-guest.md 23.1). Written from the
 * utility autodoc and the NDK's names and numbers (utility/name.h); never from AmigaOS code. */
#include "guest.h"

u32 c_Stricmp(const u8 *a, const u8 *b);        /* butil.c */

#define ANO_NameSpace 4000
#define ANO_UserSpace 4001
#define ANO_Priority  4002
#define ANO_Flags     4003
#define NSF_NODUPS    1
#define NSF_CASE      2

struct space { struct zlist list; u32 flags; };
struct nobj {                           /* what a program holds is the address of `user` (struct NamedObject) */
    u32 user;                           /* no_Object */
    struct znode node;                  /* in its name space, by priority; its name is the copy after the structure */
    struct space *in;                   /* the name space it is in, or 0 */
    u8 *msg;                            /* RemNamedObject's message, replied at the last release */
    s32 uses;
    struct space *own;                  /* its own name space (ANO_NameSpace), or 0 */
};
#define NODE(n) ((struct nobj *)((u8 *)(n) - __builtin_offsetof(struct nobj, node)))
static struct space root;

static void new_list(struct zlist *l)
{
    l->head = (struct znode *)&l->tail, l->tail = 0, l->tailpred = (struct znode *)&l->head;
}
static struct space *space_of(struct nobj *o)
{
    if (!root.list.head)
        new_list(&root.list);
    return o ? o->own : &root;
}
static int same(const struct space *s, const char *a, const char *b)
{
    return s->flags & NSF_CASE ? !strcmp(a, b) : !c_Stricmp((const u8 *)a, (const u8 *)b);
}
static struct nobj *look(struct space *s, const char *name, struct znode *n)
{
    for (; n && n->succ; n = n->succ)
        if (!name || same(s, n->name, name))
            return NODE(n);
    return 0;
}
/* the object leaves its name space; the message (or 0) is answered with it */
static void leave(struct nobj *o)
{
    u8 *m = o->msg;
    c_Remove(&o->node);
    o->in = 0, o->msg = 0;
    if (m) {
        P32(m, ZO_Node_ln_Name) = (u32)o;
        c_ReplyMsg(m);
    }
}

u32 g_AllocNamedObjectA(const char *name, zu32 *tags)
{
    if (!name)
        return 0;
    u32 user = c_GetTagData(ANO_UserSpace, 0, tags), sp = c_GetTagData(ANO_NameSpace, 0, tags);
    u32 at = (sizeof(struct nobj) + (sp ? sizeof(struct space) : 0) + 3) & ~3u, n = strlen(name) + 1;
    if (user > 0x7FFFFF00u - at - n)
        return 0;
    struct nobj *o = (struct nobj *)c_AllocVec(at + ((user + 3) & ~3u) + n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!o)
        return 0;
    if (sp) {
        o->own = (struct space *)(o + 1);
        new_list(&o->own->list);
        o->own->flags = c_GetTagData(ANO_Flags, 0, tags);
    }
    o->user = user ? (u32)o + at : 0;
    o->node.name = (char *)o + at + ((user + 3) & ~3u);
    memcpy(o->node.name, name, n);
    o->node.pri = (s8)c_GetTagData(ANO_Priority, 0, tags);
    o->uses = 1;
    return (u32)o;
}
void g_FreeNamedObject(struct nobj *o) { if (o) c_FreeVec((u32)o); }
u32 g_NamedObjectName(struct nobj *o) { return o ? (u32)o->node.name : 0; }

u32 g_AddNamedObject(struct nobj *ns, struct nobj *o)
{
    struct space *s = space_of(ns);
    if (!o || !s || o->in || (s->flags & NSF_NODUPS && look(s, o->node.name, s->list.head)))
        return 0;
    c_Enqueue(&s->list, &o->node);
    o->in = s;
    return 1;
}
u32 g_FindNamedObject(struct nobj *ns, const char *name, struct nobj *last)
{
    struct space *s = space_of(ns);
    if (!s || (last && last->in != s))
        return 0;
    struct nobj *o = look(s, name, last ? last->node.succ : s->list.head);
    if (o)
        o->uses++;
    return (u32)o;
}
void g_ReleaseNamedObject(struct nobj *o)
{
    if (o && --o->uses <= 0 && o->msg)
        leave(o);
}
u32 g_AttemptRemNamedObject(struct nobj *o)
{
    if (!o || !o->in || o->msg || o->uses > 1)      /* (the caller's own use is one) */
        return 0;
    leave(o);
    return 1;
}
void g_RemNamedObject(struct nobj *o, u8 *msg)
{
    if (!o || !msg)
        return;
    if (!o->in || o->msg) {             /* another one removed it, or is about to */
        P32(msg, ZO_Node_ln_Name) = 0;
        c_ReplyMsg(msg);
    } else
        o->msg = msg;
    g_ReleaseNamedObject(o);
}

/* VSNPrintf(buffer a0, size d0, format a1, data a2) (-312): the length it needs, the 0 counted */
struct sn { u8 *b; u32 n, at; };
static void sn_put(void *u, zu32 c)
{
    struct sn *s = u;
    if (s->b && s->at + 1 < s->n)
        s->b[s->at] = (u8)c;
    s->at++;
}
u32 g_VSNPrintf(u8 *buf, u32 size, const char *fmt, const u8 *data)
{
    struct sn s = { buf, size, 0 };
    zl_fmt(fmt, data, sn_put, &s);
    if (buf && size)
        buf[s.at < size ? s.at : size - 1] = 0;
    return s.at + 1;
}
/* Strncpy, Strncat(dst a1, src a0, size d0) (-438, -444): the end's address, or 0 when it was cut (or no buffer) */
u32 g_Strncpy(u8 *d, const u8 *s, u32 n)
{
    if (!d || !n)
        return 0;
    for (; s && *s; d++, s++) {
        if (!--n) {
            *d = 0;
            return 0;
        }
        *d = *s;
    }
    *d = 0;
    return (u32)d;
}
u32 g_Strncat(u8 *d, const u8 *s, u32 n)
{
    if (!d)
        return 0;
    while (n && *d)
        d++, n--;
    return g_Strncpy(d, s, n);
}
