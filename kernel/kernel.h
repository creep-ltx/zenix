/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
#include <stdarg.h>
#include "errno.h"              /* the error numbers, shared with the servers and libz */
#include "fsproto.h"            /* NGROUPS, struct umsg_groups (the caller's supplementary groups in a request) */

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef int8_t s8;
typedef uint64_t u64;

/* a cold function (the boot, a rare system call) in a file built -O2: -Os for it alone. The hot paths (the console,
 * messages, the task switch, the system call entry, the disk's reads) keep -O2: the list is docs/architecture.md
 * section 13, "Optimisation" (audit block 2, the kernel's shrink) */
#define KCOLD __attribute__((optimize("Os")))
/* DESIGN D45 (docs/d45-boot-memory.md): code that runs only during the boot (KINIT, kmain and what only it calls) or only
 * with a CD drive (KHWCD); its span is given back to the pool when the idle loop starts. tools/check-init.py fails the
 * build if anything that runs later can reach it. noinline: else gcc may copy it into a resident caller and the span
 * would hold nothing */
#define KINIT __attribute__((section(".zinit.text"), optimize("Os")))
#define KHWCD __attribute__((section(".zhwcd.text"), noinline, cold, optimize("Os", "no-function-cse")))
/* D45 section 13: memory protection's runtime code (kernel/mmu.c only), kept only while protection is on; reached only
 * through the table mmu_ops */
#define KMMU __attribute__((section(".zhwmmu.text")))

/* bootinfo v3, written by the bootblock at 0x1000 */
#define MEMF_CHIP 2u
#define MEMF_FAST 4u
struct bootregion { u32 attrs, lower, upper; };
struct bootinfo {
    u16 attn;                   /* exec AttnFlags: bit1 68020, bit2 68030, ... */
    u16 nregions;
    u32 kernel_pa;
    u32 kernel_size;
    u32 font;                   /* unused for now */
    struct bootregion r[8];
    u32 ram_pa, ram_size;       /* ramdisk loaded by the bootblock, 0 if none */
    u32 upd_pa, upd_size;       /* +0x78, +0x7C: an update bundle zenixboot left in memory for zup (DESIGN D15), 0 if none */
    u32 upd_flags;              /* +0x80: UPD_F_*; an older loader leaves all three 0 (the table is cleared) */
    u32 kopts;                  /* +0x84: KOPT_* boot options (DESIGN D37, zenixboot DCACHE=); 0 from an older loader */
};
/* D60 6.3: the bootinfo and the hardware table (0x1000, 0x1100 in low chip RAM, which a DMA engine in a process's
 * hands can write) copied into the kernel's own memory first thing in kmain; nothing reads the low ones after that */
extern struct bootinfo kboot;
struct hwinfo;
extern struct hwinfo khw;
#define BOOTINFO_K ((const struct bootinfo *)&kboot)
#define HWINFO_K ((const struct hwinfo *)&khw)
#define KOPT_DCACHE_OFF 1u              /* the 040/060 data cache stays off (and its store buffer, branch cache, PCR) */
#define KOPT_DCACHE_WT  2u              /* the 040/060 data cache write-through instead of copyback */
#define KOPT_MMU_ON     4u              /* DESIGN D41: memory protection on (a 68030/040/060 with a working MMU) */
#define KOPT_MMU_OFF    8u              /* DESIGN D41: memory protection off (wins over the kernel's default) */
#define KOPT_MMU_AUTO   16u             /* D41 section 19: only in the kernel file's default (ZKOPTDEF): protection on
                                         * where the CPU is known to have an MMU (LC/EC 040/060 not tried) */
#define KOPT_MMU_STRICT 32u             /* D60 12, 5.8: protection on refuses old servers' lends (zenixboot MMU=STRICT;
                                         * also in the kernel file's default, tools/kopts.py) */
#define KOPT_MMU_D41    64u             /* D60 12: D41's model, its system processes seeing all memory (zenixboot
                                         * MMU=D41): the way back on the first hardware runs; wins over STRICT */
#define KOPT_PROCS(k)   ((k) >> 24)     /* bits 24-31: the process slots asked for (zenixboot PROCS=n, tools/kopts.py;
                                         * 0: by memory, proc_alloc), NPROC_MIN .. NPROC_MAX */

/* serial.c */
void serial_init(void);
void serial_putc(char c);
void serial_flush(void);
int serial_tx_pending(void);
void serial_tx_drain(void);
void serial_rx_isr(void);               /* level 5: queues the byte only */
struct proc;
void fd_exit(const struct proc *p);     /* floppy.c (DRV-05): p ended while asleep inside a floppy operation */
void serial_tx_isr(void);               /* level 1 (DRV-03): Paula's transmit buffer is empty: the ring's next bytes */
void irq1_entry(void);
void serial_input(int on);              /* D131: received bytes are typed on the console shown, or dropped */
void tty_forget(void);                  /* the consoles' typed-ahead input dropped */
void serial_work(void);                 /* process context: the queued bytes to the tty, the 0x1d test hook */
void irq5_c(void);
/* /dev/ttyS0 (DESIGN D12): one process at a time owns the port; then the console copy, the kernel log's copy and the
 * 0x1d hook are off the wire and received bytes wait for serdev_read */
/* crashlog.c (D132): Emu68's flight recorder */
u32 crash_size(u32 run);
long crash_read(u32 at, u8 *b, u32 n);

long serdev_open(void);                 /* -EBUSY when it is open already */
void serdev_close(void);
void serdev_drop(void);                /* a panic: the port is the kernel's again, no memory touched */
u32 serdev_take(u8 *buf, u32 n);        /* bytes received so far (0: none yet) */
long serdev_write(const u8 *buf, u32 n, int nonblock);  /* all of it, waiting by ticks; on a kill or a 2 s stall the count, or
                                                         * -EINTR/-EIO; nonblock: what fits now, or -EAGAIN */
void kprintf(const char *fmt, ...);
u32 klog_read(u32 off, char *buf, u32 n);     /* the kernel log: n characters from position off (0 = the first ever) */
void klog_to_screen(void);                    /* the display is up: show the log so far and mirror new messages */
void klog_mirror_off(void);                   /* boot is finished: kprintf goes to the serial port and the log only */
void klog_mirror_on(void);                    /* a panic: its text goes to the screen too */
void klog_write(const char *s, u32 n);        /* a service's output (FT_KLOG): into the log as kprintf's */
/* previous-boot log (audit A12): the log lives in the top KLOG_AREA_SIZE bytes of chip RAM (two slots of a 256-byte
 * header and an 8 KB ring; the bootblock reserves the same size), so the next boot after a warm reset can show how
 * this one ended */
#define KLOG_AREA_SIZE  0x4200
#define KLOG_PREV       0x80000000u           /* SYS_klog offset flag: read the previous boot's log (dmesg -p) */
#define KLOG_OLDEST     0x40000000u           /* SYS_klog offset flag: answer the offset of the oldest byte held (audit F10) */
#define KLOG_END_RUNNING 0u                   /* why a boot ended, kept in the log header for the next boot */
#define KLOG_END_PANIC   1u
#define KLOG_END_REBOOT  2u                   /* the reboot system call */
#define KLOG_END_ZINE    3u                   /* DESIGN D29: during a ZINE session (an Amiga program had the machine) */
#define KLOG_END_ZINE_DAMAGED 4u              /* D29 9.4: ZINE's sums found Zenix's memory damaged (claimed, step 5) */
/* the boot note (SYS_reboot): a one-shot choice for the boot menu (boot/bootmenu.c) in the spare bytes of the log
 * area's first header, BOOTNOTE_OFF from the area's start (the top of chip RAM - KLOG_AREA_SIZE). Four longs: magic,
 * kind, ~(magic + kind), 0. The same numbers are in boot/bootmenu.c, which has one kind more: BOOTNOTE_ENTRY 0x10 + 1-9, that
 * entry, from the menu to itself over the restart another CPU needs (never from SYS_reboot). */
#define BOOTNOTE_OFF     0xF0u
/* the update note (DESIGN D15): four longs at UPDNOTE_OFF in the same spare bytes (outside every sum, before the boot
 * note): magic, kind (1 done, 2 failed, 3 confirmed, 4 confirmed but the root half failed), version, ~(magic + kind +
 * version). zenixboot reads it before the kernel starts and clears it; klog_init clears it at every start (before
 * every write), so it says what this boot did */
#define UPDNOTE_OFF      0xE0u
#define UPDNOTE_MAGIC    0x5A55504Eu          /* "ZUPN" */
#define BOOTNOTE_MAGIC   0x5A4E5854u          /* "ZNXT" */
#define BOOTNOTE_AMIGAOS 1u
#define BOOTNOTE_ZENIX   2u
#define REBOOT_HALT      0x100u               /* SYS_reboot: sync and stop disk writes as for a reset, then halt (halt(8)) */
long bootnote_set(u32 kind);                  /* -ENODEV when the log area is not in chip RAM (a small machine) */
void machine_reset(void) __attribute__((noreturn));
void klog_init(const struct bootinfo *bi);    /* first thing in kmain: read the previous log, start this one */
void klog_show_prev(void);                    /* print what klog_init found (and the previous boot's last lines) */
void klog_set_reason(u32 r);
u32 klog_area_base(void);                     /* the chip RAM address of the area, 0 if the log is not kept there */
void term_log(const char *s, u32 n);          /* text onto the visible workspace */

/* main.c */
void panic(const char *why) __attribute__((noreturn));
void *memset(void *d, int c, unsigned long n);
void *memcpy(void *d, const void *s, unsigned long n);
void *memmove(void *d, const void *s, unsigned long n);
extern volatile u32 ticks;
u32 hr_time(void);          /* E-clock ticks (eclock_hz), CIA-B timers A+B; wraps after ~1.7 h; never early */
extern u32 eclock_hz;       /* 709379 (PAL) or 715909 (NTSC), read at boot */
u32 tick_since(void);       /* D96: E-clock counts since the last tick (SYS_ticks 3) */
extern volatile u32 par_acks;   /* DESIGN D39: falling edges on the parallel port's ACK line (CIA-A's FLG) since boot,
                                 * counted by the level-2 handler at every read of CIA-A's ICR; DRV_PARACK reads it */
u32 rtc_read(void);
extern u8 rtc_ok;                       /* rtc_read found a ticking battery clock */
extern int tty_mirror;      /* 100 Hz, CIA-A timer A */

/* start.S */
void set_vbr(void *table);
extern u32 vector_table[256];             /* main.c */
u16 irq_save(void);
u16 irq_save2(void);
void irq_restore(u16 sr);
void ints_on(void);
void ints_off(void);
void cpu_idle(void);
u32 get_usp(void);                   /* the user stack pointer register (the running process's, in the kernel) */
void set_usp(u32 usp);               /* D16: the live user stack pointer (a signal frame, sigreturn) */
extern u32 kstack_bottom[];          /* the boot stack (pid 0, idle): 8 KB below kstack_top */
void cache_enable(int is040plus);    /* the instruction cache only (cache.c's fallback, 020/030, Emu68) */
void cache_flush_code(void);         /* after writing code that will run: I-cache (and Emu68 JIT) flush */
void exc_common(void);
void irq2_entry(void);
void irq2_c(u32 *rb);                /* D16: the level-2 entry saves all registers (d0-d7, a0-a6, then the CPU frame) */
void irq_other_entry(void);         /* vectors 24-31 without a handler of their own */
void irq_other_c(u32 fv);

/* cache.c (DESIGN D37): the caches at boot; the data cache on a real 68040/68060 */
void cache_setup(const struct bootinfo *bi);   /* after mem_init, interrupts masked; logs what is cached */
void cache_before_reset(void);       /* machine_reset: pushed, the registers as after a hardware reset */
void cache_push_range(u32 lo, u32 hi);  /* DRV_CACHE: [lo, hi)'s data cache lines pushed and invalidated */
#define CACHE_D_OFF 0
#define CACHE_D_WT  1
#define CACHE_D_CB  2
extern u8 cache_dmode;               /* CACHE_D_*: what the data cache does (Emu68, 020/030: OFF) */

/* mem.c */
#define MEM_CHIP     1u         /* must be chip RAM (DMA: graphics, audio, disk) */
#define MEM_FASTONLY 2u         /* fast RAM only, fail rather than use chip */
#define MEM_LOW1G    4u         /* fast RAM ending below 1 GB: what the Pi 4's VideoCore can read (the mailbox) */
#define MEM_USER     8u         /* DESIGN D41: a process's own memory: whole pages while memory protection is on */
#define MEM_LOW16M  16u         /* ending below 16 MB, the 24-bit addresses (SYS_memalloc's MEMA_LOW, d29 16.19) */
#define MEM_KEEP    32u         /* a request of a user who is not root: refused when it would leave less than mem_keep
                                 * bytes free (audit 2026-12-24 K-04, K-05; docs/d129-process-memory.md 10) */
/* Audit 2026-12-24 K2-01: with memory protection on a process sees its blocks' whole pages, and what the last
 * owner (another user's program, the kernel) left in them. So a block handed to a process is cleared on the way out:
 * MEM_ZERO all of its pages (a driver's DMA memory; SYS_memalloc clears by itself), MEM_ZTAIL only what follows the
 * bytes asked for up to the page's end (a program's blocks: the loader fills or clears the rest itself). Both do
 * nothing without protection: every byte of the machine is readable there anyway. */
#define MEM_ZERO    64u
#define MEM_ZTAIL  128u
extern u32 mem_keep;            /* bytes of memory only root's processes and the kernel may take (SYS_limit) */
extern u16 lim_uprocs;          /* processes one user who is not root may have at a time (SYS_limit) */
/* what the tables keep back for root (a user's request is refused while no more than this is free) */
#define KEEP_PROCS 4
#define KEEP_FILES 8
#define KEEP_PORTS 2
#define KEEP_PTYS  1
struct proc;
struct proc *proc_owning(u32 data);     /* proc.c: the live process whose own block starts at data, or 0 */
int proc_blame(struct proc *p, const char *what);       /* proc.c: said and ended -> 1; pid 1 or none: 0 */
u32 mem_sum_used(u32 skip);             /* mem.c (ZINE-01): the sum of Zenix's used fast RAM and the kernel's code */
void *kmalloc_u(u32 n);         /* kmalloc for a request of the running process: with MEM_KEEP unless it is root's */
long lim_call(u32 which, u32 v);        /* proc.c: SYS_limit */
void mem_init(const struct bootinfo *bi, u32 kernel_pa, u32 kernel_mem);
/* DESIGN D15: the update bundle zenixboot left in memory (bootinfo +0x78..+0x80), checked and reserved by mem_init as
 * a block in use, given back by SYS_update RELEASE; SYS_update itself is in syscall.c */
extern u32 upd_pa, upd_size, upd_flags;
void upd_release(void);
void mem_boot_release(void);            /* D45: the boot's span (and the CD's, without a drive) to the pool, once */
int ide_cd_present(void);               /* ide.c: a CD drive answered at boot (D44) */
#define UPD_INFO      1                 /* struct uupdate (usys.h; at most the size given) */
#define UPD_RELEASE   2                 /* root: the bundle's memory back to the pool */
#define UPD_NOTE      3                 /* root: kind (UPDNOTE_*), version -> the update note */
#define UPD_F_ROLLBACK 1u               /* bootinfo flags: "Zenix (previous)" (zenixboot PREVIOUS) */
#define UPD_F_TRIAL    2u               /* bootinfo flags: handed over during an unconfirmed trial (DESIGN D22 4.3;
                                         * zenixboot sets it from D22 step 7); kept after UPD_RELEASE */
