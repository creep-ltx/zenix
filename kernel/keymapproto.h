/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* DESIGN D70 stage 12 (docs/d70-zenith.md 28.2; frozen, docs/frozen-interfaces.md): SYS_console op 17 CON_KEYMAP, the
 * keyboard's keymap and its key repeat. No descriptor: the keymap is every console's and the desktop's (the keyboard's
 * own, as AmigaOS's input preferences). a2 a struct ukeymap in the caller's memory, a3 the request:
 *   KMAP_GET 0   any process: the keymap and the repeat in effect written (flags KMF_MAP | KMF_REPEAT) -> 0
 *   KMAP_SET 1   root: what flags names taken (KMF_MAP: name, map, caps; KMF_REPEAT: delay, rate) -> 0
 * -> -EINVAL (a size below UKEYMAP_FIRST, flags with other bits or none, a delay outside 5-250 or a rate outside 1-50,
 * a name without its 0), -EPERM (KMAP_SET, not root), -EFAULT. The kernel, /bin/keymap and zenith-settings include this;
 * it grows only at its end. The tables' meaning is the kernel's keymaps' (kernel/kbd.c): raw keys 0x00-0x3F, four
 * layers as AmigaOS's (plain, Shift, Alt, Shift+Alt), each byte a Latin-1 character (0: the key types nothing), Caps
 * Lock acting as Shift on the keys whose bit is set in caps. Keys 0x40 and up are the same on every keyboard. */
#define CON_KEYMAP      17
#define KMAP_GET        0
#define KMAP_SET        1
#define KMF_MAP         1               /* name, map and caps */
#define KMF_REPEAT      2               /* delay and rate */
struct ukeymap {
    unsigned int size;                  /* in: the struct's bytes, UKEYMAP_FIRST or more */
    unsigned int flags;                 /* KMF_* */
    char name[8];                       /* the keymap's short name ("sv", "us"), 0-terminated */
    unsigned short delay;               /* hundredths of a second before a held key repeats (5-250) */
    unsigned short rate;                /* hundredths of a second between repeats (1-50) */
    unsigned char map[4][64];           /* plain, Shift, Alt, Shift+Alt */
    unsigned char caps[8];              /* bit (code & 7) of byte code >> 3: Caps Lock shifts this key */
};
#define UKEYMAP_FIRST   284
