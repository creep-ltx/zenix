/* SPDX-License-Identifier: GPL-2.0-only */
/* commodities.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 16.5): brokers and
 * commodity objects made, linked, activated and deleted inside the guest, so a program's set-up (MUI's Application:
 * a broker with a hot-key filter, sender and translator) succeeds; nothing is ever delivered to them (input belongs
 * to the desktop, and guests share no broker list: section 3.5). ParseIX and MatchIX work in full on the USA keymap's
 * raw codes (MUI matches its keyboard shortcuts with them: Esc closes a window). Written from the commodities autodoc and the NDK's
 * names and numbers (libraries/commodities.h); never from AmigaOS code. */
#include "zlib.h"

#define CX_BROKER 6
#define CBERR_DUP 2
#define CBERR_VERSION 3
#define NB_VERSION 5
#define NBU_UNIQUE 1
#define NBU_NOTIFY 2
/* an object: our own (programs never look inside one) */
struct cxo { struct cxo *next, *prev, *parent, *kids; u32 type; s32 pri, err; u8 active; char name[24]; };
static struct cxo *brokers;

static void unlink_obj(struct cxo *o)
{
    struct cxo **h = o->parent ? &o->parent->kids : (o->type == CX_BROKER ? &brokers : 0);
    if (o->prev)
        o->prev->next = o->next;
    else if (h && *h == o)
        *h = o->next;
    if (o->next)
        o->next->prev = o->prev;
    o->next = o->prev = o->parent = 0;
}
static void link_obj(struct cxo **h, struct cxo *o, struct cxo *parent)
{
    o->parent = parent, o->prev = 0, o->next = *h;
    if (*h)
        (*h)->prev = o;
    *h = o;
}
static struct cxo *mk(u32 type)
{
    struct cxo *o = (struct cxo *)AllocVec(sizeof *o, MEMF_PUBLIC | MEMF_CLEAR);
    if (o)
        o->type = type;
    return o;
}
u32 c_CreateCxObj(u32 type, u32 a1, u32 a2) { (void)a1, (void)a2; return type >= 1 && type <= 9 ? (u32)mk(type) : 0; }
/* CxBroker(newBroker a0, error d0) (-36): nb_Version 5, nb_Name at 2, nb_Unique at 14; a second broker of the same
 * name with NBU_UNIQUE is refused with CBERR_DUP, as the autodoc says */
u32 c_CxBroker(const u8 *nb, s32 *err)
{
    if (!nb || nb[0] != NB_VERSION) {
        if (err)
            *err = CBERR_VERSION;
        return 0;
    }
    const char *name = (const char *)P32(nb, 2);
    if (P16(nb, 14) & NBU_UNIQUE)
        for (struct cxo *b = brokers; b && name; b = b->next) {
            u32 i = 0;
            while (i < 23 && name[i] && b->name[i] == name[i])
                i++;
            if (i == 23 || (!name[i] && !b->name[i])) {
                if (err)
                    *err = CBERR_DUP;
                return 0;
            }
        }
    struct cxo *o = mk(CX_BROKER);
    if (!o)
        return 0;
    for (u32 i = 0; name && i < 23 && name[i]; i++)
        o->name[i] = name[i];
    link_obj(&brokers, o, 0);
    if (err)
        *err = 0;
    return (u32)o;
}
s32 c_ActivateCxObj(struct cxo *o, s32 on) { if (!o) return 0; s32 was = o->active; o->active = on != 0; return was; }
void c_DeleteCxObj(struct cxo *o) { if (o) { unlink_obj(o); FreeVec(o); } }
void c_DeleteCxObjAll(struct cxo *o)
{
    if (!o)
        return;
    while (o->kids)
        c_DeleteCxObjAll(o->kids);
    c_DeleteCxObj(o);
}
u32 c_CxObjType(struct cxo *o) { return o ? o->type : 0; }
s32 c_CxObjError(struct cxo *o) { return o ? o->err : 0; }
void c_ClearCxObjError(struct cxo *o) { if (o) o->err = 0; }
void c_SetCxObjPri(struct cxo *o, s32 p) { if (o) o->pri = p; }
/* AttachCxObj answers nothing (the autodoc), but Blitz Basic programs take a 0 left in d0 as "it failed" (Viewfonts:
 * "Could not add hotkey"): the head is left there */
