/* SPDX-License-Identifier: GPL-2.0-only */
/* rexxsyslib.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 17.6): argstrings
 * and RexxMsgs made, filled, cleared and freed as the rexxsyslib autodoc describes, so a program's ARexx port (MUI's
 * Application makes one) sets up; there is no ARexx interpreter in guest mode (no RexxMast: nobody sends to the port).
 * Written from the rexxsyslib autodoc and the NDK's names and numbers (rexx/storage.h, rexx/rxslib.h); never from
 * AmigaOS code. */
#include "zlib.h"

#define RM_SIZE 128                     /* struct RexxMsg */
#define RM_LibBase 24
#define RM_Args 40
#define RM_CommAddr 108
#define RM_FileExt 112
#define NT_MESSAGE 5
static const char rexx[] = "REXX";

/* CreateArgstring(string a0, length d0) (-126): a RexxArg (ra_Size, ra_Length, ra_Flags, ra_Hash, then the bytes and a
 * 0) and a pointer to its bytes; the length is at -4 (a word), the size at -8 */
u32 c_CreateArgstring(const u8 *s, u32 n)
{
    if (n > 65535)
        return 0;
    u32 size = (8 + n + 1 + 7) & ~7u;
    u8 *ra = (u8 *)AllocVec(size < 16 ? 16 : size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!ra)
        return 0;
    P32(ra, 0) = size < 16 ? 16 : size;
    P16(ra, 4) = (u16)n;
    u8 h = 0;
    for (u32 i = 0; i < n; i++)
        h += ra[8 + i] = s ? s[i] : 0;
    ra[7] = h;
    return (u32)(ra + 8);
}
void c_DeleteArgstring(u8 *a) { if (a) FreeVec(a - 8); }
u32 c_LengthArgstring(u8 *a) { return a ? P16(a, -4) : 0; }

