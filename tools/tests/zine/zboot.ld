/* SPDX-License-Identifier: GPL-2.0-only */
/* zboot (d138 9.8): the boot block's two sectors, then the part it reads to $40000 */
SECTIONS {
    .boot 0 : AT(0) { *(.boot) . = 1024; }
    .main 0x40000 : AT(1024) { *(.text.first) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) . = ALIGN(512); zboot_end = .; }
    zboot_size = zboot_end - 0x40000;
}
