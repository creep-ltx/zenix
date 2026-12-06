/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65: a card driver's first bytes (kernel/card.h): the ZEXE header (tools/mkzexe.py fills it), the ZCRD
 * header at offset 32 (the CRC by tools/mkcarddrv.py), the entry at offset 0. Made per driver with -DCARD_FLAGS,
 * -DCARD_M0 (a Zorro manufacturer, 0 none), -DCARD_P0 (its product) and -DCARD_NAME (a string, at most 15 bytes). */
    .section .text.start,"ax"
    .globl  _start
_start:
    bra.w   card_entry              /* const struct cardops *card_entry(const struct cardenv *) */
    .ascii  "ZEXE"
    .long   0, 0, 0, 0, 0, 0
    .ascii  "ZCRD"                  /* +32 CARD_MAGIC */
    .long   2                       /* CARD_LAYOUT (kernel/card.h; 2 since D66) */
    .long   0                       /* the file's CRC32 */
    .long   CARD_FLAGS
    .word   CARD_M0
    .byte   CARD_P0, 0
    .long   0, 0, 0, 0, 0, 0, 0     /* the other seven matches: none */
1:  .ascii  CARD_NAME
    .space  16 - (. - 1b)
