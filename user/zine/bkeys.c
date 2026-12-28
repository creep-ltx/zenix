/* SPDX-License-Identifier: GPL-2.0-only */
/* console.device's RawKeyConvert and keymap.library's MapRawKey and MapANSI on the USA keymap (the ROM's default)
 * (docs/d29-zine.md 16.17; D57 14.5: shared by the take-over blob and the guest runtime, moved unchanged out of
 * binput.c). The guest first asks the desktop's own mapping of the key it last saw (gx_key_seen: the Swedish keys come
 * out right). Written from the RKRM (Devices, "Console Device"; Libraries, "Keymap Library") and the NDK 3.2's
 * names and numbers; never from AmigaOS code. */
#ifdef ZINE_BLOB
#include "blob.h"
#else
#include "guest.h"
#endif
#define IECLASS_RAWKEY 1
#define IECODE_UP 0x80
#define IEQ_SHIFT 0x0003
#define IEQ_CAPS 0x0004
#define IEQ_CONTROL 0x0008
struct ie { u32 next; u8 cls, sub; u16 code, qual; s16 x, y; u32 secs, micros; };

/* ---- the USA keymap (the ROM's default): raw codes 0x00-0x3F plain and shifted, then 0x40-0x5F ---- */
static const char klo[64] __attribute__((nonstring)) = "`1234567890-=\\\0000qwertyuiop[]\000123asdfghjkl;'\000\000456\000zxcvbnm,./\000.789";
static const char khi[64] __attribute__((nonstring)) = "~!@#$%^&*()_+|\0000QWERTYUIOP{}\000123ASDFGHJKL:\"\000\000456\000ZXCVBNM<>?\000.789";
static const char k40[32] __attribute__((nonstring)) = " \b\t\r\r\033\177\000\000\000-\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000()/*+\000";

