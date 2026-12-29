/* SPDX-License-Identifier: GPL-2.0-only */
/* Configurable keys for the desktop's programs (display/lib/keys.c; DESIGN D48 4, D50): Ahiru.keys's format, one key a
 * line, `KEYS ACTION [ARGUMENT]`; KEYS are typed characters or names in <> (<Up> <S-Up> <C-d> <Return> <Esc> <Tab>
 * <Space> <Del> <BS> <Help> <F1>..<F10>), two keys in a row a prefix; `ACTION none` takes a key away; `;` and `#`
 * comments; `[main]` the section read (others skipped). A program's built-in keys are text in this format; the
 * user's ~/.config/PROG/keys is read after them, and written with the built-in keys when it is missing. Shared by
 * files and show (one parser, D13's rule), and with irc and mail, which read keys from a terminal (keys_tty). */
#pragma once
#include "proto.h"

/* the keys' codes: libz's (user/libz.h ZK_*), one numbering for the line editor and every keys file */
#define KM_UP ZK_UP
#define KM_DOWN ZK_DOWN
#define KM_LEFT ZK_LEFT
#define KM_RIGHT ZK_RIGHT
#define KM_SUP ZK_SUP
#define KM_SDOWN ZK_SDOWN
#define KM_SLEFT ZK_SLEFT
#define KM_SRIGHT ZK_SRIGHT
#define KM_HELP ZK_HELP
#define KM_F1 ZK_F1
#define KM_CUP ZK_CUP
#define KM_CDOWN ZK_CDOWN
#define KM_CLEFT ZK_CLEFT
#define KM_CRIGHT ZK_CRIGHT
/* D70 29 (the editor): more combinations, the keys files' names <S-F1>..<S-F10>, <M-Up>.. (Alt), <C-S-Up>.., <S-Tab>, <C-Tab>, <C-h> */
#define KM_SF1 330                      /* ..339 */
#define KM_MUP 340                      /* M-Up, M-Down, M-Left, M-Right: KM_UP's order (keys_code) */
#define KM_CSUP 344                     /* C-S-Up .. */
#define KM_STAB 348
#define KM_CTAB 349                      /* <C-Tab> */
#define KM_CH 350                        /* <C-h> (not Backspace's 8) */
#define KM_WUP 351                       /* the mouse's wheel, from a terminal asked for it (ESC[?1006h, D135; keys_tty) */
#define KM_WDOWN 352
#define KM_MA 360                        /* (D112) <M-a> .. <M-z>: Alt and a letter, 360-385 (the letter's key, the
                                          * keymap's Alt character left aside) */

struct kbind { unsigned short k1, k2; unsigned char act; char arg[27]; };
struct keyset {
    const char *const *names;   /* the actions' names, by number (0: "none") */
    int nact;
    struct kbind *b;            /* the bindings (room for max) */
    int n, max;
    char bad[80];               /* the first problem in the user's file, said by the program ("keys: line 12: ...") */
};

void keys_text(struct keyset *ks, const char *t, int file);    /* lines added; file: problems noted in ks->bad */
/* the built-in keys, then ~/.config/PROG/keys (written with def, deflen bytes, when missing) -> 1 when written */
int keys_load(struct keyset *ks, const char *def, unsigned deflen, const char *prog);
int keys_prefix(const struct keyset *ks, int k);               /* k starts a two-key binding */
const struct kbind *keys_find(const struct keyset *ks, int k1, int k2);
int keys_code(const struct dpyev *e);                           /* a key event -> a key code (0: none) */
/* (D135) the mouse's wheel, sent to the window under the pointer: rows to go down (3 a step), up negative; 0: not it
 * (0x7A up, 0x7B down: NewMouse's codes on AmigaOS) */
static inline int keys_wheel(const struct dpyev *e)
{
    return e->type != EV_KEY ? 0 : e->code == 0x7A ? -3 : e->code == 0x7B ? 3 : 0;
}
void keys_name(int k, char *o);                                 /* a key code -> its name (12 bytes) */
/* a key name with modifiers, "<S-A-Return>" (docs/audit-2026-11-23-one-system.md OS-30: the desktop's global keys in
 * the same names): S Shift, C Ctrl, A the left Amiga key, RA the right one, M Alt; the key's own name (Return, Left,
 * q) into base (16 bytes); s moved past the '>'. The modifiers' bits, or -1 when s is no such name */
#define KMOD_SHIFT  1
#define KMOD_CTRL   2
#define KMOD_AMIGA  4
#define KMOD_RAMIGA 8
#define KMOD_ALT    16
int keys_mods(const char **sp, char *base);
int keys_raw(const char *base);  /* a base name's raw key code ("t", "up", "f1") -> the code, -1 none */
int keys_tty(int fd);           /* a key read from a terminal (irc, mail): a code, 0x10000 + a byte >= 0x80, -1 the end */