#define UPDNOTE_FAILED    2u
#define UPDNOTE_CONFIRMED 3u
#define UPDNOTE_ROOTFAILED 4u           /* CONFIRMED over a FAILED (or ROOTFAILED) of the same version (audit3 B1) */
long updnote_set(u32 kind, u32 version);        /* serial.c: klog area +0xE0, for zenixboot's next start */
extern u32 boot_ram_pa, boot_ram_size;
void *mem_alloc(u32 n, u32 flags, u32 owner);   /* 0 if n is 0, above MEM_ALLOC_MAX, or does not fit */
#define MEM_ALLOC_MAX 0x7FFF0000u       /* no block size near 4 GB: the rounding in mem_alloc cannot wrap */
#define MEMALLOC_MAX  (64u << 20)       /* largest region SYS_memalloc gives a process (64 MB) */
void mem_free(void *p);
u32 mem_free_owner(u32 owner);
u32 mem_free_owner_but(u32 owner, const void *keep);    /* D115: all but one block (an exit's kernel stack) */
void mem_set_owner(void *p, u32 owner);         /* a block changes hands (a loaded program's code becomes a segment's) */
#define SEG_OWNER 0x80000000u                   /* the owner of every shared code segment's block: never a pid (D13) */
#define REAP_OWNER(pid) (0x40000000u | (u32)(pid))   /* D115: kept past pid's end until it is reaped (a driver's DMA) */
void mem_stats(u32 *chip_free, u32 *fast_free);
void *kmalloc(u32 n);
void kfree(void *p);

/* gfx.c, term.c: display and the virtual consoles */
#define COLS  tcols                     /* D65: the consoles' columns: 80 on the chipset, a card's (a multiple of 4) */
#define COLS_MAX 128                    /* (a card's consoles: 128 x 100 at most, D65) */
#define TROWS_MAX 128                   /* text rows at most: a card's (D65); the chipset 64 PAL interlaced (D28 22), 32
                                         * PAL hires, NTSC 25 or 50 (trows: measured at boot, doubled by CON_MODE) */
extern int tcols;
#define NCONS 10                        /* virtual consoles /dev/tty1 .. /dev/tty10 (Amiga+F1..F10) */
/* DESIGN D20 7.2, D38 step 1: pseudo-terminals. /dev/ptmx opens the master of a free one, /dev/pts/N (N 0..NPTY-1) is
 * its slave; ttys 1..NCONS are the consoles, PTY_FIRST + N the ptys (a slave's st_ino is its tty number, a master's
 * PTY_MINO + N: never 1..NCONS). Allocated at the master's open, freed when the master, every slave descriptor and
 * every process naming it as its controlling tty are gone */
#define NPTY 8
#define PTY_FIRST (NCONS + 1)
#define NTTYS (NCONS + 1 + NPTY + 1)    /* tty numbers 1 .. NTTYS - 1 (0: none) */
#define TTY_GONE (NTTYS - 1)            /* audit 2026-12-24 CON-01: the tty of what a console's hang-up left behind: no
                                         * console, no pty: reads end, writes fail, as a hung-up pty's */
#define PTY_MINO 0x100
#define PTY_ROWS 24                     /* a new pty's size until its master sets one */
#define PTY_COLS 80
extern int trows;
int gfx_font_init(u32 gfxbase);
int gfx_init(void);
int gfx_up(void);                /* the kernel may draw: the display is up and no console is handed over (D38) */
void gfx_panic(void);            /* panic with the display up: dark red background, white text, the text stays */
extern int gfx_depth;            /* bitplanes: 1 to 4 (DESIGN D14; 0: no display) */
extern const u16 gfx_palette[16];       /* the 16 ANSI colours, 12 bits */
extern const u16 gfx_palette2[4];       /* the four colours of 2 planes */
int gfx_set_colours(int colours);       /* SYS_console CON_COLOURS: 2, 4, 8, 16 (0: ask) -> the colours shown, or -errno */
int gfx_set_mode(int mode);             /* SYS_console CON_MODE: CONM_* -> the mode shown, or -errno (D28 22) */
int term_regrid(int rows, int cols, int rows8);    /* D28 22, D65: every console's grids for that size (0 or -ENOMEM), then (0, 0)
                                         * (trows, tcols changed): the text moved into them, the old ones freed */
void tty_winch_consoles(void);          /* SIGWINCH to each console's foreground (its size changed) */
void term_redraw(void);                 /* the console shown, drawn again from its grid (a new depth) */
void term_hangup(int w);                /* term.c (CON-01): console w as new: font, rules, screen, scrollback */
void vfs_tty_gone(int n, const struct proc *p);     /* vfs.c (CON-01): p's descriptors of console n go dead */
int con_ready(int w);                   /* console w's record and tty exist or could be made (0: no memory: K-14) */
int tty_ready(int i);
/* DESIGN D20: a console's loaded 8-bit font (256 glyphs of 8 x 8, PSF1) and the console rules */
struct gfont;
struct gfont *gfx_font_new(const u8 *glyphs);   /* 2,048 bytes copied (and the table for planes) -> 0 no memory */
void gfx_font_free(struct gfont *f);
void gfx_show(const struct gfont *f, int cga, int eight, int seven);   /* the shown console's font (0: Topaz), palette (1: CGA's)
                                                 * and 8-bit mode (D28: 1, Topaz's own 0x80-0x9F; else those bytes
                                                 * are the box) */
long term_conop(u32 op, u32 a2, u32 a3);        /* SYS_console CON_FONT / CON_RULES (op word with the descriptor) */
void term_release(int pid);             /* a process ends: the fonts and rules it set are dropped */
void term_panic(void);                  /* a panic: the shown console back to Topaz and no rules, before it draws */
/* colour: foreground in the low nibble, background in the high one (0x07: grey on black) */
void gfx_cell(int row, int col, u8 ch, u8 attr, u8 colour);
/* DESIGN D28: a cell above U+00FF (v: the code point, 0xFFFE a character beyond the BMP) in the Unicode font's glyph,
 * its Topaz stand-in or the box; part 0 one cell, 1 a wide character's left half, 2 its right half (v the lead's) */
void gfx_ucell(int row, int col, u16 v, u8 attr, u8 colour, int part);
/* DESIGN D28 sections 6, 7, 9 (confont.c): the console's widths, its Unicode font (ZCF1, CON_UFONT) */
#define CONF_HDR        32
#define CONF_INDEX      512
#define CONF_MAXG       4096
#define CONF_MAXP       255
#define CONF_MAXSIZE    (CONF_HDR + CONF_INDEX + CONF_MAXP * 256 + CONF_MAXG * 8)     /* 98,848 */
int con_width(u32 c);                   /* picolibc's wcwidth (non-CJK): -1, 0, 1 or 2 */
int con_cwidth(u32 c);                  /* the same, from the loaded font's entry when it maps c */
long confont_check(const u8 *d, u32 n); /* CON_UFONT's checks on the kernel's copy -> 0 or -EINVAL */
u8 *confont_set(u8 *d);                 /* a checked copy becomes the font (0: none) -> the old copy */
extern const u8 *cf_index;              /* the loaded font: 512 index bytes (0: no font) */
extern const u16 *cf_pages;             /* its half-pages, entries in the CPU's order with the width class on top */
extern const u8 *cf_glyphs;             /* its glyphs, 8 bytes each */
extern u32 cf_nglyphs;
long term_ufont(u32 a2, u32 a3);        /* SYS_console CON_UFONT (root; no descriptor) */
int term_eight(int con);                /* console con is in 8-bit mode (CON_FONT or CONR_8BIT): no UTF-8 */
int gfx_jump(int k);                    /* D28 21: the screen up k rows -> the rows at its bottom to draw afresh (k or all) */
void gfx_done(void);                    /* D28 21: what was drawn since gfx_jump is shown from the next vertical blank */
void gfx_cells(int row, int x0, int x1, const u8 *ch, const u8 *at, const u8 *co);  /* cells x0..x1-1 of a row (no A_HI) */
void gfx_clear_text(u8 colour);
/* DESIGN D133: a row of a console's cells for the 7 x 7 drawing (row7.c): the whole row's bytes, not a run's */
struct row7 {
    const u8 *ch, *at, *co, *hi;        /* hi 0: no cell above 0xFF */
    const u8 (*font)[8];                /* the shown font's glyphs of the bytes */
    int n;                              /* the row's cells: 91 */
    u8 back;                            /* a scrollback line: a cell is above 0xFF where hi is not 0 */
    u8 eight;                           /* 8-bit mode */
};
const u8 *gfx_glyph(u32 v, int part);   /* a cell's 8 glyph bytes, the shown font's */
void gfx_row7(int row, int x0, int x1, struct row7 *r, int cur);        /* (font filled in here) */
int gfx_cell_rows(int h);               /* the chipset screen's text rows of h lines */
int term_seven(void);                   /* the system's console font is a 7 x 7 one */
void term_card(int on);                 /* a card takes the consoles, or gives them back: a font that fits */
void tty_winch(int con);                /* one console's size changed: SIGWINCH */
void confont_bytes(const u8 *d, u8 *g); /* a checked 7 x 7 font's glyphs of the bytes 0-255, 2,048 bytes */
void row7_draw(u8 *p, u32 ls, int x0, int x1, const struct row7 *r, int cur);
void gfx_fill_rows(int row, int n, u8 colour);  /* n rows take colour's background (the blitter) */
void gfx_move_rows(int dst, int src, int n);    /* n rows from src to dst, overlapping or not (the blitter) */
void gfx_vblank(void);
void term_putc(int con, char c);
void term_write(int con, const char *s, u32 n);
u32 term_write_some(int con, const char *s, u32 n, u32 max);  /* tty_write: may stop early to let input and others
                                                 * run (D20 6); never inside a UTF-8 character: then up to max (D28 4) */
void term_scroll_view(int delta);       /* Shift+Up/Down: scrollback */
int term_ckm(void);                     /* the console on the screen wants ESC O A arrows (DECCKM) */
int term_wheel(int up, int x, int y, char *s);  /* a step of the wheel for its full-screen program; 0: none (D135) */
int term_size(int con);                 /* console con's rows << 16 | columns (D133: each has its own) */
int term_page(void);                    /* the shown console's rows but one */
void con_switch(int con);               /* show console con (1..NCONS); an unused one asks init for a login */
void con_show(int con);                 /* show it now (con_switch's end; gcon.c once the display server let go) */
int con_in_use(int con);                /* is a live process's controlling tty this console? */
extern int con_cur;                     /* the console on the screen (keyboard and serial input go to it) */
extern u16 con_want;                    /* bit n: console n was shown with nobody on it (init's WAIT_CONSOLE) */
void kbd_isr(void);                     /* level 2: handshake and queue the raw code only */
void kbd_init(void);                    /* one handshake at start (the keyboard may still be waiting for one) */
/* the reset warning (kbd.c): Ctrl+Amiga+Amiga on a keyboard that sends it. KDAT is held low while init syncs the
 * filesystems (kbd_reset_flush, from proc_wait), then released; the tick lets go after 8 s in any case */
#define KRS_NONE     0
#define KRS_HELD     1                  /* KDAT held low, init not yet at it */
#define KRS_FLUSHING 2
#define KRS_DONE     3                  /* KDAT released: the keyboard resets the machine */
extern volatile u8 kbd_reset_state;
void kbd_reset_flush(void);
extern volatile int disk_frozen;        /* after the reset-warning flush: disk writes are refused (-EIO) */
extern volatile u32 reboot_deadline;    /* SYS_reboot's sync: the tick resets the machine at this tick (0: none; A7) */
extern const char *volatile reboot_who; /* ... naming the server it waited for */
void kbd_tick(void);                    /* from the 100 Hz tick: asks for kbd_work while a key repeats */
void kbd_work(void);                    /* process context: keymap, console keys, repeat, tty */
/* Deferred input work (audit B4, main.c): interrupts only queue raw input and set kwork_pending; kwork() does the
 * rest - tty line discipline, echo, Ctrl-C/Ctrl-Z, console switches, scrollback - in process context:
 * from the idle loop, at the end of every system call, when the tick or keyboard interrupt arrives while user
 * code runs (interrupts enabled again first), and between the pieces of a long terminal write. Never from inside
 * kernel code that an interrupt cut into, and never re-entered, so it needs no locks: the kernel is not preempted. */
extern volatile int kwork_pending;
void kwork(void);
void irq3_entry(void);
void irq3_c(void);

/* ide.c */
int ide_init(void);
u32 ide_sectors(void);
int ide_read(u32 lba, u32 count, void *buf);
int ide_write(u32 lba, u32 count, const void *buf);
int ide_flush(void);                     /* ATA FLUSH CACHE: the drive's write cache is on the platter */
int ide_stray_irq(void);                 /* level 2 without a CIA cause: clear Gayle's IDE interrupt latch -> 1 if it was */
int ide_gayle(void);                     /* 1: an A600/A1200 Gayle answered its ID (it has the PC Card slot; D36) */

/* blk.c: the one raw disk (IDE or SD card) behind the disk server */
int blk_init(void);
u32 blk_sectors(void);
int blk_read(u32 lba, u32 count, void *buf);
int blk_write(u32 lba, u32 count, const void *buf);
int blk_flush(void);

/* floppy.c: Amiga floppy drives df0..df3 (880 KB, MFM), polled; see the file header */
int fd_info(u32 drive);                  /* bit 0 drive, bit 1 disk, bit 2 write protected; sectors << 8 */
int fd_rw(u32 drive, u32 lba, u32 count, void *buf, int write);
void fd_tick(void);                     /* from the 100 Hz tick: motors off when idle */

/* input.c: mouse (port 1) and joystick (port 2), polled from the 100 Hz tick */
void input_init(void);
void input_poll(void);
u32 input_joy(void);
void input_joyset(u8 bits);
void input_tick(void);
void input_read(s32 *out);
int input_inject(const u8 *rec, int n); /* CON_INPUT's mouse records -> n (a part record: -EINVAL) */

/* audio.c: Paula beep (the terminal bell) */
void beep(u32 hz, u32 ms);
void audio_tick(void);                  /* from the 100 Hz tick */
extern u8 rtc_pending;                  /* rtc.c (DRV-09): the boot's clock not yet seen to tick */
void rtc_check(void);
void audio_work(void);                  /* kwork: the first beep's log line (DRV-11) */
void sock_work(void);                   /* kwork: the network watchdog's kill (DRV-16) */
void audio_hold(int on);                /* D40: the sound server holds Paula (1) or let it go (0): the channels stopped */

/* a3000.c: the Amiga 3000's on-board SCSI (WD33C93A + DMAC) */
int a3000_init(void);
u32 a3000_sectors(void);
int a3000_read(u32 lba, u32 count, void *buf);
int a3000_write(u32 lba, u32 count, const void *buf);
int a3000_flush(void);                   /* SYNCHRONIZE CACHE; -95 if the drive cannot */

/* emmc.c: the SD card of a Raspberry Pi 4 / CM4 under Emu68 (needs the hwinfo table from stage0) */
int emmc_init(void);
u32 emmc_sectors(void);
int emmc_read(u32 lba, u32 count, void *buf);
int emmc_write(u32 lba, u32 count, const void *buf);
int emmc_flush(void);