/* a key-down as the console gives it: its characters into b (at most 4), how many */
u32 zk_convert(u16 code, u16 q, u8 *b)
{
    if (code & IECODE_UP)
        return 0;
    if (code < 0x40) {
        char c = q & IEQ_SHIFT ? khi[code] : klo[code];
        if (!c)
            return 0;
        if ((q & IEQ_CAPS) && c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if ((q & IEQ_CONTROL) && ((c >= '@' && c <= '_') || (c >= 'a' && c <= 'z')))
            c = (char)(c & 0x1F);
        b[0] = (u8)c;
        return 1;
    }
    if (code < 0x60 && k40[code - 0x40]) {
        b[0] = (u8)k40[code - 0x40];
        return 1;
    }
    u32 n = 0;
    b[n++] = 0x9B;                      /* CSI */
    if (code >= 0x4C && code <= 0x4F) {     /* the cursor keys: A B C D, shifted T S and " A", " @" */
        static const char pl[] = "ABCD", sh[] = "TS A @";
        if (!(q & IEQ_SHIFT))
            b[n++] = (u8)pl[code - 0x4C];
        else if (code < 0x4E)
            b[n++] = (u8)sh[code - 0x4C];
        else
            b[n++] = ' ', b[n++] = (u8)sh[2 + 2 * (code - 0x4E) + 1];
        return n;
    }
    if (code >= 0x50 && code <= 0x59) {     /* F1-F10: "0~".."9~", shifted "10~".."19~" */
        if (q & IEQ_SHIFT)
            b[n++] = '1';
        b[n++] = (u8)('0' + code - 0x50);
        b[n++] = '~';
        return n;
    }
    if (code == 0x5F) {                 /* Help */
        b[n++] = '?', b[n++] = '~';
        return n;
    }
    return 0;
}

/* RawKeyConvert (console.device -48) and keymap.library's MapRawKey (-42): one IECLASS_RAWKEY event into its
 * characters; the keymap argument is not looked at (ZINE has the USA one only). The count, -1 when it does not fit. */
s32 c_RawKeyConvert(const struct ie *e, u8 *buf, s32 len)
{
    if (!e || !buf || !c_TypeOfMem((u32)e) || e->cls != IECLASS_RAWKEY)
        return 0;
    u8 b[4];
#ifdef ZINE_BLOB
    u32 n = zk_convert(e->code, e->qual, b);
#else
    u32 n = (e->code & IECODE_UP) ? 0 : gx_key_seen(e->code, e->qual, b);
    if (!n && !(e->code & IECODE_UP))
        n = zk_convert(e->code, e->qual, b);
#endif
    if ((s32)n > len)
        return -1;
    for (u32 i = 0; i < n; i++)
        buf[i] = b[i];
    return (s32)n;
}

/* keymap.library MapANSI (-48): characters back to raw key codes (code and qualifier byte pairs) */
s32 c_MapANSI(const u8 *s, s32 n, u8 *buf, s32 len)
{
    s32 k = 0;
    for (s32 i = 0; s && buf && i < n; i++) {
        s32 code = -1, q = 0;
        for (int c = 0; c < 64 && code < 0; c++)
            if (klo[c] && (u8)klo[c] == s[i])
                code = c;
            else if (khi[c] && (u8)khi[c] == s[i])
                code = c, q = 1;
        for (int c = 0; c < 32 && code < 0; c++)
            if (k40[c] && (u8)k40[c] == s[i])
                code = 0x40 + c;
        if (code < 0)
            return 0;                   /* not on the keymap */
        if (k + 2 > len)
            return -1;
        buf[k++] = (u8)code;
        buf[k++] = (u8)q;
    }
    return k / 2;
}


#ifndef ZINE_BLOB
/* AskKeyMapDefault (keymap.library -36): the USA keymap above as a struct KeyMap (NDK devices/keymap.h; the RKRM's
 * "Keymap Library": a type byte and a long a key, bit arrays for Caps Lock and repeat, strings by their offset from
 * the key's own descriptor), made when first asked for (d57 23.15: KeyShow draws it). 0 without memory. */
#define KCF_SHIFT 0x01
#define KCF_CONTROL 0x04
#define KC_VANILLA 0x07
#define KCF_STRING 0x40
#define KCF_NOP 0x80
struct kmap {
    u32 km[8];                          /* low types, low map, low caps, low repeat, then the high ones */
    u32 map[120];
    u8 type[120], caps[15], rep[15];
    u8 str[24][12];                     /* a string key: its descriptor's (length, offset) pairs, the characters */
};
u32 gx_keymap(void)
{
    static struct kmap *k;
    /* the keys that do not repeat: Tab's neighbours Esc, Return, the qualifiers, Help, as AmigaOS 3.2.1 has them */
    static const u8 rep[15] = { 0xFF, 0xBF, 0xFF, 0xEF, 0xFF, 0xEF, 0xFF, 0xF7, 0x47, 0xFF, 0xFF, 0x7F, 0, 0, 0 };
    if (k)
        return (u32)k;
    if (!(k = (struct kmap *)gx_alloc(sizeof *k, MEMF_PUBLIC | MEMF_CLEAR)))
        return 0;
    u32 ns = 0;
    for (u32 c = 0; c < 120; c++) {
        k->type[c] = KCF_NOP;
        if (c < 15)
            k->rep[c] = rep[c];
        if (c < 64 && klo[c]) {
            u8 l = (u8)klo[c], h = (u8)khi[c];
            u32 v = (u32)h << 8 | l;
            if (l >= 'a' && l <= 'z')
                k->caps[c >> 3] |= (u8)(1 << (c & 7));
            k->type[c] = l == h ? 0 : h >= '@' && h <= '_' ? KC_VANILLA : KCF_SHIFT;    /* (Ctrl: 0x40-0x5F) */
            k->map[c] = k->type[c] == KC_VANILLA ? v << 16 | v : l == h ? l : v;    /* (Alt gives no character of its own) */
        } else if (c == 0x44) {
            k->type[c] = KCF_CONTROL, k->map[c] = 0x0A0D;       /* Return, Ctrl: a line feed */
        } else if (c >= 0x40 && c < 0x60 && c != 0x42 && k40[c - 0x40]) {
            k->type[c] = 0, k->map[c] = (u8)k40[c - 0x40];
        } else if (c == 0x42 || (c >= 0x4C && c < 0x60)) {
            u8 *s = k->str[ns++], a[4], b[4];
            u32 na = zk_convert((u16)c, 0, a), nb = zk_convert((u16)c, IEQ_SHIFT, b);
            if (c == 0x42)
                b[0] = 0x9B, b[1] = 'Z', nb = 2;                /* Shift-Tab */
            s[0] = (u8)na, s[1] = 4, s[2] = (u8)nb, s[3] = (u8)(4 + na);
            for (u32 i = 0; i < na; i++) s[4 + i] = a[i];
            for (u32 i = 0; i < nb; i++) s[4 + na + i] = b[i];
            k->type[c] = c == 0x5F ? KCF_STRING : KCF_STRING | KCF_SHIFT;
            k->map[c] = (u32)s;
        }
    }
    for (u32 i = 0; i < 2; i++) {
        k->km[i * 4] = (u32)(k->type + 64 * i), k->km[i * 4 + 1] = (u32)(k->map + 64 * i);
        k->km[i * 4 + 2] = (u32)(k->caps + 8 * i), k->km[i * 4 + 3] = (u32)(k->rep + 8 * i);
    }
    return (u32)k;
}
#endif
