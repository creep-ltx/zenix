/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D68 (docs/d68-debugger-on-demand.md section 4): the debugger's kernel part, linked at 0 against the kernel's
 * symbols (--just-symbols); tools/mkkmod.py makes the file. The ZEXE header (dbgmod.c's .text.start) comes first. */
OUTPUT_ARCH(m68k)
ENTRY(dbgmod_entry)
SECTIONS
{
    . = 0;
    .text : {
        KEEP(*(.text.start))
        *(.text*)
    }
    .rodata : { *(.rodata*) }
    . = ALIGN(4);
    .data : { *(.data*) }
    . = ALIGN(4);
    .bss : { *(.bss*) *(COMMON) }
    . = ALIGN(4);
    __bss_end = .;
    /DISCARD/ : { *(.comment*) *(.note*) }
}