/* CreateRexxMsg(port a0, extension a1, host d0) (-144): a cleared RexxMsg replying to port */
u32 c_CreateRexxMsg(u8 *port, const char *ext, const char *host)
{
    u8 *m = (u8 *)AllocVec(RM_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return 0;
    P8(m, 8) = NT_MESSAGE;
    P32(m, 14) = (u32)port;             /* mn_ReplyPort */
    P16(m, 18) = RM_SIZE;
    P32(m, RM_LibBase) = (u32)zl_base;
    P32(m, RM_FileExt) = (u32)ext;
    P32(m, RM_CommAddr) = (u32)host;
    return (u32)m;
}
void c_DeleteRexxMsg(u8 *m) { if (m) FreeVec(m); }
/* ClearRexxMsg(msg a0, count d0) (-156): the first count arguments' argstrings freed */
void c_ClearRexxMsg(u8 *m, u32 n)
{
    for (u32 i = 0; m && i < n && i < 16; i++) {
        c_DeleteArgstring((u8 *)P32(m, RM_Args + 4 * i));
        P32(m, RM_Args + 4 * i) = 0;
    }
}
/* FillRexxMsg(msg a0, count d0, mask d1) (-162): each of the first count arguments made an argstring: a string, or (its
 * bit in mask set) a number as decimal; on a failure the ones made are freed and the old values put back: FALSE */
u32 c_FillRexxMsg(u8 *m, u32 n, u32 mask)
{
    u32 old[16];
    if (!m || n > 16)
        return 0;
    for (u32 i = 0; i < n; i++)
        old[i] = P32(m, RM_Args + 4 * i);
    for (u32 i = 0; i < n; i++) {
        u32 v = old[i], a;
        if (mask & (1u << i)) {
            char b[12], *p = b + 11;
            s32 x = (s32)v;
            u32 u = x < 0 ? -(u32)x : (u32)x;
            *p = 0;
            do *--p = (char)('0' + u % 10); while (u /= 10);
            if (x < 0)
                *--p = '-';
            a = c_CreateArgstring((const u8 *)p, zl_strlen(p));
        } else
            a = v ? c_CreateArgstring((const u8 *)v, zl_strlen((const char *)v)) : 0;
        if (v && !a) {
            for (u32 k = 0; k < i; k++)
                if (old[k])
                    c_DeleteArgstring((u8 *)P32(m, RM_Args + 4 * k));
            for (u32 k = 0; k < n; k++)
                P32(m, RM_Args + 4 * k) = old[k];
            return 0;
        }
        P32(m, RM_Args + 4 * i) = a;
    }
    return 1;
}
/* IsRexxMsg(msg a0) (-168): a message from ARexx carries the name "REXX" in its node (a host's own CreateRexxMsg
 * does not); none comes in guest mode */
u32 c_IsRexxMsg(u8 *m)
{
    const char *n = m ? (const char *)P32(m, 10) : 0;
    for (u32 i = 0; n && i < 5; i++)
        if (n[i] != rexx[i])
            return 0;
    return n != 0;
}
/* InitPort(port a0, name a1) (-228): a MsgPort made in the program's own memory: its fields set, the task's, a signal
 * allocated (the answer, -1 when there is none); not on the public list (the program's AddPort does that).
 * FreePort(port a0) (-234): the signal given back. (rexx/rxslib.i names both; DesignWorks makes its port so.) */
u32 c_RxInitPort(u8 *p, const char *name)
{
    u32 r[14] = { [D(0)] = 0xFFFFFFFFu }, t[14] = { [A(1)] = 0 };
    if (!p)
        return 0xFFFFFFFFu;
    u32 sig = zl_call(zl_sys, -330, r) & 0xFF;          /* AllocSignal */
    for (u32 i = 0; i < 34; i++)
        p[i] = 0;
    P8(p, 8) = 4;                       /* NT_MSGPORT */
    P32(p, 10) = (u32)name;
    P8(p, 14) = sig == 0xFF ? 2 : 0;    /* PA_IGNORE, PA_SIGNAL */
    P8(p, 15) = (u8)sig;
    P32(p, 16) = zl_call(zl_sys, -294, t);              /* FindTask(0) */
    P32(p, 20) = (u32)(p + 24), P32(p, 28) = (u32)(p + 20), P8(p, 32) = 5;      /* its list, empty; NT_MESSAGE */
    return sig == 0xFF ? 0xFFFFFFFFu : sig;
}
void c_RxFreePort(u8 *p)
{
    if (!p || P8(p, 15) == 0xFF)
        return;
    u32 r[14] = { [D(0)] = P8(p, 15) };
    zl_call(zl_sys, -336, r);           /* FreeSignal */
    P8(p, 14) = 2, P8(p, 15) = 0xFF;
}
u32 c_RxLock(u32 res) { (void)res; return 1; }

/* The base's own fields (struct RxsLib, rexx/rxslib.h): programs walk its lists between LockRexxBase and UnlockRexxBase
 * (ClipEdit the clips); all empty here, as there is no RexxMast. */
void c_RxSetup(void)
{
    u8 *b = (u8 *)zl_base;
    static const u8 lists[] = { 168, 184, 200, 216, 232 };      /* tasks, libraries, clips, messages, programs */
    P32(b, 36) = (u32)zl_sys, P32(b, 40) = (u32)zl_dos;
    for (u32 i = 0; i < sizeof lists; i++) {
        u8 *l = b + lists[i];
        P32(l, 0) = (u32)(l + 4), P32(l, 4) = 0, P32(l, 8) = (u32)l;
    }
    u8 *p = b + 128;                    /* rl_RexxPort: not public, nobody waits at it */
    P8(p, 8) = 4, P8(p, 14) = 2;        /* NT_MSGPORT, PA_IGNORE */
    P32(p, 20) = (u32)(p + 24), P32(p, 28) = (u32)(p + 20), P8(p, 32) = 5;
}