#include "ext2.h"

/* ZEXE header, see tools/mkzexe.py */
struct zexe {
    u16 bra, bra_disp;
    u32 magic;                  /* 'ZEXE' */
    u32 image_size, mem_size, nreloc, reloc_off, stack_size, reserved;
};
#define ZEXE_MAGIC 0x5a455845u
/* ZEX2: a program with shared code (DESIGN D13, tools/mkzexe.py, docs/d13-shared-code.md): the shared part (code and
 * constants) is file offsets 0..text_size, one copy in memory for every process running it (a segment, seg.c); the
 * data part (table, .data, then .bss) every process has its own copy of, a5 pointing at its start */
struct zex2 {
    u16 bra, bra_disp;
    u32 magic;                  /* 'ZEX2' */
    u32 text_size, data_size, mem_size, nrel_code, nrel_data, reloc_off, stack_size, reserved;
};
#define ZEX2_MAGIC 0x5a455832u
/* DESIGN D72 (docs/d72-zenith-kit.md 2.3): a shared library (ZLB1: ZEX2's layout, never run; exp_off/nexp: the export
 * table in its shared part, link addresses in slot order) and a program importing from one (ZEXL: ZEXE's image and
 * relocations, then nimp pairs (place, slot << 16 | addend), the library's path under /lib/). a5 = the library's data */
struct zlb1 {
    u16 illegal, zero;
    u32 magic;                  /* 'ZLB1' */
    u32 text_size, data_size, mem_size, nrel_code, nrel_data, reloc_off, exp_off, nexp;   /* ZEX2's 40 bytes */
};
#define ZLB1_MAGIC 0x5a4c4231u
struct zexl {
    u16 bra, bra_disp;
    u32 magic;                  /* 'ZEXL' */
    u32 image_size, mem_size, nreloc, reloc_off, stack_size, nimp;
    char lib[24];
};
#define ZEXL_MAGIC 0x5a45584cu
union zhdr { struct zexe v1; struct zex2 v2; struct zexl l; };
/* D129 (docs/d129-process-memory.md 3): the split record a ZEXE or ZEXL file may end with, directly after its tables:
 * the image's first text_size bytes are code and constants, the table's first nrel_code relocations point there, the
 * others into the data part. A loader that does not know it loads the file in one block. */
struct zspl { u32 magic, text_size, nrel_code, flags; };
#define ZSPLF_CHIP 1u                    /* the data part in chip RAM (D139 14) */
#define ZSPL_MAGIC 0x5a53504cu
#define SPLIT_MIN  (64u << 10)          /* a program whose memory is less in all stays one block */
#define ZEXE_MEM_MAX   (16u << 20)     /* the loader refuses a program asking for more (image + bss) */
#define ZEXE_FILE_MAX  (16u << 20)     /* ... or a program file larger than this (-EFBIG; was 256 KB until 2026-11-13) */
#define ZEXE_STACK_MIN 4096u            /* a stack size in the header, if not 0, lies in this range */
#define ZEXE_STACK_MAX (1u << 20)

/* process slots (proc.c): the table is sized at boot (proc_alloc: NPROC_CHIP without fast RAM, NPROC_MAX with it, or
 * zenixboot PROCS=n), at most NPROC_MAX, so that a mask of slots is one u64: bit n is procs[n] (sm_set, sm_clr,
 * sm_has: never a variable 64-bit shift, which would be libgcc's) */
#define NPROC_MAX  64
#define NPROC_CHIP 32           /* no fast RAM: 10 consoles with a login and a shell each, the servers, init and commands */
#define NPROC_MIN  16           /* the least PROCS= may ask for */
typedef u64 slotmask;
/* slot s's long in a mask (big-endian: slots 32.. in the first) and its bit there: a btst/bset/bclr on one long */
static inline u32 *sm_w(slotmask *m, int s) { return (u32 *)m + 1 - (s >> 5); }
static inline void sm_set(slotmask *m, int s) { *sm_w(m, s) |= 1u << (s & 31); }
static inline void sm_clr(slotmask *m, int s) { *sm_w(m, s) &= ~(1u << (s & 31)); }
static inline int sm_has(const slotmask *m, int s) { return (int)(*sm_w((slotmask *)m, s) >> (s & 31)) & 1; }
/* files, pipes, tty (vfs.c, tty.c) */
#define NFD   16
#define NFILE 64
enum { FT_NONE = 0, FT_INODE, FT_TTY, FT_PIPE_R, FT_PIPE_W, FT_NULL, FT_ZERO, FT_SERIAL, FT_KLOG, FT_RANDOM, FT_SOCK, FT_PTM, FT_GCON, FT_CRASH };   /* FT_PTM: a pty's master (off: its tty number), D20 7.2; FT_GCON: a console
                                         * in graphics mode's input ring (D38 step 2, gcon.c); FT_KLOG: a service's output, into the kernel log (D11); FT_RANDOM: /dev/urandom (off 0) and /dev/random (off 1), D19; FT_SOCK: a socket (ino: its ksock), D19 */
#define PIPE_SIZE 4096u              /* a pipe's ring (a power of two: the index wraps by a mask; counts fit a u16) */
struct pipe {
    u8 buf[PIPE_SIZE];
    u16 rd, wr, count;
    u8 readers, writers;
    slotmask rwait, wwait;      /* D16: the slots waiting to read, to write (event.c) */
};
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define O_NONBLOCK 0x800                /* DESIGN D19: never wait (sockets, /dev/random; pipes from SYS_pipe's flags, D20 step 4). Linux's value */
#define S_IFSOCK 0140000                /* DESIGN D19: fstat's type of a socket (Linux's value) */
struct file {
    u8 type;
    u16 refs;                   /* fds and processes sharing it: up to NPROC_MAX * NFD = 1024, so not a byte */
    u16 flags;
    struct pipe *pipe;
    u32 off;                    /* position (FT_TTY: the tty number) */
    u32 ino, mode;              /* FT_INODE: inode number and mode at open */
    u8 fs;                      /* FT_INODE: which mount (vfs.c) the inode belongs to */
};
struct umountreq { const char *path, *port, *dev, *type; };   /* SYS_mount: a filesystem server's port goes on a directory */
struct umountinfo { char path[48], port[16], dev[16], type[8]; };   /* SYS_mountinfo */
struct uupdate { u32 addr, size, flags, kvnum; char kver[16]; };   /* SYS_update INFO (D15; frozen, grows at the end) */
struct uproc {                  /* returned by SYS_procinfo */
    u32 pid, ppid, state, mem;
    char name[16];
    s32 nice;                   /* the base priority on the nice scale, -20 (most favoured) .. 19 */
    u32 pri;                    /* the effective level now, 0 (highest) .. 31; PRI_IDLE for pid 0 */
    u32 shared;                 /* D13: bytes of shared code it runs (one copy for all its users; not in mem) */
    u32 pgid;                   /* D16: its process group (rule 8: at the end) */
    u32 cpu;                    /* D72: 100 Hz ticks it was running at (sampled; slot 0, idle: the idle count) */
};
#define UPROC_FIRST 32          /* its first size (pid .. name): what a caller passing size 0 gets (D15 step 0) */
/* the first sizes of the other structs written into a program's memory (frozen, audit3 B3: never sizeof, which
 * grows with the struct): what a caller passing size 0 (every program built before D15) gets. Checked against the
 * structs' first fields in syscall.c (_Static_assert) and by tools/usize-test.sh */
#define USTAT_FIRST      28     /* ino .. links */
#define USTAT_SIZE       32     /* D49 8: and the device the kernel writes at offset 28 (the servers write the 28) */
#define UDIRENT_FIRST    72     /* ino, type, name[64] */
#define UMOUNTINFO_FIRST 88     /* path[48] .. type[8] */
#define UUPDATE_FIRST    32     /* addr .. kver[16] */
#define USTATFS_FIRST    20     /* struct ustatfs (fsproto.h) */
#define UMEMINFO_FIRST   16     /* SYS_meminfo's four words */
#define UMEMINFO_PROT    20     /* D60 11: and a fifth, memory protection: 0 none, 1 D41's, 2 full */
/* how many bytes a caller with a buffer of GIVEN bytes gets of a struct whose first size is FIRST and whose size is
 * NOW: 0 (given) -> first, below first -> 0 (refused), else at most now */
static inline u32 usize_n(u32 given, u32 first, u32 now)
{
    return !given ? first : given < first ? 0 : given < now ? given : now;
}

/* DESIGN D16: events (event.c). Fixed bits per process; objects carry masks of the waiting slots */
#define EV_IO    1u                     /* an object it registered on (tty, pipe, serial device, port) changed */
#define EV_SIG   2u                     /* a signal that runs a handler arrived */
#define EV_CHILD 4u                     /* a child ended or stopped */
#define EV_CON   8u                     /* init: a console wants a login, or the reset warning came */
struct upollfd { s32 fd; u16 events, revents; };    /* SYS_evwait's items: Linux's struct pollfd (frozen) */
#define POLLIN   0x0001                 /* poll's bits: Linux values (frozen) */
#define POLLPRI  0x0002                 /* on a port (D23 5.2): a message sent to it was cancelled since its owner last
                                         * saw a POLLPRI (an evwait that asked for it and reported it takes it as seen) */
#define POLLOUT  0x0004
#define POLLERR  0x0008
#define POLLHUP  0x0010
#define POLLNVAL 0x0020
#define POLLRDBAND 0x0080               /* on a port (D38): something was posted into its window since its owner looked */
#define POLLPORT 0x4000                 /* Zenix: fd is a port the caller owns; POLLIN = a message is queued */
#define EV_MAXITEMS 32
struct proc;
void ev_post(struct proc *p, u32 bits);
void ev_wake(slotmask *mask);                /* every slot in the mask gets EV_IO; the mask empties */
void ev_arm(slotmask *mask);                 /* the caller registers on an object and clears EV_IO */
long ev_block(u32 bits, int timed, u32 until, int restart);  /* 0 woken, -EINTR killed or a handler due */
long ev_wait_items(u32 uitems, u32 n, s32 timeout);
u16 vfs_poll(struct file *f);           /* registers the caller on the object (vfs.c) */
u16 port_poll(int port, u16 ev);        /* ipc.c: POLLIN, POLLPRI (taken as seen when ev asks for it) */
u16 serdev_poll(void);                  /* serial.c */
extern slotmask serdev_wait;
/* DESIGN D16: signals (signal.c). Numbers and default actions as Linux (frozen) */
#define SIGHUP   1
#define SIGINT   2
#define SIGQUIT  3
#define SIGILL   4        /* D57 K2: a guest's illegal or privileged instruction (no other process gets it) */
#define SIGKILL  9
#define SIGUSR1  10
#define SIGUSR2  12
#define SIGPIPE  13
#define SIGALRM  14
#define SIGVTALRM 26            /* (D57 22: GUEST_TIMER's; else as Linux: the default action ends the process) */
#define SIGTERM  15
#define SIGCHLD  17
#define SIGCONT  18
#define SIGSTOP  19
#define SIGTSTP  20
#define SIGTTIN  21
#define SIGTTOU  22
#define SIGWINCH 28
#define NSIG     32
#define SIGBIT(n) (1u << (n))
#define SIG_UNCATCHABLE (SIGBIT(SIGKILL) | SIGBIT(SIGSTOP))
#define SIG_URGENT (SIGBIT(SIGALRM) | SIGBIT(SIGVTALRM))    /* a guest's: handled in the middle of a server call too (D57 22) */
#define SIG_DUE(p) ((p)->sig_pend & ~(p)->sig_block)        /* a handler is due (only caught ones are pending unblocked) */
#define SIG_BLOCK   0
#define SIG_UNBLOCK 1
#define SIG_SETMASK 2
#define SA_RESTART  0x10000000u
struct usigaction {             /* SYS_sigaction (frozen, grows at the end; size first) */
    u32 size;                   /* USIGACT_FIRST or more */
    u32 handler;                /* 0 default, 1 ignore, anything else: caught (libz's table holds the function) */
    u32 mask, flags;            /* blocked while it runs; SA_RESTART */
    u32 entry;                  /* the program's entry for handlers (0: the one registered before) */
};
#define USIGACT_FIRST 20
struct sigframe {               /* written on the user stack for a handler, read back by sigreturn (frozen, grows at the end) */
    u32 size;                   /* SIGFRAME_FIRST */
    u32 regs[16];               /* d0-d7, a0-a6, a7 (the user stack pointer before the frame) */
    u32 pc;
    u32 ccr;                    /* the condition codes: the status register's low 5 bits */
    u32 sig;
    u32 blocked;                /* the blocked mask before the handler */
};
#define SIGFRAME_FIRST 84
#define SIG_STACK_ROOM (16u + 512u)    /* the frame leaves the guard (16 bytes) and 512 bytes below it (rule 5) */
void sig_send(struct proc *p, int sig);
long sig_group(int g, int sig, int check);
long sig_action(u32 sig, u32 uact);
long sig_procmask(u32 how, u32 set, u32 uold);
long sig_alarm(u32 t);
long sig_setpgid(int pid, int pg);
void sig_born(struct proc *p, struct proc *parent);     /* the group its parent asked for (setpgid -1, -2) */
void sig_deliver(u32 *rb, u32 nr);
long sig_return(u32 *rb, u32 f);
int may_signal(const struct proc *p);   /* syscall.c: 0, -ESRCH or -EACCES */
/* the one test on the return paths: anything for sig_deliver to do? */
#define SIG_WORK(p) (SIG_DUE(p) | (u32)(p)->killed | (p)->stop_req)

/* proc.c */
#define SLICE 5                 /* ticks (100 Hz) */
/* Priorities (DESIGN D10, architecture.md section 6): NLEVEL levels inside the kernel, 0 the highest; users see the
 * nice scale -20 (most favoured) .. 19, level = (nice + 20) * 4 / 5, so nice 0 is level 16. Every process has a base
 * (its nice) and an effective level: the base's level, or better while it serves a better client (priority
 * inheritance, ipc.c). The highest non-empty level runs; round robin within a level. */
#define NLEVEL      32
#define NICE_MIN    (-20)
#define NICE_MAX    19
#define NICE_SERVER (-10)               /* diskd, fsd, zfsd: above normal programs (level 8) */
#define PRI_IDLE    NLEVEL              /* pid 0 runs below every level */
#define NICE_LEVEL(n) ((u8)((((n) - NICE_MIN) * 4) / 5))
#define PRIO_PROCESS 0                  /* SYS_getpriority / SYS_setpriority: who is a pid (0: the caller) */
#define PRIO_PGRP    1                  /* not supported: -EINVAL (frozen, D16 rule 8) */
#define PRIO_USER    2                  /* who is a user id (0: the caller's real user id) */
#define NREG_MAX 1024           /* memory regions a process may hold at a time (D129, docs/d129-process-memory.md: its
                                 * table is a kernel block of its own, REG_FIRST entries at first, doubled when full;
                                 * 16 slots in every process slot until 2026-12-24) */
#define REG_FIRST 8
struct preg { u32 base, size; };
#define ENVMAX 1024
/* spawn's arguments (frozen): at most SPAWN_ARGC words and SPAWN_ARGBYTES bytes of text, the 0 after each word counted;
 * more is -E2BIG. Also the limit on a script's rewritten list (DESIGN D53 3.10). */
