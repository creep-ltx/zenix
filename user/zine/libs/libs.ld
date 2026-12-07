/* SPDX-License-Identifier: GPL-2.0-only */
/* the guest runtime's own libraries (DESIGN D57 14.4): every section in one, the RomTag's start first, for
 * tools/mkhunktest.py -r (one code hunk) */
SECTIONS {
    .text : { *(.text.start) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) }
}
