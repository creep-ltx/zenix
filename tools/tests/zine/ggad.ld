/* SPDX-License-Identifier: GPL-2.0-only */
/* ggad (DESIGN D57 13.8): every section in one, the entry first, for tools/mkhunktest.py -r (one code hunk) */
SECTIONS {
    .text : { *(.text.start) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) }
}