#define SPAWN_ARGC     256
#define SPAWN_ARGBYTES 8192
/* P_WAIT and P_IO are no longer entered (D16: wait and I/O block in P_EV); SYS_procinfo still reports a process in
 * P_EV as one of them (waiting for a child: P_WAIT, else P_IO), so the numbers programs know keep their meaning */
enum pstate { P_FREE = 0, P_READY, P_SLEEP, P_WAIT, P_IO, P_ZOMBIE, P_MSG, P_STOP, P_EV };
struct proc {                   /* start.S relies on the first three: */
    u32 *ksp;                   /*   offset 0 */
    u32 usp;                    /*   offset 4 */
    u32 entry;                  /*   offset 8 */
    int state;
    int pid, ppid;
    int exit_code;
    u32 wake;                   /* P_SLEEP: tick to wake at */
    u32 base, span;             /* the process's own memory: image+bss+stack, or (D129, a big program) its data part:
                                 * data, bss and its library's data; then its code and its stack are blocks of their
                                 * own, listed in reg */
    u32 kstk, ktop, ustk;       /* stack guard (proc.c): bottom and top of the kernel stack, bottom of the user stack
                                 * (0: none, pid 0); a guard pattern lies at each bottom */
    u32 stop;                   /* the top of the user stack (the arguments end there) */
    struct preg *reg;           /* D129: its blocks besides base/span, sorted by address, nreg in use of creg: the
                                 * memalloc'd regions, and a split program's code and stack (a kernel block the process
                                 * owns: freed with it) */
    u16 nreg, creg;
    u32 xcode, xsize;           /* D129: a split ZEXE/ZEXL program's own code block (0, 0: none) */
    u32 sblk;                   /* D129: the block the stack is, when it is one of its own (0: inside base/span) */
    u32 cwd_ino;
    char *cwd;                  /* the working directory as text (fsproto.h; a longer one is refused): a copy shared with
                                 * the processes that inherited it, counted (vfs.c cwd_hold, cwd_drop; audit OS-6) */
    struct file *fd[NFD];
    int killed;
    u8 exiting;                 /* in proc_exit: its own calls (FS_CLOSE) must not end it a second time */
    u8 stop_req, stop_rep;      /* stop asked for (acted on when the process next runs); the parent has been told it is stopped */
    u8 dbgf;                    /* D54 (kernel/dbg.c), DBGF_*: in the gap before priv (no BSS growth) */
    int priv;                   /* may use the raw disk (the filesystem server) */
    u16 uid, ruid, gid, umask;  /* effective and real user id, group id (inherited; a set-user-id program changes only uid); the filesystem server enforces the permissions */
    char *env;                  /* environment: NAME=value NUL ... NUL NUL, envlen bytes (at most ENVMAX) in a block
                                 * the process owns (freed with it); inherited by children. Was a 1 KB array in every
                                 * slot: 32 KB of BSS, given back for D16's memory (2026-10-26) */
    u16 envlen;
    u16 off;                    /* D10: the tick (low half) it last stopped running at to wait for something */
    struct proc *rnext;         /* run queue link */
    u8 queued;                  /* on the run queue (of level qlevel) */
    u8 qlevel;
    s8 nice;                    /* base priority, NICE_MIN .. NICE_MAX: inherited, lowered by anyone, raised by root */
    u8 blevel;                  /* NICE_LEVEL(nice), kept so that no path divides */
    u8 prio;                    /* effective level (0 highest): blevel, or a better client's while serving it */
    u8 slot;                    /* its index in procs[] (proc.c sets it with the slot; D60 stage 6: mmu.c's lookups
                                 * by slot need no division), in the gap before wait_msg */
    struct umsg *wait_msg;      /* P_MSG as a client: the request in flight */
    u8 ctty;                    /* controlling tty (1..NTTYS-1: a console or a pty): the tty of fd 0 at spawn, else the parent's */
    u8 wait_con;                /* in wait with WAIT_CONSOLE: a console switch posts it EV_CON */
    int wait_port;              /* P_MSG: as a server the port being listened on, as a client the port called */
    char name[16];
    u32 kill_at;                /* when the first kill came (a service process: 5 s later it ends even mid-request) */
    u8 svc_role;                /* D11: woken to load (SVC_ROLE_LOAD) or to keep a start's deadline (SVC_ROLE_WATCH) */
    u8 svc_depth;               /* D11: service loads under way in this process (at most 2 nested); its calls carry uid 0 */
    u8 call_ns;                 /* D11: the call in flight may not start a server (a no-start call, svc.c) */
    u8 left;                    /* D10: what was left of its slice then: woken, it goes before those that used theirs up */
    struct seg *seg;            /* D13: the shared code segment it runs (0: none, or a private copy) */
    u32 code, csize;            /* D13, a ZEX2 program: where its code is (the segment's or its own private copy); user
                                 * pointers into it may be read by system calls, never written (user_ok_rd) */
    u32 a5;                     /* D13: the a5 its code needs (the start of its data part; 0 for a ZEXE program; D72: a
                                 * ZEXL program's, its library's data part) */
    u32 cpu;                    /* D72: ticks it was the running process at (the 100 Hz tick's sample) */
    /* D16 (event.c, signal.c) */
    u32 ev_pending, ev_wait;    /* event bits (EV_*) that arrived / it waits for (0 when not in an event wait) */
    u32 sig_pend, sig_block;    /* signals (bit n: signal n) pending, blocked */
    u32 sig_catch, sig_ign, sig_rest;   /* handled by its program, ignored, restarted after the handler (SA_RESTART) */
    u32 sig_entry;              /* the program's entry for handlers (libz), registered by sigaction */
    u32 *sig_mask;              /* per signal: what is blocked while its handler runs (sa_mask); NSIG words from the
                                 * kernel heap at the first sigaction with a mask (0: all empty; 4 KB of BSS saved) */
    u32 alarm_at;               /* alarm: SIGALRM at this tick (while alarm_on) */
    int pgid;                   /* process group (inherited; no parent: its own pid) */
    u8 alarm_on;
    u8 sig_intr;                /* the system call gave up for a signal (a restart is possible, rule 4) */
    u8 kill_sig;                /* ended by this signal's default action: wait status 128 + it */
    u8 msg_cancel;              /* audit O9: a kill may take its call back while the message is still queued (sock.c) */
    /* supplementary groups (SYS_groups, owner 2026-10-31): inherited on spawn, kept across set-user-id; root sets them
     * (login, su, sudo from /etc/group). Each counts as its group in the filesystem servers' checks (UMSG_GROUPS) */
    u8 ngroups;
    u16 groups[NGROUPS];
    u32 grp_id;                 /* which list it holds: a new number at every set (0: none set), so that the cache
                                 * of a mount's search check (vfs.c mount_search) is keyed by uid, gid and this */    /* D57 (docs/d57-zine-guest.md 12.3, proc.c guest_*): a guest of ZINE's guest mode */
    struct umsg *srv_msg;       /* K-10 (ipc.c): the request it took last as a server, and whose it is */
    struct proc *srv_cli;
    u32 g4;                     /* K1: the long written at address 4 while it runs (0: not a guest) */
    u32 g0;                     /* ZINE-03: with protection on, the page of the kernel's its tree shows at address 0 (g4 in
                                 * it, read only): the real address 4 stays 0. 0: without protection */
    u32 gcia;                   /* D57 22: a guest's own page shown at the two CIAs' addresses (0: none) */
    u32 gblit;                  /* ... GUEST_BLIT's struct gblits, 0 none */
    u32 gtick;                  /* ... GUEST_TICKS' long, 0 none (cleared before its memory goes) */
    u8 gchips;                  /* ... GUEST_ALLOW was said for it (its children too) */
    u8 gsnd;                    /* ... GUEST_CHIPS 2: its writes to Paula's registers are done for it */
    u8 gheld;                   /* ... it writes CIA-A's timer B itself: the wheel leaves it alone (GUEST_TIMER 2) */
    u8 gstray;                  /* ... its reads of memory not its own that were let through (guest_access) */
    u32 upsp, upf;              /* ... its handler runs in the middle of a server call (signal.c sig_upcall): the kernel's stack
                                 * there (0: no), the frame it gives back */
    u8 *fpu;                    /* K3: its FPU state while another process runs (kernel heap, GFPU_BYTES; 0: none) */
    int nextpg;                 /* setpgid(-1 or -2, pg): the group its next program starts in, -1 one of its own (0: its own) */
    u8 nextfg;                  /* ... -2: the terminal's foreground too */
};
u32 vfs_new_grp_id(void);           /* vfs.c: the number of a list SYS_groups sets */
extern struct proc *procs;            /* nproc slots (proc_alloc, at boot) */
extern int nproc;
extern struct proc *current;
void proc_alloc(const struct bootinfo *bi);   /* the table, after mem_init and before mmu_setup */
void proc_init(void);
int proc_spawn(const char *path, char *const *argv, int argc,
               struct proc *parent, const int *stdio, int tty);
int proc_spawn_image(const void *img, u32 len, char *const *argv, int argc, int priv, int tty);   /* no parent; console tty, 0: the kernel log */
void schedule(void);
void proc_exit(int code) __attribute__((noreturn));
void proc_handover(int pid);           /* SYS_exit's second argument: the caller's child becomes its parent's (D18) */
#define WAIT_NOHANG   1       /* proc_wait flag: -2 if children exist but none has exited */
#define WAIT_UNTRACED 2       /* proc_wait flag: also report a child that has stopped, once (as ST_STOPPED) */
#define ST_STOPPED    0x114   /* proc_wait result for a stopped child (0x100 + 20, the SIGTSTP number) */
#define WAIT_CONSOLE  4       /* proc_wait flag, root only (init): also return ST_CONSOLE + n when console n was shown
                               * with nobody on it (it wants a login) */
#define ST_CONSOLE    0x200   /* ST_CONSOLE + n: see WAIT_CONSOLE; ST_CONSOLE + 0: load the Unicode font (CONUF_LAZY) */
int proc_wait(int pid, int flags);
void proc_stop(struct proc *p);       /* Ctrl-Z / jobctl: stop it when it next runs */
void proc_cont(struct proc *p);
void proc_reap_orphans(void);
void sched_tick(u16 sr, int tick);   /* the level-2 interrupt: counts the slice; switches if it cut into user code and one is wanted */
extern volatile u8 need_resched;     /* a process better than the running one is ready (or a sleeper is due) */
extern volatile u32 wake_min;        /* no sleeper or alarm is due before this tick (while ntimer) */
void resched(void);                  /* act on need_resched: switch only to a strictly better level */
void sleep_until(u32 tick);          /* current to P_SLEEP until tick (the caller then schedules) */
int proc_renice(struct proc *p, int nice);   /* set the base priority (clamped); the effective level follows */
void prio_raise(struct proc *p, u8 level);   /* inheritance: p serves a client at level: at least that until done */
void prio_recalc(struct proc *p);            /* p finished serving: back to its base or its best waiting client */
u8 ipc_best_client(int pid);                 /* ipc.c: the best level among clients waiting for or served by pid */
int user_ok_wr(const struct proc *p, u32 ptr, u32 len);   /* the process's own memory: it may be written */
int user_ok_rd(const struct proc *p, u32 ptr, u32 len);   /* ... or its shared code (D13): only read */
/* D60 5.7: a pointer the kernel follows only during the call (read, write, stat's buffer, a socket's buffers): the
 * process's own memory as above, or a window of a request it holds (p == current: a window's copy page is then the
 * client's again until the system call returns) */
int user_ok_call_wr(struct proc *p, u32 ptr, u32 len);
int user_ok_call_rd(struct proc *p, u32 ptr, u32 len);
u32 user_rd_extent(const struct proc *p, u32 ptr);        /* how many bytes from ptr on user_ok_rd allows (0: none) */
/* D129: p's table of blocks (sorted by address) */
int reg_below(const struct proc *p, u32 a);     /* the last entry starting at or below a, or -1 */
int reg_at(const struct proc *p, u32 a);        /* the entry whose block holds a (its end counts), or -1 */
int reg_user(const struct proc *p, u32 base);   /* the entry of the region SYS_memalloc gave at base, or -1 */
int reg_room(struct proc *p);                   /* room for one more entry: 0, -ENOMEM (the limit, or no memory) */
void reg_add(struct proc *p, u32 base, u32 size);       /* (after reg_room) */
void reg_del(struct proc *p, int i);
/* Stack guard (proc.c): a pattern at the bottom of every kernel and user stack, checked with the stack pointers at
 * every task switch, at every system call, at the tick when it interrupts user code and when a program faults.
 * stack_bad: 0, STK_KERNEL or STK_USER (ksp/usp: the stack pointers now; usp 0 = not known, only the guard).
 * stack_fail: says "pid N (name) overflowed its kernel/user stack" and kills it (exit 139), or panics for pid 0. */
#define STK_KERNEL 1
#define STK_USER   2
int stack_bad(const struct proc *p, u32 ksp, u32 usp);
void stack_fail(struct proc *p, int which);
#define STACK_GUARD0 0x5A53544Bu        /* the guard's first word ("ZSTK"), the one nearest the stack */
/* the cheap form for every system call and tick: the user stack pointer in bounds and the guard's first word intact;
 * the full check (all guard words, both stacks) runs at every task switch, and when this one fails */
/* (D57: a guest's tasks run on stacks in its regions: outside the stack block it is suspect, and stack_bad accepts it) */
static inline int stack_user_suspect(const struct proc *p, u32 usp)
{
    return p->ustk && (usp < p->ustk + 16 || usp > p->stop || *(const u32 *)(unsigned long)p->ustk != STACK_GUARD0);
}
void ready(struct proc *p);         /* make a blocked process runnable; a stopped one stays stopped (D16 rule 2) */
extern int ntimer;                  /* sleepers (P_SLEEP) plus alarms set: gates the tick's scan (D16 rule 3) */
void proc_kill(struct proc *p);       /* killed: 1 a kill, 2 a fault (139), 3 a second kill (at once) */
int kill_status(const struct proc *p);   /* the exit status of a killed process: 139 a fault, 128 + n signal n, 130 */
int proc_kill_now(void);              /* the end of a system call: is current killed and may it end now? */
struct proc *proc_by_pid(int pid);

/* ipc.c: ports and messages. A message lives in the sender's memory; only
 * pointers move (no MMU, so the server reads and writes the client's
 * buffers directly). The sender is blocked until the server replies. */