u32 c_AttachCxObj(struct cxo *h, struct cxo *o)
{
    if (!o)
        return (u32)h;
    if (!h) {                           /* the autodoc: a NULL head deletes the object */
        c_DeleteCxObjAll(o);
        return 0;
    }
    for (struct cxo *p = h; p; p = p->parent)
        if (p == o)
            return 0;                   /* into itself or its own child: refused (a cycle) */
    unlink_obj(o);
    link_obj(&h->kids, o, h);
    return (u32)h;
}
/* EnqueueCxObj(head a0, co a1) (-90): among the head's children in priority order, highest first, after its equals */
void c_EnqueueCxObj(struct cxo *h, struct cxo *o)
{
    c_AttachCxObj(h, o);                /* (checks, and unlinks it from wherever it was) */
    if (!h || !o || o->parent != h)
        return;
    unlink_obj(o);
    struct cxo *prev = 0, *at = h->kids;
    while (at && at->pri >= o->pri)
        prev = at, at = at->next;
    o->parent = h, o->prev = prev, o->next = at;
    if (at)
        at->prev = o;
    if (prev)
        prev->next = o;
    else
        h->kids = o;
}
void c_InsertCxObj(struct cxo *h, struct cxo *o, struct cxo *pred) { (void)pred; c_AttachCxObj(h, o); }
void c_RemoveCxObj(struct cxo *o) { if (o) unlink_obj(o); }
u32 c_CxZero(void) { return 0; }

/* ---- input expressions (libraries/commodities.h's IX: version 0, class 1, code 2, code mask 4, qualifier 6, qualifier
 * mask 8, synonyms 10; the masks are the bits that count; the RKRM Libraries' description syntax: [class] {[-]qualifier}
 * [-upstroke] key) ---- */
#define IX_VERSION 2
#define IECLASS_RAWKEY 1
#define IECLASS_RAWMOUSE 2
#define IX_NORMALQUALS 0x7FFF
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int word_is(const char *w, u32 n, const char *s)
{
    u32 i = 0;
    while (i < n && s[i] && lower(w[i]) == s[i])
        i++;
    return i == n && !s[i];
}
static const struct { const char *name; u16 bits, same; } quals[] = {
    { "lshift", 1, 0 }, { "rshift", 2, 0 }, { "shift", 1, 1 }, { "capslock", 4, 0 }, { "caps", 4, 2 },
    { "control", 8, 0 }, { "ctrl", 8, 0 }, { "lalt", 0x10, 0 }, { "ralt", 0x20, 0 }, { "alt", 0x10, 4 },
    { "lcommand", 0x40, 0 }, { "rcommand", 0x80, 0 }, { "numericpad", 0x100, 0 }, { "numpad", 0x100, 0 },
    { "repeat", 0x200, 0 }, { "midbutton", 0x1000, 0 }, { "mbutton", 0x1000, 0 }, { "rbutton", 0x2000, 0 },
    { "leftbutton", 0x4000, 0 }, { "lbutton", 0x4000, 0 }, { "relativemouse", 0x8000, 0 } };
static const struct { const char *name; u8 code; } keys[] = {
    { "space", 0x40 }, { "backspace", 0x41 }, { "tab", 0x42 }, { "enter", 0x43 }, { "return", 0x44 }, { "esc", 0x45 },
    { "escape", 0x45 }, { "del", 0x46 }, { "delete", 0x46 }, { "up", 0x4C }, { "cursor_up", 0x4C }, { "down", 0x4D },
    { "cursor_down", 0x4D }, { "right", 0x4E }, { "cursor_right", 0x4E }, { "left", 0x4F }, { "cursor_left", 0x4F },
    { "help", 0x5F }, { "comma", 0x38 }, { "f1", 0x50 }, { "f2", 0x51 }, { "f3", 0x52 }, { "f4", 0x53 },
    { "f5", 0x54 }, { "f6", 0x55 }, { "f7", 0x56 }, { "f8", 0x57 }, { "f9", 0x58 }, { "f10", 0x59 },
    { "f11", 0x4B }, { "f12", 0x6F } };
