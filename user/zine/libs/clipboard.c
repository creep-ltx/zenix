/* SPDX-License-Identifier: GPL-2.0-only */
/* clipboard.device for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 17.6): units 0-255,
 * each the file CLIPS:N as AmigaOS keeps them (CLIPS: is T:'s Clipboards folder, shared by the user's guests, gone at
 * the restart as RAM: is). A write sequence (CMD_WRITE from io_Offset 0 and io_ClipID 0, then at any offsets) builds
 * the clip in memory and CMD_UPDATE stores it; a read sequence (CMD_READ from offset 0, ClipID 0) takes a copy of
 * the file and ends when a read gets nothing. CBD_POST is answered at once (the data is written by the poster at
 * once too: no deferred satisfy messages), CBD_CURRENTREADID/WRITEID give the ids, CBD_CHANGEHOOK keeps a hook called
 * after each update. Written from the clipboard.device autodoc, the RKRM Devices ("Clipboard Device") and the NDK's
 * names and numbers (devices/clipboard.h); never from AmigaOS code. */
#include "zlib.h"

#define CMD_READ 2
#define CMD_WRITE 3
#define CMD_UPDATE 4
#define CBD_POST 9
#define CBD_CURRENTREADID 10
#define CBD_CURRENTWRITEID 11
#define CBD_CHANGEHOOK 12
#define IOERR_NOCMD (-3)
#define IOERR_BADLENGTH (-4)
#define IOERR_BADADDRESS (-5)
#define CBERR_OBSOLETEID 1
#define IOF_QUICK 1
/* struct IOClipReq */
#define IO_Unit 24
#define IO_Command 28
#define IO_Flags 30
#define IO_Error 31
#define IO_Actual 32
#define IO_Length 36
#define IO_Data 40
#define IO_Offset 44
#define IO_ClipID 48
#define MAXCLIP (1u << 20)              /* a clip of at most 1 MB (limits.md) */
#define NUNIT 4                         /* units with a sequence going on at once */
#define NHOOK 4

struct unit { u32 n; u8 *wbuf; u32 wsize, wcap; u8 *rbuf; u32 rsize; u8 used; };
static struct unit units[NUNIT];
static s32 clipid;                      /* the last id given (a write's, then the one stored) */
static u8 *hooks[NHOOK];
u32 cb_hookcall(u8 *hook, u8 *obj, const u32 *msg);

static struct unit *unit_of(u32 n)
{
    struct unit *f = 0;
    for (int i = 0; i < NUNIT; i++) {
        if (units[i].used && units[i].n == n)
            return &units[i];
        if (!units[i].used && !f)
            f = &units[i];
    }
    if (f) {
        f->used = 1, f->n = n, f->wbuf = f->rbuf = 0, f->wsize = f->wcap = f->rsize = 0;
    }
    return f;
}
static void name_of(u32 n, char *b)
{
    const char *p = "CLIPS:";
    int i = 0;
    while (*p)
        b[i++] = *p++;
    if (n >= 100)
        b[i++] = (char)('0' + n / 100);
    if (n >= 10)
        b[i++] = (char)('0' + n / 10 % 10);
    b[i++] = (char)('0' + n % 10);
    b[i] = 0;
}
static void done(u8 *io)
{
    if (!(P8(io, IO_Flags) & IOF_QUICK)) {
        u32 r[14] = { [A(1)] = (u32)io };
        zl_call(zl_sys, -378, r);       /* ReplyMsg */
    }
}