#define NSVC  12               /* D11 service entries (svc.c); port slots 0..NSVC-1 are their held ports */
#define NPORT (NSVC + 28)       /* the held ports, then 28 ordinary ones (16 until 2026-12-25: about 13 desktop programs) */
#define MSG_QUEUED  1
#define MSG_SERVING 2
#define MSG_DONE    3
struct umsg {
    struct umsg *next;          /* kernel: queue link */
    int from, server;           /* kernel: client pid, serving pid */
    u32 state;                  /* kernel: MSG_* */
    s32 result;                 /* set by the server's reply */
    u32 type;
    u32 a[4];                   /* arguments, free use */
    u16 uid, gid, umask;        /* kernel: the caller's identity, for the filesystem server */
    u16 kflags;                 /* kernel: UMSG_KERNEL if the kernel sent it for a system call (ipc_kcall), else 0 */
    struct proc *client;        /* kernel: who is waiting for the reply */
};
struct port {
    int used, owner;            /* owner 0: a held port (D11) whose server is not running */
    u32 gen;                    /* how many times this slot was created: part of the port number (audit G1) */
    struct proc *op;            /* the owner's slot (valid while owned: a dying owner's ports are closed or held) */
    char name[16];
    struct umsg *head, *tail;
    struct proc *waiter;        /* server blocked in recv */
    slotmask evw;               /* D16: the slots polling it (SYS_evwait with POLLPORT) */
    u32 ncancel, nseen;         /* D23 5.2: cancels of messages sent to it; how many its owner saw (POLLPRI) */
    u32 pbuf, psize;            /* D38: the owner's post window (SYS_post POST_BUF), 0: none */
    int pfrom;                  /* the port whose owner alone may post into it */
    u32 npost, nseenpost;       /* posts into it; how many its owner saw (POLLRDBAND) */
    u8 exact;                   /* D60 5.8: its server asks for what it touches (PEER_EXACT): no lend of the whole client */
};
extern struct port ports[NPORT];
#define PORT_ID(i) ((int)((ports[i].gen << 8) | (u32)(i)))     /* a port number: (generation << 8) | slot */
int port_create(const char *name, int owner);
int port_slot(const char *name);                /* the slot of a port by name, -1 if none */
int port_find(const char *name);
struct proc *port_owner(int port);             /* the process that owns a port, 0 if none */
long ipc_call(int port, struct umsg *m);       /* SYS_call: kflags 0 */
/* the kernel's own requests (vfs.c, sock.c, drv.c): kflags UMSG_KERNEL | KFL (0, or UMSG_LINKS from vfs.c, DESIGN
 * D26); ns: SVC_NS_*. D23's UMSG_CANCEL is ORed in by call() itself, never passed here (agreed in D26 step 0) */
long ipc_kcall(int port, struct umsg *m, int ns, u16 kfl, u8 kp);
/* kp, D60 stage 2 (docs/d60-full-protection.md 5.4): which of the kernel's protocols m is, so that its buffers are
 * known (copied into the server's slot or lent as windows while protection is on); internal, not frozen */
#define KP_PROG 0                       /* a program's SYS_call: nothing declared */
#define KP_FS   1                       /* fs_call_k (vfs.c): FS_* */
#define KP_NET  2                       /* net_call (sock.c): NET_* with a struct netreq; drv.c's NETDRV_* blocks */
long ipc_wait(struct umsg *m);                 /* the caller's m is queued: wait for the reply (and take a D11 role) */
void ipc_enqueue(struct port *p, struct umsg *m, int front);
void ipc_unqueue(struct port *p, struct umsg *m);
void ipc_cancel(struct proc *p);       /* audit O9: a kill takes back p's queued call (msg_cancel), -EINTR */
void ipc_cancel_mark(struct proc *p);  /* D23 5.1: a kill marks p's call in flight UMSG_CANCEL (the call still waits) */
void ipc_finish(struct umsg *m, s32 result);
int ipc_serving(int pid);                      /* is pid serving a request now? */
#define UMSG_KERNEL 1
#define UMSG_NETREPLY 2                 /* D19: answered by the network server's NETSRV_REPLY (sock.c), internal */
/* 4 UMSG_CANCEL (D23) and 8 UMSG_LINKS (D26) are in fsproto.h, where the servers see them */
struct proc *ipc_client(struct umsg *m);       /* the client of m if it is in flight and served by current, else 0 */
/* D60 stage 2: the kernel's record of the request m names (a server's copy in its inbox while protection is on, else
 * the message itself), if it is in flight and served by current; else 0 */
struct umsg *ipc_rec(struct umsg *m);
struct umsg *ipc_recv(int port, int wait);
struct umsg *ipc_replyrecv(struct umsg *m, s32 result, int port);
long ipc_reply(struct umsg *m, s32 result);
void ipc_proc_exit(int pid);

/* svc.c: the service manager (DESIGN D11, docs/d11-service-manager.md) */
#define SVC_TEXT 80                     /* a program and its arguments: at most 80 bytes of text, 6 words */
#define SVC_REGISTER 1                  /* SYS_svc op | nice << 8, name, program text (root) */
#define SVC_REMOVE   2                  /* op, name (root) */
#define SVC_SELF     3                  /* op -> how many times the caller's entry was started, 0 if not a service */
#define SVC_SAVE     4                  /* op, buffer, length: the started server leaves a table for its next start */
#define SVC_LOAD     5                  /* op, buffer, length -> the bytes of that table copied (0: none) */
#define SVC_OPENS    6                  /* op, buffer, length -> inode numbers the kernel holds open on the caller's mount */
#define SVC_MIDREQ   0x10000            /* SVC_SELF: the last end was in the middle of a request */
#define SVC_SAVED    512                /* the most a server may save */
#define SVC_EXIT_DAMAGED 86             /* a server's exit status: its saved table is damaged (an essential one: panic) */
#define SVC_NS_CLOSE 1                  /* no-start call: dropped if stopped, queued while loading or starting */
#define SVC_NS_SKIP  2                  /* no-start call: answered -ECONNRESET unless a server runs */
#define SVC_ROLE_LOAD  1
#define SVC_ROLE_WATCH 2
long svc_call(int slot, struct umsg *m, int ns);   /* a call to a held port with no server */
long svc_role(struct umsg *m);          /* the caller was woken to load or watch for the port of its call */
int svc_handover(int slot);             /* port_create of a registered name: the started process takes its port */
struct proc *svc_proc(int slot);        /* who works for a held port now (the loader or the starting server) */
void svc_exit(struct proc *p);          /* p is dying: the entries it served, loaded or watched */
void svc_hurry(void);                   /* the reset warning or reboot began: no more back-off, sleeping loaders go on */
void svc_born(int pid);                 /* proc_load made the server of the load under way in current */
long svc_sys(u32 op, const char *name, const char *text);
long svc_data(u32 op, void *buf, u32 len);   /* SVC_SAVE, SVC_LOAD */
int svc_is(const char *name);           /* is current the process the kernel started (or runs) for that service? */
int svc_pid(const char *name);          /* the running server of a service (its port open), 0 if none */

/* sock.c: sockets (DESIGN D19, docs/d19-network.md 4.1-4.3; the protocol in netproto.h) */
#define NSOCK 32                        /* kernel socket objects, shared by every process (a few kept for root) */
long sock_sys(u32 opw, u32 fd, u32 ureq);
long netsrv_sys(u32 op, u32 a, u32 b);
long sock_rw(struct file *f, void *buf, u32 n, int write);
u16 sock_poll(struct file *f);
void sock_release(u32 i);               /* the socket file's last close */
void sock_server_gone(void);            /* the "net" server ended (svc.c): a new epoch, every socket dead */
void sock_server_started(void);         /* current took the "net" port over (svc.c): the watchdog's server */
void sock_tick(void);                   /* the tick (main.c): the network watchdog (audit O9) */
extern u32 net_epoch;
/* drv.c: the network's drivers (DESIGN D19 2.3, 2.4; DRV_* in netproto.h) */
long drv_sys(u32 op, u32 a, u32 b);
void drv_exit(struct proc *p);          /* p is dying: its claims end (the network server's end ends them all) */
extern u8 aud_valid;                    /* D60 6.2: DRV_AUDIO's channels whose pointer the kernel checked */
void drv_freed(u32 lo, u32 hi);         /* mem.c, when aud_valid: a block freed; a channel playing from it stops */
int port_exact_of(int pid, const char *name);   /* ipc.c: pid holds port name, marked PEER_EXACT */
int chip_ok(u32 a, u32 n);              /* gcon.c: [a, a + n) lies in chip RAM */

/* vfs.c */
struct file *file_new(int type);
struct file *file_dup(struct file *f);
void file_close(struct file *f);
int fd_install(struct proc *p, struct file *f);
long vfs_read(struct file *f, void *buf, u32 n);
long vfs_write(struct file *f, const void *buf, u32 n);
struct ustat;
struct exec_src {                       /* a program file being loaded (fs_exec_open .. fs_exec_close) */
    int m; long ino; struct ustat st;
    struct exec_src *next;              /* the loads in progress (D11) */
    u32 gen;                            /* D13: the mount's generation at the open */
    u8 stale;                           /* D13: the file may have changed since the open: never enter it as a segment */
    u8 wopen;                           /* D13: it was open for writing at the open: load a private copy */
};
long fs_exec_open(const char *path, const struct proc *parent, struct exec_src *x);
long fs_exec_read(const struct exec_src *x, u32 off, void *dst, u32 n);
void fs_exec_close(struct exec_src *x);            /* FS_CLOSE for an fs_exec_open that succeeded */
long vfs_opens(const char *pname, int port, u32 *out, u32 max);
u32 vfs_mount_gen(int m);                       /* D13: changes on every mount and server restart (0: not mounted) */
void vfs_server_started(const char *pname);     /* D13: a filesystem server (re)started on that port (svc.c) */
/* seg.c: shared code segments (DESIGN D13, docs/d13-shared-code.md sections 6-7) */
#define NSEG 12                 /* (D72: the kit's library takes one too) */
struct seg {
    u32 code, size;             /* the shared part in memory; code 0: the slot is free */
    u32 sum;                    /* its add-and-rotate checksum, taken after loading */
    u16 refs;                   /* processes running it */
    u8 listed;                  /* found by seg_find: the key still names an unchanged file */
    u8 m;                       /* the key: mount slot, generation, inode, size, modification time */
    u32 gen, ino, fsize, mtime;
    u8 world;                   /* DESIGN D60 section 4: the file is readable by everyone (o+r): global pages */
    u16 sure;                   /* K-09: seg_doubt + 1 when its sum was last found right (0: never) */
};
extern u16 seg_doubt;
u32 seg_sum(u32 code, u32 size);
struct seg *seg_find(const struct exec_src *x, u32 size, const char *path);   /* a reference to a listed, intact one */
struct seg *seg_enter(const struct exec_src *x, u32 code, u32 size, u32 sum, const char *path, int *made);   /* list
                                 * it, or the one listed meanwhile (made 0: the caller frees its copy); 0: private */
void seg_put(struct seg *s);                    /* drop a reference; the last one frees the code */
void seg_disown(struct proc *p);                /* D54: the segment only p runs becomes its private copy */
void seg_unlist(int m, long ino);               /* file ino (-1: every file) of mount m may have changed */
int seg_busy(int m, const struct ustat *st);    /* a segment of that file exists (ETXTBSY) */
int seg_any(void);                              /* a segment loaded from any mount exists (D26: name_ino) */
void seg_stats(u32 *bytes, u32 *saved);         /* shared code in memory, and what sharing it saves */
void seg_crash(struct proc *p, u32 pc);         /* a process running shared code faulted: is the code intact? */   /* SVC_OPENS: the inodes held open on that mount */
/* the paths: FS_PATHMAX-byte buffers of the kernel's, each the walk's own: their contents change */
long vfs_open(char *path, int flags);
long vfs_stat(u32 op, char *path, struct ustat *st, u32 n);   /* FS_STAT or FS_LSTAT; n >= USTAT_SIZE: the device too (D49) */
long vfs_fstat(struct file *f, struct ustat *st, u32 n);   /* n >= USTAT_SIZE: the device too (D49 8) */
long vfs_chdir(char *path);
long vfs_lseek(struct file *f, s32 off, u32 whence);
long vfs_statfs(void *out, u32 mount);
long vfs_mount(const struct umountreq *r);
long vfs_umount(const char *path);
long vfs_mountinfo(u32 index, struct umountinfo *out);
long vfs_path1(u32 op, char *p, u32 a2, u32 a3);   /* chmod/utimes/lstat/readlink on a path */
long vfs_link(u32 op, char *a, char *b);
#include "clock.h"
extern struct wclock wclock;        /* SYS_time, SYS_settime (main.c, clock.h) */
extern struct proc *vfs_hold;           /* D29: zine's sync and session: other processes' filesystem requests wait */
long vfs_sync(int how);                /* VS_* bits; the network mounts last (D23 5.4) */
#define VS_REBOOT  1                    /* SYS_reboot: each server at most 5 s (then the tick resets) */
#define VS_LOCALS  4                    /* D29 ZINE: refused (-EIO) when any local mount's sync fails, not only / */
#define VS_BOUNDED 2                    /* FS_SYNC a0 1 to the network mounts: answer within 2 s (reboot, reset warning) */
long vfs_mkdir(char *path);
long vfs_unlink(char *path);
long vfs_rmdir(char *path);
long vfs_rename(char *from, char *to);
long vfs_readdir(struct file *f, struct udirent *out);
long vfs_readdirs(struct file *f, u32 buf, u32 size);    /* D49: SYS_readdirs */
long vfs_pipe(int fds[2], u32 flags);   /* flags: 0 or O_NONBLOCK (both ends) */
extern char *const cwd_root;            /* audit OS-6: the built-in "/" (never counted, never freed) */
void cwd_hold(char *s);                 /* one more process shares the working directory's text s */
void cwd_drop(char *s);                 /* one fewer: the last frees it */

/* tty.c */
void tty_init(void);
void tty_input(u8 c);                   /* to the tty of the console on the screen */
long tty_read(int tty, void *buf, u32 n);
#define TTY_RAW    1                    /* no line editing, no echo: bytes as they come */
#define TTY_NOSIG  2                    /* ^C is delivered as a byte, not a kill */
void tty_setmode(int tty, int mode, int owner_pid);
int tty_getmode(int tty);
void tty_inject(int tty, const char *s);   /* bytes into the input queue, bypassing the line discipline */
void tty_release(int pid);
int tty_take_intr(int tty);             /* and clear: was ^C typed with nobody to kill? */              /* a process exited: undo its mode */
long tty_write(int tty, const void *buf, u32 n);
void tty_setfg(int tty, int id, int group);   /* the foreground: a pid, or (group) a process group; 0 nobody */
int tty_fgpid(int tty);                 /* the foreground's pid when it is a single process, else 0 */
int tty_in_fg(int tty, const struct proc *p);   /* p is the tty's foreground (its group, or it), or nobody is set */
u16 tty_poll(int tty);                  /* D16: POLLIN when a read would not wait (registers the caller); POLLOUT */
int tty_of(const struct proc *p);
/* DESIGN D20 7.2: pseudo-terminals (tty.c) */
long pty_alloc(void);                   /* /dev/ptmx: a free pty, owned by the caller -> its tty number, or -EAGAIN/-ENOMEM */
long pty_slave_ok(int n);               /* /dev/pts/n may be opened by the caller -> its tty number, or -errno */
void tty_opened(int type, int tty);     /* a new file of type FT_TTY or FT_PTM names this tty: counted */
void tty_closed(int type, int tty);     /* its last close (the master's hangs the slave up) */
void tty_gc(int tty);                   /* a pty nobody names any more is freed */
long ptm_read(int tty, void *buf, u32 n, int nonblock);
long ptm_write(int tty, const void *buf, u32 n, int nonblock);
u16 ptm_poll(int tty);
int tty_size(int tty);                  /* rows << 16 | columns: a console's screen, or a pty's size */
long tty_ctl(struct file *f, u32 op, u32 arg);   /* SYS_ttyctl */
void tty_spawned(struct proc *p, int parent_ctty);   /* the session leader rule (D20 7.2) */
void tty_lead_move(int from_pid, int to_pid);  /* D18's step-aside: the leader's role moves with the child */
void tty_proc_gone(struct proc *p);     /* p is a zombie: its leadership ends, an unused pty is freed */