/* the USA keymap's raw codes 0x00-0x3A for a character (the console's own table, inverted) */
static const char usa[] = "`1234567890-=\\\0\0qwertyuiop[]\0\0\0\0asdfghjkl;'\0\0\0\0\0\0zxcvbnm,./";
s32 c_ParseIX(const char *d, u8 *ix)
{
    if (!d)
        return -2;
    if (!ix)
        return -1;
    u8 cls = IECLASS_RAWKEY;
    u16 code = 0, cmask = 0xFFFF, qual = 0, qmask = IX_NORMALQUALS, same = 0;
    int have = 0, up = 0;
    while (*d) {
        while (*d == ' ' || *d == '\t')
            d++;
        if (!*d)
            break;
        int neg = *d == '-';
        if (neg)
            d++;
        const char *w = d;
        while (*d && *d != ' ' && *d != '\t')
            d++;
        u32 n = (u32)(d - w), k;
        if (have)
            return -1;                  /* tokens after the key */
        if (word_is(w, n, "rawkey")) { cls = IECLASS_RAWKEY; continue; }
        if (word_is(w, n, "rawmouse")) { cls = IECLASS_RAWMOUSE; continue; }
        if (word_is(w, n, "upstroke")) { up = !neg; if (neg) cmask &= ~0x80; else cmask |= 0x80; continue; }
        for (k = 0; k < sizeof quals / sizeof quals[0]; k++)
            if (word_is(w, n, quals[k].name))
                break;
        if (k < sizeof quals / sizeof quals[0]) {
            u16 b = quals[k].bits;
            if (quals[k].same == 1) b = 3;          /* shift: either */
            if (quals[k].same == 4) b = 0x30;       /* alt: either */
            if (quals[k].same == 2) b = 7;          /* caps: shift or caps lock */
            if (neg)
                qmask &= ~b;
            else
                qual |= quals[k].bits, same |= quals[k].same;
            continue;
        }
        if (neg)
            return -1;
        for (k = 0; k < sizeof keys / sizeof keys[0]; k++)
            if (word_is(w, n, keys[k].name))
                break;
        if (k < sizeof keys / sizeof keys[0])
            code = keys[k].code;
        else if (n == 1) {              /* one character: its key on the USA keymap */
            int c = lower(w[0]), i;
            for (i = 0; i < (int)sizeof usa - 1 && usa[i] != c; i++)
                ;
            if (i >= (int)sizeof usa - 1)
                return -1;
            code = (u16)i;
            if (w[0] >= 'A' && w[0] <= 'Z')
                qual |= 1, same |= 1;
        } else
            return -1;
        have = 1;
    }
    if (!have && cls == IECLASS_RAWKEY)
        cmask = 0;                      /* qualifiers only: any key */
    ix[0] = IX_VERSION, ix[1] = cls;
    P16(ix, 2) = (u16)(code | (up ? 0x80 : 0)), P16(ix, 4) = cmask;
    P16(ix, 6) = qual, P16(ix, 8) = qmask, P16(ix, 10) = same;
    return 0;
}
/* MatchIX(event a0, ix a1) (-204): the class equal, the code's counted bits equal, the qualifier's counted bits equal
 * with the synonyms (either shift, either alt, shift or caps lock) taken as one */
u32 c_MatchIX(const u8 *ie, const u8 *ix)
{
    if (!ie || !ix || ie[4] != ix[1] || !ix[1])
        return 0;
    if ((P16(ie, 6) ^ P16(ix, 2)) & P16(ix, 4))
        return 0;
    u16 q = P16(ie, 8), want = P16(ix, 6), same = P16(ix, 10), m = P16(ix, 8);
    if ((same & 1) && (q & 3))
        q = (u16)((q & ~3) | (want & 3));
    if ((same & 2) && (q & 7))
        q = (u16)((q & ~7) | (want & 7));
    if ((same & 4) && (q & 0x30))
        q = (u16)((q & ~0x30) | (want & 0x30));
    return ((q ^ want) & m) == 0;
}