static s32 cmd_write(struct unit *u, u8 *io)
{
    u32 off = P32(io, IO_Offset), n = P32(io, IO_Length);
    const u8 *src = (const u8 *)P32(io, IO_Data);
    if (off == 0 && P32(io, IO_ClipID) == 0) {  /* a new write: a new id */
        u->wsize = 0;
        P32(io, IO_ClipID) = (u32)++clipid;
    }
    if (n > MAXCLIP || off > MAXCLIP - n)
        return IOERR_BADLENGTH;
    if (off + n > u->wcap) {
        u32 cap = (off + n + 4095) & ~4095u;
        u8 *b = (u8 *)AllocVec(cap, MEMF_PUBLIC | MEMF_CLEAR);
        if (!b)
            return IOERR_BADLENGTH;
        if (u->wbuf) {
            zl_copy(b, u->wbuf, u->wsize);
            FreeVec(u->wbuf);
        }
        u->wbuf = b, u->wcap = cap;
    }
    if (src)
        zl_copy(u->wbuf + off, src, n);
    if (off + n > u->wsize)
        u->wsize = off + n;
    P32(io, IO_Actual) = n;
    P32(io, IO_Offset) = off + n;
    return 0;
}
static s32 cmd_update(struct unit *u, u8 *io)
{
    char name[16];
    name_of(u->n, name);
    u32 fh = Open(name, MODE_NEWFILE);
    if (!fh)
        return IOERR_BADADDRESS;
    s32 ok = !u->wsize || Write(fh, u->wbuf, (s32)u->wsize) == (s32)u->wsize;
    Close(fh);
    if (u->wbuf)
        FreeVec(u->wbuf);
    u->wbuf = 0, u->wsize = u->wcap = 0;
    if (!ok)
        return IOERR_BADADDRESS;
    u32 m[3] = { 0, CMD_UPDATE, (u32)clipid };     /* struct ClipHookMsg: chm_Type, chm_ChangeCmd, chm_ClipID */
    for (int i = 0; i < NHOOK; i++)
        if (hooks[i])
            cb_hookcall(hooks[i], io, m);
    P32(io, IO_ClipID) = (u32)clipid;
    return 0;
}
static s32 cmd_read(struct unit *u, u8 *io)
{
    u32 off = P32(io, IO_Offset), n = P32(io, IO_Length);
    u8 *dst = (u8 *)P32(io, IO_Data);
    if (off == 0 && P32(io, IO_ClipID) == 0) {  /* a new read: a copy of the clip as it is now */
        char name[16];
        name_of(u->n, name);
        if (u->rbuf)
            FreeVec(u->rbuf);
        u->rbuf = 0, u->rsize = 0;
        u32 fh = Open(name, MODE_OLDFILE);
        if (fh) {
            s32 sz = Seek(fh, 0, OFFSET_END);
            sz = Seek(fh, 0, OFFSET_BEGINNING);
            if (sz > 0 && (u32)sz <= MAXCLIP && (u->rbuf = (u8 *)AllocVec((u32)sz, MEMF_PUBLIC)) &&
                Read(fh, u->rbuf, sz) == sz)
                u->rsize = (u32)sz;
            Close(fh);
        }
        P32(io, IO_ClipID) = (u32)(clipid ? clipid : 1);
    }
    u32 got = off < u->rsize ? u->rsize - off : 0;
    got = got < n ? got : n;
    if (dst && got)
        zl_copy(dst, u->rbuf + off, got);
    else if (dst && n && off >= u->rsize)
        dst[0] = 0;
    P32(io, IO_Actual) = got;
    P32(io, IO_Offset) = off + got;
    if (!got && u->rbuf) {              /* read past the end: the sequence is over */
        FreeVec(u->rbuf);
        u->rbuf = 0, u->rsize = 0;
    }
    return 0;
}

void c_CbBeginIO(u8 *io)
{
    u32 n = P32(io, IO_Unit);
    struct unit *u = n <= 255 ? unit_of(n) : 0;
    s32 e = 0;
    P8(io, IO_Error) = 0;
    if (!u)
        e = IOERR_BADADDRESS;
    else
        switch (P16(io, IO_Command)) {
        case CMD_WRITE: e = cmd_write(u, io); break;
        case CMD_UPDATE: e = cmd_update(u, io); break;
        case CMD_READ: e = cmd_read(u, io); break;
        case CBD_POST: P32(io, IO_ClipID) = (u32)++clipid; break;
        case CBD_CURRENTREADID:
        case CBD_CURRENTWRITEID: P32(io, IO_ClipID) = (u32)clipid; break;
        case CBD_CHANGEHOOK: {
            u8 *h = (u8 *)P32(io, IO_Data);
            int k;
            for (k = 0; k < NHOOK && hooks[k] != h; k++)
                ;
            if (P32(io, IO_Length) && k == NHOOK) {
                for (k = 0; k < NHOOK && hooks[k]; k++)
                    ;
                if (k < NHOOK)
                    hooks[k] = h;
                else
                    e = IOERR_BADLENGTH;
            } else if (!P32(io, IO_Length) && k < NHOOK)
                hooks[k] = 0;
            break;
        }
        default: e = IOERR_NOCMD;
        }
    P8(io, IO_Error) = (u8)e;
    done(io);
}
u32 c_CbAbortIO(u8 *io) { (void)io; return 0; }     /* every request ends at once: nothing to abort */