/* syscalls: TRAP #0, number in d0, args d1-d3, result in d0 */
#define SYS_exit    1    /* status; a2 (DESIGN D18): a child's pid, made the parent's child first (0: none) */
#define SYS_write   2
#define SYS_yield   3
#define SYS_getpid  4
#define SYS_spawn   5
#define SYS_wait    6
#define SYS_sleep   7
#define SYS_open    8
#define SYS_close   9
#define SYS_read    10
#define SYS_lseek   11
#define SYS_readdir 12
#define SYS_stat    13
#define SYS_fstat   14
#define SYS_chdir   15
#define SYS_getcwd  16
#define SYS_pipe    17   /* int fds[2], flags (0, or O_NONBLOCK for both ends: Linux's pipe2; D20 step 4) */
#define SYS_memalloc 18   /* size, flags (MEMA_CHIP chip RAM, DESIGN D38: the display server's screen; MEMA_LOW below 16 MB,
                           * d29 16.19: ZINE's loader; other bits ignored) */
#define MEMA_CHIP    1
#define MEMA_LOW     2
#define MEMA_NREG    0x100     /* D129: with a size of 0 (which every kernel before answered with 0): how many regions a
                                * process may hold on this kernel (NREG_MAX); malloc asks once */
#define SYS_memfree  19
#define SYS_ticks   20   /* 0 -> the 100 Hz tick count (wraps); 1 -> whole seconds since boot (unsigned, F9); 2 -> CLOCK_* bits;
                          * 3 -> microseconds into the current second, 0-999,999 (D96: the tick's count and the E-clock
                          * since the tick; clock.h) */
#define CLOCK_RTC   1    /* SYS_ticks 2: the battery clock set the time at boot (D21 8.3) */
#define CLOCK_NET   2    /* SYS_ticks 2: set this boot from a checked source (SYS_settime's second argument 1: sntp) */
#define CLOCK_LOCAL 4    /* SYS_ticks 2: D121: the battery clock's boot time was local time, corrected to UTC (SYS_settime 2) */
#define SYS_procinfo 21
#define SYS_meminfo 22
#define SYS_setfg   23
#define SYS_kill    24
#define SYS_mkdir   25
#define SYS_unlink  26
#define SYS_rmdir   27
#define SYS_rename  28
#define SYS_port_create 29
#define SYS_port_find   30
#define SYS_call        31
#define SYS_recv        32
#define SYS_reply       33
#define SYS_blk_read    34
#define SYS_blk_write   35
#define SYS_hrtime      36   /* E-clock ticks since boot (709379 Hz PAL, 715909 NTSC) */
/* 39 and 40 (the workspace shell requests) and 68 (the login session) were removed in audit batch E: free */
#define SYS_statfs      43   /* filesystem usage of the root: struct ustatfs* */
#define SYS_sync        44
#define SYS_ttymode     45   /* a1 = TTY_* flags for this process's tty */
#define SYS_ttyinfo     46   /* rows << 16 | columns */
#define SYS_envset      47   /* replace this process's environment (inherited by children) */
#define SYS_envget      48
#define SYS_dup         49   /* lowest free fd >= 3 referring to the same file */
#define SYS_dup2        50
#define SYS_ttyintr     51   /* did the user type ^C while this process (a shell) was the one running? */
#define SYS_chmod       52   /* path, mode */
#define SYS_link        53   /* existing, new */
#define SYS_symlink     54   /* target text, link path */
#define SYS_readlink    55   /* path, buffer, max */
#define SYS_utimes      56   /* path, modification time */
#define SYS_lstat       57   /* like stat, but a final symbolic link is not followed */
#define SYS_time        58   /* seconds since 1970 (UTC) */
#define SYS_settime     59   /* t, 0 (clears the CLOCK_* bits) or 1 (from a checked source: sets CLOCK_NET); D121: 2, the
                              * battery clock's boot time was local: t is it in UTC (once a boot, only while the clock is
                              * the battery clock's alone; keeps CLOCK_RTC, adds CLOCK_LOCAL; else -EALREADY) */
#define SYS_isatty      60
#define SYS_getuid      61
#define SYS_getgid      62
#define SYS_setuid      63   /* root: to anyone; others: only back to their own id */
#define SYS_setgid      64
#define SYS_umask       65   /* mask -> old mask */
#define SYS_chown       66   /* path, uid, gid (-1 keeps one): root only */
#define SYS_geteuid     67
#define SYS_fd_info     76   /* drive -> bit 0 drive present, 1 disk inserted, 2 write protected; sectors << 8 (disk server only) */
#define SYS_fd_rw       77   /* lba | drive << 28 | write << 27, count, buffer -> 0 or -1 (disk server only) */
#define SYS_input       74   /* s32[4] <- mouse dx, dy (since the last call), mouse buttons, joystick bits (0 up, 1 down, 2 left, 3 right, 4 fire, 5 second button) */
#define SYS_klog        73   /* offset, buffer, length -> characters of the kernel log copied (0 = nothing more) */
#define SYS_blk_ram     42   /* where the boot ramdisk is: u32[2] = address, size (disk server only); D60 stage 3, a2 not 0:
                              * a2 sectors from sector a1 (bit 31: write) to or from buffer a3, copied by the kernel (with
                              * memory protection on only, else -EINVAL) */
#define SYS_blk_size    41   /* sectors on the disk (disk server only) */
#define SYS_jobctl      75   /* pid, op: 0 = stop, 1 = continue (own processes, or root) */
#define SYS_mount       69   /* struct umountreq*: put a running filesystem server on a directory */
#define SYS_umount      70   /* path: tell the server to quit and remove the mount */
#define SYS_mountinfo   71   /* index, struct umountinfo*: 0, or -1 past the end */
#define SYS_blk_flush   72   /* make everything written so far durable (disk server only) */
#define SYS_replyrecv   38   /* reply to a message and wait for the next, in one trap */
#define SYS_ttymirror   37   /* root: 0 = stop copying screen output to the serial port, 1 = copy again; D131: 2 = what
                              * the port receives is no longer typed on the console (nor the 0x1d hook's), 3 = again */
#define SYS_getpriority 78   /* which (PRIO_*), who -> 20 - nice (1 .. 40, never a negative errno's range), or -errno */
#define SYS_setpriority 79   /* which, who, nice: anyone lowers their own processes, only root raises */
#define SYS_reboot      80   /* note (0, BOOTNOTE_AMIGAOS, BOOTNOTE_ZENIX, REBOOT_HALT): root only; sync, stop disk writes, reset (or halt) */
#define SYS_svc         81   /* op (SVC_*), arg, buffer: the service manager (D11, svc.c) */
#define SYS_update      82   /* op (UPD_*), a, b: the update bundle, the kernel's version, the update note (D15) */
/* DESIGN D16, events and signals (docs/d16-events-and-signals.md). SYS_kill's third argument 1: the new form (pid, sig;
 * sig 0 only asks whether it exists; pid 0 the caller's group, -g group g); 0: the old form, as before. SYS_setfg's
 * second argument 1: the foreground is a process group. SYS_jobctl's stop and continue are SIGSTOP and SIGCONT. */
#define SYS_evwait      83   /* struct upollfd *, count, timeout in ticks (-1: none) -> items ready, 0, -EINTR */
#define SYS_sigaction   84   /* sig, struct usigaction * (0: only ask) -> old disposition: 0 default, 1 ignored, 2 caught */
#define SYS_sigprocmask 85   /* how (SIG_BLOCK ...), set, u32 *old (0: none) */
#define SYS_sigreturn   86   /* the frame the entry was given: back from a handler (returns the frame's d0) */
#define SYS_alarm       87   /* ticks (0: off) -> ticks the previous alarm had left */
#define SYS_setpgid     88   /* pid (0: self; SETPG_NEXT, SETPG_NEXTFG), pgid (0: pid): oneself or one's own children */
#define SETPG_NEXT   -1  /* ... the next program the caller spawns (one spawn, also one that fails): it starts in that group */
#define SETPG_NEXTFG -2  /* ... which is also the terminal's foreground from its start */
#define SYS_console     89   /* op (CON_*), value: the text console's settings (the 2 MB diet, D14 section 11) */
#define CON_COLOURS     1    /* value 2, 4, 8 or 16: set (root only); 0: ask -> the colours shown now */
/* DESIGN D20 4.5 (frozen): the op word is op | (fd + 1) << 8; the ops below name their console by that descriptor
 * (a console that is the caller's controlling tty, where it is in the foreground, or any console for root) */
#define CON_FD_SHIFT    8
#define CON_FONT        2    /* a2 PSF1 data (mode 0, height 8, 2,052 bytes), a3 its size; a2 0 drops it -> 0 */
#define CON_RULES       3    /* a2 the new bits, a3 the mask of bits to change (0 asks) -> the bits before */
#define CONR_PCCTRL     1    /* bytes 1-31 but BEL BS HT LF CR ESC stored and drawn as glyphs; NUL ignored */
#define CONR_WRAPNOW    2    /* writing the last column wraps at once */
#define CONR_CLRHOME    4    /* ESC[2J also homes the cursor */
#define CONR_BRIGHT     8    /* SGR 1 is the bright foreground (colour + 8), not bold; 22 and 0 end it */
#define CONR_ICE        16   /* SGR 5 and 6 the bright background (colour + 8), 25 ends it */
#define CONR_CGAPAL     32   /* the CGA/VGA palette while this console is shown */
#define CONR_LFONLY     64   /* LF moves down one row, same column (no CR) */
#define CONR_8BIT       128  /* DESIGN D28: 8-bit mode with Topaz (no UTF-8; the keys Latin-1), as a CON_FONT implies */
#define CONR_ALL        255
#define CON_UFONT       4    /* DESIGN D28 7: no descriptor; root; a2 ZCF1 data, a3 its size; a2 0 drops it -> 0 */
#define CONUF_LAZY      1    /* CON_UFONT a2 0, a3 this: none now, init asked for it at the first character (OS-5) */
/* DESIGN D24 6.1-6.3 (the remote control; frozen): root only (-EPERM), named by any console's descriptor. CON_READ,
 * CON_LINE and CON_INPUT's text: a console never used is -ENXIO (nothing is allocated); raw keys act as the real
 * keyboard does (Amiga+Fn to an unused console allocates it and asks init for a login). Op 4 is D28's CON_UFONT. */
#define CON_READ        5    /* a2 struct uconread *, a3 the cells' form (CONRF_*) -> the cell bytes written */
#define CONRF_CELL3     0    /* 3 bytes a cell: the stored byte (a cell above U+00FF: its low byte), CONA_*, colour */
#define CONRF_CELL4     1    /* DESIGN D28: 4 bytes a cell: the 16-bit value (big-endian), CONA_*, colour */
#define CON_LINE        6    /* a2 a display line, a3 struct uconline * -> the pens written; -ENXIO: not shown */
#define CON_INPUT       7    /* a2 the bytes, a3 count | kind << 16 (CONI_*; count at most 256) -> how many taken */
#define CONI_RAW        0    /* raw Amiga key codes into the keyboard path (the shown console) */
#define CONI_TEXT       1    /* text into that console's tty, as the serial line's bytes */
#define CONI_MOUSE      2    /* DESIGN D38: the mouse: records of 3 bytes, dx and dy (signed counts), the buttons (bit
                              * 0 left, 1 right, 2 middle; held until the next record) -> the bytes taken */
#define CONI_JOY        3    /* DESIGN D139: the joystick in port 2: a byte, CON_JOY's bits, held (beside the real one's)
                              * until the next -> 1 */
#define CONI_MAX        256
struct uconread {            /* CON_READ: the caller fills size, cells, ncells; the kernel the rest */
    u32 size;                /* the caller's size of this struct (0: the first size); back: the bytes filled */
    u32 cells;               /* where the cells go: rows x cols of 3 bytes (glyph, CONA_* bits, colour) */
    u32 ncells;              /* its size in bytes: at most that many are written */
    u16 rows, cols, crow, ccol;     /* the grid and the cursor */
    u32 changes;             /* raised on every write, font or rules change, switch or scrollback move */
    u8 flags;                /* CONRD_* */
    u8 csize;                /* bytes a cell: 3, or 4 (CONRF_CELL4) */
    u16 pad;
};
#define UCONREAD_FIRST  28
#define CONRD_SHOWN     1    /* the console on the display */
#define CONRD_FONT      2    /* an 8-bit font is loaded (CON_FONT): each glyph is that font's, CP437 for the PC's */
#define CONRD_BACK      4    /* the display shows its scrollback (the grid is the live screen) */
#define CONRD_CURSOR    8    /* the cursor is shown */
#define CONA_INV        1    /* a cell's attribute bits: inverse, underline, bold */
#define CONA_UND        2
#define CONA_BOLD       4
struct uconline {            /* CON_LINE: the caller fills size, pens, npens; the kernel the rest */
    u32 size;                /* the caller's size of this struct (0: the first size); back: the bytes filled */
    u32 pens;                /* where the line goes: one pen a pixel */
    u32 npens;               /* its size: at most that many are written (0: only the display's facts) */
    u16 width, height, depth, pad;  /* pixels, display lines, planes */
    u32 generation;          /* raised when the depth, the planes or the palette change */
    u16 palette[16];         /* pens 0 .. 2^depth - 1 as the next frame shows them, 12 bits 0x0RGB; the rest 0 */
};
#define UCONLINE_FIRST  56
/* DESIGN D38 step 2 (gcon.c; frozen): a console in graphics mode for a display server. CON_GRAB: root, the console
 * named by the op word's descriptor; a2 struct ucongrab -> a new descriptor whose reads give struct ugevent records
 * (whole ones; waits unless O_NONBLOCK) and whose poll gives POLLIN; its last close gives the console back. -EBUSY: a
 * console is grabbed already; -ENODEV: no display. CON_GACK: the grab's descriptor in the op word; a2 the number of
 * the GEV_RELEASE being answered: the server has let go of the screen and the blitter (-EINVAL: none asked, or an
 * older one). No answer within 1 s: the kernel switches anyway and logs it. */
#define CON_GRAB        8
#define CON_GACK        9
/* D38 (zdesk's mouse setting): CON_MOUSE on the grab's descriptor, a2 THRESHOLD | MULTIPLIER << 8: in each frame, the
 * mouse's counts beyond THRESHOLD (0..127) along an axis count MULTIPLIER (1..8) times; 1 is none. A grab starts
 * without. -EINVAL out of range, -EBADF not the grab's descriptor. D61 (docs/d61-mouse.md): a3 not 0 is a struct
 * umouse in the caller's memory (a2 then 0, else -EINVAL): the pointer's units, bounds, speed, acceleration, sprite scale and
 * hot spot, and where it goes; -EFAULT, -EINVAL out of range. A grab starts in hires pixels and frame lines, gains
 * 0x200 across and 0x100 down, as D38's. */
#define CON_MOUSE       10
struct umouse {              /* D61: CON_MOUSE's a3 (kernel/pointer.h has the arithmetic) */
    u16 size;                /* UMOUSE_FIRST or more */
    u16 gainx, gainy;        /* the pointer's units a mouse count across and down, in 256ths (1..0x1000) */
    u16 mult;                /* in a frame, the counts beyond `thresh` along an axis count mult/256 times (0x100..0x800;
                              * 0x100 is no acceleration) */
    u8 thresh;               /* 0..127 */
    u8 shift;                /* the sprite: x >> (shift & 3) is its hires pixel, y >> (shift >> 2) its frame line (0..15) */
    u16 w, h;                /* the pointer stays in 0..w-1, 0..h-1 (1..4096): GEV_* records' x, y are these units */
    short x, y;              /* where it goes now (clamped); negative: where it is */
    s8 hotx, hoty;           /* the sprite's hot spot: hires pixels, frame lines (as ucongrab's) */
};
#define UMOUSE_FIRST    20
_Static_assert(sizeof(struct umouse) == UMOUSE_FIRST, "umouse is 20 bytes");
/* DESIGN D28 22: the text console's mode, every console's (no descriptor; root to set): a2 CONM_HIRES (32 rows PAL,
 * 25 NTSC) or CONM_LACE (interlaced: 64 and 50), CONM_ASK asks -> the mode shown now. -EBUSY while a display server
 * has the screen, -ENOMEM (the screen's chip RAM or the consoles' grids), the display as it was. Each console's
 * foreground gets SIGWINCH. */
#define CON_JOY         18   /* DESIGN D139 5: the grab's descriptor: the joystick in port 2 as SYS_input's fourth word; 0 while
                              * another console is shown */
#define CON_MODE        11
#define CONM_HIRES      0
#define CONM_LACE       1
#define CONM_ASK        0xFF
/* D62 (docs/d62-screen-modes.md 3): a2 may add CONM_PAL or CONM_NTSC, the video standard (the console's and the
 * desktop's: one beam); only an ECS/AGA Agnus switches (-ENODEV the other one on OCS); the answer then is the mode |
 * the standard's bit. CONM_INFO (any process) -> the mode | the standard's bit | CONMI_* (what the chips are) */
#define CONM_PAL        0x10
#define CONM_NTSC       0x20
#define CONM_INFO       0xFE
#define CONMI_AGA       0x100   /* Lisa: AGA */
#define CONMI_SHRES     0x200   /* an ECS Denise or Lisa: super-hires */
#define CONMI_BEAM      0x400   /* an ECS/AGA Agnus: BEAMCON0, PAL and NTSC */
#define CONMI_NTSCX     0x800   /* the Agnus is an NTSC part (the machine's crystal) */
/* DESIGN D55 6 (docs/d55-screens.md): CON_VBLANK (no descriptor, any process): a2 the vertical-blank count to wait for
 * -> the count now (31 bits); the wait ends when the count reaches a2 ((s32)((now - a2) << 1) >= 0), after 100 ms at
 * most, or -EINTR (a signal; not restarted); a2 with bit 31 set only asks; -ENODEV without a display. CON_HOLD (the
 * grab's descriptor, the grab's process): a2 a pid, a3 the base of a chip RAM region that pid's memalloc gave -> its
 * size: held while a screen shows it (the owner's memfree -EBUSY; the owner's end hands the block to the grab's process
 * and puts GEV_GONE in the ring); a2 0: let go of the region at a3 (a dead owner's block is freed then). -EINVAL, -ESRCH,
 * -EBUSY (held already, NHOLD held). */
#define CON_VBLANK      12
#define CON_HOLD        13
#define NHOLD           4
#define CONV_ASK        0x80000000u
struct ucongrab {            /* CON_GRAB: the caller fills size .. hoty; the kernel the rest */
    u32 size;                /* UCONGRAB_FIRST or more */
    u32 cop;                 /* the Copper list: the caller's chip RAM, ending 0xFFFF 0xFFFE (at most 4,096 moves);
                              * it sets all eight sprite pointers every frame, sprite 0 at `sprite`, keeps FMODE's
                              * sprite bits 0 (16-pixel sprites), and fetches at least one bitplane (in FS-UAE no
                              * sprite shows without); FMODE, BPLCON3/4, the modulos and DDF carry over from the
                              * kernel's list unless it sets them; it leaves BEAMCON0 alone */
    u32 sprite;              /* sprite 0, the pointer: its two control words (the kernel writes them), sprh line pairs,
                              * two zero words; the caller's chip RAM */
    u16 sprh;                /* its height in lines, 1..255 */
    s8 hotx, hoty;           /* the hot spot in the sprite: hires pixels, lines */
    u16 width, height;       /* back: the screen in hires pixels and lines (640 x 256 PAL, 640 x 200 NTSC) */
    u16 depth;               /* back: the planes the text console uses (D14's choice for this machine) */
    u16 chips;               /* back: GCHIP_* */
    u32 topaz;               /* (UCONGRAB_TOPAZ) where the Topaz glyphs go: the caller's memory, 1,792 bytes; 0 none */
    u32 busy;                /* (UCONGRAB_BUSY) a long in the caller's data block, not 0 while it writes the blitter's
                              * registers itself (a grab with a list of its own); 0 none */
};
#define UCONGRAB_FIRST  24
#define UCONGRAB_TOPAZ  28           /* D38 step 3: a size of 28 or more adds `topaz`, a buffer of 1,792 bytes the kernel
                                      * fills with the console's Topaz 8 (Latin-1 32-255, 8 bytes each, bit 7 left) */
#define UCONGRAB_BUSY   32           /* D139: a size of 32 or more adds `busy` */
#define GCHIP_AGA       1
struct ugevent {             /* a record of the grab's ring (16 bytes, frozen) */
    u8 type;                 /* GEV_* */
    u8 code;                 /* GEV_KEY: the raw key code, bit 7 set when it goes up */
    u16 qual;                /* GQ_* bits: the qualifiers and the mouse buttons when it happened */
    short x, y;              /* the pointer (hires pixels, lines); GEV_RELEASE: x its number; GEV_LOST: x how many */
    u8 ch[4];                /* GEV_KEY going down: the keymap's character as UTF-8 (0-filled), none for other keys */
    u32 time;                /* the 100 Hz tick */
};
#define GEV_KEY         1
#define GEV_POINTER     2    /* moved, or a button changed (merged while unread) */
#define GEV_RELEASE     3    /* let go of the screen and the blitter, then CON_GACK x */
#define GEV_ACQUIRE     4    /* the console is shown: the screen and the blitter are the server's */
#define GEV_LOST        5    /* the ring was full: x records were dropped */
#define GEV_GONE        6    /* (D55) a held region's owner ended: x the hold's slot, ch the region's base big-endian;
                              * the block is the grab's process's now, CON_HOLD 0 frees it (and turns a GEV_GONE of it
                              * still unread into a record of type 0, which says nothing: readers skip it) */
#define GQ_LSHIFT       0x0001          /* AmigaOS's IEQUALIFIER values */
#define GQ_RSHIFT       0x0002
#define GQ_CAPS         0x0004
#define GQ_CTRL         0x0008
#define GQ_LALT         0x0010
#define GQ_RALT         0x0020
#define GQ_LAMIGA       0x0040
#define GQ_RAMIGA       0x0080
#define GQ_REPEAT       0x0200
#define GQ_MBUTTON      0x1000
#define GQ_RBUTTON      0x2000
#define GQ_LBUTTON      0x4000
#include "chipsproto.h"                /* DESIGN D69: CON_BLIT 15, CON_COPPER 16 and their structs (frozen) */
long gcon_grab(int con, u32 a2);
long gcon_ack(struct file *f, u32 op, u32 a, u32 m);    /* CON_GACK, CON_MOUSE */
long gcon_hold(struct file *f, u32 pid, u32 base);      /* CON_HOLD (D55) */
long gfx_vwait(u32 want);               /* CON_VBLANK (D55) */
void gfx_vwake(void);                   /* kwork (gcon_work): the vertical blank's waiters woken */
long gcon_read(struct file *f, void *buf, u32 n);
u16 gcon_poll(struct file *f);
void gcon_close(struct file *f);
int gcon_active(void);                  /* the grabbed console is shown: keys and the mouse go to its ring */
int gcon_grabbed(void);                 /* a console is in graphics mode (card.c's palette and test view refuse) */
int gcon_away(int to);                  /* con_switch: ask the server to let go -> 1, the switch waits */
int gcon_shown(int con);                /* con_show: con is the grabbed console -> 1, the server's screen */
int gcon_full(void);                    /* its ring has no room for another key with its modifiers */
void gcon_key(u8 code, u16 qual, const u8 *ch);
void gcon_work(void);                   /* kwork: the pointer's records, the release's deadline */
void gcon_vblank(void);                 /* the vertical-blank interrupt: the pointer's control words */
void gcon_proc_exit(int pid);           /* the server ends: the grab with it */
int gcon_uses(u32 base, u32 size);      /* SYS_memfree: the grab's Copper list or sprite lies in this region */
long gcon_chips(struct file *f, u32 op, u32 a2, u32 a3);   /* D69: CON_BLIT, CON_COPPER (chips.c through mmu_ops) */
extern u16 nguest;                      /* proc.c: ZINE's guests running */
void gfx_blit_cpu(int on);              /* the kernel copies and fills with the CPU (a forced switch) */
int gfx_present(void);                  /* the display is up (also while a server has it: a panic takes it back) */
int gfx_server_shown(void);             /* D69: the chipset's Copper runs a display server's list now */
void gfx_reclaim(void);                 /* a panic: the kernel's display back at once */
void kbd_forget(void);                  /* no key repeats on (a switch between text and graphics mode) */
void gfx_hand(u32 cop);                 /* the Copper list shown: a server's (sprites on), or 0 the kernel's */
int gfx_diwv(void);                     /* the display window's first line */
void gfx_geom(u16 *w, u16 *h);          /* the screen in hires pixels and lines */
int gfx_aga(void);
void gfx_topaz(u8 *dst);                /* the console's Topaz 8: 224 glyphs (Latin-1 32-255) of 8 bytes */
void kbd_wheel(int n);                  /* the wheel on a text console, n steps up (D135) */
u16 kbd_qual(void);                     /* the qualifiers held now (GQ_* bits, no buttons) */
void input_wheel_ask(int busy);         /* the scroll wheel (D135): asked at the vertical blank, read by timer B */
int input_wheel_isr(void);
int input_wheel(void);
int gtimer_busy(void);                  /* CIA-A's timer B is a guest's */
void input_take(s32 *dx, s32 *dy, u32 *buttons);   /* the mouse's movement since, cleared, and its buttons */
long gfx_conline(u32 line, struct uconline *d);  /* CON_LINE's display part, console and struct checked (term_conop) */
int kbd_inject(const u8 *codes, int n);  /* CON_INPUT's raw keys -> n, or -EINVAL (a refused code: nothing taken) */
int tty_type(int con, const u8 *b, int n);      /* CON_INPUT's text -> bytes taken, -ENXIO: no tty yet */
/* DESIGN D19, the network (docs/d19-network.md section 4.2; ops and structs in netproto.h) */
#define SYS_sock        90   /* op (SOCK_*) | request size << 16, fd, struct usockreq * -> per op */
#define SYS_netsrv      91   /* op (NETSRV_*), a, b: only the network server */
#define SYS_drv         92   /* op (DRV_*), a, b: only the network server's children, its drivers (drv.c) */
#define SYS_zine        93   /* op (ZINE_INFO, ZINE_GO: kernel/zine.h), a, b: DESIGN D29, an Amiga program (zine.c) */
/* supplementary groups (2026-10-31, frozen): GROUPS_GET a2 u16 buffer, a3 its room in ids (0: only count) -> the ids
 * held (at most NGROUPS), -EINVAL if more than the room; GROUPS_SET a2 u16 ids, a3 count (0 .. NGROUPS, else -EINVAL;
 * root only, else -EPERM) -> 0. The primary gid is not in the list unless it was set there */
#define SYS_groups      94   /* op, buffer, count */
#define GROUPS_GET      0
#define GROUPS_SET      1
/* DESIGN D20 7.2 (frozen): a terminal's settings, named by a descriptor (a console, a pty's slave or master) */
#define SYS_ttyctl      95   /* fd, op (TTYC_*), arg -> 0 or -errno (-ENOTTY: not a terminal) */
#define TTYC_GWINSZ     1    /* arg struct uwinsize *: its size (a console's: the screen's) */
#define TTYC_SWINSZ     2    /* arg struct uwinsize *: a pty's new size; a change sends SIGWINCH to its foreground */
#define TTYC_OWNER      3    /* arg a uid: root only, a pty: who may open its slave (login sets the user) */
#define TTYC_SCTTY      4    /* arg 0: the caller's controlling tty becomes this one and the caller its session leader,
                              * if nobody (else) living leads it (-EPERM); TIOCSCTTY's subset, used by libz's setsid */
#define TTYC_HANGUP     6    /* arg 0, root, a console's descriptor: the console hangs up (CON-01, tty.c tty_hangup): init
                              * calls it when a session there ended, before the next login */
#define TTYC_MODE       5    /* arg TTY_* bits: a pty's SLAVE's mode (as SYS_ttymode on one's own tty) -> the old mode;
                              * -EINVAL for other bits, a master, a console (D57 19.2) */
struct uwinsize { u16 row, col, xpixel, ypixel; };   /* Linux's struct winsize (frozen) */
/* DESIGN D38 step 3 (frozen; ipc.c): what a server needs to serve clients that are not the kernel without an MMU. */
#define SYS_peer        96   /* msg (a request the caller is serving), op (PEER_*), arg */
#define PEER_CTTY       1    /* -> the client's controlling tty (1..NTTYS-1) */
#define PEER_RD         2    /* arg struct upeermem *: 0 if those bytes are the client's own memory to read, else -EFAULT */
#define PEER_WR         3    /* ... to write */
#define PEER_PORT       4    /* arg a port number: 0 if the client owns it, else -EPERM */
#define PEER_EXACT      5    /* D60 5.5, 5.8 (msg 0): arg a port the caller owns: its server asks (PEER_RD/WR) for
                              * every client byte it touches, and gets no lend of the whole client (0, else -EPERM) */
struct upeermem { u32 addr, len; };
#define SYS_post        97   /* op (POST_*), port, arg: a window in a port owner's memory others may write into */
#define POST_BUF        1    /* the caller owns port; arg struct upostbuf *: its window (0 size: none) and who may post */
#define POST_WRITE      2    /* the caller owns the window's `from` port; arg struct upost *: bytes copied into the
                              * window at off, then the port's owner woken (POLLRDBAND); len 0 only wakes */
struct upostbuf { u32 addr, size; s32 from; };
struct upost { u32 off, src, len; };
#define POST_READ       3    /* D60 5.5: as POST_WRITE, but up to POST_READMAX bytes copied out of the window into src */
#define POST_READMAX 4096    /* (D141; 16 before ABI 15) */
#define SYS_atapi       98   /* struct uatapi * (diskproto.h): a packet to the ATAPI CD drive (disk server only; DESIGN D44) */
#define SYS_readdirs    99   /* fd, buffer, size (>= UDIRX_MAX): the directory's next records (kernel/udirx.h), as many
                              * whole ones as fit -> their bytes, 0 at the end; -ENOSYS: its server lacks FS_READDIRS
                              * (DESIGN D49, docs/d49-readdir.md 3.1) */
#define SYS_debug      100   /* op, pid, arg: the debugger's call (DESIGN D54, kernel/dbgproto.h, kernel/dbg.c) */
/* DESIGN D60 stage 3 (docs/d60-full-protection.md 7.4): memory shared on purpose. Without memory protection the calls
 * answer 0 and change nothing (all memory is visible anyway) */
#define SYS_shm        101   /* op (SHM_*), addr, arg */
#define SHM_OFFER       1    /* addr a region of the caller's (SYS_memalloc, or its claim's DMA memory), arg a pid | SHMF_RO */
#define SHM_TAKE        2    /* addr in a region offered to the caller: part of its view from now on, at the same address */
#define SHM_DROP        3    /* addr in a region: a holder lets go; its owner withdraws the offers not taken */
#define SHM_INFO        4    /* addr in a region the caller owns or holds, arg struct ushm * (16 bytes, fixed: a bigger one
                              * would come with an op of its own) */
#define SHMF_RO         0x80000000u     /* in SHM_OFFER's arg: read only for the receiver */
#define NSHM            8    /* regions a process may hold of others' (and offers it may make) */
struct ushm { u32 size, owner, holders, flags; };
/* D60 5.5: SYS_call with the buffers of the request declared (lent to the server at its receive, exactly those bytes) */
#define SYS_callv      102   /* port, message, struct ucalldecl * */
#define NCALLB          4
#define CALLB_RD        1    /* the server may read the buffer */
#define CALLB_WR        2    /* ... and write it */
struct ucallbuf { u32 addr, len, flags; };
struct ucalldecl { u32 n; struct ucallbuf b[NCALLB]; };     /* n 0..NCALLB */
/* D57 (docs/d57-zine-guest.md 12.3): ZINE's guest mode. guest(op, a, b) */
#define SYS_guest      103
#define GUEST_ON        1    /* a: the long for address 4 (in the caller's memory, not a valid ExecBase) -> AttnFlags.
                              * Open to every process on purpose (a guest is an ordinary user's program): what it
                              * gives is its own faults as signals, page 0 read only and its long at address 4 (audit
                              * 2026-12-24 ZINE-04; ZINE-03, the long a keyboard reset may find there, is open) */
#define GUEST_CACHE     2    /* the caches flushed as after a program's load -> 0 (any process) */
#define GUEST_ALLOW     3    /* root only (/bin/zine, for root and the group zine): this process may ask GUEST_CHIPS -> 0 */
#define GUEST_CHIPS     4    /* D57 22: a 1: this guest may write the custom chips' registers, a 0: only read -> 0, -EPERM (no
                              * GUEST_ALLOW, MMU=STRICT), -ENOMEM. Without memory protection it changes nothing.
                              * a 2 (23.33): only read, and a write to Paula's channels or the sound bits of DMACON, INTREQ and
                              * ADKCON, stopped by memory protection, is done by the kernel (MOVEM, and where the CPU runs the
                              * instruction again: vector 2, and the guest asks GUEST_PAULA) */
#define GUEST_TIMER     5    /* D57 22: CIA-A's timer B as SIGVTALRM to this guest, every a E-clocks (1000 to 65536), a 1: as the
                              * program itself has set the timer, a 0: off, a 2: the program will write its registers itself, Zenix keeps
                              * its hands off it until the guest ends (without memory protection) -> 0, -EPERM (no guest), -EBUSY (another's), -EINVAL */
#define GUEST_BLIT      6    /* D57 23.21: a: a struct gblits in the caller's memory, 0: none. A write of the guest's to the blitter's
                              * registers, stopped by memory protection, is noted there; at one that starts a blit, or when it is full,
                              * the guest gets SIGILL with vector 2 -> 0, -EINVAL */
#define GUEST_PAULA     7    /* D57 23.33: a: the register's address, the write's size (1, 2, 4) in the top byte; b: the value. The
                              * write done, as above -> 0, -EPERM (no GUEST_CHIPS 2) */
#define GUEST_TICKS     8    /* D57 23.38: a: a long in the caller's own data (0: none), where the kernel writes the ticks (SYS_ticks) at
                              * each one that finds it running -> 0, -EINVAL */
struct gblits {
    u32 n, fa;                  /* how many are noted; the last access's address (n 0: the CPU runs the instruction again) */
    struct { u32 a, d; } w[30]; /* the address, its top byte the size (1, 2, 4); the data in the low bytes */
};
#define SIGFRAME_GUEST 88    /* a guest's SIGILL frame (K2): struct sigframe, then u32 vec (the exception's vector) */
#define GFPU_BYTES    328    /* K3: kept flag (2), FPCR/FPSR/FPIAR (12), FP0-7 (96), pad (2), the fsave frame (216) */
long guest_call(u32 op, u32 a, u32 b);         /* proc.c */
void paula_put(u32 a, u32 d, u32 n);           /* signal.c */
void gtimer_isr(void);
void guest_point(void);
void guest_calmed(struct proc *p);              /* ... and its handler has run there: the server back to its level */
void guest_urgent(struct proc *p);              /* a SIG_URGENT is due for the guest p: out of its wait, before the others */
int sig_upcall(void);                           /* signal.c */
void up_enter(u32 pc, u32 frame, u32 a5, u32 *save);    /* start.S */
void up_leave(u32 sp) __attribute__((noreturn));
/* p waits for the reply to wait_msg (a guest may run its urgent handler meanwhile, in any state) */
static inline int in_call(const struct proc *p) { return p->wait_msg && (p->state == P_MSG || p->g4); }
void guest_wait(void);                          /* ipc_wait's sleep for a guest (signal.c) */
int guest_fault(u32 *rb, u32 vec);              /* signal.c: K2, 1 when a SIGILL frame was built */
int guest_stack(const struct proc *p, u32 usp); /* proc.c: usp in one of a guest's regions */
static inline void guest_put4(u32 v) { __asm__ volatile("move.l %0,4.w" : : "d"(v) : "memory"); }
void guest_reset4(void);                        /* proc.c: address 4 cleared before a reset the kernel makes */
void gfpu_save(u8 *area);                       /* gfpu.S: the FPU's state into area, then the FPU reset */
void gfpu_restore(u8 *area);                    /* gfpu.S: area's state into the FPU */
void gfpu_reset(void);                          /* gfpu.S: the FPU reset (a null frame) */
void gfpu_null(void);                           /* gfpu.S: a null frame restored (the FPU reset; DFP must be clear) */
extern u8 gfpu_060;                             /* gfpu.S: the FPU is a 68060's (its PCR may have it off) */
/* DESIGN D105 (docs/d105-fpu.md 5): the FPU for ordinary processes. fpu(op, a, b) */
#define SYS_fpu        104
#define FPU_INFO        0    /* -> the kind (FK_*) | FPUI_USABLE | FPUI_NEEDSP (any process, no effect) */
#define FPU_ON          1    /* the caller becomes an FPU user -> 0, -ENODEV, -EAGAIN (the FPSP part first), -ENOMEM */
#define FPU_LOAD        2    /* a: the FPSP part's file in memory, b: its length -> 0, -ENODEV, -ENOEXEC, -ENOMEM, -EFAULT */
#define FK_NONE         0
#define FK_68881        1
#define FK_68882        2
#define FK_040          3    /* a full 68040 */
#define FK_060          4    /* a full 68060 (PCR $0430) */
#define FK_EMU68        5
#define FPUI_USABLE 0x100    /* FPU_ON would succeed (an FPU, and on a real 68040/060 its FPSP part loaded) */
#define FPUI_NEEDSP 0x200    /* a real 68040/060 whose FPSP part is not loaded yet */
/* Audit 2026-12-24 K-04, K-05 (docs/d129-process-memory.md 10): limit(which, value) -> the value now; a value other
 * than LIM_ASK sets it (root; -EPERM, -EINVAL) */
#define SYS_limit      106
#define LIM_RESERVE     0    /* KB of memory only root's processes and the kernel may take (at most 65536) */
#define LIM_UPROCS      1    /* processes one user who is not root may have at a time (1 .. the process slots) */
#define LIM_ASK 0xFFFFFFFFu
/* DESIGN D121 (docs/d121-time.md 4): the battery clock now. rtc(op, t) */
#define SYS_rtc        105
#define RTC_READ        0    /* a2 a struct urtc (rtcdigits.h) filled: the digits now, the hour form, the chip; any process */
#define RTC_WRITE       1    /* root: a2's digits written (each masked to 4 bits) -> 0; both -ENODEV without a clock */
extern struct proc *fpu_owner;                  /* proc.c: whose registers the FPU holds (interrupts masked) */
extern u8 fpu_kind, fpu_eager, fpu_dfps, fpu_sp, dfp_now;
void fpu_init(const struct bootinfo *bi);       /* proc.c, at boot */
void fpu_take(struct proc *n);                  /* proc.c: the switch: n's registers in, the owner's saved */
void fpu_flush(void);                           /* proc.c: the owner's saved, the FPU reset */
void fpu_drop(struct proc *p);                  /* proc.c: p's registers dropped (interrupts masked) */
void fpu_resumed(void);                         /* proc.c: after a ZINE take-over */
u8 *fpu_area(void);                             /* proc.c: a zeroed area for an FPU user */
void fpu_adopt(struct proc *c, u8 *f);          /* proc.c: c an FPU user (interrupts masked) */
long fpu_call(u32 op, u32 a, u32 b);            /* proc.c: SYS_fpu */
void fpu_fault(u32 fv);                         /* proc.c: exc_c (the frame's format/vector word): an FPU fault
                                                 * named, the FPU left as no one's */
/* step 2 (6): what an FPSP part's entry answers (fpsp040.S, fpsp060.S): the exceptions it took so far (FPU_INFO with
 * a = 1), then n vectors and their entries. Kernel-internal: the part and the kernel are one build, pinned by hash */
struct fspinfo { const u32 *count; u32 n; struct { u32 vec, at; } v[]; };
long fpu_probe(void *buf);                      /* gfpu.S: boot: the idle FSAVE frame's first long, -1 without FPU */
long fpu_fullset(void);                         /* gfpu.S: boot: 1 if FSIN runs (no FPSP needed), 0 if it traps */
void fpu_dfp(int set);                          /* gfpu.S: a 68060's DFP bit (dfp_now its shadow) */
int svc_any(void);           /* current is the process the service manager started (or runs) for some service */
struct uatapi;
int ide_atapi(struct uatapi *q);
/* dbg.c, dbgmod.c (DESIGN D54, docs/d54-debugger.md; D68): the live debugger's kernel part. struct proc's dbgf: */
#define DBGF_TRACED  1                  /* it has a debugger (a block in dbgs[]) */
#define DBGF_NEXT    2                  /* the next spawn it makes starts traced */
#define DBGF_NODEBUG 4                  /* only root may attach; no register lines at a crash (sticky: section 4) */
#define DBGF_INEXC   8                  /* held inside exc_c: schedule()'s stop branch leaves stops to exc_c */
#define NDBG 4                          /* traced processes at once, the whole system */
#define NBP 16                          /* breakpoints a process */
extern u8 ndbg;                         /* debug blocks in use (the part counts them): 0 = nothing to do at an exit */
long dbg_sys(u32 op, u32 pid, u32 arg); /* SYS_debug: DBG_LOAD here, the rest the part's (-ENOSYS until loaded) */
int dbg_exc_r(u32 *rb, u32 vec, u32 pc, u32 faddr); /* exc_c: 1 = handled (return through exc_common's rte) */
int dbg_readable(u32 mode, u32 uid, u32 gid, const struct proc *c);  /* may c's real id read a file of this mode? */
void dbg_crash(const struct proc *p, const u32 *rb); /* exc_c: the register and frame lines (section 17) */
#define KMOD_DBG    0                   /* the kernel's parts loaded on demand (dbg.c kmod_pin): the debugger's, */
#define KMOD_FPSP40 1                   /* ... D105: a 68040's FPSP, a 68060's */
#define KMOD_FPSP60 2
#define NKMOD       3
long kmod_load(int k, u32 len, u32 buf, const void **entry); /* dbg.c: part k's file, only the one built with this kernel */
int kmod_bad(void);                     /* D68 7: a loaded part's code no longer its sum at the load (ZINE's check) */
int card_part_bad(void);                /* D69 11a: a card driver's code no longer its sum at the load (ZINE's check) */
/* DESIGN D68 (docs/d68-debugger-on-demand.md section 6): the debugger's part (kernel/dbgmod.c, /lib/zdb/dbg.kmod) is
 * loaded on first use; the hooks call it through dbgm, each only behind a bit only the part sets (DBGF_TRACED,
 * DBGF_NEXT, ndbg), so dbgm is never 0 there. Kernel-internal: the part and the kernel are one build, pinned by hash. */
struct dbg;
struct dbgops {
    long (*sys)(u32 op, u32 pid, u32 arg);
    int (*exc)(u32 *rb, u32 vec, u32 pc, u32 faddr);
    int (*stopped)(struct proc *p);     /* schedule()'s stop branch: 1 = a debugger's stop (the parent is not told) */
    int (*held)(const struct proc *p);  /* held by its debugger: SIGCONT and wait leave it */
    int (*sigint)(struct proc *p);      /* SIGINT to a traced process: 1 = made a debugger's stop */
    void (*jobstop)(struct proc *p);    /* a job-control stop while held: remembered */
    void (*exit)(struct proc *p, int code);     /* proc_exit (ndbg set): as a debugger and as a target */
    struct dbg *(*pending)(const struct proc *parent);  /* proc_load, the parent's DBGF_NEXT: the block DBG_NEXT reserved */
    void (*entry)(struct dbg *d, u32 entry);    /* ... an ILLEGAL at its entry (before the loader's cache flush) */
    void (*link)(struct dbg *d, struct proc *p);        /* ... the new process traced */
};
extern const struct dbgops *dbgm;
#ifndef DBGMOD
#define dbg_stopped(p)      dbgm->stopped(p)
#define dbg_held(p)         dbgm->held(p)
#define dbg_sigint(p)       dbgm->sigint(p)
#define dbg_jobstop(p)      dbgm->jobstop(p)
#define dbg_exit(p, c)      dbgm->exit(p, c)
#define dbg_pending(p)      dbgm->pending(p)
#define dbg_entry(d, e)     dbgm->entry(d, e)
#define dbg_link(d, p)      dbgm->link(d, p)
#endif
long ipc_peer(u32 msg, u32 op, u32 arg);
long ipc_post(u32 op, u32 port, u32 arg);
long zine_sys(u32 op, u32 a, u32 b);
struct zine_range;
u32 mem_ranges(const struct zine_range **r);    /* D29: mem.c's pool ranges, for ZINE's blob */
void mem_totals(u32 *chip, u32 *fast);          /* the bytes in the chip and fast pools */
void drv_zine(void);                            /* D29: every claimed device quiesced, its driver killed */
void fd_zine(void);                             /* D29: floppy motors off, heads unknown, track cache dropped, every
                                                 * disk counted as changed (it may have been swapped meanwhile) */
void ide_zine(void);                            /* D29: Gayle's IDE interrupt enable and latch as ide_init left them */
void kbd_zine(void);                            /* D29: held keys forgotten, one handshake */
u32 gfx_zine(u16 *diw);                         /* D29: the Copper list; DIWSTRT, DIWSTOP into diw[0..1] */
void gfx_zine_back(void);                      /* D62: the video standard shown again after ZINE */
void syscall_c(u32 *rb);
void trap0_entry(void);
void irq5_entry(void);
void switch_to(struct proc *old, struct proc *next);
void user_first_entry(void);
