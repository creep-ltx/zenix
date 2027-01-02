# SPDX-License-Identifier: GPL-2.0-only
# The m68k-elf cross toolchain (gcc, binutils). Give its prefix with `make TOOLPREFIX=/path/to/bin/m68k-elf-` or in the
# environment; by default m68k-elf-gcc from PATH, else the default install place $(HOME)/opt/m68k-elf. Exported, so
# tools/mkzexe.py and tools/check-68020-60.sh use the same one.
ifeq ($(origin TOOLPREFIX),undefined)
TOOLPREFIX := $(if $(shell command -v m68k-elf-gcc 2>/dev/null),m68k-elf-,$(HOME)/opt/m68k-elf/bin/m68k-elf-)
endif
export TOOLPREFIX
# every compile goes through tools/depcc.sh: the compiler with "-MMD -MP -MF OUT.dep" added, so each object's real
# headers are written beside it and included at the end of this file (audit 2026-12-24 SYS-02). DEPTO: for the few
# recipes whose object is not the rule's target (the dependency is the target's): $(CC) ... -o X.o $(DEPTO) X.o.dep
CC      := tools/depcc.sh
DEPTO    = -MMD -MP -MT $@ -MF
export ZENIX_DEPBASE = $(BUILD)
OBJCOPY := $(TOOLPREFIX)objcopy
BUILD   := build

# -m68020-60: code that runs on every CPU from the 68020 to the 68060 (no 64-bit mulu.l/divu.l, which a 68060 lacks and
# nothing emulates under Zenix); tools/check-68020-60.sh proves it on every kernel, stage0 and program
CFLAGS  := -m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib \
           -O2 -g -Wall -Wextra -fno-strict-aliasing -fno-common -ffunction-sections -fdata-sections
DIWV    ?= 0x2C
CFLAGS  += -DDIW_V=$(DIWV)
# the display's bitplanes (DESIGN D14): empty = chosen by the machine at boot; GFXDEPTH=1, 3 or 4 for the screenshot
# test builds (4 only on AGA). Not tracked as a dependency: use a build directory of its own (make BUILD=/tmp/x ...).
GFXDEPTH ?=
CFLAGS  += $(if $(GFXDEPTH),-DGFX_DEPTH=$(GFXDEPTH))
ASFLAGS := -m68020-60 -x assembler-with-cpp -c
# the version (kernel/version.h, DESIGN D15): a test build may give its own number and string (ZVNUM=2026102701
# ZVSTR=0.2-test, in a build directory of its own: not tracked as a dependency); tools/mkzup.py reads them too
ZVNUM ?=
ZVSTR ?=
CFLAGS  += $(if $(ZVNUM),-DZENIX_VNUM_SET=$(ZVNUM)u) $(if $(ZVSTR),'-DZENIX_VSTR_SET="$(ZVSTR)"')
export ZVNUM ZVSTR
# test builds only (audit A11/A12, docs/pi-first-boot.md): DIAG=-DDIAG_STOP=N hangs at boot stage N (its colour stays),
# DIAG=-DDIAG_PANIC=N panics there. Use a build directory of its own (make BUILD=/tmp/x DIAG=...): flags are not tracked.
DIAG    ?=
CFLAGS  += $(DIAG)
# DESIGN D65: CARDTEST=1 builds a kernel for the card tests (a test's pretend Pi taken as a board, the load's door left
# open: docs/d65-native-rtg.md 4). Use a build directory of its own: not tracked as a dependency.
CARDTEST ?=
CFLAGS  += $(if $(CARDTEST),-DCARD_TEST)
ASFLAGS += $(DIAG)
# the same for the programs: UDIAG=-DDIAG_SLOWZUP (boot's short zup time limit and a stage-2 zup that hangs: the
# update test's slowzup build)
UDIAG   ?=
# libgcc's 64-bit helpers (__udivdi3, __muldi3) in the default multilib use the 64-bit mulu.l/divu.l themselves; the
# 68060 multilib's do not and run on every 68020+, so that one is linked (the check below covers it too)
LIBGCC  := $(shell $(TOOLPREFIX)gcc -mcpu=68060 -msoft-float -print-libgcc-file-name 2>/dev/null)
# DESIGN D105 (docs/d105-fpu.md 8): FPU=1 builds the programs and the C library for the FPU (in a build directory of
# its own: not tracked as a dependency; the kernel stays soft-float): -m68881 (every 68881/2, 68040, 68060 and Emu68
# runs what gcc emits for -m68020-60 -m68881: 8.1), each operation rounded as C says (8.2), no jump tables in the code
# (tools/check-fpu.sh reads it), the flags recorded in each object (8.4). libgcc stays the soft multilib's: only its
# float-returning helpers differ, and the FPU C library carries those (libc/zenix/fltdi.c).
FPU     ?=
UFLOAT  := $(if $(FPU),-m68881 -fexcess-precision=standard -fno-jump-tables -frecord-gcc-switches,-msoft-float)
# The switches above are compiler options, which make does not see change. tools/swcheck.py keeps them in
# $(BUILD)/.switches: when DIWV, GFXDEPTH, CARDTEST, DIAG or UDIAG differ from the directory's, the objects that can
# see the changed macro are made old and so rebuilt (a test seeds its directory from the shared build and rebuilds a
# handful); ZVNUM, ZVSTR, FPU and RELEASE are refused there: a build directory of its own.
ifeq ($(filter clean,$(MAKECMDGOALS)),)
SWERR := $(shell python3 tools/swcheck.py '$(BUILD)' 'DIWV=$(DIWV)' 'GFXDEPTH=$(GFXDEPTH)' 'CARDTEST=$(CARDTEST)' 'DIAG=$(DIAG)' 'UDIAG=$(UDIAG)' 'ZVNUM=$(ZVNUM)' 'ZVSTR=$(ZVSTR)' 'FPU=$(FPU)' 'RELEASE=$(RELEASE)')
ifneq ($(SWERR),)
$(error $(SWERR))
endif
endif

KOBJS := $(BUILD)/start.o $(BUILD)/main.o $(BUILD)/serial.o $(BUILD)/mem.o $(BUILD)/ide.o $(BUILD)/emmc.o $(BUILD)/floppy.o $(BUILD)/input.o $(BUILD)/audio.o $(BUILD)/a3000.o $(BUILD)/blk.o $(BUILD)/rtc.o $(BUILD)/proc.o $(BUILD)/syscall.o $(BUILD)/vfs.o $(BUILD)/tty.o $(BUILD)/gfx.o $(BUILD)/row7.o $(BUILD)/term.o $(BUILD)/confont.o $(BUILD)/kbd.o $(BUILD)/ipc.o $(BUILD)/svc.o $(BUILD)/seg.o $(BUILD)/event.o $(BUILD)/signal.o $(BUILD)/random.o $(BUILD)/sock.o $(BUILD)/drv.o $(BUILD)/zine.o $(BUILD)/cache.o $(BUILD)/mmu.o $(BUILD)/gcon.o $(BUILD)/chips.o $(BUILD)/dbg.o $(BUILD)/card.o $(BUILD)/gfpu.o $(BUILD)/crashlog.o $(BUILD)/embed.o

UAPPS := diskd init sh ls cat echo pwd ps free wc grep uname hello spin crash badptr boot \
          mkdir rmdir rm cp mv touch msgpingd msgping socktestd socktest bench fdisk mkfs_ext2 fsck_ext2 df sync termtest \
          head tail sort uniq cut tr tee seq basename dirname yes sleep true false env printenv which clear \
          whoami hostname id uptime cmp hexdump stat expr find xargs du \
          sed diff chmod ln readlink date hwclock less edit man gzip tar input beep dmesg dd login su passwd keyring chown sha256sum printf \
          tac rev nl fold paste comm expand mktemp realpath base64 md5sum cal time timeout kill pgrep watch tree mount umount eject mkfs_zenixfs fsck_zenixfs \
          nice renice priotest reboot bootconf cu awk svctest useradd userdel gpasswd sudo zup sigtest ptytest gcontest dpytest zdesk term netstat nettest ifconfig route ping host telnet irc mail sftp ftp \
          rz cryptotest ssh ssh-keygen wget sntp zpkg sumi maki markdown ahiru ctop zine unlha zinstall conmirror keymap screenprefs mouseprefs pidisplay files show ttf2font \
          play modplay lsusb lsblk deskbench lua make zld zas tcc zdb \
          frotz adventure arithmetic banner fortune hangman number rain robots tetris worm worms wump zintro
UCFLAGS := -m68020-60 $(UFLOAT) -ffreestanding -fno-builtin -nostdlib \
           -O2 -g -Wall -Wextra -fno-strict-aliasing -fno-common -ffunction-sections -fdata-sections
UCFLAGS += $(UDIAG)
# Stack sizes written into each program's ZEXE header (the loader gives this much; no guard below it). Default 16 KB;
# these need more (measured with -fstack-usage, docs/limits.md): sh's recursive parser and runner (its own depth
# guard, STK_LIMIT, keeps to 16 KB and the rest is margin), gzip's deflate (about 12 KB of frames in one chain), edit.
STACK_DEFAULT := 16384
STACK_sh := 24576
STACK_gzip := 32768
STACK_edit := 32768
STACK_awk := 65536
# Markdown (ports/markdown): upstream's renderer recurses once per container inside a container, about 1 KB a level, to
# MAXDEPTH 24 (md.c), and upstream itself runs on a 32 KB stack (its STACKSZ): the same here
STACK_markdown := 32768
# Lua (ports/lua, DESIGN D52 section 9 "The C stack"): Lua stops a script at LUAI_MAXCCALLS (100) nested C calls or
# parser levels (110 while it handles that error); the deepest kind (string.gsub calling itself, a traceback made at
# the bottom) needed more than 96 KB and at most 112 KB in FS-UAE (rootfs/tests/lua/cstack.lua): 128 KB
STACK_lua := 131072
# make (ports/pdpmake, DESIGN D52 section 4): upstream recurses once per level of prerequisites (make and make1, about
# 100 bytes a level in the probe build's measurement) and once per level of nested macros (expand_macros), bounded only by
# the Makefile's size: measured with the stack probe build (tools/make-test.sh, docs/limits.md)
STACK_make := 32768
STACK_keyringd := 8192
# tcc (ports/tcc, DESIGN D52 section 7): its parser recurses once per level of nested brackets, statements,
# initializers, declarators and macro calls (about 350 bytes a level of brackets); the recursive functions stop the
# compile with "nested too deeply for tcc's stack" when the stack's use passes TCC_STACK_LIMIT, 16 KB below the end
# (tcc compiling its own source used under 6 KB; about 135 levels of brackets fit): docs/limits.md
STACK_tcc := 65536
# boot (pid 1, built into the kernel image) lives for ever: its frames are under 500 bytes (-fstack-usage, 2026-10-26),
# so 4 KB, the loader's least; it gave back the memory D15 cost in 1 MB of chip RAM (three sessions again)
STACK_boot := 4096
# the 2 MB diet (DESIGN D18): init and diskd live for ever too and use under 700 bytes of stack (measured 2026-10-26
# in FS-UAE: the deepest byte written after a boot, logins on two consoles, ls -l, df, mount); init's frames are its
# 512-byte /etc/console buffer and printf, diskd has no recursion: 4 KB and 8 KB (16 before)
STACK_init := 4096
# cold commands (CLAUDE.md's golden path: "small everywhere else: cold code at -Os"): run once, a few system calls, no
# loop over data a user waits for; the throughput commands (cat, cp, grep, sort, sed, wc, ls, tar, gzip, less ...) stay
# -O2. About a quarter of their code (audit 2026-11-23: the room the one-system command line takes on the demo floppy)
COLDAPPS := mkdir rmdir ln echo pwd ps free uname uptime date clear kill dmesg sleep true false env hostname id whoami \
            touch umount eject reboot ifconfig route ping host netstat df chmod stat which printf basename dirname readlink \
            expr pgrep tree cal time seq du find man mount login su passwd sync useradd userdel gpasswd conmirror lsusb lsblk deskbench \
            fdisk mkfs_zenixfs zinstall zup ssh-keygen screenprefs input beep zdb
$(COLDAPPS:%=$(BUILD)/%.uo) $(COLDAPPS:%=$(BUILD)/%.po): UCFLAGS += -Os
# init is cold code (it waits for its children all its life): -Os, which also pays for /etc/daemons (DESIGN D24 7)
$(BUILD)/init.uo: UCFLAGS += -Os
STACK_diskd := 8192
# every program links only the parts of libz it calls (libz is built one section per function)
ULDFLAGS := -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections
USERZX := $(UAPPS:%=$(BUILD)/%.zx)
# servers that live on the disk as files (DESIGN D19 step 1), installed as /sbin/NAME on every full root image and in
# the base package: the ZenixFS server, which mount registers as a file service (D11 6.4), and the network server.
# Not commands: no page; wasabid (D24), the remote control daemon root starts, has docs/man/wasabid.txt; nfscd (D23),
# the server of an NFS mount, is described in docs/man/mount.txt, as are fatd (D30), the server of a FAT mount, ffsd (D31), of an OFS or FFS mount, and pfs3d (D32), of a PFS3 mount, and iso9660d (D44), of an ISO 9660 mount (a CD), and exfatd (D47), of an exFAT mount.
SBINAPPS := zfsd netd wasabid nfscd fatd ffsd pfs3d iso9660d exfatd displayd dlogin sndd usbd gfxcard keyringd
SBINZX := $(SBINAPPS:%=$(BUILD)/%.zx)
# the network's drivers (DESIGN D19 steps 7-8): user processes netd starts as /sbin/net/NAME IFACE [ARGS], from
# net/drv/NAME.c, built as drv-NAME. NETDRVS are shipped (/sbin/net on every full root image and in the base package);
# TESTDRVS only built: the driver protocol's test driver, which tools/drv-test.sh puts on its own image
NETDRVS := a2065 genet ne2000 plipbox
TESTDRVS := fake
NETDRVZX := $(NETDRVS:%=$(BUILD)/drv-%.zx)
# programs with shared code (ZEX2, below) in the test images' /tests only, not commands (tools/mkroot.sh, DESIGN D13)
TESTPZX := $(BUILD)/hello.pzx $(BUILD)/crash.pzx $(BUILD)/sigtest.pzx
# the C library's test program (DESIGN D27 section 11, tools/libc-test.sh), in the test images' /tests: its ZEXE
# build and its ZEX2 one (libctestpure)
TESTLIBC := $(BUILD)/libctest.zx $(BUILD)/libctest.pzx $(BUILD)/tuitest.zx $(BUILD)/lua-probe.zx $(BUILD)/make-probe.zx \
            $(BUILD)/fputorture.zx

# (root-install.img: so that a program that outgrew the install floppy's RAM disk fails here and not in the nightly check)
all: $(BUILD)/zenix.adf $(BUILD)/zenix.hdf $(BUILD)/root-install.img $(TESTDRVS:%=$(BUILD)/drv-%.zx) $(BUILD)/libc-pure.a

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/bootblock.o: boot/bootblock.S boot/handoff.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/bootblock.elf: $(BUILD)/bootblock.o
	$(CC) $(CFLAGS) -nostartfiles -Wl,-Ttext=0 -Wl,--build-id=none $< -o $@
$(BUILD)/bootblock.bin: $(BUILD)/bootblock.elf
	$(OBJCOPY) -O binary $< $@

# stage0: reads the Pi's hardware addresses from Emu68's device tree while AmigaOS is alive. Position
# independent (-mpcrel), no data, no relocations; embedded in the kernel image (start.S) and called by the bootblock.
$(BUILD)/stage0.o: boot/stage0.c boot/genet-stop.h boot/xhci-stop.h net/drv/genet.h kernel/hwinfo.h boot/dtapi_amiga.h | $(BUILD)
	$(CC) -m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -Os -Wall -Wextra -mpcrel \
	    -fno-asynchronous-unwind-tables -c $< -o $@
	@test -z "$$($(TOOLPREFIX)readelf -r $@ | grep -E "R_68K_(32|16|8|GOT|PLT)")" || { echo "stage0 must have no absolute relocations"; exit 1; }
$(BUILD)/stage0.elf: $(BUILD)/stage0.o link/stage0.ld
	$(CC) -nostartfiles -nostdlib -T link/stage0.ld -Wl,--build-id=none $< $(LIBGCC) -o $@
$(BUILD)/stage0.bin: $(BUILD)/stage0.elf tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	$(OBJCOPY) -O binary $< $@

# zenixboot: the AmigaOS program that boots Zenix from files on a hard disk, CF or SD card partition
# (docs/man/zenixboot.txt). Built with the same m68k-elf compiler as the kernel, freestanding (it calls AmigaOS through
# one assembly stub), linked like a Zenix program and then wrapped into an AmigaOS hunk executable by tools/mkhunk.py,
# so it needs no Amiga toolchain. It shares the hand-over code with the bootblock (boot/handoff.S). It checks a bundle's
# signature (DESIGN D21 6.4) with the crypto library's zc_sig_verify against the build's keys ($(BUILD)/zpkgkeys.h,
# below: the TEST key, or with RELEASE=1 the release keys).
$(BUILD)/zenixboot-start.o: boot/zenixboot-start.S boot/handoff.S boot/handoff-c.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/zenixboot.bo: boot/zenixboot.c boot/bootmem.h $(BUILD)/zpkgkeys.h crypto/zc/zc.h | $(BUILD)
	$(CC) $(CFLAGS) -Os -I$(BUILD) -c $< -o $@
$(BUILD)/zenixboot.bo: user/sha256.h
$(BUILD)/sha256.bo: user/sha256.c user/sha256.h user/bytes.h | $(BUILD)
	$(CC) $(CFLAGS) -Os -c $< -o $@
$(BUILD)/zenixboot.elf: $(BUILD)/zenixboot-start.o $(BUILD)/zenixboot.bo $(BUILD)/sha256.bo $(BUILD)/libcrypto.a link/user.ld
	$(CC) $(CFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    $(BUILD)/zenixboot-start.o $(BUILD)/zenixboot.bo $(BUILD)/sha256.bo $(BUILD)/libcrypto.a $(LIBGCC) -o $@
$(BUILD)/zenixboot.zx: $(BUILD)/zenixboot.elf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@
$(BUILD)/zenixboot: $(BUILD)/zenixboot.zx tools/mkhunk.py
	python3 tools/mkhunk.py $< $@

# The demo floppy (DESIGN D25 revision 3, section 6; make demo): its bootblock reads and relocates the stage 2, the
# stage 2 shows the bar, unpacks the kernel and the RAM disk with miniz's tinfl (the same source as gzip's and zup's,
# at -O2: it must keep pace with the floppy) and hands over through boot/handoff.S as zenixboot does. The screen's
# code (demoscreen.c) is built for the 68000: it is what a 68000 Amiga runs to say why it cannot start the disk.
$(BUILD)/demoboot.o: boot/demoboot.S | $(BUILD)
	$(CC) $(filter-out -m68020-60,$(ASFLAGS)) -m68000 $< -o $@
$(BUILD)/demoboot.elf: $(BUILD)/demoboot.o
	$(CC) $(CFLAGS) -nostartfiles -Wl,-Ttext=0 -Wl,--build-id=none $< -o $@
$(BUILD)/demoboot.bin: $(BUILD)/demoboot.elf
	$(OBJCOPY) -O binary $< $@
$(BUILD)/demoload-start.o: boot/demoload-start.S boot/handoff.S boot/handoff-c.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
	@e=$$($(TOOLPREFIX)nm $@ | awk '$$3 == "msg_kick" { print "0x" $$1 }'); \
	    test -n "$$e" && test -z "$$($(TOOLPREFIX)objdump -d -m m68k:68000 -j .text.start --stop-address=$$e $@ | grep '\.short\|(bad)')" || \
	    { echo "demoload-start.S: the entry up to msg_kick must be 68000 code (a 68000 Amiga runs it)"; rm -f $@; exit 1; }
$(BUILD)/demoload.bo: boot/demoload.c boot/demounpack.h boot/bootmem.h | $(BUILD)
	$(CC) $(CFLAGS) -Os -c $< -o $@
$(BUILD)/demoscreen.bo: boot/demoscreen.c | $(BUILD)
	$(CC) $(filter-out -m68020-60,$(CFLAGS)) -Os -m68000 -c $< -o $@
	@test -z "$$($(TOOLPREFIX)nm -u $@ | grep -v zb_os | grep -v SysBase)" || { echo "demoscreen must call nothing but zb_os (it runs on a 68000)"; exit 1; }
$(BUILD)/demounpack.bo: boot/demounpack.c boot/demounpack.h | $(BUILD)
	$(CC) $(CFLAGS) $(MINIZ_CFLAGS) -DMINIZ_NO_MALLOC -c $< -o $@
$(BUILD)/demo-tinfl.bo: user/miniz/miniz_tinfl.c | $(BUILD)
	$(CC) $(CFLAGS) $(MINIZ_CFLAGS) -DMINIZ_NO_MALLOC -c $< -o $@
DEMOLOADOBJS := $(BUILD)/demoload-start.o $(BUILD)/demoload.bo $(BUILD)/demoscreen.bo $(BUILD)/demounpack.bo $(BUILD)/demo-tinfl.bo
$(BUILD)/demoload.elf: $(DEMOLOADOBJS) link/user.ld
	$(CC) $(CFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections $(DEMOLOADOBJS) $(LIBGCC) -o $@
$(BUILD)/demoload.zx: $(BUILD)/demoload.elf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@

# bootmenu: the boot menu of a disk with several systems (docs/man/bootmenu.txt), built the same way as zenixboot
$(BUILD)/bootmenu-start.o: boot/bootmenu-start.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/bootmenu.bo: boot/bootmenu.c | $(BUILD)
	$(CC) $(CFLAGS) -Os -c $< -o $@
$(BUILD)/bootmenu.elf: $(BUILD)/bootmenu-start.o $(BUILD)/bootmenu.bo link/user.ld
	$(CC) $(CFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    $(BUILD)/bootmenu-start.o $(BUILD)/bootmenu.bo $(LIBGCC) -o $@
$(BUILD)/bootmenu.zx: $(BUILD)/bootmenu.elf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@
$(BUILD)/bootmenu: $(BUILD)/bootmenu.zx tools/mkhunk.py
	python3 tools/mkhunk.py $< $@

$(BUILD)/start.o: kernel/start.S $(BUILD)/stage0.bin | $(BUILD)
	$(CC) $(ASFLAGS) -Wa,-I$(BUILD) $< -o $@
# -fcallgraph-info=su: each object's call graph with its frames' sizes (NAME.ci beside it; the code is not changed),
# for the kernel stack's budget (tools/kstack-check.py, run by the kernel.bin rule: audit 2026-12-24 K-07)
$(BUILD)/%.o: kernel/%.c $(wildcard kernel/*.h) | $(BUILD)
	$(CC) $(CFLAGS) $(KOPT_$*) -fcallgraph-info=su -c $< -o $@
# -Os for the kernel files that are truly cold (DESIGN D13, docs/d13-shared-code.md section 10: room for the shared
# code): every wait in them is timed by the E-clock or a timer, none is on a hot path. The floppy's track coding
# (mfm.h) keeps -O2 through a pragma in floppy.c. Everything else stays -O2.
KOPT_floppy := -Os
KOPT_emmc := -Os
KOPT_a3000 := -Os
KOPT_rtc := -Os
KOPT_kbd := -Os
KOPT_gfx := -Os
KOPT_term := -Os
KOPT_gcon := -Os
KOPT_chips := -Os -fno-jump-tables
# DESIGN D65: the system call switch (its cases call the hot code elsewhere: vfs, ipc, proc; the dispatch is the same
# jump table) at -Os pays for the card hooks and the consoles' variable width, so the stock A1200 keeps its free memory
KOPT_syscall := -Os
# DESIGN D28: the console's widths and the Unicode font's checks (cold, -Os; the width lookup keeps -O2 by an
# attribute), with the width table generated from the C library's own tables (picolibc's combining.t and wide.t)
KOPT_confont := -Os -I$(BUILD)
$(BUILD)/confont.o: $(BUILD)/conwidth.h
$(BUILD)/conwidth.h: tools/mkconfont.py libc/picolibc/newlib/libc/string/combining.t libc/picolibc/newlib/libc/string/wide.t | $(BUILD)
	python3 tools/mkconfont.py widths $@
# DESIGN D16 rule 14 (room for events and signals, measured 2026-10-26): tty.c (line discipline at typing speed) and
# vfs.c (dispatch and path routing; the time goes to the servers) at -Os save 4048 bytes of the RAM floppy's kernel; the
# pipes copy with main.c's memcpy (-O2; audit 2026-11-23 OS-13). The scheduler, ipc.c and the interrupt entries stay -O2.
KOPT_tty := -Os
KOPT_vfs := -Os
# DESIGN D16's own files (rule 14): events and signals at -Os; only the one-word test on the return paths is inline
KOPT_event := -Os
KOPT_signal := -Os
# DESIGN D19 9.3: the entropy pool and the random devices: cold, -Os in their own file
KOPT_random := -Os
# DESIGN D19 4.1-4.3: the socket layer (the time goes to the network server): -Os in its own file
KOPT_sock := -Os
# DESIGN D19 step 7: the drivers' system call (claims, DMA memory, quiesce, the blocks to netd): cold, -Os
KOPT_drv := -Os
# DESIGN D29 step 2: ZINE's kernel part (SYS_zine: the checks, the sync, the hand-over and the resume): cold, -Os
KOPT_zine := -Os
# D57 K3: a guest's FPU state (the kernel is soft-float: this file alone is assembled for the FPU)
$(BUILD)/gfpu.o: kernel/gfpu.S | $(BUILD)
	$(CC) $(ASFLAGS) -m68881 $< -o $@
$(BUILD)/%.o: kernel/%.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
# DESIGN D68 (docs/d68-debugger-on-demand.md section 4): the debugger's kernel part, /lib/zdb/dbg.kmod, is not in the
# kernel: kernel/dbgmod.c is linked against this very kernel's symbols (--just-symbols) and tools/mkkmod.py writes its
# BLAKE2s-256 and length into kernel.elf (dbgmod_pin) before kernel.bin is made, so the kernel takes only this file.
# The kernel keeps every symbol the part uses (dbgmod-keep.ld: EXTERN of dbgmod.o's undefined symbols, roots for
# --gc-sections). No sibling calls in the part: a tail call into the kernel would be PC-relative (mkkmod refuses it).
# DESIGN D105 step 2 (docs/d105-fpu.md 6): the two FPSP parts the same way, /lib/fpu/fpsp040.kmod and fpsp060.kmod:
# Motorola's packages (user/zine/msp, unchanged) with the kernel's call-outs; each one object first (ld -r), every
# symbol but its entry made local.
KOPT_dbgmod := -fno-optimize-sibling-calls
KOPT_fpspmod := -fno-optimize-sibling-calls
FPSP040SRC := $(filter-out user/zine/msp/040/skeleton.S,$(wildcard user/zine/msp/040/*.S))
$(BUILD)/fpsp060-k.o: kernel/fpsp060.S kernel/fpsp.h user/zine/msp/060/fpsp.sa | $(BUILD)
	$(CC) -m68060 -x assembler-with-cpp -c -Ikernel $< -o $@
$(BUILD)/fpsp040-k.o: kernel/fpsp040.S kernel/fpsp.h user/zine/msp/040/fpsp.h | $(BUILD)
	$(CC) -m68040 -x assembler-with-cpp -c -Ikernel $< -o $@
$(BUILD)/fpsp060-r.o: $(BUILD)/fpsp060-k.o $(BUILD)/fpspmod.o
$(BUILD)/fpsp040-r.o: $(BUILD)/fpsp040-k.o $(BUILD)/fpspmod.o $(FPSP040SRC:user/zine/msp/040/%.S=$(BUILD)/zsp040-%.o)
$(BUILD)/fpsp060-r.o $(BUILD)/fpsp040-r.o:
	$(TOOLPREFIX)ld -r $^ -o $@
$(BUILD)/fpsp060.o $(BUILD)/fpsp040.o: $(BUILD)/fpsp%.o: $(BUILD)/fpsp%-r.o
	$(TOOLPREFIX)objcopy --keep-global-symbol=fpspmod_entry $< $@
KPARTS := $(BUILD)/dbgmod.o $(BUILD)/fpsp040.o $(BUILD)/fpsp060.o
KMODS := $(BUILD)/dbg.kmod $(BUILD)/fpsp040.kmod $(BUILD)/fpsp060.kmod
$(BUILD)/dbgmod-keep.ld: $(KPARTS)
	$(TOOLPREFIX)nm -u $^ | awk 'NF == 2 { print "EXTERN(" $$2 ")" }' | sort -u > $@
# kernel-zfs.elf: the kernel for a ZenixFS root (DESIGN D34), the same but for these objects; the parts carry what it needs
# to take them too (mkkmod --also)
KZDIFF := embed svc syscall dbg
KZOBJS := $(foreach o,$(KOBJS),$(if $(filter $(KZDIFF:%=$(BUILD)/%.o),$(o)),$(BUILD)/zfs-$(notdir $(o)),$(o)))
$(BUILD)/kernel.elf $(BUILD)/kernel-zfs.elf $(KMODS) &: $(KOBJS) $(KZOBJS) $(KPARTS) $(BUILD)/dbgmod-keep.ld link/kernel.ld link/kmod.ld tools/mkkmod.py tools/mkzexe.py
	$(CC) $(CFLAGS) -nostartfiles -T link/kernel.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    $(KOBJS) $(BUILD)/dbgmod-keep.ld $(LIBGCC) -o $(BUILD)/kernel.elf
	$(CC) $(CFLAGS) -nostartfiles -T link/kernel.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    $(KZOBJS) $(BUILD)/dbgmod-keep.ld $(LIBGCC) -o $(BUILD)/kernel-zfs.elf
	$(CC) $(CFLAGS) -nostartfiles -T link/kmod.ld -Wl,--build-id=none -Wl,-q \
	    -Wl,--just-symbols=$(BUILD)/kernel.elf $(BUILD)/dbgmod.o -o $(BUILD)/dbgmod.elf
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/dbgmod.elf
	TOOLPREFIX=$(TOOLPREFIX) tools/mkkmod.py --also $(BUILD)/kernel-zfs.elf $(BUILD)/kernel.elf $(BUILD)/dbgmod.o $(BUILD)/dbgmod.elf $(BUILD)/dbg.kmod
	n=1; for p in fpsp040 fpsp060; do \
	    $(CC) $(CFLAGS) -nostartfiles -T link/kmod.ld -Wl,--build-id=none -Wl,-q \
	        -Wl,-e,fpspmod_entry -Wl,--just-symbols=$(BUILD)/kernel.elf $(BUILD)/$$p.o -o $(BUILD)/$$p.elf && \
	    TOOLPREFIX=$(TOOLPREFIX) tools/mkkmod.py --also $(BUILD)/kernel-zfs.elf $(BUILD)/kernel.elf $(BUILD)/$$p.o $(BUILD)/$$p.elf $(BUILD)/$$p.kmod \
	        $$n fpspmod_entry || exit 1; n=$$((n + 1)); done
# The RAM floppy (zenix-ram.adf) holds the bootblock (1 KB), the kernel and the RAM disk (RAMDISK_K KB) in 880 KB: the
# kernel may grow to KERNEL_MAX bytes. Every build says how much is left; tools/mkadf.py refuses an image that is over.
# The mount tests' floppy (zenix-mount.adf) has a RAM disk of its own size (RAMDISK_MOUNT_K: it carries /sbin/zfsd,
# DESIGN D19 step 1). Its RAM disk carries no test scripts (NOTESTS=1: the mount tests run none of /tests); that made
# room for D20 step 1's 8 KB (3 blocks were free). Since D97 (2026-12-18) it is an HD floppy (1.76 MB, booted from an
# HD drive in FS-UAE: fsuae/mounts.fs-uae), so the RAM floppy alone binds the kernel (KERNEL_MAX, ksize-check's ROOM).
# 616 since the file-system audit's fixes (2026-12-25, branch fixfs: 2.9 KB of the built-in ext2 server).
# 627 since D97 (2026-12-18): 10 KB of the RAM floppy's 48 free blocks given to the kernel (38 left).
# 621 since the audit of 2026-12-24's kernel fixes (D129 and K-01 to K-14, DRV-01 to DRV-11: tools/ksize-budget): 6 KB
# more of the RAM floppy's free blocks given to the kernel (32 left); 619 with the second round's (K2-01, ZINE-01,
# CON-01: 30 left).
# 611 since DESIGN D133 (2026-12-26, consoles of 7 x 7 cells: 4.7 KB of kernel.bin); 610 since D57 22 (2026-12-27, a
# guest's timer interrupt: 1.4 KB); 609 since /dev is listed (2026-12-27: 0.8 KB).
# 608 since the second screen (2026-12-28, D14 12).
# 607 since D57 23.21 (2026-12-28, the blitter's registers noted for the guest: 0.4 KB).
# 606 since D57 23.33 (2026-12-28, a guest's writes to Paula's registers done for it: 0.4 KB).
# 605 since 2026-12-29 (DESIGN D135, the mouse's wheel: 450 bytes of kernel.bin),
# 604 for the memory copies eight long words a round and the names fsd remembers (930 bytes).
RAMDISK_K := 601
# 637 since DESIGN D72 (2026-12-15, the kit as a shared library: ZEXL programs bound to a ZLB1 library at load, and
# the per-process CPU count: 1.5 KB of kernel.bin; the RAM floppy had 284 bytes left).
# 639 since DESIGN D57 (2026-12-07, ZINE's guest mode: K1-K3 and SYS_guest, 1.2 KB of kernel.bin).
# 712 since DESIGN D28 step 2 (2026-10-29): the console's UTF-8 took about 9 KB of kernel; 33 blocks stay free there.
# Not less: at 708 (12 blocks free) mounttest's links part runs out of space in /tmp (2026-10-31). tar, tree and realpath left it
# when fsck.zenixfs grew by its repairs (DESIGN D34): zenixfstest carries them on its own disk. 710 since DESIGN D37
# (2026-11-04, the 040/060 data cache: 2 KB of kernel): 41 blocks free there (43 at 712). 704 since DESIGN D38 step 1
# (2026-11-04, pseudo-terminals: 3.6 KB of kernel): 35 blocks free, mounttest passes. 700 since DESIGN D38 step 2
# (2026-11-04, the console handed to the display server: 4 KB of kernel). 699 since DESIGN D28 20 (2026-11-04, the
# console's ring of rows: 1.3 KB of kernel). Its free blocks are the room the mount tests write into (about 13 blocks:
# mount points and files in / and /tmp; tools/mounttest.sh refuses to run below 16): by 2026-11-06 only 1 was left,
# and LEAN=1 (tools/mkroot.sh: no /etc/zdesk, a one-block /lost+found) gave 25 back (26 free). 692 since DESIGN D41
# (2026-11-12, memory protection: about 7 KB of kernel, kernel/mmu.c and its hooks). 689 since DESIGN D44 (2026-11-12,
# the CD drive: about 2.4 KB of kernel, ATAPI in kernel/ide.c and cd0 in the built-in diskd). 688 since DESIGN D45
# revision 3 (2026-11-12, memory protection's code in a span of its own: 200 bytes of kernel.bin). 685 since DESIGN D46
# (2026-11-12, USB sticks: 3.4 KB of kernel.bin: the built-in diskd's usb0 2.3 KB, stage0's boot-only lookup 0.7 KB).
# 684 since DESIGN D49 (2026-11-13, directories in batches: 1.1 KB of kernel.bin, the built-in fsd's 0.7 KB). 683
# since DESIGN D53 (2026-11-13, scripts started by their #! line: 712 bytes of kernel.bin). 678 since DESIGN D54
# (2026-11-13, the live debugger: 4.9 KB of kernel.bin, kernel/dbg.c and its hooks).
# 677 with both (D54 and d29 16.23, merged 2026-11-14).
# 676 since D41 section 19 (2026-11-17, protection on by default: telling a full 68040/060 from an LC or EC one, 130
# bytes of kernel.bin), and the full audit (2026-11-14: K1's group checks and K2's debugger record looked up again,
# 68 bytes of kernel.bin). 674 since DESIGN D60 stage 1 (2026-11-22, a translation tree per process: 2 KB of
# kernel.bin); 666 since D60 stage 2 (2026-11-22, the records, inboxes and windows: 8.3 KB of kernel.bin); 660 since D60
# stage 3 (2026-11-23, every server confined: grants, SYS_shm, SYS_callv, the peer lend, 6.6 KB of kernel.bin); 658 for its
# two reviews' fixes (2026-11-23). 655 since D60 stage 4 (2026-11-23, DRV_AUDIO, DRV_PARXFER with the plipbox's line,
# the boot tables' copies, the chip RAM checks: 4.2 KB of kernel.bin, 2.6 KB of it in the protection span). 652 since
# D60 stage 5 (2026-11-23, zup's bundle copies, ZINE's checks and rebuild, MMU=STRICT and MMU=D41: about 3 KB, most of
# it in the protection span). 649 since D60 stage 6 (2026-11-24, the speed pass: 2.6 KB of kernel.bin, 2.2 KB of it in
# the protection span; with D61's CON_MOUSE the floppy had 700 bytes left, under the 800 kept). 648 since the audit
# of 2026-11-23's memory and pipe wins (2026-11-24, OS-3 to OS-6 and OS-13: about 380 bytes of kernel.bin; the floppy
# had 516 bytes left). 647 since DESIGN D63 (2026-11-28, the Pi's HDMI size and EDID asked at boot, boot-only: 590
# bytes of kernel.bin; the floppy had 568 bytes left). 646 since DESIGN D65 (2026-12-06, native RTG: 1.3 KB more
# kernel.bin, 2.4 KB of it the card span given back at boot on a machine without a card; the system call switch at -Os
# paid for the rest; the floppy had 236 bytes left). 645 since DESIGN D66 (2026-12-06, UI scaling: about 390 bytes of
# kernel.bin, all but 16 of them in the card span; the floppy had 540 bytes left). DESIGN D68 (2026-12-06, the debugger's
# kernel part loaded on first use, /lib/zdb/dbg.kmod) made kernel.bin 2.9 KB smaller; the RAM disk was left as it is.
# 640 since DESIGN D69 (2026-12-07, D60 stage 7, the checked blitter and Copper: 8.1 KB more kernel.bin, 6.3 KB of
# it the protection span given back at boot without an MMU; the floppy keeps 1,072 bytes). 638 since DESIGN D57
# (2026-12-07, ZINE's guest mode: 1.2 KB of kernel.bin for K1-K3 and SYS_guest). 637 since DESIGN D72 (2026-12-15).
# 700 since D97 (2026-12-18), the HD floppy: room for /lib/card's drivers (23 KB, which left 11 free blocks at 637,
# under the 16 mounttest needs) and the tests' files.
RAMDISK_MOUNT_K := 700
KERNEL_MAX := $(shell echo $$((901120 - 1024 - $(RAMDISK_K) * 1024)))
KERNEL_MAX_MOUNT := $(shell echo $$((1802240 - 1024 - $(RAMDISK_MOUNT_K) * 1024)))
$(BUILD)/kernel.bin: $(BUILD)/kernel.elf tools/mkzexe.py tools/check-68020-60.sh tools/check-init.py tools/ksize-check.sh tools/ksize-budget tools/uok-check.py tools/kstack-check.py
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	TOOLPREFIX=$(TOOLPREFIX) tools/check-init.py $<
	tools/uok-check.py kernel/syscall.c
	tools/mkzexe.py --delta $< $@
	@KSIZE_SKIP=$(if $(DIAG)$(GFXDEPTH),1) TOOLPREFIX=$(TOOLPREFIX) tools/ksize-check.sh $(BUILD) $@ $(KERNEL_MAX) || { rm -f $@; exit 1; }
	@python3 tools/kstack-check.py $(BUILD) || { rm -f $@; exit 1; }
	@s=$$(wc -c < $@); echo "$@: $$s of $(KERNEL_MAX) bytes, $$(($(KERNEL_MAX) - s)) left for the kernel on the RAM floppy" \
	    "($$(($(KERNEL_MAX_MOUNT) - s)) on the mount tests' floppy)"; \
	    [ $$s -le $(KERNEL_MAX) ] || echo "$@: WARNING: $$((s - $(KERNEL_MAX))) bytes too big for the RAM floppy (zenix-ram.adf)"; \
	    [ $$s -le $(KERNEL_MAX_MOUNT) ] || echo "$@: WARNING: $$((s - $(KERNEL_MAX_MOUNT))) bytes too big for the mount tests' floppy (zenix-mount.adf)"

# The test-only kernel (DESIGN D19 step 1): the same kernel with the ZenixFS server built in, for the emulator tests
# that boot a ZenixFS root (zroot-test, svc-test z and zo). A ZenixFS root needs its server before any file can be read,
# and the shipped kernel no longer carries one. Too big for a RAM floppy: on a kernel-only floppy, zenix-zfs.adf.
# Updates never install it over a ZenixFS root's kernel by mistake: zenixboot reads the kernel's root list (ZSRV).
# boot, built again for it with the choices for a damaged ZenixFS root (DESIGN D34): no bytes for every other machine
$(BUILD)/bootz.uo: user/boot.c user/rootpick.h user/volid.h user/rdb.h user/randseed.h kernel/diskproto.h kernel/fsproto.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -DKERNEL_ZFSD -c $< -o $@
$(BUILD)/bootz.uelf: $(BUILD)/bootz.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/bootz.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/bootz.zx: $(BUILD)/bootz.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(STACK_boot)
$(BUILD)/zfs-%.o: kernel/%.c $(wildcard kernel/*.h) | $(BUILD)
	$(CC) $(CFLAGS) $(KOPT_$*) -DKERNEL_ZFSD -c $< -o $@
$(BUILD)/zfs-embed.o: kernel/embed.S $(BUILD)/fsd.zx $(BUILD)/bootz.zx $(BUILD)/diskd.zx $(BUILD)/zfsd.zx | $(BUILD)
	$(CC) $(ASFLAGS) -DKERNEL_ZFSD -Wa,-I$(BUILD) $< -o $@
$(BUILD)/kernel-zfs.bin: $(BUILD)/kernel-zfs.elf tools/mkzexe.py tools/check-68020-60.sh tools/check-init.py
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	TOOLPREFIX=$(TOOLPREFIX) tools/check-init.py $<
	tools/mkzexe.py --delta $< $@
$(BUILD)/zenix-zfs.adf: $(BUILD)/bootblock.bin $(BUILD)/kernel-zfs.bin tools/mkadf.py
	python3 tools/mkadf.py $(BUILD)/bootblock.bin $(BUILD)/kernel-zfs.bin $@

# the standard floppy carries only the bootblock and the kernel (the root filesystem is on the disk)
$(BUILD)/zenix.adf: $(BUILD)/bootblock.bin $(BUILD)/kernel.bin tools/mkadf.py
	python3 tools/mkadf.py $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $@

# The floppy has room for about 780 KB of root filesystem after the kernel. The RAM-disk image only serves the RAM-boot
# and disk-tool tests, so it gets a fixed short list of programs instead of everything (a new program does not need
# adding here, and cannot overflow the image).
RAMAPPS := init login sh ls cat echo pwd ps free wc hello crash uname df fdisk mkfs_ext2 fsck_ext2 sync mkdir rmdir rm cp mv \
           touch head tail sleep true false chmod id whoami su passwd chown ln stat cmp date env printenv dmesg lsblk
# the mount tests (tools/mounttest.sh) boot their own small floppy: the standard RAM image is full (passwd, whoami,
# uname and touch left out 2026-10-30, no mount test runs them: the allocator's code, about 1 KB more in each program,
# had taken the room the tests write into; 25 KB stay free, as before; rmdir, id, head and env left out 2026-11-23,
# no mount test runs them: --help, --version and the refusal of unknown options, about 0.5 KB more in each program)
MOUNTAPPS := init login sh ls ln cmp seq cat echo pwd mkdir rm cp mv df sync fdisk mkfs_ext2 fsck_ext2 mount umount \
             mkfs_zenixfs fsck_zenixfs su chmod wc tail ps stat sleep true false \
             kill pgrep grep dmesg svctest zfsd readlink

# development/test image: the same, plus a small root filesystem that the bootblock loads into RAM.
# For machines without an IDE disk (a Gotek boot) and for testing. Not part of the standard build.
$(BUILD)/root-ram.img: $(USERZX) $(shell find rootfs -type f) tools/mkroot.sh
	NOCARD=1 NOMAN=1 NOTESTS=1 tools/mkroot.sh $@ $(BUILD) "$(RAMAPPS)" $(RAMDISK_K)K 128

$(BUILD)/root-mount.img: $(USERZX) $(SBINZX) $(shell find rootfs -type f) tools/mkroot.sh Makefile
	NOCARD=1 LEAN=1 NOMAN=1 NOPURE=1 NOTESTS=1 tools/mkroot.sh $@ $(BUILD) "$(MOUNTAPPS)" $(RAMDISK_MOUNT_K)K 128

$(BUILD)/zenix-mount.adf: $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $(BUILD)/root-mount.img tools/mkadf.py
	python3 tools/mkadf.py $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $@ $(BUILD)/root-mount.img hd

$(BUILD)/zenix-ram.adf: $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $(BUILD)/root-ram.img tools/mkadf.py
	python3 tools/mkadf.py $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $@ $(BUILD)/root-ram.img

# The install floppies (DESIGN D35, tools/mkinstall.py): disk 1 boots a RAM disk with zinstall and what it runs; the rest of disk 1
# and the other disks hold the set, package bundles one after another. RAMDISK_INSTALL_K: enough for those programs and /tmp;
# what it takes from disk 1 is what the set does not get there (the build says how much is left). The kernel and it must fit
# disk 1 (880 KB): 2026-12-25 they no longer did, so the graphics card drivers, the desktop's settings, ps, free and df
# are not on it, nor since 2026-12-31 echo, which the shell has itself (mkdir is: the way back, zinstall --undo, asks for it). About 10 KB of it are free for /tmp
# (mkroot.sh LEAN: the 12 KB mke2fs wants for a moment are not needed).
INSTALLAPPS := init login sh ls cat sync mount umount mkdir mkfs_ext2 mkfs_zenixfs fsck_ext2 fsck_zenixfs fdisk reboot zfsd zinstall
# 606 since 2026-12-27 (dmesg left out: the kernel had outgrown disk 1 again, seen only by the nightly's zinstall-test).
# 605 since 2026-12-28 (D57 23.33), 604 and then 603 since 2026-12-29 (D135, lcopy.h), 602 and then 601 since 2026-12-31 (D139, D69 18), 600 since 2027-01-02 (libz.c's memset). Always smaller than RAMDISK_K: then a kernel that fits the RAM floppy (every build checks that) fits disk 1 too.
RAMDISK_INSTALL_K := 600
ifneq ($(shell [ $(RAMDISK_INSTALL_K) -lt $(RAMDISK_K) ] && echo y),y)
$(error RAMDISK_INSTALL_K ($(RAMDISK_INSTALL_K)) must be below RAMDISK_K ($(RAMDISK_K)): the install floppy holds the same kernel)
endif
$(BUILD)/root-install.img: $(USERZX) $(SBINZX) $(shell find rootfs -type f) tools/mkroot.sh Makefile
	NOCARD=1 LEAN=1 NOMAN=1 NOPURE=1 NOTESTS=1 MOUNTDIRS="mnt" tools/mkroot.sh $@ $(BUILD) "$(INSTALLAPPS)" $(RAMDISK_INSTALL_K)K 96
# and, for a start from AmigaOS with no floppy (install/from-amigaos/: zenixboot, the kernel, zinstall-ram.img), the same programs with
# the install set as files (tools/mkinstall.py CORE: the optional packages come by zpkg -S later): RAMDISK_INSTALL_HD_K, for a
# machine with fast RAM (zenixboot loads it whole; kept small enough for the 4 MB minimum: 3,400 with the whole set failed,
# FA-3). mkinstall.py fails with the numbers when the set outgrows it.
RAMDISK_INSTALL_HD_K := 2900
$(BUILD)/root-install-hd.img: $(USERZX) $(SBINZX) $(shell find rootfs -type f) tools/mkroot.sh
	NOCARD=1 LEAN=1 NOMAN=1 NOPURE=1 NOTESTS=1 MOUNTDIRS="mnt" tools/mkroot.sh $@ $(BUILD) "$(INSTALLAPPS)" $(RAMDISK_INSTALL_HD_K)K 128
install-floppies: $(BUILD)/install/zenix-install-1.adf
$(BUILD)/install/zenix-install-1.adf: $(BUILD)/bootblock.bin $(BUILD)/kernel.bin $(BUILD)/kernel-zfs.bin $(BUILD)/root-install.img $(BUILD)/root-install-hd.img $(BUILD)/zenixboot $(BUILD)/pkg/list tools/mkinstall.py tools/mkadf.py tools/mkzup.py
	python3 tools/mkinstall.py $(BUILD) $(BUILD)/install

# ---- servers built into the kernel image ----
$(BUILD)/ext2_fsd.uo: kernel/ext2.c kernel/ext2.h kernel/fsperm.h user/fsenv.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -DFSD -c $< -o $@
$(BUILD)/regex.uo: user/regex.c user/regex.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
$(BUILD)/sed.uelf: $(BUILD)/sed.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/sed.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/less.uelf: $(BUILD)/less.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/less.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/edit.uelf: $(BUILD)/edit.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/edit.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

MINIZ_CFLAGS := -Iuser/miniz/shim -Iuser/miniz -Wno-unused-parameter -Wno-sign-compare -Wno-implicit-fallthrough -Wno-misleading-indentation -Wno-unused-function
$(BUILD)/miniz_tdef.uo: user/miniz/miniz_tdef.c | $(BUILD)
	$(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/miniz_tinfl.uo: user/miniz/miniz_tinfl.c | $(BUILD)
	$(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/gzip.uo: user/gzip.c user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/gzip.uelf: $(BUILD)/gzip.uo $(BUILD)/miniz_tdef.uo $(BUILD)/miniz_tinfl.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/gzip.uo $(BUILD)/miniz_tdef.uo $(BUILD)/miniz_tinfl.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

# zup (DESIGN D15, /sbin/zup): inflate (miniz), SHA-256 (sha.c) and the package formats' parsers (zpkgfmt.c, D22 4.2:
# one copy for zup, zpkg and the tests)
$(BUILD)/sha256.uo $(BUILD)/sha256.po: user/sha256.h user/bytes.h
$(BUILD)/zpkgfmt.uo: user/zpkgfmt.c user/zpkgfmt.h user/sha256.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zup.uo: user/zup.c user/zpkgfmt.h user/libz.h user/usys.h user/sha256.h kernel/fsproto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/zup.uelf: $(BUILD)/zup.uo $(BUILD)/zpkgfmt.uo $(BUILD)/miniz_tinfl.uo $(BUILD)/sha256.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/zup.uo $(BUILD)/zpkgfmt.uo $(BUILD)/miniz_tinfl.uo $(BUILD)/sha256.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

# zinstall (DESIGN D35, docs/man/zinstall.txt): the tables and the boot partition's writer in files of their own (the PC's tests
# build the same files, tools/zinstall-host-test.py), inflate, SHA-256 and the package formats as zup has them
ZINSTALLOBJS := $(BUILD)/zinstall-table.uo $(BUILD)/zinstall-ffsw.uo $(BUILD)/zinstall-bootkeep.uo $(BUILD)/cr/user/zpkg/bootfs.o \
                $(BUILD)/zpkgfmt.uo $(BUILD)/miniz_tinfl.uo $(BUILD)/sha256.uo $(BUILD)/pw.uo $(BUILD)/sha.uo
$(BUILD)/zinstall-table.uo: user/zinstall/table.c user/zinstall/table.h user/rdb.h user/sha256.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zinstall-ffsw.uo: user/zinstall/ffsw.c user/zinstall/ffsw.h user/sha256.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zinstall-bootkeep.uo: user/zinstall/bootkeep.c user/zinstall/bootkeep.h user/zpkg/zpkg.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zinstall.uo: user/zinstall.c user/pw.h user/zpw.h user/zinstall/table.h user/zinstall/ffsw.h user/zinstall/bootkeep.h user/zpkg/zpkg.h user/zpkgfmt.h user/sha256.h user/libz.h user/usys.h kernel/diskproto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/zinstall.uelf: $(BUILD)/zinstall.uo $(ZINSTALLOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/zinstall.uo $(ZINSTALLOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@

# programs that look up users and groups (/etc/passwd, /etc/group), and those that also check passwords
PWAPPS := ls id whoami chown renice useradd userdel gpasswd netstat
AUTHAPPS := login su sudo passwd sha256sum
$(PWAPPS:%=$(BUILD)/%.uelf): $(BUILD)/%.uelf: $(BUILD)/%.uo $(BUILD)/pw.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $< $(BUILD)/pw.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
$(AUTHAPPS:%=$(BUILD)/%.uelf): $(BUILD)/%.uelf: $(BUILD)/%.uo $(BUILD)/pw.uo $(BUILD)/sha.uo $(BUILD)/sha256.uo $(BUILD)/zkr.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $< $(BUILD)/pw.uo $(BUILD)/sha.uo $(BUILD)/sha256.uo $(BUILD)/zkr.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# DESIGN D75 (docs/d75-keyring.md): the keyring. zkr is its client (login, passwd, dlogin, keyring; zkr.no for Zenith's
# programs), keyringd the service that holds the keys (/sbin/keyringd, port keyring), krstore the store's format with
# Monocypher's Argon2i and XChaCha20-Poly1305 (the PC's test builds the same file: tools/host/keyring-test.sh)
$(BUILD)/zkr.uo: user/zkr.c user/zkr.h user/krproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zkr.no: user/zkr.c user/zkr.h user/krproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/login.uo $(BUILD)/passwd.uo $(BUILD)/keyring.uo: user/zkr.h user/krproto.h
$(BUILD)/keyring.uelf: $(BUILD)/keyring.uo $(BUILD)/zkr.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/keyring.uo $(BUILD)/zkr.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/krstore.uo: user/krstore.c user/krstore.h crypto/monocypher/monocypher.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/keyringd.uo: user/keyringd.c user/krstore.h user/krproto.h crypto/zc/zc.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
# keyringd's own Monocypher: BLAKE2b not unrolled (its 43 KB at -O2 become 3 KB; Argon2i hashes with it only at its
# start and end), Argon2i's rounds at -O2 (the unlock's time); zc's generator from the library
$(BUILD)/kr-monocypher.uo: crypto/monocypher/monocypher.c crypto/monocypher/monocypher.h | $(BUILD)
	$(CC) -m68020-60 -msoft-float -ffunction-sections -fdata-sections -fno-common -g -O2 -DBLAKE2_NO_UNROLLING -c $< -o $@
$(BUILD)/keyringd.uelf: $(BUILD)/keyringd.uo $(BUILD)/krstore.uo $(BUILD)/kr-monocypher.uo $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/keyringd.uo $(BUILD)/krstore.uo $(BUILD)/kr-monocypher.uo $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/pw.uo $(BUILD)/sha.uo: $(BUILD)/%.uo: user/%.c user/pw.h user/sha256.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@

$(BUILD)/grep.uelf: $(BUILD)/grep.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/grep.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/awk.uelf: $(BUILD)/awk.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/awk.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/expr.uelf: $(BUILD)/expr.uo $(BUILD)/regex.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/expr.uo $(BUILD)/regex.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/fsck_ext2.uelf: $(BUILD)/fsck_ext2.uo $(BUILD)/ext2_fsd.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/fsck_ext2.uo $(BUILD)/ext2_fsd.uo $(BUILD)/libz.uo $(LIBGCC) -o $@

$(BUILD)/fsd.uelf: $(BUILD)/fsd.uo $(BUILD)/ext2_fsd.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/fsd.uo $(BUILD)/ext2_fsd.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/fsd.zx: $(BUILD)/fsd.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ 16384
$(BUILD)/boot.uo: user/rootpick.h user/volid.h user/rdb.h kernel/diskproto.h
$(BUILD)/diskd.uo: user/say.h user/rdb.h kernel/diskproto.h
$(BUILD)/fsd.uo: user/volid.h user/diskcall.h kernel/diskproto.h kernel/fsproto.h
$(BUILD)/embed.o: kernel/embed.S $(BUILD)/fsd.zx $(BUILD)/boot.zx $(BUILD)/diskd.zx | $(BUILD)
	$(CC) $(ASFLAGS) -Wa,-I$(BUILD) $< -o $@

# ---- ZenixFS: the library (zenixfs/zenixfs.c, also built for the host) as a Zenix program part, its tools and server ----
$(BUILD)/zenixfs_lib.uo: zenixfs/zenixfs.c zenixfs/zenixfs.h user/zenixfs_env.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -ffunction-sections -fdata-sections -DZENIXFS_FREESTANDING -Iuser -c $< -o $@
ZENIXFS_OBJS := $(BUILD)/zenixfs_lib.uo $(BUILD)/zenixfs_disk.uo
$(BUILD)/zenixfs_disk.uo: user/zenixfs_disk.c user/zenixfs_disk.h user/diskcall.h zenixfs/zenixfs.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -ffunction-sections -c $< -o $@
$(BUILD)/zenixfsd.uo: user/zenixfsd.c user/volid.h user/rdb.h kernel/fsperm.h kernel/fsproto.h user/zenixfs_disk.h zenixfs/zenixfs.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -ffunction-sections -c $< -o $@
$(BUILD)/zenixfsd.uelf: $(BUILD)/zenixfsd.uo $(ZENIXFS_OBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/zenixfsd.uo $(ZENIXFS_OBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/zfsd.zx: $(BUILD)/zenixfsd.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ 32768
$(BUILD)/mkfs_zenixfs.uelf: $(BUILD)/mkfs_zenixfs.uo $(ZENIXFS_OBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/mkfs_zenixfs.uo $(ZENIXFS_OBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/fsck_zenixfs.uelf: $(BUILD)/fsck_zenixfs.uo $(ZENIXFS_OBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $(BUILD)/fsck_zenixfs.uo $(ZENIXFS_OBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/mkfs_zenixfs.zx $(BUILD)/fsck_zenixfs.zx: %.zx: %.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ 32768

# ---- netd (DESIGN D19 step 4, docs/man/netd.txt): the network server, /sbin/netd, loaded from the disk the first time
# a program opens a socket. lwIP 2.2.1 (net/lwip, BSD-3: its notice ships as /usr/share/licenses/lwIP), its port
# (net/port: lwipopts.h, the random numbers, the checksum and the copy in 68020 assembler) and netd's core and main
# program (net/netd). Cold code at -Os; SLIP's byte loop (slipif.c, iface.c) at -O2 (the golden path). ----
LWIPSRC := net/lwip/src
LWIP_CORE := def dns inet_chksum init ip mem memp netif pbuf raw stats sys tcp tcp_in tcp_out timeouts udp
LWIP_IPV4 := dhcp etharp icmp ip4 ip4_addr ip4_frag
NETDOBJS := $(LWIP_CORE:%=$(BUILD)/lw-%.no) $(LWIP_IPV4:%=$(BUILD)/lw-%.no) $(BUILD)/lw-ethernet.no $(BUILD)/lw-slipif.no \
            $(BUILD)/np-port.no $(BUILD)/np-rand.no $(BUILD)/np-m68k.no \
            $(BUILD)/nd-core.no $(BUILD)/nd-sock.no $(BUILD)/nd-iface.no $(BUILD)/nd-config.no $(BUILD)/nd-main.no
NETCFLAGS := $(UCFLAGS) -Os -Inet/port/shim -Inet/port -I$(LWIPSRC)/include -Wno-unused-parameter -Wno-sign-compare \
             -Wno-implicit-fallthrough
NETHDRS := $(wildcard net/port/*.h net/port/arch/*.h net/netd/*.h $(LWIPSRC)/include/lwip/*.h \
                      $(LWIPSRC)/include/lwip/priv/*.h $(LWIPSRC)/include/lwip/prot/*.h $(LWIPSRC)/include/netif/*.h) \
           kernel/netproto.h user/libz.h user/usys.h
NOPT_slipif := -O2
NOPT_iface := -O2
$(BUILD)/lw-%.no: $(LWIPSRC)/core/%.c $(NETHDRS) | $(BUILD)
	$(CC) $(NETCFLAGS) $(NOPT_$*) -c $< -o $@
$(BUILD)/lw-%.no: $(LWIPSRC)/core/ipv4/%.c $(NETHDRS) | $(BUILD)
	$(CC) $(NETCFLAGS) $(NOPT_$*) -c $< -o $@
$(BUILD)/lw-%.no: $(LWIPSRC)/netif/%.c $(NETHDRS) | $(BUILD)
	$(CC) $(NETCFLAGS) $(NOPT_$*) -c $< -o $@
$(BUILD)/np-%.no: net/port/%.c $(NETHDRS) | $(BUILD)
	$(CC) $(NETCFLAGS) $(NOPT_$*) -c $< -o $@
$(BUILD)/np-m68k.no: net/port/m68k.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/nd-%.no: net/netd/%.c $(NETHDRS) | $(BUILD)
	$(CC) $(NETCFLAGS) $(NOPT_$*) -c $< -o $@
$(BUILD)/netd.uelf: $(NETDOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(NETDOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
# nettest checks netd's assembler against C (nettest asm)
$(BUILD)/nettest.uelf: $(BUILD)/nettest.uo $(BUILD)/np-m68k.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/nettest.uo $(BUILD)/np-m68k.no $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/nettest.uo $(BUILD)/netstat.uo $(BUILD)/ifconfig.uo $(BUILD)/route.uo $(BUILD)/ping.uo $(BUILD)/host.uo: user/socket.h kernel/netproto.h
# telnet (DESIGN D20, docs/man/telnet.txt) over telnet's core in net/telnet/ (no system calls, shared with the PC tests,
# tools/host/telnet-test.sh): the protocol, the keys and the tables cold (-Os), the stream filter every byte (-O2)
TNOBJS := $(BUILD)/tn-proto.no $(BUILD)/tn-filter.no $(BUILD)/tn-keys.no $(BUILD)/tn-cp437.no
TNOPT_filter := -O2
$(BUILD)/tn-%.no: net/telnet/%.c net/telnet/telnet.h | $(BUILD)
	$(CC) $(UCFLAGS) $(if $(TNOPT_$*),$(TNOPT_$*),-Os) -c $< -o $@
$(BUILD)/telnet.uo: user/telnet.c net/telnet/telnet.h user/xfer/xfer.h user/socket.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/telnet.uelf: $(BUILD)/telnet.uo $(TNOBJS) $(BUILD)/xf-detect.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/telnet.uo $(TNOBJS) $(BUILD)/xf-detect.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# wasabid (DESIGN D24, docs/man/wasabid.txt): the remote control daemon, /sbin/wasabid, its OS layer (user/wasabid.c)
# over its core in net/wasabi/ (no system calls, shared with the PC tests, tools/host/wasabi-test.sh) and regex.c
# (TEXT's patterns), and the menus' text's reader (display/menutext.h: UI's menu lines, D24 parity). All of it cold code:
# -Os (the main session, D24 step 0)
WSBOBJS := $(patsubst %,$(BUILD)/ws-%.no,core files info pure run screen desk tlsio regex) $(BUILD)/menutext.no
$(BUILD)/ws-%.no: net/wasabi/%.c net/wasabi/wasabi.h net/wasabi/wasabi_int.h user/regex.h display/menutext.h crypto/zc/zc_tls13s.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/ws-regex.no: user/regex.c user/regex.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/wasabid.uo: user/wasabid.c net/wasabi/wasabi.h user/socket.h kernel/netproto.h display/proto.h kernel/keymapproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/wasabid.uelf: $(BUILD)/wasabid.uo $(WSBOBJS) $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/wasabid.uo $(WSBOBJS) $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_wasabid := 8192
# nfscd (DESIGN D23, docs/d23-nfs.md): the server of an NFS mount, /sbin/nfscd, its OS layer (user/nfscd.c) over the
# NFS client core in net/nfs/ (no system calls, shared with the PC tests, tools/host/nfs-test.sh). Cold code: -Os
NFSOBJS := $(patsubst %,$(BUILD)/nfs-%.no,core ops proto rpc table write)
$(BUILD)/nfs-%.no: net/nfs/%.c net/nfs/nfs.h net/nfs/nfs_int.h kernel/fsproto.h kernel/errno.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/nfscd.uo: user/nfscd.c net/nfs/nfs.h user/socket.h kernel/netproto.h kernel/fsproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/nfscd.uelf: $(BUILD)/nfscd.uo $(NFSOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/nfscd.uo $(NFSOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_nfscd := 8192
# fatd (DESIGN D30, docs/d30-fat.md): the server of a FAT mount, /sbin/fatd, one file. Cold code: -Os
$(BUILD)/fatd.uo: user/fatd.c user/bytes.h user/utf16name.h user/volid.h user/diskcall.h kernel/fsperm.h kernel/fsproto.h kernel/diskproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
STACK_fatd := 8192
# ffsd (DESIGN D31, docs/d31-ffs.md): the server of an OFS or FFS mount, /sbin/ffsd, one file. Cold code: -Os
$(BUILD)/ffsd.uo: user/ffsd.c user/amigatext.h user/volid.h user/diskcall.h user/rdb.h kernel/fsperm.h kernel/fsproto.h kernel/diskproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
STACK_ffsd := 8192
# pfs3d (DESIGN D32, docs/d32-pfs3.md): the server of a PFS3 mount, read-only, /sbin/pfs3d, one file. Cold code: -Os
$(BUILD)/pfs3d.uo: user/pfs3d.c user/bytes.h user/amigatext.h user/volid.h user/diskcall.h kernel/fsperm.h kernel/fsproto.h kernel/diskproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
STACK_pfs3d := 8192
# iso9660d (DESIGN D44, docs/d44-cd.md): the server of an ISO 9660 mount (a CD), read-only, /sbin/iso9660d. Cold code: -Os
$(BUILD)/iso9660d.uo: user/iso9660d.c user/bytes.h user/volid.h user/diskcall.h kernel/fsperm.h kernel/fsproto.h kernel/diskproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
STACK_iso9660d := 8192
# exfatd (DESIGN D47, docs/d47-exfat.md): the server of an exFAT mount (a USB stick), read-only, /sbin/exfatd. Cold code: -Os
$(BUILD)/exfatd.uo: user/exfatd.c user/bytes.h user/utf16name.h user/volid.h user/diskcall.h kernel/fsperm.h kernel/fsproto.h kernel/diskproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
STACK_exfatd := 8192
# ---- Zenix Desktop (DESIGN D38, docs/d38-desktop.md): the display server /sbin/displayd (display/server/: the
# protocol, the input and the font reader cold, -Os; the drawing and the fonts -O2: the golden path, input to screen), the client
# library display/lib/libdisplay.c linked into each client (static, D38 5), the test client dpytest ----
DPYDOBJS := $(patsubst %,$(BUILD)/dpyd-%.no,displayd win draw font cell7 amifont fb screen)
$(BUILD)/dpyd-%.no: display/server/%.c display/server/dpyd.h display/server/amifont.h display/ttf/ttfont.h display/ttf/ttf.h display/server/fb.h display/server/hvslist.h kernel/hwinfo.h kernel/cardproto.h kernel/chipsproto.h display/proto.h display/penmap.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -DDIW_V=$(DIWV) $(if $(filter displayd win amifont fb screen hvslist,$*),-Os) -c $< -o $@
$(BUILD)/displayd.uelf: $(DPYDOBJS) $(BUILD)/screenfile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(DPYDOBJS) $(BUILD)/screenfile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_displayd := 8192
# the Pi's own graphics (DESIGN D63, docs/d63-pistorm-gfx.md): displayd draws on the Pi's picture with
# display/server/hvslist.c (no system calls: tools/hvs-host-test.sh builds it on the PC); /sbin/pidisplay lists the
# modes (screenprefs runs it), shows the display list, a test picture, the console's picture back
$(BUILD)/pidisplay.uo: display/drv/pidisplay.c display/server/hvslist.h kernel/hwinfo.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/pidisplay.uelf: $(BUILD)/pidisplay.uo $(BUILD)/dpyd-hvslist.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/pidisplay.uo $(BUILD)/dpyd-hvslist.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# the demo floppies' displayd (audit 2026-11-12 block 6, 2.3): the same files with -DNO_RTG, without fb.c and the card's
# branches (their bootblock writes no card record, D43 3), and -DNO_SCREEN, without screen.c (D55: no program on them
# opens a screen of its own), put on them as /sbin/displayd; every other image the full one
DPYDNOBJS := $(patsubst %,$(BUILD)/dpydn-%.no,displayd win draw font cell7 amifont)
$(BUILD)/dpydn-%.no: display/server/%.c display/server/dpyd.h display/server/amifont.h display/ttf/ttfont.h display/ttf/ttf.h display/server/fb.h kernel/hwinfo.h display/proto.h display/penmap.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -DNO_RTG -DNO_SCREEN -DDIW_V=$(DIWV) $(if $(filter displayd win amifont,$*),-Os) -c $< -o $@
$(BUILD)/displayd-nortg.uelf: $(DPYDNOBJS) $(BUILD)/screenfile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(DPYDNOBJS) $(BUILD)/screenfile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_displayd-nortg := 8192
# Zenith's display server (DESIGN D70, docs/d70-zenith.md 4.1): the same files with -DZENITH and deep.c (the deep
# screen in RGB on a card of 15-32 bits), installed by the package zenith as /sbin/displayd-zenith; displayd itself is
# built without it (not one byte different). deep.c's blending and smooth text are the golden path: -O2
DPYDZOBJS := $(patsubst %,$(BUILD)/dpydz-%.no,displayd win draw font cell7 amifont fb screen deep)
$(BUILD)/dpydz-%.no: display/server/%.c display/server/dpyd.h display/server/deep.h display/server/amifont.h display/ttf/ttfont.h display/ttf/ttf.h display/server/fb.h display/server/hvslist.h kernel/hwinfo.h kernel/cardproto.h kernel/chipsproto.h display/proto.h display/penmap.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -DZENITH -DDIW_V=$(DIWV) $(if $(filter displayd win amifont fb screen hvslist,$*),-Os) -c $< -o $@
$(BUILD)/displayd-zenith.uelf: $(DPYDZOBJS) $(BUILD)/screenfile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(DPYDZOBJS) $(BUILD)/screenfile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_displayd-zenith := 8192
$(BUILD)/libdisplay.no: display/lib/libdisplay.c display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# the desktop's screen file's reader (display/screenfile.h): displayd's (zdesk reads a user's with its conf.c)
# DESIGN D65: /sbin/gfxcard (a card's driver into the kernel at boot; the screen file's console-card line)
$(BUILD)/gfxcard.uo: user/gfxcard.c kernel/cardproto.h display/screenfile.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/gfxcard.uelf: $(BUILD)/gfxcard.uo $(BUILD)/screenfile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/gfxcard.uo $(BUILD)/screenfile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/screenfile.no: display/lib/screenfile.c display/screenfile.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# deskbench (docs/d136-bench.md 9): what a person does to the desktop, timed
$(BUILD)/deskbench.uo: display/deskbench.c display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
$(BUILD)/deskbench.uelf: $(BUILD)/deskbench.uo $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/deskbench.uo $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/dpytest.uo: display/test/dpytest.c display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -DDIW_V=$(DIWV) -Os -c $< -o $@
$(BUILD)/dpytest.uelf: $(BUILD)/dpytest.uo $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/dpytest.uo $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# DESIGN D70: Zenith's proof client (display/test/zenproof.c) and the PNG decoder it links (display/img/png.c, built
# on the PC too); tools/zenith-test.sh copies it onto its test image (not a command of the system)
$(BUILD)/png.no: display/img/png.c display/img/png.h user/miniz/miniz_tinfl.h | $(BUILD)
	$(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -Os -c $< -o $@
$(BUILD)/zenproof.uo: display/test/zenproof.c display/img/png.h display/display.h display/proto.h kernel/hwinfo.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/img -Os -c $< -o $@
$(BUILD)/zenproof.uelf: $(BUILD)/zenproof.uo $(BUILD)/png.no $(BUILD)/miniz_tinfl.uo $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/zenproof.uo $(BUILD)/png.no $(BUILD)/miniz_tinfl.uo $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# DESIGN D70 stage 5: libzt, Zenith's widget kit (display/zt/, docs/man/libzt.txt), linked into each Zenith program
# (static, --gc-sections); its theme reader (theme.c) also names a theme's pictures for the window manager. ztgallery
# (display/test/ztgallery.c) shows every widget in every theme for tools/zt-test.sh (not a command of the system)
# DESIGN D72 (docs/d72-zenith-kit.md 2): the kit as one shared library, /lib/libzt.1 (ZLB1: pure code, its data
# through a5, one copy in memory for every Zenith program): libzt, libdisplay, the keys files, the PNG reader with
# tinfl, zpk and the libz functions its export list names (display/zt/libzt.exports: slots, append only). The Zenith
# programs are ZEXL: their own code private (built with -ffixed-a5), bound to the library's exports by the kernel at
# load (crt0-zl.S, build/zl/libzt.imp.ld); no libz of their own; the constructor arrays' bounds asked for so mkzexe
# can refuse a program that has one (_zlstart runs none)
ZLPO := $(patsubst %,$(BUILD)/zl/zt-%.po,zt ztw theme choose zlstart) $(patsubst %,$(BUILD)/zl/%.po,zpk keys png tinfl libdisplay)
ZLIMP := $(BUILD)/zl/libzt.imp.ld
ZLDEPS := $(BUILD)/crt0-zl.o $(ZLIMP) $(BUILD)/libzt.1 link/user.ld
ZLARRAYS := -Wl,-u,__init_array_start,-u,__init_array_end,-u,__fini_array_start,-u,__fini_array_end
ZLLINK = $(CC) $(UCFLAGS) $(ULDFLAGS) $(ZLARRAYS) $(BUILD)/crt0-zl.o $(filter %.no %.uo,$^) $(ZLIMP) $(LIBGCC) -o $@
$(BUILD)/zl:
	mkdir -p $@
$(BUILD)/zl/zt-%.po: display/zt/%.c display/zt/zt.h display/zt/ztint.h display/display.h display/keys.h display/proto.h display/img/png.h display/img/zpk.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) -Iuser -Idisplay/img -Os -c $< -o $@
$(BUILD)/zl/zpk.po: display/img/zpk.c display/img/zpk.h tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) -O2 -c $< -o $@
$(BUILD)/zl/keys.po: display/lib/keys.c display/keys.h display/proto.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zl/png.po: display/img/png.c display/img/png.h user/miniz/miniz_tinfl.h tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -Os -c $< -o $@
$(BUILD)/zl/tinfl.po: user/miniz/miniz_tinfl.c tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -c $< -o $@
$(BUILD)/zl/libdisplay.po: display/lib/libdisplay.c display/display.h display/proto.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)/zl
	tools/purecc.sh $(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zl/libzt-hdr.S $(BUILD)/zl/libzt.ext.ld $(ZLIMP) $(BUILD)/zl/libzt.list $(BUILD)/zl/libzt-abi.h &: display/zt/libzt.exports tools/mklib.py | $(BUILD)/zl
	python3 tools/mklib.py $< $(BUILD)/zl libzt 1
$(BUILD)/zl/libzt-hdr.o: $(BUILD)/zl/libzt-hdr.S
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/libzt.puelf: $(BUILD)/zl/libzt-hdr.o $(BUILD)/zl/libzt.ext.ld $(ZLPO) $(BUILD)/libz.po link/pure.ld
	$(CC) $(UCFLAGS) $(PULDFLAGS) $(BUILD)/zl/libzt-hdr.o $(BUILD)/zl/libzt.ext.ld $(ZLPO) $(BUILD)/libz.po $(LIBGCC) -o $@
$(BUILD)/libzt.1: $(BUILD)/libzt.puelf $(BUILD)/zl/libzt.list tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --exports $(BUILD)/zl/libzt.list $< $@
$(BUILD)/crt0-zl.o: user/crt0-zl.S $(BUILD)/zl/libzt-abi.h | $(BUILD)
	$(CC) $(ASFLAGS) $(if $(FPU),-m68881 -DZENIX_FPU) -DZL_PATH='"/lib/libzt.1"' -include $(BUILD)/zl/libzt-abi.h $< -o $@
# every object of a library program leaves a5 to the library (mkzexe refuses a program whose code names it)
ZLAPPOBJS := $(patsubst %,$(BUILD)/zn-%.no,zenith panel launch desk cal zclock leave notice) $(patsubst %,$(BUILD)/zf-%.no,main list ops pics amicon) \
    $(patsubst %,$(BUILD)/ze-%.no,buf edit syn) $(BUILD)/zv-zview.no $(BUILD)/zs-settings.no $(BUILD)/zterm.no \
    $(BUILD)/zterm-model.no $(BUILD)/term-tio.no $(BUILD)/zd-wmkeys.no $(BUILD)/menutext.no $(BUILD)/mousefile.no \
    $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(BUILD)/cfgfile.uo $(BUILD)/gq-zprefix.uo $(BUILD)/gq-dkname.uo $(BUILD)/miniz_tdef.uo $(BUILD)/ztgallery.uo \
    $(BUILD)/zltest.uo $(BUILD)/zkr.no \
    $(patsubst %,$(BUILD)/zx-%.no,zx calc calcnum monitor shot zrun pngw software mdview mdr help) \
    $(patsubst %,$(BUILD)/zx-%.no,zdefl archive arcz connect pdf pdfobj pdfdraw pdfrast pngbench amiga amiset amidisk amicat look need) $(BUILD)/places.no \
    $(patsubst %,$(BUILD)/%.uo,arcread arclha arclzx arc-core arc-zip) $(BUILD)/ttf-ttf.no $(BUILD)/zdev-zdebug.no \
    $(BUILD)/zdec.no $(BUILD)/zdecfn.no $(BUILD)/recent.no $(patsubst %,$(BUILD)/zo-%.no,sheet series fxcomp fxeval fxfn numfmt book recalc bookio filter chart iff pdfw print pdfimp xlsx ods zdoc arczip filesimp filtui filtimp chdraw chedit chartui chartimp fxmore fxfin fxstat fxeng functionsimp) $(BUILD)/zpart.no $(BUILD)/zt-ztsheet.no
ZLAPPOBJS += $(patsubst %,$(BUILD)/zo-%.no,write wextra wdoc wlay wio wfont keep wprint wzip docx odt wspell wpdfimp wfilesimp spellimp)     # (D127: zenith-write and its parts)
$(ZLAPPOBJS): UCFLAGS += -ffixed-a5
# tools/zlib-test.sh's program bound to the library (display/test/zltest.c; only the test's image's /tests)
$(BUILD)/zltest.uo: display/test/zltest.c user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zltest.uelf: $(BUILD)/zltest.uo $(ZLDEPS)
	$(ZLLINK)
ZTOBJS := $(BUILD)/zt-zt.no $(BUILD)/zt-ztw.no $(BUILD)/zt-theme.no $(BUILD)/zt-choose.no $(BUILD)/zpk.no
$(BUILD)/zt-%.no: display/zt/%.c display/zt/zt.h display/zt/ztint.h display/display.h display/keys.h display/proto.h display/img/png.h display/img/zpk.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/img -Os -c $< -o $@
# a theme's pack of decoded pictures (display/img/zpk.h, D70 stage 9): its decoder is hot, -O2
$(BUILD)/zpk.no: display/img/zpk.c display/img/zpk.h | $(BUILD)
	$(CC) $(UCFLAGS) -O2 -c $< -o $@
$(BUILD)/ztgallery.uo: display/test/ztgallery.c display/zt/zt.h display/display.h display/proto.h kernel/hwinfo.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/ztgallery.uelf: $(BUILD)/ztgallery.uo $(ZLDEPS)
	$(ZLLINK)
# DESIGN D70 stage 6: zenith, Zenith's session (display/zenith/): the window manager, the panel, the launcher, over
# libzt; zdesk's keys reader (wmkeys.c) shared. In the package zenith only (/bin/zenith), never on an image
ZENITHOBJS := $(patsubst %,$(BUILD)/zn-%.no,zenith panel launch desk cal zclock leave notice)
# D73: cal (the clock's calendar pop-up), zclock (dates, zones, the clock's texts: zenith-settings links it too); the
# .ics reader is /lib/zenith/calday's (below), started while the pop-up is open
$(BUILD)/zn-%.no: display/zenith/%.c display/zenith/zenith.h display/zenith/zclock.h user/ztz.h display/zenith/ics.h display/zt/zt.h display/zdesk/wmkeys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zenith.uelf: $(ZENITHOBJS) $(BUILD)/zd-wmkeys.no $(BUILD)/menutext.no $(BUILD)/mousefile.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D70 stage 9: zenith-files, Zenith's file manager (display/zfiles/), over libzt; its thumbnails made by the
# picture decoders (stage 10, imgload). In the package zenith only (/bin/zenith-files)
ZFILESOBJS := $(patsubst %,$(BUILD)/zf-%.no,main list ops pics amicon)
$(BUILD)/zf-%.no: display/zfiles/%.c display/zfiles/zfiles.h display/zfiles/amicon.h user/miniz/miniz_tinfl.h display/zt/zt.h display/keys.h display/display.h display/proto.h display/imgload.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Iuser/miniz -Idisplay/zt -Idisplay/img -Os -c $< -o $@
$(BUILD)/zenith-files.uelf: $(ZFILESOBJS) $(BUILD)/places.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D70 stage 10: the picture library's decoders, each a program of its own (display/img/imgdec.c built once a
# format with its decoder and the box reducer), /lib/img/NAME in the package desktop: zenith-view, zenith-files'
# thumbnails and show start them through display/lib/imgload.c, so a program pays only for the formats it opens.
# The decoders' inner loops are the golden path: -O2 (jpeg.c also -fwrapv: a damaged stream's sums wrap, defined)
IMGFMTS := jpeg png bmp ilbm gif
IMGDECS := $(IMGFMTS:%=$(BUILD)/img-%.zx)
$(BUILD)/img-jpeg.no: display/img/jpeg.c display/img/img.h | $(BUILD)
	$(CC) $(UCFLAGS) -O2 -fwrapv -mtune=68020 -c $< -o $@
# D70 stage 11: the entropy loop and the 8 x 8 IDCT in assembler (docs/d70-zenith.md 27.2); jpegc: the decoder with
# jpeg.c's C there instead, built only for tools/jpeg68k-test.sh's comparison (never shipped)
$(BUILD)/img-jpeg68k.no: display/img/jpeg68k.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/img-jpegc.no: display/img/jpeg.c display/img/img.h | $(BUILD)
	$(CC) $(UCFLAGS) -O2 -fwrapv -mtune=68020 -DJPEG_C -c $< -o $@
$(BUILD)/imgdec-jpegc.uo: display/img/imgdec.c display/img/img.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -DFMT_JPEG -c $< -o $@
$(BUILD)/img-bmp.no $(BUILD)/img-imgscale.no: $(BUILD)/img-%.no: display/img/%.c display/img/img.h | $(BUILD)
	$(CC) $(UCFLAGS) -O2 -mtune=68020 -c $< -o $@
$(BUILD)/img-imgrows.no $(BUILD)/img-imgkind.no: $(BUILD)/img-%.no: display/img/%.c display/img/img.h display/img/png.h display/img/pic.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/imgdec-%.uo: display/img/imgdec.c display/img/img.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -DFMT_$(shell echo $* | tr a-z A-Z) -c $< -o $@
IMGDEC_COMMON := $(BUILD)/img-imgscale.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
IMGDEC_OBJ_jpeg := $(BUILD)/img-jpeg.no $(BUILD)/img-jpeg68k.no
IMGDEC_OBJ_bmp := $(BUILD)/img-bmp.no
IMGDEC_OBJ_png := $(BUILD)/img-imgrows.no $(BUILD)/png.no $(BUILD)/miniz_tinfl.uo
IMGDEC_OBJ_ilbm := $(BUILD)/img-imgrows.no $(BUILD)/show-pic.uo
IMGDEC_OBJ_gif := $(BUILD)/img-imgrows.no $(BUILD)/show-pic.uo
$(IMGFMTS:%=$(BUILD)/img-%.uelf): $(BUILD)/img-%.uelf: $(BUILD)/imgdec-%.uo $(BUILD)/img-jpeg.no $(BUILD)/img-jpeg68k.no $(BUILD)/img-bmp.no $(BUILD)/img-imgrows.no $(BUILD)/png.no $(BUILD)/miniz_tinfl.uo $(BUILD)/show-pic.uo $(IMGDEC_COMMON)
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/imgdec-$*.uo $(IMGDEC_OBJ_$*) $(BUILD)/img-imgscale.no $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/img-jpegc.uelf: $(BUILD)/imgdec-jpegc.uo $(BUILD)/img-jpegc.no $(IMGDEC_COMMON)
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/imgdec-jpegc.uo $(BUILD)/img-jpegc.no $(BUILD)/img-imgscale.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# the client side (display/imgload.h): the format by the first bytes, the decoder started, its stream read
$(BUILD)/imgload.no: display/lib/imgload.c display/imgload.h display/img/img.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# DESIGN D70 stage 10: zenith-view, Zenith's picture viewer (display/zview/), over libzt; pictures through the
# decoder programs (imgload). In the package zenith only (/bin/zenith-view)
$(BUILD)/zv-zview.no: display/zview/zview.c display/zt/zt.h display/keys.h display/imgload.h display/img/img.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zenith-view.uelf: $(BUILD)/zv-zview.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D70 stage 13: zenith-edit, Zenith's text editor (display/edit/: the text, the syntax rules, the window), over
# libzt; its syntax files (display/edit/syntax/) read when a file of their language opens. In the package zenith only
ZEDITOBJS := $(patsubst %,$(BUILD)/ze-%.no,edit buf syn)
$(BUILD)/ze-%.no: display/edit/%.c display/edit/edit.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zenith-edit.uelf: $(ZEDITOBJS) $(BUILD)/recent.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D74 (docs/d74-zenith-dev.md): the Zenith developer environment, the package zenith-dev: zenith-debug (zdb in a
# window, display/dev/zdebug.c), zenith-new (display/dev/zenith-new, a script), the template and the examples
# (display/dev/), the headers, crt0-zl.o and the import list for tcc -zenith, the guide; staged by tools/mkzenithdev.sh
$(BUILD)/zdev-zdebug.no: display/dev/zdebug.c display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zenith-debug.uelf: $(BUILD)/zdev-zdebug.no $(ZLDEPS)
	$(ZLLINK)
ZDEVFILES := $(shell find display/dev -type f) docs/zenith-dev-guide.md user/libz.h user/usys.h display/zt/zt.h display/display.h display/proto.h display/keys.h display/dblit.h display/lib/dblit.c kernel/chipsproto.h
$(BUILD)/zenith-dev.staged: $(ZDEVFILES) $(BUILD)/crt0-zl.o $(ZLIMP) tools/mkzenithdev.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/mkzenithdev.sh $(BUILD)
# DESIGN D70 stage 12: zenith-settings, Zenith's settings (display/settings/), over libzt; the files the system's own
# tools write (cfgfile, the mouse file), screenprefs and keymap run for theirs. In the package zenith only
$(BUILD)/zs-settings.no: display/settings/settings.c display/zenith/zclock.h user/ztz.h display/zt/zt.h display/keys.h display/mousefile.h display/imgload.h kernel/keymapproto.h user/cfgfile.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zs-settings.no: user/zkr.h user/krproto.h net/sntp/sntp.h
# (its long switch ends in a jump table that the a5 check of mkzexe reads as code)
$(BUILD)/zs-settings.no: UCFLAGS += -fno-jump-tables
$(BUILD)/zenith-settings.uelf: $(BUILD)/zs-settings.no $(BUILD)/zkr.no $(BUILD)/zn-zclock.no $(BUILD)/mousefile.no $(BUILD)/cfgfile.uo $(BUILD)/sntpconf.uo $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D110 (docs/d110-web-options.md): zenith-web-options, Zenith Web's options window (ports/netsurf/zenix/
# zoptions.c) over libzt, the browsers' settings file through their own zset.c (built here with libz) and the keyring's
# client; in the package zenith-web
$(BUILD)/zwo-zoptions.no $(BUILD)/zwo-zset.no $(BUILD)/zwo-zoptkeys.no: UCFLAGS += -ffixed-a5
$(BUILD)/zwo-zoptions.no $(BUILD)/zwo-zset.no $(BUILD)/zwo-zoptkeys.no: $(BUILD)/zwo-%.no: ports/netsurf/zenix/%.c ports/netsurf/zenix/zset.h ports/netsurf/zenix/zwebkeys.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h user/zkr.h user/krproto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Idisplay -Os -c $< -o $@
$(BUILD)/zenith-web-options.uelf: $(BUILD)/zwo-zoptions.no $(BUILD)/zwo-zset.no $(BUILD)/zwo-zoptkeys.no $(BUILD)/zkr.no $(ZLDEPS)
	$(ZLLINK)
$(BUILD)/pkg/list: $(BUILD)/zenith-web-options.zx     # (the package zenith-web, tools/mkzup.py)
# DESIGN D71 (docs/d71-zenith-tools.md): Zenith's small tools (display/ztools/), over libzt and the tools' shared
# frame (zx.c). In the package zenith only (/bin/zenith-NAME)
ZTOOLSZX := $(patsubst %,$(BUILD)/zenith-%.zx,calc monitor shot software mdview help archive connect pdf amiga look) $(BUILD)/calday.zx
ZXCOMMON := $(BUILD)/zx-zx.no $(ZLDEPS)
ZXLINK = $(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(filter %.no %.uo,$^) $(LIBGCC) -o $@
$(BUILD)/zx-%.no: display/ztools/%.c $(wildcard display/ztools/*.h) display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
# DESIGN D127 (docs/d127-office.md): Zenith Office (display/office/): the core (formulas, sheets, files) compiled into
# each program; zenith-sheet the spreadsheet. The formula machine and the cells are the recalculation: -O2, the rest -Os
OFFCORE := $(patsubst %,$(BUILD)/zo-%.no,fxcomp fxeval fxfn numfmt book recalc bookio filter chart iff) $(BUILD)/zdec.no $(BUILD)/zdecfn.no
OFFHDRS := display/office/fx.h display/office/iff.h display/lib/zdec.h display/zt/zt.h display/zt/ztsheet.h display/keys.h display/display.h display/proto.h display/ztools/zx.h user/libz.h user/usys.h
$(BUILD)/zo-%.no: display/office/%.c $(OFFHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt $(if $(filter fxeval recalc,$*),-O2,-Os) -c $< -o $@
$(BUILD)/zpart.no: display/lib/zpart.c display/lib/zpart.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zo-pdfw.no: display/office/pdfw.h display/ztools/zdefl.h display/ttf/ttf.h
$(BUILD)/zo-print.no: display/office/print.h display/office/pdfw.h
$(BUILD)/zo-sheet.no: display/office/print.h display/lib/zpart.h
# the parts loaded on demand (/usr/lib/zenith-office/NAME, ZPT1: tools/mkpart.py, as zenith-web's): linked at 0 with the
# program's functions left open; the program holds each part's table (zo-NAMEimp.c, from the part's list).
# $(call OFFPART,NAME,ENTRY,OBJECTS): the entry not in the first object: mkpart.py takes 0 for none
define OFFPART
$$(BUILD)/zo-$(1)part.elf: $(3) link/user.ld
	$$(CC) $$(UCFLAGS) $$(ULDFLAGS) -Wl,-u,__init_array_start,-u,__init_array_end,-u,__fini_array_start,-u,__fini_array_end \
	    -Wl,-e,$(2) -Wl,--unresolved-symbols=ignore-all -Wl,--no-warn-rwx-segments $(3) $$(LIBGCC) -o $$@
$$(BUILD)/zo-$(1)part.names: $$(BUILD)/zo-$(1)part.elf tools/mkpart.py
	TOOLPREFIX=$$(TOOLPREFIX) tools/mkpart.py --names $$< $$@
$$(BUILD)/zo-$(1)imp.c: $$(BUILD)/zo-$(1)part.names tools/mkpart.py
	tools/mkpart.py --table $$< $(1)imp $$@
$$(BUILD)/zo-$(1)imp.no: $$(BUILD)/zo-$(1)imp.c
	$$(CC) $$(UCFLAGS) -Os -w -c $$< -o $$@
$$(BUILD)/zenith-office-$(1): $$(BUILD)/zo-$(1)part.elf $$(BUILD)/zo-$(1)part.names tools/mkpart.py tools/check-68020-60.sh
	TOOLPREFIX=$$(TOOLPREFIX) tools/check-68020-60.sh $$<
	TOOLPREFIX=$$(TOOLPREFIX) tools/mkpart.py $$< $$(BUILD)/zo-$(1)part.names $$@
endef
# pdf: the PDF writer; files: other programs' documents (.xlsx, .ods); filt: a filter's question; chart: charts drawn, and theirs;
# functions: the rarer functions (d127-office.md 24)
$(eval $(call OFFPART,pdf,office_pdf_start,$(patsubst %,$(BUILD)/zo-%.no,pdfw print) $(BUILD)/zx-zdefl.no $(BUILD)/ttf-ttf.no))
$(eval $(call OFFPART,files,office_files_start,$(patsubst %,$(BUILD)/zo-%.no,xlsx ods zdoc arczip) $(BUILD)/zx-zdefl.no))
$(eval $(call OFFPART,filt,office_filter_start,$(BUILD)/zo-filtui.no))
$(eval $(call OFFPART,functions,office_functions_start,$(patsubst %,$(BUILD)/zo-%.no,fxmore fxfin fxstat fxeng)))
$(eval $(call OFFPART,chart,office_chart_start,$(patsubst %,$(BUILD)/zo-%.no,chdraw chedit chartui)))
$(patsubst %,$(BUILD)/zo-%.no,fxfn fxmore fxfin fxstat fxeng): display/office/fxin.h display/office/fxmore.def
$(patsubst %,$(BUILD)/zo-%.no,fxmore fxfin fxstat fxeng): display/office/fxmore.h
$(BUILD)/zo-filtui.no $(BUILD)/zo-sheet.no: display/office/filtui.h
$(BUILD)/zo-chdraw.no $(BUILD)/zo-chedit.no $(BUILD)/zo-chartui.no $(BUILD)/zo-print.no $(BUILD)/zo-sheet.no: display/office/chart.h
$(BUILD)/zo-xlsx.no $(BUILD)/zo-ods.no $(BUILD)/zo-zdoc.no: $(BUILD)/zo-%.no: display/office/%.c display/office/zdoc.h display/office/zdocint.h display/ztools/zdefl.h ports/ahiru/upstream/core/zip.h ports/ahiru/upstream/core/arc.h $(OFFHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser $(ARC_FLAGS) -Os -c $< -o $@
$(BUILD)/zo-arczip.no: ports/ahiru/upstream/core/zip.c ports/ahiru/upstream/core/zip.h ports/ahiru/upstream/core/arc.h | $(BUILD)      # (-O2: a document's opening waits for it)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Wno-sign-compare -O2 -c $< -o $@
$(BUILD)/zo-sheet.no: display/office/zdoc.h
$(BUILD)/zt-ztsheet.no: display/zt/ztsheet.h
$(BUILD)/zo-keep.no $(BUILD)/zo-write.no $(BUILD)/zo-sheet.no $(BUILD)/zo-budget.no: display/office/keep.h   # (D127 22: the unsaved work kept)
$(BUILD)/zenith-sheet.uelf: $(BUILD)/zo-sheet.no $(BUILD)/zo-series.no $(BUILD)/zo-keep.no $(BUILD)/recent.no $(BUILD)/zt-ztsheet.no $(OFFCORE) $(BUILD)/zpart.no $(patsubst %,$(BUILD)/zo-%imp.no,pdf files filt chart functions) $(ZXCOMMON)
	$(ZLLINK)
# D127 6.2 (docs/d127-office.md 17-18): zenith-budget, the home budget: its document (bgt, bgtcsv) and its window; a month
# or a year as a sheet or a PDF is made by its part `budget`, which holds Sheet's core and the tables of Sheet's parts
$(BUILD)/zo-budget.no $(BUILD)/zo-bgt.no $(BUILD)/zo-bgtcsv.no $(BUILD)/zo-bgtout.no: display/office/bgt.h display/office/bgtout.h
$(BUILD)/zo-budget.no: display/lib/zpart.h
$(patsubst %,$(BUILD)/zo-%.no,budget bgt bgtcsv bgtout budgetimp): UCFLAGS += -ffixed-a5
$(BUILD)/zo-bgtout.no: display/office/zdoc.h display/office/print.h display/lib/zpart.h
$(eval $(call OFFPART,budget,office_budget_start,$(BUILD)/zo-bgtout.no $(OFFCORE) $(BUILD)/zo-pdfimp.no $(BUILD)/zo-filesimp.no))
$(BUILD)/zenith-budget.uelf: $(patsubst %,$(BUILD)/zo-%.no,budget bgt bgtcsv iff keep budgetimp) $(BUILD)/recent.no $(BUILD)/zpart.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/pkg/list: $(BUILD)/zenith-budget.zx $(BUILD)/zenith-office-budget display/office/budget.app     # (the package zenith-budget, tools/mkzup.py)
# D127 19 (docs/d127-office.md): zenith-base, the database: the record store (zdb.c: its trees are every look at a row,
# -O2) and its tables (zbase.c), the window (base.c); Sheet's files, other programs' and PDF by the part `sheets`
# (basex.c with the office core, which loads the parts files and pdf itself). The package zenith-base (tools/mkzup.py)
BASEHDRS := display/office/zdb.h display/office/basex.h display/lib/zdec.h display/lib/zpart.h display/zt/zt.h display/zt/ztsheet.h display/keys.h display/display.h display/proto.h display/ztools/zx.h user/libz.h user/usys.h
$(BUILD)/zo-zdb.no $(BUILD)/zo-zbase.no $(BUILD)/zo-base.no: $(BUILD)/zo-%.no: display/office/%.c $(BASEHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Idisplay/zt $(if $(filter zdb,$*),-O2,-Os) -c $< -o $@
$(BUILD)/zo-basex.no $(BUILD)/zo-sheetsimp.no: UCFLAGS += -ffixed-a5
$(BUILD)/zo-basex.no: display/office/basex.h display/office/zdb.h display/office/zdoc.h display/office/print.h display/lib/zpart.h
$(eval $(call OFFPART,sheets,office_sheets_start,$(BUILD)/zo-basex.no $(OFFCORE) $(BUILD)/zo-pdfimp.no $(BUILD)/zo-filesimp.no))
$(BUILD)/zenith-base.uelf: $(BUILD)/zo-base.no $(BUILD)/recent.no $(BUILD)/zo-zdb.no $(BUILD)/zo-zbase.no $(BUILD)/zt-ztsheet.no $(BUILD)/zdec.no $(BUILD)/zpart.no $(BUILD)/zo-sheetsimp.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/pkg/list: $(BUILD)/zenith-base.zx $(BUILD)/zenith-office-sheets display/office/base.app      # (the package zenith-base)
# D127 6.4 (docs/d127-office.md 20-21): zenith-write the word processor: the document, its lines and pages (wdoc, wlay; the
# line breaker is a key's time: -O2), its files (wio), the window (write, wextra); its parts: wpdf (pages as a PDF), wfiles
# (.docx and .odt), spell (the spelling checker)
WRITEHDRS := display/office/wdoc.h display/office/wview.h display/office/wfont.h display/office/wprint.h display/office/wfile.h display/office/wspell.h
$(patsubst %,$(BUILD)/zo-%.no,wdoc wlay wio wfont write wextra wprint wzip docx odt wspell): $(WRITEHDRS)
$(BUILD)/zo-wlay.no: display/office/wlay.c $(OFFHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -O2 -c $< -o $@
$(BUILD)/zo-wfont.no: display/ttf/ttf.h
$(BUILD)/zo-wprint.no: display/office/pdfw.h
$(BUILD)/zo-wzip.no $(BUILD)/zo-docx.no $(BUILD)/zo-odt.no: $(BUILD)/zo-%.no: display/office/%.c display/office/zdoc.h display/office/zdocint.h display/ztools/zdefl.h ports/ahiru/upstream/core/zip.h ports/ahiru/upstream/core/arc.h $(OFFHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser $(ARC_FLAGS) -Os -c $< -o $@
$(eval $(call OFFPART,wpdf,office_wpdf_start,$(patsubst %,$(BUILD)/zo-%.no,wprint pdfw) $(BUILD)/zx-zdefl.no $(BUILD)/ttf-ttf.no))
$(eval $(call OFFPART,wfiles,office_wfiles_start,$(patsubst %,$(BUILD)/zo-%.no,wzip docx odt zdoc arczip) $(BUILD)/zx-zdefl.no))
$(BUILD)/zo-wzip.no $(BUILD)/zo-docx.no $(BUILD)/zo-odt.no: display/office/wfint.h
# the spelling checker, a part; a language's Hunspell dictionary packed for it (tools/mkspell.py), a package each
$(eval $(call OFFPART,spell,office_spell_start,$(BUILD)/zo-wspell.no))
$(BUILD)/spell-%.zsd: display/office/dict/%.aff display/office/dict/%.dic tools/mkspell.py | $(BUILD)
	python3 tools/mkspell.py display/office/dict/$*.aff display/office/dict/$*.dic $@ >/dev/null
SPELLLANGS := sv_SE en_US
$(BUILD)/zenith-write.uelf: $(patsubst %,$(BUILD)/zo-%.no,write wextra wdoc wlay wio wfont iff keep wpdfimp wfilesimp spellimp) $(BUILD)/recent.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(BUILD)/ttf-ttf.no $(BUILD)/zpart.no $(ZXCOMMON)
	$(ZLLINK)
# D134 (docs/d134-pixel.md): zenith-pixel, the icon and font editor: its document (pix.c, with the PNG reader and writer, the
# Amiga font reader and writer) and its window; the package zenith-pixel (tools/mkzup.py)
$(BUILD)/zx-pix.no $(BUILD)/zx-pixel.no: display/img/png.h display/server/amifont.h display/ttf/ttfont.h display/recent.h display/office/keep.h display/office/iff.h
$(BUILD)/zx-pix.no $(BUILD)/zx-pixel.no $(patsubst %,$(BUILD)/pix-%.no,amifont ttfont png): UCFLAGS += -ffixed-a5
$(BUILD)/pix-amifont.no: display/server/amifont.c display/server/amifont.h
$(BUILD)/pix-ttfont.no: display/ttf/ttfont.c display/ttf/ttfont.h display/ttf/ttf.h
$(BUILD)/pix-png.no: display/img/png.c display/img/png.h user/miniz/miniz_tinfl.h
$(patsubst %,$(BUILD)/pix-%.no,amifont ttfont png): user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) $(MINIZ_CFLAGS) -Iuser -Os -c $(firstword $(filter %.c,$^)) -o $@
$(BUILD)/zenith-pixel.uelf: $(BUILD)/zx-pixel.no $(BUILD)/zx-pix.no $(BUILD)/zx-pngw.no $(BUILD)/zx-zdefl.no $(patsubst %,$(BUILD)/pix-%.no,amifont ttfont png) $(BUILD)/zo-iff.no $(BUILD)/zo-keep.no $(BUILD)/recent.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/pkg/list: $(BUILD)/zenith-pixel.zx display/ztools/pixel.app     # (the package zenith-pixel)
$(BUILD)/zenith-calc.uelf: $(BUILD)/zx-calc.no $(BUILD)/zx-calcnum.no $(BUILD)/zdec.no $(BUILD)/zdecfn.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/zx-calc.no $(BUILD)/zx-calcnum.no: display/lib/zdec.h
# D127 (docs/d127-office.md 4.2): the exact decimal numbers zenith-calc and the office programs share: the arithmetic
# is a sheet's recalculation (-O2), the functions rare (-Os)
$(BUILD)/zdec.no: display/lib/zdec.c display/lib/zdec.h | $(BUILD)
	$(CC) $(UCFLAGS) -O2 -c $< -o $@
$(BUILD)/zdecfn.no: display/lib/zdecfn.c display/lib/zdec.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zx-monitor.no: user/socket.h kernel/netproto.h
# D71 12: the PNG's row filter and the 68k's deflate (zdefl) are the screenshot's time: -O2 (UCFLAGS)
$(BUILD)/zx-pngw.no $(BUILD)/zx-zdefl.no: $(BUILD)/zx-%.no: display/ztools/%.c display/ztools/pngw.h display/ztools/zdefl.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -c $< -o $@
$(BUILD)/zenith-shot.uelf: $(BUILD)/zx-shot.no $(BUILD)/zx-pngw.no $(BUILD)/zx-zdefl.no $(ZXCOMMON)
	$(ZLLINK)
# D71 12.2: zenith-archive over arcz.c: D33's LhA and LZX readers and Ahiru's zip reader (the same objects unlha and
# Ahiru build from), the library's tinfl (libzt.1 exports it since D74); the window and arcz cold (-Os)
$(BUILD)/zx-archive.no $(BUILD)/zx-arcz.no: $(BUILD)/zx-%.no: display/ztools/%.c display/ztools/arcz.h display/ztools/zx.h display/ztools/zrun.h display/ztools/zdefl.h $(ARC_HDRS) display/zt/zt.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt $(ARC_FLAGS) $(MINIZ_CFLAGS) -Os -c $< -o $@
$(BUILD)/arc-zip.uo: ports/ahiru/upstream/core/zip.c $(ARC_HDRS) | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Wno-sign-compare -Os -c $< -o $@
$(BUILD)/zenith-archive.uelf: $(BUILD)/zx-archive.no $(BUILD)/zx-arcz.no $(BUILD)/zx-zdefl.no $(BUILD)/zx-zrun.no $(BUILD)/arcread.uo $(BUILD)/arclha.uo $(BUILD)/arclzx.uo $(BUILD)/arc-core.uo $(BUILD)/arc-zip.uo $(ZXCOMMON)
	$(ZLLINK)
# D71 12.3: zenith-connect, the network places (their file shared with zenith-files: display/lib/places.c)
$(BUILD)/zx-connect.no: display/places.h
$(BUILD)/zx-connect.no: user/zkr.h user/krproto.h
$(BUILD)/zenith-connect.uelf: $(BUILD)/zx-connect.no $(BUILD)/zx-zrun.no $(BUILD)/places.no $(BUILD)/zkr.no $(ZXCOMMON)
	$(ZLLINK)
# DESIGN D77 (docs/d77-zenith-irc.md): zenith-irc, IRC in a Zenith window (display/zirc/), over irc's core and its
# connection (net/irc/, built again here with a5 left to the library) and the keyring's client; the package zenith-irc
# (tools/mkzup.py) with its launcher entry display/zirc/irc.app, its TLS through /lib/tls/tlspipe (the package tls)
ZIRCOBJS := $(BUILD)/zirc-zirc.no $(BUILD)/zirc-zfmt.no $(BUILD)/zirc-core.no $(BUILD)/zirc-net.no
$(ZIRCOBJS): UCFLAGS += -ffixed-a5
$(BUILD)/zirc-zirc.no $(BUILD)/zirc-zfmt.no: $(BUILD)/zirc-%.no: display/zirc/%.c display/zirc/zfmt.h display/ztools/zx.h net/irc/irc.h net/irc/ircnet.h user/zkr.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zirc-core.no: net/irc/irc.c net/irc/irc.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zirc-net.no: net/irc/ircnet.c net/irc/ircnet.h net/irc/irc.h user/socket.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zenith-irc.uelf: $(ZIRCOBJS) $(BUILD)/zenc.uo $(BUILD)/zkr.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/pkg/list: $(BUILD)/zenith-irc.zx display/zirc/irc.app      # (the package zenith-irc, tools/mkzup.py)
$(BUILD)/pkg/list: $(BUILD)/zenith-calendar.zx $(BUILD)/calsync.zx display/zcal/calendar.app   # (the package zenith-calendar)
# D71 12.5: zenith-pdf, its own renderer (the objects and the interpreter at -Os; the rasteriser at -O2), the
# TrueType rasteriser ttf2font's (display/ttf/ttf.c), the pictures through the decoders (imgload)
PDFH := display/ztools/pdf.h display/ztools/pdfint.h display/ttf/ttf.h
$(BUILD)/zx-pdfobj.no: display/ztools/pdfobj.c $(PDFH) user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser $(MINIZ_CFLAGS) -Os -c $< -o $@
$(BUILD)/zx-pdfdraw.no: display/ztools/pdfdraw.c $(PDFH) user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zx-pdfrast.no: display/ztools/pdfrast.c $(PDFH) user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -c $< -o $@
$(BUILD)/zx-pdf.no: $(PDFH) display/imgload.h
# its stack 24 KB (audit 2026-12-24, desktop-03): forms inside forms and objects found through objects are held to
# counted depths (tools/stack-limits.tab) that sum to 15 KB under a painted page; the default 16 KB left no margin
STACK_zenith-pdf := 24576
$(BUILD)/zenith-pdf.uelf: $(BUILD)/zx-pdf.no $(BUILD)/zx-pdfobj.no $(BUILD)/zx-pdfdraw.no $(BUILD)/zx-pdfrast.no $(BUILD)/ttf-ttf.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZXCOMMON)
	$(ZLLINK)
# a test program only (tools/png68k-test.sh): the PNG's time on the 68020, zdefl's levels against batch 1's tdefl
$(BUILD)/zx-pngbench.no: display/ztools/pngbench.c display/ztools/pngw.h display/ztools/zdefl.h user/libz.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser $(MINIZ_CFLAGS) -Os -c $< -o $@
$(BUILD)/pngbench.uelf: $(BUILD)/zx-pngbench.no $(BUILD)/zx-pngw.no $(BUILD)/zx-zdefl.no $(BUILD)/miniz_tdef.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(ZXLINK)
$(BUILD)/zenith-software.uelf: $(BUILD)/zx-software.no $(BUILD)/zx-zrun.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/zenith-mdview.uelf: $(BUILD)/zx-mdview.no $(BUILD)/zx-mdr.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/zenith-help.uelf: $(BUILD)/zx-help.no $(BUILD)/zx-mdr.no $(BUILD)/zx-zrun.no $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(ZXCOMMON)
	$(ZLLINK)
# D73 10.3: /lib/zenith/calday, the calendar pop-up's .ics reader (display/zenith/calday.c, ics.c, zclock.c): a classic
# program over libz, started by the session while the pop-up is open
$(BUILD)/cd-%.uo: display/zenith/%.c display/zenith/ics.h display/zenith/zclock.h user/ztz.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/calday.uelf: $(BUILD)/cd-calday.uo $(BUILD)/cd-ics.uo $(BUILD)/cd-zclock.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(ZXLINK)
# D112 4.7: zenith-look, the look's lines in a window
$(BUILD)/zenith-look.uelf: $(BUILD)/zx-look.no $(ZXCOMMON)
	$(ZLLINK)
$(BUILD)/zenith-monitor.uelf: $(BUILD)/zx-monitor.no $(ZXCOMMON)
	$(ZLLINK)
# DESIGN D88 (docs/d88-zine-desktop.md): Amiga Programs, ZINE's programs started from the desktop (kit widgets only)
$(BUILD)/zx-amiset.no: user/cfgfile.h user/zine/zprefix.h
$(BUILD)/zx-amidisk.no $(BUILD)/zx-amiga.no: user/zine/disks.h user/zine/dkname.h
$(BUILD)/zenith-amiga.uelf: $(BUILD)/zx-amiga.no $(BUILD)/zx-amiset.no $(BUILD)/zx-amidisk.no $(BUILD)/zx-amicat.no $(BUILD)/zx-zrun.no $(BUILD)/cfgfile.uo $(BUILD)/gq-zprefix.uo $(BUILD)/gq-dkname.uo $(ZLDEPS)
	$(ZLLINK)
# the menus' text's reader (display/menutext.h): zdesk's bar and Zenith's panel (D70 stage 6: one reader)
$(BUILD)/menutext.no: display/lib/menutext.c display/menutext.h display/proto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
# zdesk (DESIGN D38 step 5): the floating window manager, its bar, desktop and settings (display/zdesk/), cold: -Os
ZDESKOBJS := $(patsubst %,$(BUILD)/zd-%.no,zdesk conf bar desk wmkeys) $(BUILD)/keys.no $(BUILD)/menutext.no
$(BUILD)/zd-%.no: display/zdesk/%.c display/zdesk/zdesk.h display/zenith/zclock.h user/ztz.h display/zdesk/wmkeys.h display/display.h display/proto.h display/mousefile.h user/libz.h user/usys.h user/socket.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zdesk.uelf: $(ZDESKOBJS) $(BUILD)/libdisplay.no $(BUILD)/mousefile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(ZDESKOBJS) $(BUILD)/libdisplay.no $(BUILD)/mousefile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# the mouse's settings and pointer files (DESIGN D61, display/mousefile.h): zdesk's and mouseprefs'
$(BUILD)/mousefile.no: display/lib/mousefile.c display/mousefile.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# the preference programs (D38 "Preferences", D28 section 22, D62): settings files written by user/cfgfile.c; screenprefs
# lists the Amiga fonts' sizes with the server's own contents reader (amifont.c), cold: -Os
$(BUILD)/cfgfile.uo: user/cfgfile.c user/cfgfile.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
# screenprefs (DESIGN D62, docs/d62-screen-modes.md): the screen's settings, the console's and the desktop's (the
# window, the text form, the command line); conprefs and deskprefs are other names of it (tools/mkroot.sh)
$(BUILD)/screenprefs.uo: display/prefs/screenprefs.c display/server/hvslist.h kernel/hwinfo.h kernel/cardproto.h display/prefswin.h display/display.h display/proto.h display/screenfile.h display/keys.h display/server/amifont.h user/cfgfile.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/screenprefs.uelf: $(BUILD)/screenprefs.uo $(BUILD)/libdisplay.no $(BUILD)/prefswin.no $(BUILD)/keys.no $(BUILD)/screenfile.no $(BUILD)/dpyd-amifont.no $(BUILD)/dpyd-hvslist.no $(BUILD)/cfgfile.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/screenprefs.uo $(BUILD)/libdisplay.no $(BUILD)/prefswin.no $(BUILD)/keys.no $(BUILD)/screenfile.no $(BUILD)/dpyd-amifont.no $(BUILD)/dpyd-hvslist.no $(BUILD)/cfgfile.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# keymap (DESIGN D70 stage 12, docs/d70-zenith.md 28.2): the keyboard's keymap and key repeat (CON_KEYMAP), /etc/keymap
$(BUILD)/keymap.uo: user/keymap.c kernel/keymapproto.h user/cfgfile.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/keymap.uelf: $(BUILD)/keymap.uo $(BUILD)/cfgfile.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/keymap.uo $(BUILD)/cfgfile.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# the preference programs' window (display/prefswin.h): screenprefs' and mouseprefs'
$(BUILD)/prefswin.no: display/lib/prefswin.c display/prefswin.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# mouseprefs (DESIGN D61, docs/d61-mouse.md 7): the mouse's settings
$(BUILD)/mouseprefs.uo: display/prefs/mouseprefs.c display/prefswin.h display/mousefile.h display/display.h display/proto.h user/cfgfile.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/mouseprefs.uelf: $(BUILD)/mouseprefs.uo $(BUILD)/libdisplay.no $(BUILD)/prefswin.no $(BUILD)/mousefile.no $(BUILD)/cfgfile.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/mouseprefs.uo $(BUILD)/libdisplay.no $(BUILD)/prefswin.no $(BUILD)/mousefile.no $(BUILD)/cfgfile.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# ttf2font (DESIGN D51, docs/d51-truetype.md): a TrueType font drawn once a size into an AmigaOS bitmap font, run by
# displayd for a .ttf with no cache file; run once a size, so cold: -Os (ttf.c's reader and rasteriser, ttfont.c's
# writer: no system calls, tools/ttf-host-test.sh builds the same files)
$(BUILD)/ttf-%.no: display/ttf/%.c display/ttf/ttf.h display/ttf/ttfont.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/ttf2font.uelf: $(patsubst %,$(BUILD)/ttf-%.no,ttf2font ttf ttfont) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(patsubst %,$(BUILD)/ttf-%.no,ttf2font ttf ttfont) $(BUILD)/libz.uo $(LIBGCC) -o $@
# irc (DESIGN D58, docs/man/irc.txt) over its core in net/irc/ (no system calls, shared with the PC tests,
# tools/host/irc-test.sh) and the shared key parser; cold code (-Os). Its TLS helper /lib/tls/tlspipe (not a command,
# the package tls, shared with mail) carries the crypto library, so that irc does not: loaded only for a TLS server
$(BUILD)/irc-core.no: net/irc/irc.c net/irc/irc.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
# D77: the connection (socket, TLS helper, paced queue, reconnect) shared with zenith-irc (net/irc/ircnet.c)
$(BUILD)/irc-net.no: net/irc/ircnet.c net/irc/ircnet.h net/irc/irc.h user/socket.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/irc.uo: user/irc.c net/irc/irc.h net/irc/ircnet.h display/keys.h user/socket.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/irc.uelf: $(BUILD)/irc.uo $(BUILD)/irc-core.no $(BUILD)/irc-net.no $(BUILD)/keys.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/irc.uo $(BUILD)/irc-core.no $(BUILD)/irc-net.no $(BUILD)/keys.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# mail (DESIGN D59, docs/man/mail.txt) over its core in net/mail/ (the protocols, MIME, the messages written; no system
# calls, shared with the PC tests, tools/host/mail-test.sh), the shared key parser and the TLS helper /lib/tls/tlspipe;
# cold code (-Os)
MAILCORE := $(BUILD)/mail-proto.no $(BUILD)/mail-mime.no $(BUILD)/mail-compose.no
$(BUILD)/mail-%.no: net/mail/%.c net/mail/mail.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/mail.uo: user/mail.c net/mail/mail.h display/keys.h user/socket.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/mail.uo: user/mailconn.h user/zkr.h
# D77: the connection (socket, TLS helper, a password command) shared with zenith-mail (mailconn.no, -ffixed-a5)
$(BUILD)/mailconn.uo: user/mailconn.c user/mailconn.h net/mail/mail.h user/socket.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/mail.uelf: $(BUILD)/mail.uo $(BUILD)/mailconn.uo $(BUILD)/zkr.uo $(MAILCORE) $(BUILD)/keys.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/mail.uo $(BUILD)/mailconn.uo $(BUILD)/zkr.uo $(MAILCORE) $(BUILD)/keys.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# DESIGN D77 (docs/d77-zenith-mail.md): zenith-mail, Zenith Mail (display/zmail/), over libzt, mail's core and its
# connection (built again with -ffixed-a5: zmc-*.no, mailconn.no), the keyring's client and the clock's time zones;
# cold code (-Os). The package zenith-mail (tools/mkzup.py) with its launcher entry display/zmail/mail.app
ZMAILOBJS := $(patsubst %,$(BUILD)/zm-%.no,zmail zmform zmcomp) $(patsubst %,$(BUILD)/zmc-%.no,proto mime compose) $(BUILD)/mailconn.no
$(BUILD)/zm-%.no: display/zmail/%.c display/zmail/zmail.h net/mail/mail.h user/mailconn.h user/zkr.h display/zenith/zclock.h user/ztz.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zmc-%.no: net/mail/%.c net/mail/mail.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/mailconn.no: user/mailconn.c user/mailconn.h net/mail/mail.h user/socket.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/zenith-mail.uelf: $(ZMAILOBJS) $(BUILD)/zenc.uo $(BUILD)/zkr.no $(BUILD)/zn-zclock.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D79 (docs/d79-transfer.md): file transfer. net/fx/ (SFTP and FTP, no system calls, shared with the PC tests,
# tools/host/fx-test.sh), the connection user/fxconn.c (SFTP through /bin/ssh -Z -s, FTP through mailconn and the TLS
# helper) and the terminal loop user/fxcli.c; sftp and ftp carry one protocol each (fxconn-s.uo, fxconn-f.uo); cold
# code (-Os)
$(BUILD)/fx-%.no: net/fx/%.c net/fx/fx.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
FXHDRS := user/fxconn.h user/fxcli.h user/mailconn.h net/fx/fx.h net/mail/mail.h user/zkr.h user/socket.h user/libz.h user/usys.h
$(BUILD)/fxconn-s.uo: user/fxconn.c $(FXHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Os -DFXC_FTP=0 -c $< -o $@
$(BUILD)/fxconn-f.uo: user/fxconn.c $(FXHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Os -DFXC_SFTP=0 -c $< -o $@
$(BUILD)/fxcli.uo $(BUILD)/sftp.uo $(BUILD)/ftp.uo: $(BUILD)/%.uo: user/%.c $(FXHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/sftp.uelf: $(BUILD)/sftp.uo $(BUILD)/fxcli.uo $(BUILD)/fxconn-s.uo $(BUILD)/zkr.uo $(BUILD)/fx-list.no $(BUILD)/fx-sftp.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(filter %.uo %.no,$(filter-out $(BUILD)/libz.uo,$^)) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/ftp.uelf: $(BUILD)/ftp.uo $(BUILD)/fxcli.uo $(BUILD)/fxconn-f.uo $(BUILD)/mailconn.uo $(BUILD)/zkr.uo $(BUILD)/fx-list.no $(BUILD)/fx-ftp.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(filter %.uo %.no,$(filter-out $(BUILD)/libz.uo,$^)) $(BUILD)/libz.uo $(LIBGCC) -o $@
# Zenith Transfer (display/ztransfer/) over libzt, the cores built again with -ffixed-a5 (zfx-*.no), the connection
# (fxconn.no: both protocols), mailconn.no and the keyring's client; cold code (-Os). The package zenith-transfer
# (tools/mkzup.py) with its launcher entry display/ztransfer/transfer.app
ZTRANSOBJS := $(BUILD)/ztr-ztransfer.no $(patsubst %,$(BUILD)/zfx-%.no,list sftp ftp) $(BUILD)/fxconn.no $(BUILD)/mailconn.no
$(BUILD)/ztr-%.no: display/ztransfer/%.c $(FXHDRS) display/zt/zt.h display/keys.h display/display.h display/proto.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zfx-%.no: net/fx/%.c net/fx/fx.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/fxconn.no: user/fxconn.c $(FXHDRS) | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/zenith-transfer.uelf: $(ZTRANSOBJS) $(BUILD)/zkr.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D80 (docs/d80-calendar.md): calsync, the calendar's sync (net/cal/: XML, CalDAV, the sync, the events
# written) over net/http, mail's connection and the keyring's client; zenith-calendar's helper and the terminal's tool.
# The package zenith-calendar (tools/mkzup.py); cold code (-Os)
CALCORE := $(BUILD)/cal-ical.no $(BUILD)/cal-dav.no $(BUILD)/cal-sync.no
$(BUILD)/cal-%.no: net/cal/%.c net/cal/cal.h display/zenith/zclock.h user/ztz.h display/zenith/ics.h net/http/http.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/calsync.uo: user/calsync.c net/cal/cal.h user/mailconn.h user/zkr.h user/zpw.h net/mail/mail.h net/http/http.h user/socket.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
CALSYNCOBJS := $(BUILD)/calsync.uo $(CALCORE) $(BUILD)/cr/net/http/http.o $(BUILD)/mailconn.uo $(BUILD)/zkr.uo $(BUILD)/pw.uo $(BUILD)/mail-mime.no $(BUILD)/cd-zclock.uo
$(BUILD)/calsync.uelf: $(CALSYNCOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(CALSYNCOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
# D80: zenith-calendar, Zenith Calendar (display/zcal/), over libzt, D73's .ics reader and the clock's zones, and
# net/cal's events written and accounts file (built again with -ffixed-a5: zcc-*.no); the sync is calsync's (above),
# started while it runs. The package zenith-calendar with its launcher entry display/zcal/calendar.app
ZCALOBJS := $(patsubst %,$(BUILD)/zc-%.no,zcal zcedit zcform) $(BUILD)/zcc-ical.no $(BUILD)/zcc-dav.no $(BUILD)/zcc-ics.no
$(BUILD)/zc-%.no: display/zcal/%.c display/zcal/zcal.h net/cal/cal.h display/zenith/zclock.h user/ztz.h display/zenith/ics.h net/http/http.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zcc-ical.no $(BUILD)/zcc-dav.no: $(BUILD)/zcc-%.no: net/cal/%.c net/cal/cal.h display/zenith/zclock.h user/ztz.h display/zenith/ics.h net/http/http.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/zcc-ics.no: display/zenith/ics.c display/zenith/ics.h display/zenith/zclock.h user/ztz.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Os -c $< -o $@
$(BUILD)/zenith-calendar.uelf: $(ZCALOBJS) $(BUILD)/zn-zclock.no $(ZLDEPS)
	$(ZLLINK)
# DESIGN D78 (docs/d78-media.md 6): zenith-player, Zenith Player (display/zplayer/), over libzt: ZMV's reader
# (user/zmv.c, -O2) with its block decoder in assembler (user/zmv68k.S), play's sound reader and sndd's client, the
# HTTP core, built again with -ffixed-a5 (zp-*.no); the window's code cold (-Os). The package zenith-player
# (tools/mkzup.py) with its launcher entry display/zplayer/player.app
ZPLAYOBJS := $(patsubst %,$(BUILD)/zp-%.no,zplayer zpsrc zmv snddec sndlib http) $(BUILD)/zmv68k.no
$(BUILD)/zp-zplayer.no $(BUILD)/zp-zpsrc.no: $(BUILD)/zp-%.no: display/zplayer/%.c display/zplayer/zplayer.h user/zmv.h user/sndlib.h user/sndproto.h user/snddec.h net/http/http.h user/socket.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Iuser -Idisplay/zt -Os -c $< -o $@
$(BUILD)/zp-zmv.no: user/zmv.c user/zmv.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -O2 -DZMV_ASM -c $< -o $@
$(BUILD)/zp-snddec.no $(BUILD)/zp-sndlib.no: $(BUILD)/zp-%.no: user/%.c user/snddec.h user/sndlib.h user/sndproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/zp-http.no: net/http/http.c net/http/http.h | $(BUILD)
	$(CC) $(UCFLAGS) -ffixed-a5 -Os -c $< -o $@
$(BUILD)/zmv68k.no: user/zmv68k.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/zenith-player.uelf: $(ZPLAYOBJS) $(ZLDEPS)
	$(ZLLINK)
# the desktop programs' configurable keys (display/keys.h: files' parser, shared with show, DESIGN D50), cold: -Os
# D71 12.3: the remembered network places, zenith-files' and zenith-connect's (display/places.h)
# the files a program had open last (File, Recent): zenith-edit and the office programs
$(BUILD)/recent.no: display/lib/recent.c display/recent.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/ze-edit.no $(BUILD)/zo-sheet.no $(BUILD)/zo-write.no $(BUILD)/zo-budget.no $(BUILD)/zo-base.no: display/recent.h
$(BUILD)/places.no: display/lib/places.c display/places.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/keys.no: display/lib/keys.c display/keys.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
# the file view (DESIGN D48, docs/d48-fileview.md): a client of the display, cold: -Os
$(BUILD)/files.uo: display/files/files.c display/display.h display/keys.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/files.uelf: $(BUILD)/files.uo $(BUILD)/keys.no $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/files.uo $(BUILD)/keys.no $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# the picture viewer (DESIGN D50, docs/d50-viewers.md): cold (-Os), the per-pixel loops in pic.c marked -O2 there and
# tuned for the 68020 (the floor: without it gcc turns the shifts and adds back into muls.l, 28+ cycles on a 68020,
# 2 on a 060); pic.c has no system calls (tools/show-host-test.sh builds the same file)
$(BUILD)/show.uo: display/show/show.c display/img/pic.h display/img/img.h display/imgload.h display/display.h display/keys.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/show-pic.uo: display/img/pic.c display/img/pic.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -mtune=68020 -c $< -o $@
$(BUILD)/show.uelf: $(BUILD)/show.uo $(BUILD)/show-pic.uo $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(BUILD)/keys.no $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/show.uo $(BUILD)/show-pic.uo $(BUILD)/imgload.no $(BUILD)/img-imgkind.no $(BUILD)/keys.no $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# the Zenix intro (DESIGN D55 13, docs/d55-screens.md): a screen of its own; its logo, font, text and module made by
# tools/mkintro.py into a header (nothing third-party); the music through sndd with modplay's replayer
$(BUILD)/zintro-data.h: tools/mkintro.py tools/mkmod.py | $(BUILD)
	python3 tools/mkintro.py header $@ >/dev/null
$(BUILD)/zintro.uo: display/intro/zintro.c $(BUILD)/zintro-data.h display/display.h display/proto.h user/sndlib.h user/sndproto.h user/modrep.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -I$(BUILD) -c $< -o $@
$(BUILD)/zintro.uelf: $(BUILD)/zintro.uo $(BUILD)/modrep.uo $(BUILD)/sndlib.uo $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/zintro.uo $(BUILD)/modrep.uo $(BUILD)/sndlib.uo $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# dlogin (DESIGN D38 revision 3): the graphical login; zdesk's theme reader (conf.c) and login's password test
# (pw_auth in sha.c) linked in, not copied
$(BUILD)/dlogin.uo: display/dlogin/dlogin.c display/screenfile.h display/zdesk/zdesk.h display/zenith/zclock.h user/ztz.h display/display.h display/proto.h user/pw.h user/zpw.h user/zkr.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/dlogin.uelf: $(BUILD)/dlogin.uo $(BUILD)/zd-conf.no $(BUILD)/zd-wmkeys.no $(BUILD)/libdisplay.no $(BUILD)/screenfile.no $(BUILD)/pw.uo $(BUILD)/sha.uo $(BUILD)/sha256.uo $(BUILD)/zkr.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/dlogin.uo $(BUILD)/zd-conf.no $(BUILD)/zd-wmkeys.no $(BUILD)/libdisplay.no $(BUILD)/screenfile.no $(BUILD)/pw.uo $(BUILD)/sha.uo $(BUILD)/sha256.uo $(BUILD)/zkr.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# term (DESIGN D38 step 6): the terminal window; its cell model is the console's kernel/term.c and confont.c built
# into it unchanged (display/term/model.c: D38 5, one parser for two users), -O2 as the console's
$(BUILD)/term-model.no: display/term/model.c display/term/model.h kernel/term.c kernel/confont.c $(wildcard kernel/*.h) $(BUILD)/conwidth.h | $(BUILD)
	$(CC) $(UCFLAGS) -I$(BUILD) -c $< -o $@
$(BUILD)/term-main.no: display/term/term.c display/term/model.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/term-tio.no: display/term/tio.c display/term/tio.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/term.uelf: $(BUILD)/term-main.no $(BUILD)/term-model.no $(BUILD)/term-tio.no $(BUILD)/libdisplay.no $(BUILD)/screenfile.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/term-main.no $(BUILD)/term-model.no $(BUILD)/term-tio.no $(BUILD)/libdisplay.no $(BUILD)/screenfile.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# DESIGN D70 stage 11: zenith-term, Zenith's terminal (display/term/zterm.c over libzt): the same cell model built with
# a longer scrollback (1,000 lines a tab) and the grids 128 columns wide; tabs are the model's consoles. In the
# package zenith only (/bin/zenith-term). Its drawing is the hot path: -O2
$(BUILD)/zterm-model.no: display/term/model.c display/term/model.h kernel/term.c kernel/confont.c $(wildcard kernel/*.h) $(BUILD)/conwidth.h | $(BUILD)
	$(CC) $(UCFLAGS) -I$(BUILD) -DHLINES=1000 -DHSLOT=u16 -c $< -o $@
$(BUILD)/zterm.no: display/term/zterm.c display/term/model.h display/term/tio.h display/zt/zt.h display/keys.h display/display.h display/proto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Idisplay/zt -c $< -o $@
$(BUILD)/zenith-term.uelf: $(BUILD)/zterm.no $(BUILD)/zterm-model.no $(BUILD)/term-tio.no $(ZLDEPS)
	$(ZLLINK)
# unlha, unlzx (DESIGN D33, docs/d33-archives.md): one program, two names (/bin/unlzx is a link). The readers are shared with Ahiru.
# The program's own part is cold (-Os); the two decoders are where the time goes (UCFLAGS' -O2). core/arc.c gives the CRCs and dates.
ARC_FLAGS := -Iports/ahiru/upstream/core
ARC_HDRS := user/arcread.h ports/ahiru/upstream/core/arc.h
$(BUILD)/unlha.uo: user/unlha.c $(ARC_HDRS) user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Os -c $< -o $@
$(BUILD)/arcread.uo: user/arcread.c $(ARC_HDRS) | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Os -c $< -o $@
$(BUILD)/arclha.uo $(BUILD)/arclzx.uo: $(BUILD)/%.uo: user/%.c $(ARC_HDRS) | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -c $< -o $@
$(BUILD)/arc-core.uo: ports/ahiru/upstream/core/arc.c $(ARC_HDRS) | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Os -c $< -o $@
$(BUILD)/unlha.uelf: $(BUILD)/unlha.uo $(BUILD)/arcread.uo $(BUILD)/arclha.uo $(BUILD)/arclzx.uo $(BUILD)/arc-core.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/unlha.uo $(BUILD)/arcread.uo $(BUILD)/arclha.uo $(BUILD)/arclzx.uo \
	    $(BUILD)/arc-core.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# sound (DESIGN D40, docs/d40-sound.md): the server /sbin/sndd (port "audio"), play with its file reader, modplay with
# its replayer; the client library in both. Cold code at -Os; the reader's and the replayer's loops at -O2
$(BUILD)/sndd.uo $(BUILD)/play.uo $(BUILD)/modplay.uo $(BUILD)/sndlib.uo: $(BUILD)/%.uo: user/%.c user/sndproto.h user/sndlib.h user/snddec.h user/modrep.h kernel/netproto.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/snddec.uo $(BUILD)/modrep.uo: $(BUILD)/%.uo: user/%.c user/snddec.h user/modrep.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
$(BUILD)/play.uelf: $(BUILD)/play.uo $(BUILD)/snddec.uo $(BUILD)/sndlib.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/play.uo $(BUILD)/snddec.uo $(BUILD)/sndlib.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# the tracker player (DESIGN D56, docs/d56-tracker-player.md): modplay over the replayers behind trk.h (MOD through
# modrep.c, MED, S3M, XM) and the mixer; the replayers at -Os (a tick's work, 50 a second), the mixer's loop at -O2
TRKOBJS := $(BUILD)/trk.uo $(BUILD)/medrep.uo $(BUILD)/s3mrep.uo $(BUILD)/xmrep.uo $(BUILD)/trkmix.uo
$(BUILD)/trk.uo $(BUILD)/medrep.uo $(BUILD)/s3mrep.uo $(BUILD)/xmrep.uo: $(BUILD)/%.uo: user/%.c user/trk.h user/modrep.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/trkmix.uo: user/trkmix.c user/trkmix.h user/trk.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
# (its keys through the desktop programs' shared parser, display/keys.h)
$(BUILD)/modplay.uo: user/trk.h user/trkmix.h display/keys.h
$(BUILD)/modplay.uelf: $(BUILD)/modplay.uo $(BUILD)/modrep.uo $(TRKOBJS) $(BUILD)/keys.no $(BUILD)/sndlib.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/modplay.uo $(BUILD)/modrep.uo $(TRKOBJS) $(BUILD)/keys.no $(BUILD)/sndlib.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# the crypto library (DESIGN D21 3.5, docs/d21-crypto-ssh-https.md): BearSSL and Monocypher (only the files used,
# crypto/*/README) and Zenix's crypto/zc/, as one archive linked with --gc-sections into the programs that use it
# (cryptotest, ssh, ssh-keygen, tlspipe, wasabid, keyringd, zpkg, zenixboot). Cold code at -Os; the files a handshake waits on at -O2 (D21 3.6 step 1: the curve25519
# and Ed25519 arithmetic, the i15 Montgomery multiply, P-256, ChaCha20, Poly1305, SHA-2)
CRYPTO_SRCS := $(sort $(wildcard crypto/zc/*.c)) crypto/monocypher/monocypher.c crypto/monocypher/monocypher-ed25519.c \
               $(sort $(shell find crypto/bearssl/src -name '*.c')) crypto/openssh/blowfish.c crypto/openssh/bcrypt_pbkdf.c
CRYPTO_O2 := crypto/monocypher/monocypher.c crypto/monocypher/monocypher-ed25519.c crypto/bearssl/src/ec/ec_c25519_m15.c \
             crypto/bearssl/src/int/i15_montmul.c crypto/bearssl/src/ec/ec_p256_m15.c crypto/bearssl/src/symcipher/chacha20_ct.c \
             crypto/bearssl/src/symcipher/poly1305_ctmul32.c crypto/bearssl/src/hash/sha2small.c crypto/bearssl/src/hash/sha2big.c
# BR_USE_UNIX_TIME=0: x509_minimal never calls time() and loses its 64-bit division (D21 3.5, 8.3: the date comes
# from zc_clock's callback; newlib's headers would switch it on)
CRYPTO_DEF := -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DBR_USE_UNIX_TIME=0 \
              -Icrypto/bearssl/inc -Icrypto/bearssl/src -Icrypto/openssh
CRYPTO_OBJS := $(patsubst %.c,$(BUILD)/cr/%.o,$(CRYPTO_SRCS)) $(BUILD)/cr/crypto/zc/zc_chapoly68k.o
$(BUILD)/cr/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) -m68020-60 -c $< -o $@
$(BUILD)/cr/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) -m68020-60 -msoft-float -ffunction-sections -fdata-sections -fno-common -g $(CRYPTO_DEF) \
	    $(if $(filter $<,$(CRYPTO_O2)),-O2,-Os) -c $< -o $@
$(BUILD)/libcrypto.a: $(CRYPTO_OBJS) Makefile
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(CRYPTO_OBJS)
$(BUILD)/cryptotest.uo: user/cryptotest.c tools/host/crypto-vectors.h crypto/zc/zc.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/cryptotest.uelf: $(BUILD)/cryptotest.uo $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/cryptotest.uo $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_cryptotest := 24576
# ssh and ssh-keygen (DESIGN D21 4, docs/man/ssh.txt): ssh's core in net/ssh/ (system-call free, shared with the PC
# tests) over the library, and telnet's Unix-mode filter and keys (net/telnet/)
SSHCORE := auth channel config keys knownhosts transport wire
SSHOBJS := $(SSHCORE:%=$(BUILD)/cr/net/ssh/%.o)
$(BUILD)/cr/net/ssh/%.o: net/ssh/%.c net/ssh/ssh.h net/ssh/ssh_int.h
	@mkdir -p $(dir $@)
	$(CC) -m68020-60 -msoft-float -ffunction-sections -fdata-sections -fno-common -g $(CRYPTO_DEF) -Os -c $< -o $@
$(BUILD)/ssh.uo $(BUILD)/ssh-keygen.uo: $(BUILD)/%.uo: user/%.c net/ssh/ssh.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/ssh.uelf: $(BUILD)/ssh.uo $(BUILD)/pw.uo $(SSHOBJS) $(TNOBJS) $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/ssh.uo $(BUILD)/pw.uo $(SSHOBJS) $(TNOBJS) $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/ssh-keygen.uelf: $(BUILD)/ssh-keygen.uo $(SSHOBJS) $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/ssh-keygen.uo $(SSHOBJS) $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
STACK_ssh := 16384
# ssh is a program with shared code (D13, D21 3.5: one copy of its ~100 KB for every session): pure builds of the
# library, the core and telnet's filter (tools/purecc.sh), linked as ssh.pzx and installed as ssh (PUREAPPS)
CRYPTO_POBJS := $(patsubst %.c,$(BUILD)/crp/%.o,$(CRYPTO_SRCS)) $(BUILD)/cr/crypto/zc/zc_chapoly68k.o
SSHPOBJS := $(SSHCORE:%=$(BUILD)/crp/net/ssh/%.o) $(patsubst %,$(BUILD)/crp/net/telnet/%.o,proto filter keys cp437)
$(BUILD)/crp/%.o: %.c tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) -m68020-60 -msoft-float -ffunction-sections -fdata-sections -fno-common -g $(CRYPTO_DEF) \
	    $(if $(filter $<,$(CRYPTO_O2) net/telnet/filter.c),-O2,-Os) -c $< -o $@
$(BUILD)/libcrypto-pure.a: $(CRYPTO_POBJS) Makefile
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(CRYPTO_POBJS)
$(BUILD)/ssh.po: user/ssh.c net/ssh/ssh.h user/pw.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(UCFLAGS) -Os -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/ssh.puelf: $(BUILD)/ssh.po $(BUILD)/pw.po $(SSHPOBJS) $(BUILD)/libcrypto-pure.a $(BUILD)/crt0-pure.o $(BUILD)/libz.po link/pure.ld
	$(CC) $(UCFLAGS) $(PULDFLAGS) $(BUILD)/crt0-pure.o $(BUILD)/ssh.po $(BUILD)/pw.po $(SSHPOBJS) $(BUILD)/libcrypto-pure.a $(BUILD)/libz.po $(LIBGCC) -o $@
STACK_ssh-keygen := 16384
# the define above is not tracked: the one file it changes is rebuilt when the Makefile changes
$(BUILD)/cr/crypto/bearssl/src/x509/x509_minimal.o $(BUILD)/crp/crypto/bearssl/src/x509/x509_minimal.o: Makefile
# the build date (DESIGN D21 8.3: the floor certificate dates are never judged below): the first day (00:00 UTC) of
# the month of the last commit, so one commit always builds the same programs and a release changing only an app
# leaves the programs that carry it (zpkg in the base group; sysutils, sntp, tls, wget) as they were (D86 section 8:
# the commit's own time made every release a new system); SOURCE_DATE_EPOCH when given (a build outside git), else 0.
# The header changes only when the date does
BUILD_TIME := $(or $(SOURCE_DATE_EPOCH),$(shell git log -1 --format=%ct 2>/dev/null),0)
BUILD_DATE := $(shell date -u -d "$$(date -u -d @$(BUILD_TIME) +%Y-%m-01)" +%s 2>/dev/null || echo 0)
# and every time inside a root image (tools/mkroot.sh): the same files give the same image (audit SYS-13)
export ZENIX_IMAGE_EPOCH := $(BUILD_DATE)
$(BUILD)/builddate.h: FORCE | $(BUILD)
	@printf '#define ZENIX_BUILD_DATE %su\n' '$(BUILD_DATE)' > $@.new; cmp -s $@.new $@ || mv $@.new $@; rm -f $@.new
FORCE:
# wget (DESIGN D21 8, docs/man/wget.txt) over its core (user/wget/) and net/http/ (shared with zpkg); its TLS through
# the helper /lib/tls/tlspipe, the system's one TLS path (audit 2026-11-23 OS-12: the package tls); sntp (D21 8.3, docs/man/sntp.txt) over
# net/sntp/ and the clock file's code (crypto/zc/zc_clock.c). The cores are system-call free (tools/host/tls-test.sh)
WGETOBJS := $(BUILD)/cr/user/wget/plan.o $(BUILD)/cr/net/http/http.o
SNTPOBJS := $(BUILD)/cr/net/sntp/sntp.o $(BUILD)/sntpconf.uo $(BUILD)/clockfile.uo
# D121 (docs/d121-time.md 5): init's periodic sync reads /etc/sntp with sntp's own parser (net/sntp/sntpconf.c);
# (zenith-settings too); hwclock, the battery clock (SYS_rtc, kernel/rtcdigits.h) in the machine's zone (/etc/clock,
# display/zenith/zclock.c)
$(BUILD)/sntpconf.uo: net/sntp/sntpconf.c net/sntp/sntp.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -ffixed-a5 -c $< -o $@
$(BUILD)/init.uo: net/sntp/sntp.h
$(BUILD)/init.uelf: $(BUILD)/init.uo $(BUILD)/sntpconf.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/init.uo $(BUILD)/sntpconf.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/hwclock.uo: UCFLAGS += -Os
$(BUILD)/hwclock.uo: kernel/rtcdigits.h display/zenith/zclock.h user/ztz.h
$(BUILD)/hwclock.uelf: $(BUILD)/hwclock.uo $(BUILD)/cd-zclock.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/hwclock.uo $(BUILD)/cd-zclock.uo $(BUILD)/libz.uo $(LIBGCC) -o $@
# /var/lib/clock's reading and writing, one copy for sntp and reboot (reboot raises the floor from a trusted clock)
CLOCKOBJS := $(BUILD)/clockfile.uo $(BUILD)/cr/crypto/zc/zc_clock.o
$(BUILD)/clockfile.uo: user/clockfile.c user/clockfile.h crypto/zc/zc_clock.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/reboot.uo $(BUILD)/sntp.uo: user/clockfile.h
# reboot's floor is never below the build date (audit 2026-10-29 B2-2)
$(BUILD)/reboot.uo: user/reboot.c $(BUILD)/builddate.h crypto/zc/zc_clock.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -I$(BUILD) -c $< -o $@
$(BUILD)/reboot.uelf: $(BUILD)/reboot.uo $(CLOCKOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/reboot.uo $(CLOCKOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/cr/user/wget/plan.o: user/wget/wget.h net/http/http.h
$(BUILD)/cr/net/http/http.o: net/http/http.h
$(BUILD)/cr/net/sntp/sntp.o: net/sntp/sntp.h
$(BUILD)/wget.uo $(BUILD)/sntp.uo: $(BUILD)/%.uo: user/%.c $(BUILD)/builddate.h crypto/zc/zc_clock.h user/socket.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -I$(BUILD) -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/wget.uo: user/wget/wget.h net/http/http.h
$(BUILD)/tlspipe.uo: user/tlspipe.c user/tlstrust.h $(BUILD)/builddate.h crypto/zc/zc_tls.h user/socket.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -I$(BUILD) -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/tlspipe.uelf: $(BUILD)/tlspipe.uo $(BUILD)/tlstrust.uo $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/tlspipe.uo $(BUILD)/tlstrust.uo $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
# tlspipe is a program with shared code (D13): one copy of its ~100 KB of code for every TLS connection open at once
# (zenith-mail holds IMAP's while it sends through SMTP; irc and mail beside it), built as ssh is (pure builds of the
# library: libcrypto-pure.a) and installed as tlspipe.zx (PUREAPPS)
$(BUILD)/tlspipe.po: user/tlspipe.c user/tlstrust.h $(BUILD)/builddate.h crypto/zc/zc_tls.h user/socket.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(UCFLAGS) -Os -I$(BUILD) -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/tlstrust.po: user/tlstrust.c user/tlstrust.h crypto/zc/zc_tls.h crypto/zc/zc_x509.h crypto/zc/zc_clock.h user/libz.h user/usys.h tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(UCFLAGS) -Os -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/tlspipe.puelf: $(BUILD)/tlspipe.po $(BUILD)/tlstrust.po $(BUILD)/libcrypto-pure.a $(BUILD)/crt0-pure.o $(BUILD)/libz.po link/pure.ld
	$(CC) $(UCFLAGS) $(PULDFLAGS) $(BUILD)/crt0-pure.o $(BUILD)/tlspipe.po $(BUILD)/tlstrust.po $(BUILD)/libcrypto-pure.a $(BUILD)/libz.po $(LIBGCC) -o $@
# the clock's rules, the seed and the trust anchors of the TLS helper (user/tlstrust.h)
$(BUILD)/tlstrust.uo: user/tlstrust.c user/tlstrust.h crypto/zc/zc_tls.h crypto/zc/zc_x509.h crypto/zc/zc_clock.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/sntp.uo: net/sntp/sntp.h kernel/rtcdigits.h display/zenith/zclock.h user/ztz.h
# zpkg (DESIGN D22, docs/man/zpkg.txt) over its cores (user/zpkg/: the list and the trust rules, the resolver),
# net/http/, the package formats (zpkgfmt.c), Ed25519 from the library, the clock file's code; its trusted keys built
# in (tools/zsign.py cheader: the TEST key, or with RELEASE=1 tools/keys/zenix-release-*.pub, D21 6.3)
ZPKGOBJS := $(BUILD)/zpkg-bootpart.uo $(BUILD)/cr/user/zpkg/index.o $(BUILD)/cr/user/zpkg/resolve.o $(BUILD)/cr/user/zpkg/bootfs.o $(BUILD)/cr/net/http/http.o $(BUILD)/zpkgfmt.uo \
            $(BUILD)/sha256.uo $(BUILD)/cr/crypto/zc/zc_clock.o
# RELEASE_KEYS: where the release public keys are (default tools/keys; the tests give a folder of their own)
RELEASE_KEYS ?= tools/keys
ifneq ($(filter-out 1,$(RELEASE)),)
$(error RELEASE=1 makes a release build; leave it out for a test build (RELEASE=$(RELEASE) means neither))
endif
ifdef RELEASE
export ZENIX_RELEASE := 1
endif
# The TEST key of a build is in its own directory ($(BUILD)/sign-test), unless the environment names one
# (ZSIGN_TEST_DIR: tools/check.sh and the tests that sign give every build of a run one key). Before 2026-12-24 a
# build with BUILD=/elsewhere still wrote build/sign-test into the source tree (audit SYS-12).
export ZSIGN_TEST_DIR ?= $(abspath $(BUILD))/sign-test
$(BUILD)/zpkgkeys.h: tools/zsign.py FORCE | $(BUILD)
	@python3 tools/zsign.py cheader $@ $(if $(RELEASE),--release $(RELEASE_KEYS))
$(BUILD)/cr/user/zpkg/index.o $(BUILD)/cr/user/zpkg/resolve.o $(BUILD)/cr/user/zpkg/bootfs.o: user/zpkg/zpkg.h
# the boot partition found (user/zpkg/bootpart.c): zpkg's and bootconf's (docs/man/bootconf.txt)
$(BUILD)/zpkg-bootpart.uo: user/zpkg/bootpart.c user/zpkg/bootpart.h user/zpkg/zpkg.h $(BUILD)/builddate.h user/rdb.h user/ztz.h user/libz.h user/usys.h kernel/diskproto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -I$(BUILD) -c $< -o $@
$(BUILD)/bootconf.uo: user/bootconf.c user/zpkg/bootpart.h user/zpkg/zpkg.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
BOOTCONFOBJS := $(BUILD)/zpkg-bootpart.uo $(BUILD)/cr/user/zpkg/bootfs.o
$(BUILD)/bootconf.uelf: $(BUILD)/bootconf.uo $(BOOTCONFOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/bootconf.uo $(BOOTCONFOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/zpkg.uo: user/zpkg.c $(BUILD)/zpkgkeys.h $(BUILD)/builddate.h user/zpkg/bootpart.h user/zpkg/zpkg.h user/zpkgfmt.h net/http/http.h crypto/zc/zc.h crypto/zc/zc_clock.h user/socket.h user/libz.h user/usys.h user/rdb.h kernel/diskproto.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -I$(BUILD) -Inet/port/shim $(CRYPTO_DEF) -c $< -o $@
$(BUILD)/zpkg.uelf: $(BUILD)/zpkg.uo $(ZPKGOBJS) $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/zpkg.uo $(ZPKGOBJS) $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/wget.uelf: $(BUILD)/wget.uo $(WGETOBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/wget.uo $(WGETOBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/sntp.uelf: $(BUILD)/sntp.uo $(SNTPOBJS) $(BUILD)/cd-zclock.uo $(BUILD)/libcrypto.a $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/sntp.uo $(SNTPOBJS) $(BUILD)/cd-zclock.uo $(BUILD)/libcrypto.a $(BUILD)/libz.uo $(LIBGCC) -o $@
# rz and sz (DESIGN D20 5, docs/man/rz.txt; sz is a link to rz): the Zmodem engine (user/xfer/, CTerm's, MIT) at -O2
# (every byte of a transfer goes through it), the download rules (rzrules.c, shared with the PC tests) and rz.c cold
XFEROBJS := $(BUILD)/xf-zmodem.no $(BUILD)/xf-detect.no $(BUILD)/xf-rzrules.no
XFOPT_zmodem := -O2
$(BUILD)/xf-%.no: user/xfer/%.c user/xfer/xfer.h user/xfer/rzrules.h | $(BUILD)
	$(CC) $(UCFLAGS) -Inet/port/shim $(if $(XFOPT_$*),$(XFOPT_$*),-Os) -c $< -o $@
$(BUILD)/rz.uo: user/rz.c user/xfer/xfer.h user/xfer/rzrules.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/rz.uelf: $(BUILD)/rz.uo $(XFEROBJS) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/rz.uo $(XFEROBJS) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/drv-%.uo: net/drv/%.c net/drv/drv.h kernel/netproto.h kernel/hwinfo.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
# a driver's frames are its stack's few hundred bytes (the transfer block is static): 8 KB
STACK_drv-fake := 8192
STACK_drv-a2065 := 8192
STACK_drv-genet := 8192
STACK_drv-ne2000 := 8192
STACK_drv-plipbox := 8192
# USB (DESIGN D46, docs/d46-usb.md): the server /sbin/usbd (port "usb"; the xHCI back end and the USB core are
# included by usb/usbd.c, and by the host test tools/usb-host-test.c against the model), and lsusb
$(BUILD)/usbd.uo: usb/usbd.c usb/xhci-core.c usb/core.c usb/xhci.h usb/usb.h usb/usbproto.h kernel/netproto.h kernel/hwinfo.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/lsusb.uo: usb/usbproto.h
# a partition's filesystem by its type (user/ptype.h): mount's and lsblk's
$(BUILD)/mount.uo $(BUILD)/lsblk.uo: user/ptype.h user/rdb.h kernel/diskproto.h
STACK_usbd := 8192
# genet's chip and PHY code is genet-core.c, included by genet.c (and by the host test against the model)
$(BUILD)/drv-genet.uo: net/drv/genet-core.c net/drv/genet.h
$(BUILD)/drv-ne2000.uo: net/drv/ne2000-core.c net/drv/ne2000.h
$(BUILD)/drv-plipbox.uo: net/drv/plipbox-core.c net/drv/plipbox.h
# netd's stack: lwIP's deepest chain (a segment in, its answer out) and the log's formatting (D19 7.3: 8 KB)
STACK_netd := 8192

# ---- the C library (DESIGN D27, docs/d27-c-library.md): picolibc 1.8.10 vendored in libc/picolibc (only the files
# built, LIBC_SRCS in its sources.mk; no meson), Zenix's port in libc/zenix, and the files it shares with libz
# (user/zshare.h). Two archives, as libz's two builds: libc.a for ZEXE programs, libc-pure.a (every C object through
# tools/purecc.sh) for ZEX2. -Os, the formatter included; -O2 for the string functions, m68k's memcpy/memset, the
# stdio buffer path and the allocator (section 4's golden path). Zenix's constants come from the kernel's headers
# (tools/libc-consts.sh); the port's headers go ahead of picolibc's. A C library program links $(BUILD)/libc.a before
# $(LIBGCC), with the long long printf (LIBC_LDFLAGS). ----
include libc/picolibc/sources.mk
# libz's files the C library builds too (user/zshare.h; libz.uo below): the allocator, the environment, the buffered
# output, the error texts, the signals, poll and select, the sockets, the helpers (paths, colours), the passwd parser
# and the pseudo-terminals (DESIGN D20 7.2)
LIBZ_SHARED := zmalloc zenv zout zerrtab zsig zpoll zsock zhelp zpw zpty zscr ztz
# the port: the system layer, the start and the end, the streams, strerror, dprintf, directories, the 64-bit division
# (section 7: libgcc's is not pure), the terminal, processes, users, glob, regcomp (over user/regex.c, the one engine)
LIBC_PORT = libc/zenix/sys.c libc/zenix/pathtime.c libc/zenix/start.c libc/zenix/stdio.c libc/zenix/strerror.c libc/zenix/dprintf.c libc/zenix/dirent.c \
             libc/zenix/divdi3.c libc/zenix/termios.c libc/zenix/spawn.c libc/zenix/pwd.c libc/zenix/glob.c libc/zenix/regcomp.c \
             libc/zenix/locale.c libc/zenix/tzset.c \
             user/regex.c $(LIBZ_SHARED:%=user/%.c) $(if $(FPU),libc/zenix/fltdi.c)
LIBC_O2 := $(filter newlib/libc/machine/m68k/%,$(LIBC_SRCS)) \
           $(addprefix newlib/libc/string/,memchr.c memcmp.c memmove.c strcat.c strchr.c strcmp.c strcpy.c strcspn.c \
             strlen.c strncat.c strncmp.c strncpy.c strnlen.c strrchr.c strspn.c strstr.c) \
           $(addprefix newlib/libc/tinystdio/,bufio.c fgetc.c fputc.c fgets.c fputs.c fwrite.c fread.c getchar.c \
             putchar.c) \
           user/zmalloc.c
LIBC_INC := -Ilibc/zenix/include -I$(BUILD)/libc-inc -Ilibc/picolibc/newlib/libc/machine/m68k \
            -Ilibc/picolibc/newlib/libc/tinystdio -Ilibc/picolibc/newlib/libc/locale -Ilibc/picolibc \
            -Ilibc/picolibc/newlib/libc/include -Ilibc/picolibc/newlib/libm/common
LIBC_CFLAGS := -m68020-60 $(UFLOAT) -ffreestanding -nostdlib -g -ffunction-sections -fdata-sections -fno-common \
               -frounding-math -fsignaling-nans -fno-builtin-copysignl -fno-stack-protector -D_LIBC -U_FORTIFY_SOURCE \
               $(LIBC_INC)
LIBC_HDRS := $(BUILD)/libc-inc/zenix-consts.h libc/picolibc/picolibc.h $(wildcard libc/zenix/include/*.h libc/zenix/include/*/*.h) \
             user/socket.h user/zpw.h user/regex.h
LIBC_OBJS = $(patsubst %,$(BUILD)/lc/%.o,$(basename $(LIBC_SRCS))) $(patsubst %.c,$(BUILD)/lcz/%.o,$(LIBC_PORT))
LIBC_POBJS = $(patsubst %,$(BUILD)/lcp/%.o,$(basename $(LIBC_SRCS))) $(patsubst %.c,$(BUILD)/lczp/%.o,$(LIBC_PORT))
LIBC_OPT = $(if $(filter $(1),$(LIBC_O2)),-O2,-Os)
LIBC_NOBUILTIN = $(if $(filter newlib/libc/machine/m68k/%,$(1)),-fno-builtin)
# mkostemps' mask names O_SYNC, which Zenix does not define (a caller cannot pass it): 0 there
LIBC_DEF_newlib/libc/tinystdio/mktemp.c := -DO_SYNC=0
# DESIGN D28 11: picolibc's setlocale ignores the environment for ""; the port's (libc/zenix/locale.c) reads LC_ALL,
# LC_CTYPE and LANG and calls picolibc's under this name
LIBC_DEF_newlib/libc/locale/setlocale.c := -Dsetlocale=__pico_setlocale
$(BUILD)/lc/newlib/libc/locale/setlocale.o $(BUILD)/lcp/newlib/libc/locale/setlocale.o: Makefile
LIBC_LDFLAGS := -Wl,--defsym=vfprintf=__l_vfprintf -Wl,--defsym=vfscanf=__l_vfscanf
$(BUILD)/libc-inc/zenix-consts.h: tools/libc-consts.sh kernel/kernel.h kernel/fsproto.h kernel/ext2.h kernel/netproto.h user/usys.h
	@mkdir -p $(dir $@)
	tools/libc-consts.sh $@
$(BUILD)/lc/%.o: libc/picolibc/%.c $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) $(LIBC_DEF_$*.c) $(call LIBC_NOBUILTIN,$*.c) $(call LIBC_OPT,$*.c) -c $< -o $@
$(BUILD)/lc/%.o: libc/picolibc/%.S
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -fno-builtin -O2 -c $< -o $@
$(BUILD)/lcz/%.o: %.c $(LIBC_HDRS) user/zshare.h user/usys.h
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -Wall -Wextra -DZENIX_LIBC -Iuser -Ilibc/picolibc/newlib/libc/tinystdio $(call LIBC_OPT,$*.c) $(UDIAG) -c $< -o $@
$(BUILD)/lcp/%.o: libc/picolibc/%.c $(LIBC_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_CFLAGS) $(LIBC_DEF_$*.c) $(call LIBC_NOBUILTIN,$*.c) $(call LIBC_OPT,$*.c) -c $< -o $@
$(BUILD)/lcp/%.o: libc/picolibc/%.S
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -fno-builtin -O2 -c $< -o $@
$(BUILD)/lczp/%.o: %.c $(LIBC_HDRS) user/zshare.h user/usys.h tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_CFLAGS) -Wall -Wextra -DZENIX_LIBC -Iuser $(call LIBC_OPT,$*.c) $(UDIAG) -c $< -o $@
$(BUILD)/libc.a: $(LIBC_OBJS) libc/picolibc/sources.mk tools/check-68020-60.sh
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(LIBC_OBJS)
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
# C library programs (LIBCAPPS; the size table's test programs, tools/libc-size.sh, in $(BUILD)/lcs): compiled against
# the port's and picolibc's headers, linked with libz's crt0 and libc.a, the long long printf unless the program
# names the floating point one (LIBC_FLOAT_name = 1: printf's %f, %g, scanf's too)
LIBCAPPS := libctest
LIBC_PFLAGS := -m68020-60 $(UFLOAT) -ffreestanding -nostdlib -g -Os -Wall -Wextra -fno-common -ffunction-sections \
               -fdata-sections $(LIBC_INC)
LIBC_FLOATLD := -Wl,--defsym=vfprintf=__d_vfprintf -Wl,--defsym=vfscanf=__d_vfscanf
LIBC_FLOAT_float := 1
$(LIBCAPPS:%=$(BUILD)/%.co): $(BUILD)/%.co: user/%.c $(LIBC_HDRS) | $(BUILD)
	$(CC) $(LIBC_PFLAGS) -c $< -o $@
$(BUILD)/lcs/%.co: tools/tests/libc-size/%.c $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -c $< -o $@
$(BUILD)/%.celf: $(BUILD)/%.co $(BUILD)/crt0.o $(BUILD)/libc.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(if $(LIBC_FLOAT_$(notdir $*)),$(LIBC_FLOATLD),$(LIBC_LDFLAGS)) \
	    $(BUILD)/crt0.o $< $(BUILD)/libc.a $(LIBGCC) -o $@
$(LIBCAPPS:%=$(BUILD)/%.zx): $(BUILD)/%.zx: $(BUILD)/%.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(or $(STACK_$*),$(STACK_DEFAULT))
$(BUILD)/lcs/%.zx: $(BUILD)/lcs/%.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(STACK_DEFAULT)
$(BUILD)/libc-pure.a: $(LIBC_POBJS) libc/picolibc/sources.mk tools/check-68020-60.sh
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(LIBC_POBJS)
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
# C library programs with shared code (ZEX2, DESIGN D27 section 7): compiled through tools/purecc.sh, linked with the
# pure crt0, link/pure.ld and libc-pure.a (its own 64-bit division ahead of libgcc's, which a pure program cannot use);
# libctest.pzx is /tests/libctestpure on the test images (tools/libc-test.sh runs it on two consoles at once)
$(LIBCAPPS:%=$(BUILD)/%.cpo): $(BUILD)/%.cpo: user/%.c $(LIBC_HDRS) tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(LIBC_PFLAGS) -c $< -o $@
$(BUILD)/%.cpuelf: $(BUILD)/%.cpo $(BUILD)/crt0-pure.o $(BUILD)/libc-pure.a link/pure.ld
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(BUILD)/crt0-pure.o $< $(BUILD)/libc-pure.a $(LIBGCC) -o $@
$(LIBCAPPS:%=$(BUILD)/%.pzx): $(BUILD)/%.pzx: $(BUILD)/%.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_$*),$(STACK_DEFAULT))

# the ported programs' --help and --version (ports/common/zmain.c, docs/audit-2026-11-23-one-system.md section 3): a
# constructor built per program and linked with it: ZMAIN_LD for the ZEX2 programs (pure), ZMAINZ_LD for the ZEXE ones
# -K (the built-in keys, docs/audit-2026-11-23-one-system.md section 3) for the programs with a keys file: upstream's
# own table (static "defaults", ctop's "defkeys") made global as zport_keys by objcopy, upstream's source unchanged
ZMAIN_KEYS := sumi maki markdown ahiru
$(BUILD)/%/keys-k.o: $(BUILD)/%/keys.o
	$(TOOLPREFIX)objcopy --redefine-sym defaults=zport_keys --globalize-symbol=zport_keys $< $@
$(BUILD)/ctop/ctop-k.o: $(BUILD)/ctop/ctop.o
	$(TOOLPREFIX)objcopy --redefine-sym defkeys=zport_keys --globalize-symbol=zport_keys $< $@
ZMAIN_LD = $(BUILD)/zmain/$(1).o
ZMAINZ_LD = $(BUILD)/zmainz/$(1).o
$(BUILD)/zmain/%.o: ports/common/zmain.c $(LIBC_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_PFLAGS) -DZPORT_NAME=$* $(if $(filter $*,$(ZMAIN_KEYS)),-DZPORT_KEYS) -c $< -o $@
$(BUILD)/zmainz/%.o: ports/common/zmain.c $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -DZPORT_NAME=$* -c $< -o $@
# ---- the text-UI library (roadmap block 3; DESIGN D27 sections 8-9: linked into each program, no shared library):
# the owner's tui.library, its upstream source pinned in ports/tui/upstream (tools/tui-vendor.sh, unchanged) and
# compiled through Zenix's layer in ports/tui/zenix (ports/tui/README). TUI_UTF8=1 (the default since the console's
# UTF-8, DESIGN D28) is UTF-8 output and the C library's wcwidth; TUI_UTF8=0 the Latin-1 build of before. tuitest is
# its test program (/tests/tuitest, tools/tui-test.sh), a C library program linked with libtui.a.
TUI_UTF8 ?= 1
TUI_CFLAGS := $(LIBC_PFLAGS) -Iports/tui/zenix/include -Iports/tui/upstream/include -DTUI_STATIC \
              $(if $(filter 1,$(TUI_UTF8)),-DZENIX_TUI_UTF8)
TUI_HDRS := $(LIBC_HDRS) $(wildcard ports/tui/zenix/include/*.h ports/tui/zenix/include/*/*.h) \
            $(wildcard ports/tui/upstream/include/*.h ports/tui/upstream/include/*/*.h) Makefile
# (Makefile: TUI_UTF8's default lives here, and the objects must follow it)
$(BUILD)/tui/%.o: ports/tui/zenix/%.c ports/tui/upstream/src/%.c $(TUI_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(TUI_CFLAGS) -c $< -o $@
# (core-other.o: the other setting's build of the same file, compiled with every build so the switch keeps building;
# not used)
$(BUILD)/tui/core-other.o: ports/tui/zenix/core.c ports/tui/upstream/src/core.c $(TUI_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -DZENIX_TUI_UTF8,$(TUI_CFLAGS)) $(if $(filter 1,$(TUI_UTF8)),,-DZENIX_TUI_UTF8) -c $< -o $@
# (sigfd.o: TuiWait's extra signals none, a member of its own: linked only when the program gives none, ports/common)
$(BUILD)/tui/sigfd.o: ports/tui/zenix/sigfd.c $(TUI_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(TUI_CFLAGS) -c $< -o $@
$(BUILD)/libtui.a: $(BUILD)/tui/core.o $(BUILD)/tui/glue.o $(BUILD)/tui/sigfd.o $(BUILD)/tui/core-other.o tools/check-68020-60.sh
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(BUILD)/tui/core.o $(BUILD)/tui/glue.o $(BUILD)/tui/sigfd.o
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
$(BUILD)/tuitest.co: user/tuitest.c $(TUI_HDRS) user/usys.h | $(BUILD)
	$(CC) $(TUI_CFLAGS) -Iuser -c $< -o $@
$(BUILD)/tuitest.celf: $(BUILD)/tuitest.co $(BUILD)/crt0.o $(BUILD)/libtui.a $(BUILD)/libc.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_LDFLAGS) $(BUILD)/crt0.o $< $(BUILD)/libtui.a $(BUILD)/libc.a $(LIBGCC) -o $@
$(BUILD)/tuitest.zx: $(BUILD)/tuitest.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(STACK_DEFAULT)
# the pure build of the library (D27 9 rule 4), for the programs with shared code that use it (Sumi, Maki, Markdown)
$(BUILD)/tuip/%.o: ports/tui/zenix/%.c ports/tui/upstream/src/%.c $(TUI_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TUI_CFLAGS) -c $< -o $@
$(BUILD)/tuip/sigfd.o: ports/tui/zenix/sigfd.c $(TUI_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TUI_CFLAGS) -c $< -o $@
$(BUILD)/libtui-pure.a: $(BUILD)/tuip/core.o $(BUILD)/tuip/glue.o $(BUILD)/tuip/sigfd.o tools/check-68020-60.sh
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(BUILD)/tuip/core.o $(BUILD)/tuip/glue.o $(BUILD)/tuip/sigfd.o
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@

# ---- The owner's terminal programs (roadmap block 3; the owner's TextTools: Sumi the editor, Maki the pager,
# Markdown the viewer; ports/PROG/README): upstream's files pinned in ports/PROG/upstream (tools/texttools-vendor.sh,
# unchanged), compiled over Zenix's AmigaOS layer shared by the three (ports/common: the headers and dos.c, compiled
# for each program with the settings names it maps) and linked with the text-UI library and the C library, as
# programs with shared code (ZEX2: a second one costs only its data). /bin/sumi, /bin/maki, /bin/markdown (UAPPS; no
# user/PROG.c: these rules build them). TT_NAMES_PROG: the names after ENVARC: (and ENV:) the program's own literals
# use, mapped to $HOME/.config/NAME; the first is the program's, also for T:NAME- (/tmp/NAME-). ----
TEXTTOOLS := sumi maki markdown
TT_SRCS_sumi := main buf file syntax clip keys-k
TT_SRCS_maki := main src keys-k drawer filecol
TT_SRCS_markdown := main buf file syntax clip keys-k md mdedit view
TT_NAMES_sumi := "Sumi"
TT_NAMES_maki := "Maki","FileColours"
TT_NAMES_markdown := "Markdown"
TT_CFLAGS := $(LIBC_PFLAGS) -Iports/common/include -Iports/tui/upstream/include -DTUI_STATIC
TT_HDRS := $(LIBC_HDRS) $(wildcard ports/common/include/*.h ports/common/include/*/*.h ports/tui/upstream/include/*.h \
           ports/tui/upstream/include/*/*.h)
define TEXTTOOL_RULES
$$(BUILD)/$(1)/%.o: ports/$(1)/upstream/src/%.c $$(TT_HDRS) $$(wildcard ports/$(1)/upstream/src/*.h) tools/purecc.sh
	@mkdir -p $$(dir $$@)
	tools/purecc.sh $$(CC) $$(TT_CFLAGS) -Wno-sign-compare -Wno-unused-parameter -Wno-unused-but-set-variable -c $$< -o $$@
$$(BUILD)/$(1)/zenix-dos.o: ports/common/dos.c $$(TT_HDRS) tools/purecc.sh Makefile
	@mkdir -p $$(dir $$@)
	tools/purecc.sh $$(CC) $$(TT_CFLAGS) '-DZENIX_TT_NAMES=$$(TT_NAMES_$(1))' -c $$< -o $$@
$$(BUILD)/$(1).cpuelf: $$(TT_SRCS_$(1):%=$$(BUILD)/$(1)/%.o) $$(BUILD)/$(1)/zenix-dos.o $$(BUILD)/crt0-pure.o \
                       $$(BUILD)/libtui-pure.a $$(BUILD)/libc-pure.a link/pure.ld $$(BUILD)/zmain/$(1).o
	$$(CC) $$(LIBC_PFLAGS) $$(PULDFLAGS) $$(LIBC_LDFLAGS) $$(BUILD)/zmain/$(1).o $$(BUILD)/crt0-pure.o $$(TT_SRCS_$(1):%=$$(BUILD)/$(1)/%.o) \
	    $$(BUILD)/$(1)/zenix-dos.o $$(BUILD)/libtui-pure.a $$(BUILD)/libc-pure.a $$(LIBGCC) -o $$@
$$(BUILD)/$(1).pzx: $$(BUILD)/$(1).cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$$(TOOLPREFIX) tools/check-68020-60.sh $$<
	tools/mkzexe.py $$< $$@ $$(or $$(STACK_$(1)),$$(STACK_DEFAULT))
$$(BUILD)/$(1).zx: $$(BUILD)/$(1).pzx
	cp $$< $$@
endef
$(foreach p,$(TEXTTOOLS),$(eval $(call TEXTTOOL_RULES,$(p))))

# ---- Lua (roadmap block 7, DESIGN D52, docs/d52-self-hosting.md section 9; ports/lua/README): Lua 5.4.9's source
# pinned unchanged in ports/lua/upstream, Zenix's settings as flags and upstream's user-header hook (no patch):
# LUA_USE_POSIX (popen, mkstemp, fseeko), _setjmp/_longjmp named setjmp/longjmp (picolibc's save no signal mask), the
# C levels LUAI_MAXCCALLS and ports/lua/zenix/luauser.h's smaller buffers against the stack (STACK_lua, d52 9 "The C
# stack"). /bin/lua (UAPPS), a plain ZEXE program: libgcc's soft float (lb1sf68) reaches
# its data by absolute addresses, which a program with shared code cannot have (d52 9). Linked with the C library's
# floating-point printf and scanf (%g, tonumber). luac is not built. ----
LUA_SRCS := $(filter-out lua,$(basename $(notdir $(wildcard ports/lua/upstream/src/*.c)))) lua
LUA_MAXCCALLS := 100
LUA_CFLAGS := $(LIBC_PFLAGS) -DLUA_USE_POSIX -D_setjmp=setjmp -D_longjmp=longjmp -DLUAI_MAXCCALLS=$(LUA_MAXCCALLS) \
              -Iports/lua/zenix '-DLUA_USER_H="luauser.h"' \
              -Wno-sign-compare -Wno-unused-parameter
$(BUILD)/lua/%.o: ports/lua/upstream/src/%.c $(LIBC_HDRS) $(wildcard ports/lua/upstream/src/*.h) ports/lua/zenix/luauser.h \
                  Makefile
	@mkdir -p $(dir $@)
	$(CC) $(LUA_CFLAGS) -c $< -o $@
# Lua's "zenix" module (roadmap block 7 item 7, docs/man/zenix-lua.txt): ports/lua/zenix/lzenix.c, with the display's
# client library, the sound server's and the MOD replayer compiled unchanged for the C library (the header
# ports/lua/zenix/shim/libz.h stands in for libz's; sndlib.c from a copy in the build, as its own folder has libz.h),
# registered in package.preload by wrapping luaL_openlibs (Lua's files unchanged). In /bin/lua only, not the probe build.
LUAZ_CFLAGS := $(LIBC_PFLAGS) -Iports/lua/zenix/shim -Iuser -Idisplay -Iports/lua/upstream/src -Iports/lua/zenix \
               '-DLUA_USER_H="luauser.h"' -DLUAI_MAXCCALLS=$(LUA_MAXCCALLS) -Wno-unused-parameter -Wno-sign-compare
LUAZ_OBJS := $(BUILD)/luaz/lzenix.o $(BUILD)/luaz/libdisplay.o $(BUILD)/luaz/sndlib.o $(BUILD)/luaz/modrep.o
LUAZ_HDRS := ports/lua/zenix/shim/libz.h display/display.h display/proto.h user/sndlib.h user/sndproto.h user/modrep.h \
             user/usys.h $(LIBC_HDRS) $(wildcard ports/lua/upstream/src/*.h) ports/lua/zenix/luauser.h
$(BUILD)/luaz/lzenix.o: ports/lua/zenix/lzenix.c $(LUAZ_HDRS) Makefile
	@mkdir -p $(dir $@)
	$(CC) $(LUAZ_CFLAGS) -c $< -o $@
$(BUILD)/luaz/libdisplay.o: display/lib/libdisplay.c $(LUAZ_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LUAZ_CFLAGS) -c $< -o $@
$(BUILD)/luaz/sndlib.c: user/sndlib.c
	@mkdir -p $(dir $@)
	cp $< $@
$(BUILD)/luaz/sndlib.o: $(BUILD)/luaz/sndlib.c $(LUAZ_HDRS)
	$(CC) $(LUAZ_CFLAGS) -c $< -o $@
$(BUILD)/luaz/modrep.o: user/modrep.c user/modrep.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LUAZ_CFLAGS) -c $< -o $@
$(BUILD)/lua.celf: $(LUA_SRCS:%=$(BUILD)/lua/%.o) $(LUAZ_OBJS) $(BUILD)/crt0.o $(BUILD)/libc.a link/user.ld $(BUILD)/zmainz/lua.o
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) -Wl,--wrap=luaL_openlibs $(call ZMAINZ_LD,lua) $(BUILD)/crt0.o \
	    $(LUA_SRCS:%=$(BUILD)/lua/%.o) $(LUAZ_OBJS) $(BUILD)/libc.a $(LIBGCC) -o $@
$(BUILD)/lua.zx: $(BUILD)/lua.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(STACK_lua)
# the test build with the stack probe (ports/lua/zenix/stackprobe.c): /tests/lua/luaprobe on the test images, a 256 KB
# stack of which 240 KB are painted, so it measures what /bin/lua's stack must hold (tools/lua-test.sh)
$(BUILD)/luap/%.o: ports/lua/upstream/src/%.c $(LIBC_HDRS) $(wildcard ports/lua/upstream/src/*.h) ports/lua/zenix/luauser.h \
                   Makefile
	@mkdir -p $(dir $@)
	$(CC) $(LUA_CFLAGS) -DZENIX_LUA_STACKPROBE -c $< -o $@
$(BUILD)/luap/stackprobe.o: ports/lua/zenix/stackprobe.c $(LIBC_HDRS) Makefile
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -DZX_PROBE_BYTES=245760 -c $< -o $@
$(BUILD)/lua-probe.celf: $(LUA_SRCS:%=$(BUILD)/luap/%.o) $(BUILD)/luap/stackprobe.o $(BUILD)/crt0.o $(BUILD)/libc.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(BUILD)/crt0.o $(LUA_SRCS:%=$(BUILD)/luap/%.o) $(BUILD)/luap/stackprobe.o \
	    $(BUILD)/libc.a $(LIBGCC) -o $@
$(BUILD)/lua-probe.zx: $(BUILD)/lua-probe.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ 262144

# ---- zenith-lua (DESIGN D74 5, docs/d74-zenith-dev.md; docs/man/zenith-lua.txt): Lua built again as a program bound
# to the kit's shared library (ZEXL), with the module zt (ports/lua/zenix/lzt.c). A ZEXL program's code never touches
# a5, so Lua's objects and the C library are compiled once more with -ffixed-a5 (libc-zl.a, in the build only). The
# kit's allocator is the program's (one heap: the C library's is the same source, user/zmalloc.c); every other name
# both the C library and the kit's library define is the program's own (libzt-lua.imp.ld leaves them out). lua.c's
# main is lua_main: lzt.c's main sets the C library's state first (its constructors: mkzexe --ctors). In the package
# zenith-dev only. ----
LIBCZL_OBJS = $(patsubst %,$(BUILD)/lcl/%.o,$(basename $(LIBC_SRCS))) $(patsubst %.c,$(BUILD)/lczl/%.o,$(LIBC_PORT))
$(BUILD)/lcl/%.o: libc/picolibc/%.c $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -ffixed-a5 $(LIBC_DEF_$*.c) $(call LIBC_NOBUILTIN,$*.c) $(call LIBC_OPT,$*.c) -c $< -o $@
$(BUILD)/lcl/%.o: libc/picolibc/%.S
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -fno-builtin -O2 -c $< -o $@
$(BUILD)/lczl/%.o: %.c $(LIBC_HDRS) user/zshare.h user/usys.h
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -ffixed-a5 -Wall -Wextra -DZENIX_LIBC -Iuser -Ilibc/picolibc/newlib/libc/tinystdio $(call LIBC_OPT,$*.c) $(UDIAG) -c $< -o $@
$(BUILD)/libc-zl.a: $(LIBCZL_OBJS)
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(LIBCZL_OBJS)
$(BUILD)/lual/%.o: ports/lua/upstream/src/%.c $(LIBC_HDRS) $(wildcard ports/lua/upstream/src/*.h) ports/lua/zenix/luauser.h
	@mkdir -p $(dir $@)
	$(CC) $(LUA_CFLAGS) -ffixed-a5 $(if $(filter lua,$*),-Dmain=lua_main) -c $< -o $@
$(BUILD)/lual/lzt.o: ports/lua/zenix/lzt.c $(LUAZ_HDRS) display/zt/zt.h kernel/version.h
	@mkdir -p $(dir $@)
	$(CC) $(LUAZ_CFLAGS) -ffixed-a5 -Idisplay/zt -include kernel/version.h -c $< -o $@
$(BUILD)/zl/libzt-lua.imp.ld: $(ZLIMP) $(BUILD)/libc-zl.a
	$(TOOLPREFIX)nm --defined-only $(BUILD)/libc-zl.a | awk 'NF == 3 { print $$3 }' | grep -vxE 'malloc|free|calloc|realloc' | sort -u >$@.libc
	{ awk 'NR == FNR { x[$$1] = 1; next } !($$1 in x)' $@.libc $(ZLIMP); grep '^zwhy ' $(ZLIMP) | sed 's/^zwhy/zl_zwhy/'; } >$@.new
	rm -f $@.libc
	mv $@.new $@
$(BUILD)/lual/zlsetjmp.o: ports/lua/zenix/zlsetjmp.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) $< -o $@
ZLUA_OBJS := $(LUA_SRCS:%=$(BUILD)/lual/%.o) $(BUILD)/lual/lzt.o $(BUILD)/lual/zlsetjmp.o
$(BUILD)/zenith-lua.uelf: $(ZLUA_OBJS) $(BUILD)/crt0-zl.o $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(ZLARRAYS) -Wl,--wrap=luaL_openlibs $(BUILD)/crt0-zl.o $(ZLUA_OBJS) \
	    $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a $(LIBGCC) -o $@
$(BUILD)/zenith-lua.zx: $(BUILD)/zenith-lua.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split --ctors $< $@ $(STACK_lua)

# ---- zenith-web, the web browser (DESIGN D82, docs/d82-browser.md): NetSurf's rules in their own file ----
include ports/netsurf/netsurf.mk

# ---- make (roadmap block 7, DESIGN D52 section 4; ports/pdpmake/README): pdpmake 2.0.4's source (Ron Yorston's POSIX
# make, the Unlicense) pinned unchanged in ports/pdpmake/upstream, compiled as it is: no patch, no extra flags. What it
# needed from the C library (utimensat with UTIME_NOW and AT_FDCWD, realpath) is in the C library (libc/zenix/pathtime.c). /bin/make (UAPPS;
# no user/make.c: these rules build it) is a program with shared code (ZEX2: it uses no floating point), so a make
# running another make ($(MAKE)) costs the second only its data. Its stack: STACK_make. ----
MAKE_SRCS := $(basename $(notdir $(wildcard ports/pdpmake/upstream/*.c)))
MAKE_CFLAGS := $(LIBC_PFLAGS) -Wno-sign-compare -Wno-unused-parameter -Wno-implicit-fallthrough
$(BUILD)/make/%.o: ports/pdpmake/upstream/%.c $(LIBC_HDRS) $(wildcard ports/pdpmake/upstream/*.h) tools/purecc.sh Makefile
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(MAKE_CFLAGS) -c $< -o $@
$(BUILD)/make.cpuelf: $(MAKE_SRCS:%=$(BUILD)/make/%.o) $(BUILD)/crt0-pure.o $(BUILD)/libc-pure.a link/pure.ld $(BUILD)/zmain/make.o
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(call ZMAIN_LD,make) $(BUILD)/crt0-pure.o $(MAKE_SRCS:%=$(BUILD)/make/%.o) \
	    $(BUILD)/libc-pure.a $(LIBGCC) -o $@
$(BUILD)/make.pzx: $(BUILD)/make.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_make),$(STACK_DEFAULT))
$(BUILD)/make.zx: $(BUILD)/make.pzx
	cp $< $@
# the test build with the stack probe (ports/pdpmake/zenix/stackprobe.c, upstream's main wrapped by the linker):
# /tests/make/makeprobe on the test images, a 256 KB stack of which 240 KB are painted, so it measures what
# /bin/make's stack must hold (tools/make-test.sh)
$(BUILD)/make/stackprobe.o: ports/pdpmake/zenix/stackprobe.c $(LIBC_HDRS) tools/purecc.sh Makefile
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_PFLAGS) -DZX_PROBE_BYTES=245760 -c $< -o $@
$(BUILD)/make-probe.cpuelf: $(MAKE_SRCS:%=$(BUILD)/make/%.o) $(BUILD)/make/stackprobe.o $(BUILD)/crt0-pure.o \
                            $(BUILD)/libc-pure.a link/pure.ld
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) -Wl,--wrap=main $(BUILD)/crt0-pure.o \
	    $(MAKE_SRCS:%=$(BUILD)/make/%.o) $(BUILD)/make/stackprobe.o $(BUILD)/libc-pure.a $(LIBGCC) -o $@
$(BUILD)/make-probe.zx: $(BUILD)/make-probe.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ 262144

# ---- zld, the linker (roadmap block 7, DESIGN D52 section 5, docs/d52-self-hosting.md): ELF objects and archives
# straight to a ZEXE or ZEX2 program, the same bytes as ld + tools/mkzexe.py (tools/zld-host-test.sh). Ours, written in
# standard C, so the same file builds for the PC (the host test); on Zenix a C library program with shared code.
$(BUILD)/zld/zld.o: user/zld.c kernel/version.h $(LIBC_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_PFLAGS) -include kernel/version.h -c $< -o $@
$(BUILD)/zld.cpuelf: $(BUILD)/zld/zld.o $(BUILD)/crt0-pure.o $(BUILD)/libc-pure.a link/pure.ld
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(BUILD)/crt0-pure.o $(BUILD)/zld/zld.o $(BUILD)/libc-pure.a \
	    $(LIBGCC) -o $@
$(BUILD)/zld.pzx: $(BUILD)/zld.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_zld),$(STACK_DEFAULT))
$(BUILD)/zld.zx: $(BUILD)/zld.pzx
	cp $< $@
# ---- zas, the assembler (roadmap block 7, DESIGN D52 section 6): GNU as's m68k syntax to ELF objects, the same
# objects as the PC's as for the whole build (tools/zas-host-test.sh). Ours, in standard C like zld: the same file builds
# for the PC; on Zenix a C library program with shared code.
$(BUILD)/zas/zas.o: user/zas.c $(LIBC_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(LIBC_PFLAGS) -c $< -o $@
$(BUILD)/zas.cpuelf: $(BUILD)/zas/zas.o $(BUILD)/crt0-pure.o $(BUILD)/libc-pure.a link/pure.ld
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(BUILD)/crt0-pure.o $(BUILD)/zas/zas.o $(BUILD)/libc-pure.a \
	    $(LIBGCC) -o $@
$(BUILD)/zas.pzx: $(BUILD)/zas.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_zas),$(STACK_DEFAULT))
$(BUILD)/zas.zx: $(BUILD)/zas.pzx
	cp $< $@
# ---- tcc, the C compiler (roadmap block 7, DESIGN D52 section 7; ports/tcc/README): TinyCC's source pinned unchanged in
# ports/tcc/upstream, with Zenix's 68k back end and driver (ports/tcc/zenix: m68k-gen.c, m68k-link.c, zenix-driver.c)
# and a patch (tcc.patch) put together in $(BUILD)/tcc/src. Two builds of it: the PC's cross compiler
# ($(BUILD)/tcc/m68k-tcc, the host's cc: the tests compile with it) and /bin/tcc (UAPPS), a plain ZEXE program: tcc
# folds constants in doubles, so libgcc's soft float, which a program with shared code cannot have (d52 9). Linked with
# the floating-point printf. Its headers (stdarg.h, stddef.h, float.h, ...) go to /usr/lib/tcc/include in the
# development package (tools/mkdevel.sh). ----
TCC_SRC := $(BUILD)/tcc/src
TCC_UP := $(wildcard ports/tcc/upstream/*.c ports/tcc/upstream/*.h ports/tcc/upstream/include/*.h)
$(TCC_SRC)/.patched: $(TCC_UP) ports/tcc/upstream/stab.def $(wildcard ports/tcc/zenix/*) Makefile
	rm -rf $(TCC_SRC) && mkdir -p $(TCC_SRC)/include
	cp ports/tcc/upstream/*.c ports/tcc/upstream/*.h ports/tcc/upstream/stab.def ports/tcc/upstream/VERSION $(TCC_SRC)/
	cp ports/tcc/upstream/include/*.h $(TCC_SRC)/include/
	cp ports/tcc/zenix/*.c ports/tcc/zenix/config.h $(TCC_SRC)/
	cd $(TCC_SRC) && patch -p1 -s --no-backup-if-mismatch <$(CURDIR)/ports/tcc/zenix/tcc.patch
	touch $@
# tccdefs.h (the predefined macros and builtins) as C strings in the program, by upstream's c2str (conftest.c)
$(BUILD)/tcc/c2str: $(TCC_SRC)/.patched
	cc -O2 -DC2STR -o $@ $(TCC_SRC)/conftest.c
$(TCC_SRC)/tccdefs_.h: $(BUILD)/tcc/c2str $(TCC_SRC)/.patched
	$(BUILD)/tcc/c2str $(TCC_SRC)/include/tccdefs.h $@
TCC_DEPS := $(TCC_SRC)/.patched $(TCC_SRC)/tccdefs_.h
# the PC's cross compiler (x86 to 68k ELF objects; it links with zld like /bin/tcc, see zenix-driver.c)
$(BUILD)/tcc/m68k-tcc: $(TCC_DEPS)
	cc -O2 -g -w -DTCC_TARGET_M68K -DONE_SOURCE=1 -I$(TCC_SRC) -o $@ $(TCC_SRC)/tcc.c -lm
# /bin/tcc
TCC_CFLAGS := $(LIBC_PFLAGS) -DTCC_TARGET_M68K -DONE_SOURCE=1 -DTCC_STACK_LIMIT=$$(($(STACK_tcc) - 16384)) \
              -I$(TCC_SRC) -w
$(BUILD)/tcc/tcc.o: $(TCC_DEPS) $(LIBC_HDRS)
	$(CC) $(TCC_CFLAGS) -c $(TCC_SRC)/tcc.c -o $@
$(BUILD)/tcc.celf: $(BUILD)/tcc/tcc.o $(BUILD)/crt0.o $(BUILD)/libc.a link/user.ld $(BUILD)/zmainz/tcc.o
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(call ZMAINZ_LD,tcc) $(BUILD)/crt0.o $(BUILD)/tcc/tcc.o $(BUILD)/libc.a $(LIBGCC) -o $@
$(BUILD)/tcc.zx: $(BUILD)/tcc.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(STACK_tcc)
# the development package's other files (DESIGN D52 section 2), staged for tools/mkzup.py's family devel
$(BUILD)/devel/usr/lib/libc.a: $(BUILD)/libc.a $(BUILD)/libc-pure.a $(BUILD)/crt0.o $(BUILD)/crt0-pure.o link/user.ld \
                               link/pure.ld $(LIBGCC) $(LIBC_HDRS) tools/mkdevel.sh $(TCC_SRC)/.patched
	tools/mkdevel.sh $(BUILD) $(LIBGCC)

# ---- Frotz, the text-adventure player (roadmap block 7 item 7, "fun"; DESIGN D52 section 8; ports/frotz/README):
# Frotz 2.55's core and its dumb front end (plain text in and out, no screen positioning: it fits the console, term,
# a telnet line and a script alike) pinned unchanged in ports/frotz/upstream; the two headers upstream's Makefile
# writes (defs.h, hash.h) are ports/frotz/zenix's, without Blorb; -fwrapv for its random numbers (README). /bin/frotz
# (UAPPS, the games package), a plain program (ZEXE): the dumb front end's speed factor is a float (soft float). ----
FROTZ_SRCS := $(addprefix common/,buffer err fastmem files getopt hotkey input main math missing object process \
              quetzal random redirect screen sound stream table text variable) \
              $(addprefix dumb/,dblorb dinit dinput doutput dpic)
FROTZ_CFLAGS := $(LIBC_PFLAGS) -std=gnu99 -fwrapv -Iports/frotz/zenix -Wno-unused-parameter -Wno-sign-compare \
                -Wno-char-subscripts -Wno-implicit-fallthrough -Wno-missing-field-initializers \
                -Wno-unterminated-string-initialization
FROTZ_HDRS := $(wildcard ports/frotz/upstream/src/*/*.h ports/frotz/zenix/*.h)
$(BUILD)/frotz/%.o: ports/frotz/upstream/src/%.c $(FROTZ_HDRS) $(LIBC_HDRS) Makefile
	@mkdir -p $(dir $@)
	$(CC) $(FROTZ_CFLAGS) -c $< -o $@
$(BUILD)/frotz.celf: $(FROTZ_SRCS:%=$(BUILD)/frotz/%.o) $(BUILD)/crt0.o $(BUILD)/libc.a link/user.ld $(BUILD)/zmainz/frotz.o
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(call ZMAINZ_LD,frotz) $(BUILD)/crt0.o $(FROTZ_SRCS:%=$(BUILD)/frotz/%.o) \
	    $(BUILD)/libc.a $(LIBGCC) -o $@
$(BUILD)/frotz.zx: $(BUILD)/frotz.celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(or $(STACK_frotz),$(STACK_DEFAULT))

# ---- The BSD games (roadmap block 7 item 7; DESIGN D52 section 8; ports/bsdgames/README): twelve of NetBSD 10.2's
# games pinned unchanged in ports/bsdgames/upstream, compiled with NetBSD's macros and the BSD calls Zenix's C library
# lacks (ports/bsdgames/zenix: zgames.h included first, compat.c), a small curses of Zenix's own (curses.c) and
# tetris's terminfo (term.c), in libzgames.a; two patches (wump.patch: no fork; adventure.patch: a clock at 1970).
# /bin/NAME (UAPPS, the games package), plain programs (ZEXE); arithmetic and hangman print floats (the float printf). On the PC: adventure's mkdata (its
# text "encrypted" with random(), so built with the C library's own generator, zenix/zrandom.c, and the game decrypts
# it on Zenix) and fortune's strfile (the fortunes' index, big-endian on any host). ----
BSDGAMES := adventure arithmetic banner fortune hangman number rain robots tetris worm worms wump
BG_SRCS_adventure := $(addprefix adventure/,main init done save subr vocab wizard io crc)
BG_SRCS_fortune := fortune/fortune/fortune
BG_SRCS_hangman := $(addprefix hangman/,endgame extern getguess getword main playgame prdata prman prword setup)
BG_SRCS_robots := $(addprefix robots/,auto extern init_field main make_level move move_robs play_level query rnd_pos \
                  score flush_in)
BG_SRCS_tetris := $(addprefix tetris/,input screen shapes scores tetris)
BG_FLOAT := arithmetic hangman
BG_SRC := $(BUILD)/bg/src
BG_CFLAGS := $(LIBC_PFLAGS) -std=gnu99 -D_DEFAULT_SOURCE -Iports/bsdgames/zenix/include \
             -include ports/bsdgames/zenix/include/zgames.h -I$(BG_SRC)/fortune/strfile \
             -DMAX_PER_UID=5 -DFANCY -Wno-unused-parameter -Wno-sign-compare -Wno-unused-variable \
             -Wno-implicit-fallthrough -Wno-missing-field-initializers -Wno-char-subscripts -Wno-format-truncation \
             -Wno-unused-but-set-variable -Wno-old-style-declaration -Wno-type-limits \
             -fmacro-prefix-map=$(BG_SRC)/=bsdgames/
# (the prefix map: assert's file names do not carry the build folder, so the games package is the same from any
# build folder: the full audit 2026-11-14, sysupdate-test's "the builds differ")
BG_HDRS := $(wildcard ports/bsdgames/zenix/include/*.h ports/bsdgames/zenix/include/*/*.h) $(LIBC_HDRS)
$(BG_SRC)/.patched: $(shell find ports/bsdgames/upstream -type f) $(wildcard ports/bsdgames/zenix/*.patch)
	rm -rf $(BG_SRC) && mkdir -p $(BG_SRC) && cp -r ports/bsdgames/upstream/. $(BG_SRC)/
	for p in ports/bsdgames/zenix/*.patch; do (cd $(BG_SRC) && patch -p1 -s --no-backup-if-mismatch) <$$p || exit 1; done
	touch $@
$(BUILD)/bg/%.o: $(BG_SRC)/.patched $(BG_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(BG_CFLAGS) -c $(BG_SRC)/$*.c -o $@
$(BUILD)/bg/z/%.o: ports/bsdgames/zenix/%.c $(BG_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(BG_CFLAGS) -c $< -o $@
$(BUILD)/libzgames.a: $(BUILD)/bg/z/compat.o $(BUILD)/bg/z/curses.o $(BUILD)/bg/z/term.o tools/check-68020-60.sh
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(filter %.o,$^)
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
# the PC's tools
$(BUILD)/bg/mkdata: $(BG_SRC)/.patched ports/bsdgames/zenix/zrandom.c ports/bsdgames/zenix/host.h
	cc -O2 -include ports/bsdgames/zenix/host.h -Drandom=zx_random -Dsrandom=zx_srandom -o $@ \
	    $(BG_SRC)/adventure/setup.c ports/bsdgames/zenix/zrandom.c
$(BUILD)/bg/strfile: $(BG_SRC)/.patched ports/bsdgames/zenix/host.h
	cc -O2 -include ports/bsdgames/zenix/host.h -o $@ $(BG_SRC)/fortune/strfile/strfile.c
$(BUILD)/bg/adventure/data.c: $(BUILD)/bg/mkdata
	@mkdir -p $(dir $@)
	$(BUILD)/bg/mkdata $(BG_SRC)/adventure/glorkz >$@
$(BUILD)/bg/adventure/data.o: $(BUILD)/bg/adventure/data.c
	$(CC) $(BG_CFLAGS) -c $< -o $@
BG_OBJS_adventure := $(BUILD)/bg/adventure/data.o
# the fortunes (Zenix's own, games/fortunes: no third-party collection) and their index
$(BUILD)/bg/fortunes.dat: games/fortunes $(BUILD)/bg/strfile
	cp games/fortunes $(BUILD)/bg/fortunes
	$(BUILD)/bg/strfile -s $(BUILD)/bg/fortunes $@
# what the games package and the full images hold beside the programs (tools/mkzup.py FAMILY_EXTRA)
GAMESDATA := $(BUILD)/bg/fortunes.dat games/gridrun.lua games/words ports/frotz/stories/devours.z5 \
             ports/frotz/stories/README ports/bsdgames/LICENSE
define BSDGAME_RULES
$$(BUILD)/$(1).celf: $$(patsubst %,$$(BUILD)/bg/%.o,$$(or $$(BG_SRCS_$(1)),$(1)/$(1))) $$(BG_OBJS_$(1)) \
                     $$(BUILD)/libzgames.a $$(BUILD)/crt0.o $$(BUILD)/libc.a link/user.ld $$(BUILD)/zmainz/$(1).o
	$$(CC) $$(LIBC_PFLAGS) $$(ULDFLAGS) $$(if $$(filter $(1),$$(BG_FLOAT)),$$(LIBC_FLOATLD),$$(LIBC_LDFLAGS)) \
	    $$(BUILD)/crt0.o $$(filter-out $$(BUILD)/crt0.o,$$(filter %.o,$$^)) $$(BUILD)/libzgames.a $$(BUILD)/libc.a $$(LIBGCC) -o $$@
$$(BUILD)/$(1).zx: $$(BUILD)/$(1).celf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$$(TOOLPREFIX) tools/check-68020-60.sh $$<
	tools/mkzexe.py --split $$< $$@ $$(or $$(STACK_$(1)),$$(STACK_DEFAULT))
endef
$(foreach g,$(BSDGAMES),$(eval $(call BSDGAME_RULES,$(g))))

# ---- Ahiru, the owner's file manager (roadmap block 3; ports/ahiru/README): its upstream files and the CFile core's
# under it (the owner's CFile repository: ahiru/src, core/, fs/), pinned in ports/ahiru/upstream (tools/ahiru-vendor.sh,
# unchanged but for the MIT notice Zenix's copy adds), compiled over the AmigaOS layer of the owner's programs
# (ports/common: dos.c with Ahiru's settings names, gui.c: the screen calls, which never open) and Ahiru's own Zenix
# files (ports/ahiru/zenix: the core's OS layer os.c, the parts with no place on Zenix none.c, and term.c and list.c,
# upstream's compiled with one function each of Zenix's), linked with the text-UI library and the C library as a
# program with shared code (ZEX2). /bin/ahiru (UAPPS). Each directory's objects in a folder of their own (fs/ops.c and
# ahiru/src/ops.c, core/sums.c and fs/sums.c share names). ----
AHIRU_UP := main ui preview ops fe keys-k more more2 filecol
AHIRU_CORE := core util arc zip adf adfw iso dms version rename sums
AHIRU_ARC := arcread arclha arclzx       # Zenix's clean readers (DESIGN D33), the commands' own files
AHIRU_FS := find place icon kind arcfs arcw keymap sync renames usercmd sums
AHIRU_ZX := os none term list ops     # ops: upstream's fs/ops.c with a check before a paste (FA-11)
AHIRU_OBJS := $(AHIRU_UP:%=$(BUILD)/ahiru/ahiru/%.o) $(AHIRU_CORE:%=$(BUILD)/ahiru/core/%.o) \
              $(AHIRU_FS:%=$(BUILD)/ahiru/fs/%.o) $(AHIRU_ZX:%=$(BUILD)/ahiru/zenix/%.o) $(AHIRU_ARC:%=$(BUILD)/ahiru/arc/%.o) \
              $(BUILD)/ahiru/zenix-dos.o $(BUILD)/ahiru/zenix-gui.o
AHIRU_CFLAGS := $(TT_CFLAGS) -Iports/ahiru/upstream -Iports/ahiru/upstream/core -Iports/ahiru/upstream/src -Iports/ahiru/upstream/ahiru/src \
                -Wno-sign-compare -Wno-unused-parameter -Wno-unused-but-set-variable -Wno-pointer-sign \
                -Wno-missing-field-initializers
AHIRU_HDRS := $(TT_HDRS) $(wildcard ports/ahiru/upstream/*/*.h ports/ahiru/upstream/ahiru/src/*.h)
$(BUILD)/ahiru/ahiru/%.o: ports/ahiru/upstream/ahiru/src/%.c $(AHIRU_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(AHIRU_CFLAGS) -c $< -o $@
$(BUILD)/ahiru/arc/%.o: user/%.c user/arcread.h ports/ahiru/upstream/core/arc.h tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(AHIRU_CFLAGS) -c $< -o $@
$(BUILD)/ahiru/core/%.o: ports/ahiru/upstream/core/%.c $(AHIRU_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(AHIRU_CFLAGS) -c $< -o $@
$(BUILD)/ahiru/fs/%.o: ports/ahiru/upstream/fs/%.c $(AHIRU_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(AHIRU_CFLAGS) -c $< -o $@
$(BUILD)/ahiru/zenix/%.o: ports/ahiru/zenix/%.c $(AHIRU_HDRS) $(wildcard ports/ahiru/upstream/ahiru/src/*.c) ports/ahiru/upstream/fs/ops.c tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(AHIRU_CFLAGS) -c $< -o $@
$(BUILD)/ahiru/zenix-dos.o: ports/common/dos.c $(TT_HDRS) tools/purecc.sh Makefile
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TT_CFLAGS) '-DZENIX_TT_NAMES="Ahiru","FileColours"' -c $< -o $@
$(BUILD)/ahiru/zenix-gui.o: ports/common/gui.c $(TT_HDRS) tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TT_CFLAGS) -c $< -o $@
$(BUILD)/ahiru.cpuelf: $(AHIRU_OBJS) $(BUILD)/crt0-pure.o $(BUILD)/libtui-pure.a $(BUILD)/libc-pure.a link/pure.ld $(BUILD)/zmain/ahiru.o
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(call ZMAIN_LD,ahiru) $(BUILD)/crt0-pure.o $(AHIRU_OBJS) $(BUILD)/libtui-pure.a \
	    $(BUILD)/libc-pure.a $(LIBGCC) -o $@
$(BUILD)/ahiru.pzx: $(BUILD)/ahiru.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_ahiru),$(STACK_DEFAULT))
$(BUILD)/ahiru.zx: $(BUILD)/ahiru.pzx
	cp $< $@

# ---- ctop, the owner's btop-like monitor (roadmap block 3; ports/ctop/README): upstream's ctop.c pinned in
# ports/ctop/upstream (tools/ctop-vendor.sh, unchanged), compiled over the AmigaOS layer of the owner's programs
# (ports/common: dos.c with ctop's settings name) and ctop's own Zenix files (ports/ctop/zenix: the part of CUtils'
# library it calls, cu.h and cu.c, and bsdsocket.library's base, sockbase.S), linked with the text-UI library and the
# C library as a program with shared code (ZEX2). /bin/ctop (UAPPS). ----
CTOP_OBJS := $(BUILD)/ctop/ctop-k.o $(BUILD)/ctop/cu.o $(BUILD)/ctop/sockbase.o $(BUILD)/ctop/zenix-dos.o
CTOP_HDRS := $(TT_HDRS) ports/ctop/zenix/cu.h
# upstream calls bsdsocket.library itself (inline asm: the base in a6, registers named without %): the assembler is
# told so, and nothing is inlined, so that no function holding those calls keeps its frame in a6 (this GCC's frame
# pointer; AmigaOS's GCC frames with a5): an inlined call wrote ctop's locals into its code (found 2026-10-30)
CTOP_FIX := -Wa,--register-prefix-optional -fno-inline
$(BUILD)/ctop/ctop.o: ports/ctop/upstream/src/ctop.c $(CTOP_HDRS) tools/purecc.sh Makefile
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TT_CFLAGS) -Iports/ctop/zenix -Wno-sign-compare -Wno-unused-parameter $(CTOP_FIX) -c $< -o $@
$(BUILD)/ctop/cu.o: ports/ctop/zenix/cu.c ports/common/zmain.c $(CTOP_HDRS) user/usys.h kernel/netproto.h tools/purecc.sh
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TT_CFLAGS) -Iports/ctop/zenix -c $< -o $@
$(BUILD)/ctop/sockbase.o: ports/ctop/zenix/sockbase.S | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/ctop/zenix-dos.o: ports/common/dos.c $(TT_HDRS) tools/purecc.sh Makefile
	@mkdir -p $(dir $@)
	tools/purecc.sh $(CC) $(TT_CFLAGS) '-DZENIX_TT_NAMES="ctop"' -c $< -o $@
$(BUILD)/ctop.cpuelf: $(CTOP_OBJS) $(BUILD)/crt0-pure.o $(BUILD)/libtui-pure.a $(BUILD)/libc-pure.a link/pure.ld
	$(CC) $(LIBC_PFLAGS) $(PULDFLAGS) $(LIBC_LDFLAGS) $(BUILD)/crt0-pure.o $(CTOP_OBJS) $(BUILD)/libtui-pure.a \
	    $(BUILD)/libc-pure.a $(LIBGCC) -o $@
$(BUILD)/ctop.pzx: $(BUILD)/ctop.cpuelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_ctop),$(STACK_DEFAULT))
$(BUILD)/ctop.zx: $(BUILD)/ctop.pzx
	cp $< $@

# ---- user programs: ZEXE, relocated by the kernel at load ----
$(BUILD)/crt0.o: user/crt0.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
# libz.uo is user/libz.c and the files it shares with the C library (DESIGN D27 section 6 step 1, user/zshare.h),
# joined into one object (ld -r keeps every function's section, so --gc-sections still takes only what is called)
$(BUILD)/libz-main.uo: user/libz.c user/libz.h user/zshare.h user/usys.h kernel/cwidth.h $(BUILD)/conwidth.h | $(BUILD)
	$(CC) $(UCFLAGS) -I$(BUILD) -c $< -o $@
$(LIBZ_SHARED:%=$(BUILD)/%.uo) $(LIBZ_SHARED:%=$(BUILD)/%.po): user/zshare.h user/zpw.h user/zdate.h
# local time (DESIGN D128): cold code, a time shown costs a comparison once the zone is known
$(BUILD)/ztz.uo $(BUILD)/ztz.po: UCFLAGS += -Os
$(BUILD)/ztz.uo $(BUILD)/ztz.po $(BUILD)/libz-main.uo $(BUILD)/libz-main.po: user/ztz.h
$(BUILD)/zsock.uo $(BUILD)/zsock.po: user/socket.h kernel/netproto.h
$(BUILD)/libz.uo: $(BUILD)/libz-main.uo $(LIBZ_SHARED:%=$(BUILD)/%.uo) $(BUILD)/zcrc.uo $(BUILD)/zenc.uo
	$(CC) -m68020-60 -nostdlib -r $^ -o $@
$(BUILD)/libz-main.po: user/libz.c user/libz.h user/zshare.h user/usys.h kernel/cwidth.h $(BUILD)/conwidth.h tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(UCFLAGS) -I$(BUILD) -c $< -o $@
# base64 is also linked into the Zenith programs that use it (no libz of their own): it leaves a5 alone
$(BUILD)/zenc.uo $(BUILD)/zenc.po: UCFLAGS += -ffixed-a5 -Os
# the CRC-32's table as constant data in a library's shared code, not in every process's bss (user/zcrc.c)
$(BUILD)/zcrc.po: UCFLAGS += -DZCRC_ROM
$(BUILD)/libz.po: $(BUILD)/libz-main.po $(LIBZ_SHARED:%=$(BUILD)/%.po) $(BUILD)/zcrc.po $(BUILD)/zenc.po
	$(CC) -m68020-60 -nostdlib -r $^ -o $@
# DESIGN D54: the program tools/zdb-test.sh debugs keeps a frame pointer (zdb's bt walks a6), its ZEX2 build too
$(BUILD)/dbgtest.uo $(BUILD)/dbgtest.po: UCFLAGS += -fno-omit-frame-pointer -fno-optimize-sibling-calls
$(BUILD)/zdb.uo $(BUILD)/dbgtest.uo $(BUILD)/dbgcheck.uo: kernel/dbgproto.h
# DESIGN D105 (docs/d105-fpu.md 10.1): the FPU test (/tests/fputorture, tools/fpu-test.sh) uses the FPU only in its
# own inline assembly and passes no floating point to libz, so it is assembled for the FPU and linked as any program
$(BUILD)/fputorture.uo: UCFLAGS := $(subst -msoft-float,-m68881,$(UCFLAGS))
$(BUILD)/%.uo: user/%.c user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
# bench (docs/d136-bench.md): user/bench.c and user/bench/. flt.c is built twice, for the FPU (behind the system call
# fpu) and for the software arithmetic; only whole numbers pass between it and the rest, which stays soft-float
BENCHO := $(BUILD)/bench.uo $(patsubst %,$(BUILD)/bench-%.uo,engine cpu mem sys soft hard)
$(BUILD)/bench-hard.uo: user/bench/flt.c user/bench/bench.h user/bench/want-flt.h user/fpupart.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(filter-out -msoft-float -m68881,$(UCFLAGS)) -m68881 -fexcess-precision=standard -ffp-contract=off -fno-jump-tables -DBENCH_HARD -c $< -o $@
$(BUILD)/bench-soft.uo: user/bench/flt.c user/bench/bench.h user/bench/want-flt.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(filter-out -msoft-float -m68881,$(UCFLAGS)) -msoft-float -ffp-contract=off -c $< -o $@
$(BUILD)/bench-%.uo: user/bench/%.c $(wildcard user/bench/*.h) user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -c $< -o $@
$(BUILD)/bench.uelf: $(BENCHO) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BENCHO) $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/%.uelf: $(BUILD)/%.uo $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) \
	    $(BUILD)/crt0.o $< $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/%.zx: $(BUILD)/%.uelf tools/mkzexe.py tools/check-68020-60.sh Makefile
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(or $(STACK_$*),$(STACK_DEFAULT))

# ---- ZINE (DESIGN D29, docs/d29-zine.md): /bin/zine, its blob /lib/zine/zine.blob (the small AmigaOS, run by the
# kernel in supervisor mode; a ZEXE image zine relocates, with a "ZINB" header and a CRC: tools/mkzblob.py) and the
# test programs, AmigaOS hunk executables written for the purpose (tools/tests/zine/*.S, tools/mkhunktest.py), in
# the test images' /tests/zine. The cores of user/zine/ are shared by zine and the blob (and the host tests). ----
ZINEH := kernel/zine.h $(wildcard user/zine/*.h)
$(BUILD)/zc-%.uo: user/zine/%.c $(ZINEH) | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
$(BUILD)/zine.uo: user/zine.c $(ZINEH) user/pw.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -c $< -o $@
ZINECMD := $(BUILD)/zine.uo $(BUILD)/gq-dkset.uo $(BUILD)/gq-dksave.uo $(BUILD)/pw.uo $(BUILD)/zc-hunk.uo $(BUILD)/zc-zvol.uo $(BUILD)/zc-lvo.uo $(BUILD)/zc-lvo40.uo
# (D72 2.4: zine runs foreign code in its own process, so it stays ZEXE: never linked against libzt.1 as ZEXL, whose
# a5 an AmigaOS program would reach; the guest below likewise)
$(BUILD)/zine.uelf: $(ZINECMD) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(ZINECMD) $(BUILD)/libz.uo $(LIBGCC) -o $@
ZBLOBOBJS := $(BUILD)/zb-blobs.o $(BUILD)/zb-blob.o $(BUILD)/zb-binput.o $(BUILD)/zb-bgad.o $(BUILD)/zb-blibs.o $(BUILD)/zb-blibload.o $(BUILD)/zb-bres.o $(BUILD)/zb-bkeys.o $(BUILD)/zb-bmore.o $(BUILD)/zb-bmath.o $(BUILD)/zb-bnext.o $(BUILD)/zb-btext.o $(BUILD)/zb-bfont.o $(BUILD)/zb-amifont.o $(BUILD)/zb-bfpu.o $(BUILD)/zb-btask.o $(BUILD)/zb-btrack.o $(BUILD)/zb-bcore.o $(BUILD)/zb-bmem.o $(BUILD)/zb-bdraw.o $(BUILD)/zb-butil.o $(BUILD)/zb-bargs.o $(BUILD)/zc-zpath.uo $(BUILD)/zc-hunk.uo $(BUILD)/zc-zvol.uo $(BUILD)/zc-zplan.uo
$(BUILD)/zb-blobs.o: user/zine/blobs.S user/zine/zcf.i user/zine/zlibx.i | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
# the blob writes low memory (the vectors at 0, ExecBase at 0x800): addresses near 0 are not null pointers to it
ZBFLAGS := -Os -fno-delete-null-pointer-checks --param=min-pagesize=0
# bargs.c (shared with the guest, D57 13.3) reaches the take-over session's fields directly; bdraw.c has no layers there (14.3)
$(BUILD)/zb-bargs.o $(BUILD)/zb-bdraw.o $(BUILD)/zb-bres.o $(BUILD)/zb-bkeys.o: ZBFLAGS += -DZINE_BLOB
$(BUILD)/zb-%.o: user/zine/%.c $(ZINEH) | $(BUILD)
	$(CC) $(UCFLAGS) $(ZBFLAGS) -c $< -o $@
# the math libraries on the FPU when there is one (16.13): the soft-float calls wrapped (bfpu.S)
ZBCOMMA := ,
ZBWRAP := $(patsubst %,-Wl$(ZBCOMMA)--wrap=__%,adddf3 subdf3 muldf3 divdf3 addsf3 subsf3 mulsf3 divsf3 floatsidf floatsisf extendsfdf2 truncdfsf2 fixdfsi fixsfsi)
$(BUILD)/zb-bfpu.o: user/zine/bfpu.S | $(BUILD)
	$(CC) $(ASFLAGS) -m68881 $< -o $@
# diskfont (16.13) checks fonts with the desktop's reader
$(BUILD)/zb-amifont.o: display/server/amifont.c display/server/amifont.h | $(BUILD)
	$(CC) $(UCFLAGS) $(ZBFLAGS) -c $< -o $@
$(BUILD)/zb-bfont.o: display/server/amifont.h
$(BUILD)/zine-blob.elf: $(ZBLOBOBJS) link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(ZBWRAP) $(ZBLOBOBJS) $(LIBGCC) -o $@
$(BUILD)/zine.blob: $(BUILD)/zine-blob.elf tools/mkzexe.py tools/mkzblob.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@.zx
	python3 tools/mkzblob.py $@.zx $@
# the CPU support packages (d29 16.14): Motorola's 68060 and 68040 packages (user/zine/msp, their licence there) with
# ZINE's call-outs, /lib/zine/sp060 and sp040, loaded by zine on a 68040/060 only
ZSP040SRC := $(filter-out user/zine/msp/040/skeleton.S,$(wildcard user/zine/msp/040/*.S))
ZSP040OBJS := $(BUILD)/zsp040.o $(ZSP040SRC:user/zine/msp/040/%.S=$(BUILD)/zsp040-%.o)
$(BUILD)/zsp060.o: user/zine/zsp060.S user/zine/msp/060/fpsp.sa user/zine/msp/060/isp.sa | $(BUILD)
	$(CC) -m68060 -x assembler-with-cpp -c -Iuser/zine $< -o $@
$(BUILD)/zsp040.o: user/zine/zsp040.S user/zine/msp/040/fpsp.h | $(BUILD)
	$(CC) -m68040 -x assembler-with-cpp -c -Iuser/zine $< -o $@
$(BUILD)/zsp040-%.o: user/zine/msp/040/%.S user/zine/msp/040/fpsp.h | $(BUILD)
	$(CC) -m68040 -x assembler-with-cpp -c -Iuser/zine/msp/040 $< -o $@
$(BUILD)/sp060 $(BUILD)/sp040: $(BUILD)/sp%: $(BUILD)/zsp%.elf tools/mkzexe.py
	tools/mkzexe.py $< $@
$(BUILD)/zsp060.elf: $(BUILD)/zsp060.o link/user.ld
	$(CC) -nostdlib $(ULDFLAGS) $< -o $@
$(BUILD)/zsp040.elf: $(ZSP040OBJS) link/user.ld
	$(CC) -nostdlib $(ULDFLAGS) $(ZSP040OBJS) -o $@
# ---- DESIGN D65 (docs/d65-native-rtg.md): the graphics cards' drivers, kernel code loaded on demand from
# /lib/card/NAME.card (a ZEXE image with the ZCRD header, tools/mkcarddrv.py): card/start.S made per driver, card/con.c
# (the consoles on a card) and the card's own file; the VideoCore's links D63's hvslist.c ----
CARDS := picasso2 vc4
CARDFILES := $(CARDS:%=$(BUILD)/%.card)
CARDH := kernel/card.h kernel/cardproto.h kernel/kernel.h kernel/hwinfo.h card/con.h
CARDCFLAGS := $(CFLAGS) -O2 -fno-delete-null-pointer-checks
$(BUILD)/card-%.o: card/%.c $(CARDH) display/server/hvslist.h | $(BUILD)
	$(CC) $(CARDCFLAGS) -c $< -o $@
$(BUILD)/card-hvslist.o: display/server/hvslist.c display/server/hvslist.h kernel/hwinfo.h | $(BUILD)
	$(CC) $(CARDCFLAGS) -Os -c $< -o $@
$(BUILD)/card-start-picasso2.o: card/start.S | $(BUILD)
	$(CC) $(ASFLAGS) -DCARD_FLAGS=0 -DCARD_M0=2167 -DCARD_P0=12 '-DCARD_NAME="picasso2"' $< -o $@
$(BUILD)/card-start-vc4.o: card/start.S | $(BUILD)
	$(CC) $(ASFLAGS) -DCARD_FLAGS=1 -DCARD_M0=0 -DCARD_P0=0 '-DCARD_NAME="vc4"' $< -o $@
$(BUILD)/picasso2.cardelf: $(BUILD)/card-start-picasso2.o $(BUILD)/card-cirrus.o $(BUILD)/card-con.o link/user.ld
	$(CC) $(CFLAGS) $(ULDFLAGS) $(filter %.o,$^) $(LIBGCC) -o $@
$(BUILD)/vc4.cardelf: $(BUILD)/card-start-vc4.o $(BUILD)/card-vc4.o $(BUILD)/card-con.o $(BUILD)/card-hvslist.o link/user.ld
	$(CC) $(CFLAGS) $(ULDFLAGS) $(filter %.o,$^) $(LIBGCC) -o $@
$(BUILD)/%.card: $(BUILD)/%.cardelf tools/mkzexe.py tools/mkcarddrv.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@.zx
	python3 tools/mkcarddrv.py $@.zx $@ $<
# the trace build (tests only, /tests/zine/trace.blob): every library call named on the serial port
ZTBLOBOBJS := $(BUILD)/zt-blobs.o $(BUILD)/zb-blob.o $(BUILD)/zb-binput.o $(BUILD)/zb-bgad.o $(BUILD)/zb-blibs.o $(BUILD)/zb-blibload.o $(BUILD)/zb-bres.o $(BUILD)/zb-bkeys.o $(BUILD)/zb-bmore.o $(BUILD)/zb-bmath.o $(BUILD)/zb-bnext.o $(BUILD)/zb-btext.o $(BUILD)/zb-bfont.o $(BUILD)/zb-amifont.o $(BUILD)/zb-bfpu.o $(BUILD)/zb-btask.o $(BUILD)/zb-btrack.o $(BUILD)/zb-bcore.o $(BUILD)/zb-bmem.o $(BUILD)/zb-bdraw.o $(BUILD)/zb-butil.o $(BUILD)/zb-bargs.o $(BUILD)/zc-zpath.uo $(BUILD)/zc-hunk.uo $(BUILD)/zc-zvol.uo $(BUILD)/zc-zplan.uo
$(BUILD)/zt-blobs.o: user/zine/blobs.S user/zine/zcf.i user/zine/zlibx.i | $(BUILD)
	$(CC) $(ASFLAGS) -DZINE_TRACE $< -o $@
$(BUILD)/zine-trace.elf: $(ZTBLOBOBJS) link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(ZBWRAP) $(ZTBLOBOBJS) $(LIBGCC) -o $@
$(BUILD)/zine-trace.blob: $(BUILD)/zine-trace.elf tools/mkzexe.py tools/mkzblob.py
	tools/mkzexe.py $< $@.zx
	python3 tools/mkzblob.py $@.zx $@
ZINETESTS := zexit zarg zhello ztake zcrash zwb zbadcall zalloc zscreen zmmu zfpu zfpux zcon zcache zovl zpkt zlibs zwrite zcase zexec zpart zcrunch zsuper zcalls znext zview zintsrv zrow ztask zdetach zsound zinput zpoke zstop
# the null blob (step 2's tests): the pause and the resume with nothing in between (user/zine/nullblob.S)
$(BUILD)/zb-nullblob.o: user/zine/nullblob.S | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/zine-null.elf: $(BUILD)/zb-nullblob.o link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/zb-nullblob.o -o $@
$(BUILD)/zine-null.blob: $(BUILD)/zine-null.elf tools/mkzexe.py tools/mkzblob.py
	tools/mkzexe.py $< $@.zx
	python3 tools/mkzblob.py $@.zx $@
$(BUILD)/zinetests/%: tools/tests/zine/%.S tools/tests/zine/zt.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) -Itools/tests/zine $< -o $(BUILD)/zinetests/$*.o
	python3 tools/mkhunktest.py $(BUILD)/zinetests/$*.o $@
$(BUILD)/zinetests/zwb: tools/tests/zine/zwb.S tools/tests/zine/zt.i tools/mkhunktest.py | $(BUILD)	# (its jsr is relocated)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) -Itools/tests/zine $< -o $(BUILD)/zinetests/zwb.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/zwb.o $@
# zovl, the overlaid one (d29 16.6): a root and two overlay nodes, laid out by tools/mkovltest.py
$(BUILD)/zinetests/zovl: tools/tests/zine/zovl.S tools/tests/zine/zt.i tools/mkovltest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) -Itools/tests/zine $< -o $(BUILD)/zinetests/zovl.o
	python3 tools/mkovltest.py $(BUILD)/zinetests/zovl.o $@
# zlibs carries zt.library (ztlib.S, with HUNK_RELOC32: mkhunktest.py -r) and writes it to RAM: (d29 16.8)
$(BUILD)/zinetests/zcrunch: tools/tests/zine/zpkt.S tools/tests/zine/zt.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) -DCRUNCH -Itools/tests/zine $< -o $(BUILD)/zinetests/zcrunch.o
	python3 tools/mkhunktest.py -c $(BUILD)/zinetests/zcrunch.o $@
# the big one (16.12): its file and hunks do not fit together on the test machine; /tests/zinebig with its data files
$(BUILD)/zinetests/big/zbig: tools/tests/zine/zbig.S tools/tests/zine/zt.i tools/mkbigtest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests/big
	$(CC) $(ASFLAGS) -Itools/tests/zine $< -o $(BUILD)/zinetests/zbig.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkbigtest.py $(BUILD)/zinetests/zbig.o $(BUILD)/zinetests/big
$(BUILD)/zinetests/ztlib.hunk: tools/tests/zine/ztlib.S tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) $< -o $(BUILD)/zinetests/ztlib.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/ztlib.o $@
$(BUILD)/zinetests/zlibs: tools/tests/zine/zlibs.S tools/tests/zine/zt.i tools/mkhunktest.py $(BUILD)/zinetests/ztlib.hunk | $(BUILD)
	$(CC) $(ASFLAGS) -Itools/tests/zine -Wa,-I$(BUILD)/zinetests $< -o $(BUILD)/zinetests/zlibs.o
	python3 tools/mkhunktest.py $(BUILD)/zinetests/zlibs.o $@
# ---- ZINE's guest mode (DESIGN D57, docs/d57-zine-guest.md 12): /lib/zine/guest, an ordinary user program (ZEXE,
# libz, libdisplay) holding the shared parts of the blob (bcore, bmem, bdraw: built again here), the hunk loader and the
# LVO names; the test programs g* (tools/tests/zine/g*.S) in /tests/zine ----
GUESTOBJS := $(BUILD)/gq-guest.uo $(BUILD)/gq-gexec.uo $(BUILD)/gq-gdos.uo $(BUILD)/gq-dkset.uo $(BUILD)/gq-gcmd.uo $(BUILD)/gq-zpath.uo $(BUILD)/gq-gintui.uo $(BUILD)/gq-gdraw.uo $(BUILD)/gq-gimage.uo $(BUILD)/gq-gstub.o \
             $(BUILD)/gq-ggad.uo $(BUILD)/gq-ggt.uo $(BUILD)/gq-gmenu.uo $(BUILD)/gq-greq.uo $(BUILD)/gq-gtimer.uo $(BUILD)/gq-ginput.uo $(BUILD)/gq-gblit.uo $(BUILD)/gq-g060.uo $(BUILD)/gq-gres.uo $(BUILD)/gq-gaudio.uo \
             $(BUILD)/gq-glayer.uo $(BUILD)/gq-garea.uo $(BUILD)/gq-gmore.uo $(BUILD)/gq-gdosm.uo $(BUILD)/gq-ginst.uo $(BUILD)/gq-gnotify.uo $(BUILD)/gq-gmores.o $(BUILD)/gq-gscreen.uo $(BUILD)/keys.no $(BUILD)/cfgfile.uo $(BUILD)/gq-bres.uo $(BUILD)/gq-bkeys.uo $(BUILD)/gq-gutil.uo $(BUILD)/gq-gname.uo $(BUILD)/gq-g47.uo \
             $(BUILD)/gq-bcore.uo $(BUILD)/gq-bmem.uo $(BUILD)/gq-bdraw.uo $(BUILD)/gq-butil.uo $(BUILD)/gq-bargs.uo \
             $(BUILD)/gq-zprefix.uo $(BUILD)/gq-bmath.uo $(BUILD)/zb-bfpu.o $(BUILD)/zc-hunk.uo $(BUILD)/zc-lvo.uo $(BUILD)/zc-lvo40.uo
# small, but for exec's tasks, messages, lists and memory, which programs call all the time (D57 23.40)
GQOPT := -Os
$(BUILD)/gq-gexec.uo $(BUILD)/gq-bmem.uo $(BUILD)/gq-bcore.uo: GQOPT := -O2
$(BUILD)/gq-%.uo: user/zine/%.c user/zine/guest.h user/zine/bshare.h user/zine/bblit.h $(ZINEH) user/libz.h user/usys.h display/display.h display/proto.h | $(BUILD)
	$(CC) $(UCFLAGS) $(GQOPT) -c $< -o $@
$(BUILD)/gq-gstub.o: user/zine/gstub.S user/zine/zcf.i user/zine/zlibx.i | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/gq-gmores.o: user/zine/gmore.S user/zine/zcf.i user/zine/zhook.i | $(BUILD)
	$(CC) $(ASFLAGS) $< -o $@
$(BUILD)/guest.uelf: $(GUESTOBJS) $(BUILD)/sndlib.uo $(BUILD)/libdisplay.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(ZBWRAP) $(BUILD)/crt0.o $(GUESTOBJS) $(BUILD)/sndlib.uo $(BUILD)/libdisplay.no $(BUILD)/libz.uo $(LIBGCC) -o $@
$(BUILD)/guest.zx: $(BUILD)/guest.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split $< $@ $(STACK_DEFAULT)
# the prefix tool (15.3): /lib/zine/prefix, run by zine install/uninstall/list as the user
$(BUILD)/zprefix.uelf: $(BUILD)/gq-prefix.uo $(BUILD)/gq-disks.uo $(BUILD)/gq-dkset.uo $(BUILD)/gq-dkname.uo $(BUILD)/gq-adf.uo $(BUILD)/gq-zprefix.uo $(BUILD)/cfgfile.uo $(BUILD)/zx-amicat.no $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/gq-prefix.uo $(BUILD)/gq-disks.uo $(BUILD)/gq-dkset.uo $(BUILD)/gq-dkname.uo $(BUILD)/gq-adf.uo $(BUILD)/gq-zprefix.uo $(BUILD)/cfgfile.uo $(BUILD)/zx-amicat.no $(BUILD)/libz.uo $(LIBGCC) -o $@
# (a set of disk images, d138: Ahiru's reader of AmigaDOS disks)
$(BUILD)/gq-adf.uo: ports/ahiru/upstream/core/adf.c ports/ahiru/upstream/core/adf.h ports/ahiru/upstream/core/arc.h | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Os -c $< -o $@
$(BUILD)/gq-disks.uo $(BUILD)/gq-dkset.uo $(BUILD)/gq-dksave.uo: $(BUILD)/gq-%.uo: user/zine/%.c user/zine/disks.h user/zine/zvol.h ports/ahiru/upstream/core/adf.h ports/ahiru/upstream/core/arc.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) $(ARC_FLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/gq-dkname.uo $(BUILD)/gq-prefix.uo: user/zine/dkname.h
$(BUILD)/zprefix.zx: $(BUILD)/zprefix.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(STACK_DEFAULT)
$(BUILD)/zenix.hdf $(BUILD)/root-card.img $(BUILD)/pkg/list: $(BUILD)/zprefix.zx $(BUILD)/zneed.zx
# the window that asks for a missing library or font (d57 24): /lib/zine/need, one of the kit's programs, run by the guest runtime
$(BUILD)/zx-need.no: user/zine/need.c display/ztools/zrun.h display/zt/zt.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -Os -c $< -o $@
$(BUILD)/zneed.uelf: $(BUILD)/zx-need.no $(BUILD)/zx-zrun.no $(ZLDEPS)
	$(ZLLINK)
# the runtime's own Amiga libraries, loaded on demand (14.4): /lib/zine/libs/NAME.library, each one code hunk built from
# freestanding C (only exec and dos through their bases), its start and vectors (user/zine/libs/NAME.S, zlib.i)
GUESTLIBS := icon locale asl diskfont boopsi commodities iffparse workbench rexxsyslib datatypes zcon zscreen zgels cybergraphics tlayers tintui lowlevel bsdsocket
ZLCF := -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall
$(BUILD)/zlibs/iffparse.library: ZLOWN := -ffixed-a4    # its hooks find the caller's A4, as AmigaOS's leaves it (d57 28)
$(BUILD)/zlibs/%.library: user/zine/libs/%.c user/zine/libs/%.S user/zine/bprop.h user/zine/bframe.h user/zine/bscroll.h user/zine/libs/zlib.h user/zine/libs/zlib.i user/zine/libs/zlibc.c user/zine/libs/libs.ld user/zine/zcf.i display/penmap.h tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) $(ZLOWN) -c $< -o $(BUILD)/zlibs/$*-c.o $(DEPTO) $(BUILD)/zlibs/$*-c.o.dep
	$(CC) $(ZLCF) -c user/zine/libs/zlibc.c -o $(BUILD)/zlibs/$*-lc.o $(DEPTO) $(BUILD)/zlibs/$*-lc.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/$*-c.o
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/$*.S -o $(BUILD)/zlibs/$*-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/zlibs/$*-s.o $(BUILD)/zlibs/$*-c.o $(BUILD)/zlibs/$*-lc.o -o $(BUILD)/zlibs/$*.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/$*.o $@
# layers for the whole-machine mode (d29 16.25): the window mode's drawing files built once more, what is not called left out
TLSRC := bdraw butil glayer garea gdraw gimage gmore gutil g47
TLOBJS := $(TLSRC:%=$(BUILD)/zlibs/tl-%.o) $(BUILD)/zlibs/tl-tlayers.o $(BUILD)/zlibs/tl-zlibc.o $(BUILD)/zlibs/tl-zgels.o
TLHDRS := user/zine/zhook.i user/zine/libs/zlib.h $(ZINEH) user/libz.h user/usys.h user/zine/libs/zlib.i user/zine/zcf.i
define TLOBJ
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -DZINE_NOCX -ffunction-sections -fdata-sections -c $< -o $@
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
endef
$(TLSRC:%=$(BUILD)/zlibs/tl-%.o): $(BUILD)/zlibs/tl-%.o: user/zine/%.c $(TLHDRS) | $(BUILD)
	$(TLOBJ)
$(BUILD)/zlibs/tl-tlayers.o $(BUILD)/zlibs/tl-zlibc.o $(BUILD)/zlibs/tl-zgels.o: $(BUILD)/zlibs/tl-%.o: user/zine/libs/%.c $(TLHDRS) | $(BUILD)
	$(TLOBJ)
$(BUILD)/zlibs/tlayers.library: $(TLOBJS) user/zine/libs/tlayers.S user/zine/libs/libs.ld $(TLHDRS) tools/mkhunktest.py | $(BUILD)
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/tlayers.S -o $(BUILD)/zlibs/tl-s.o
	$(TOOLPREFIX)ld -r -S --gc-sections -e _start -u tl_table -T user/zine/libs/libs.ld $(BUILD)/zlibs/tl-s.o $(TLOBJS) $(LIBGCC) -o $(BUILD)/zlibs/tlayers.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/tlayers.o $@
# questions, windows and gadgets for the whole-machine mode (d29 16.73): the window mode's ggad.c and gimage.c once more, as above
TTOBJS := $(BUILD)/zlibs/tt-tintui.o $(BUILD)/zlibs/tt-twin.o $(BUILD)/zlibs/tt-zlibc.o $(BUILD)/zlibs/tt-ggad.o $(BUILD)/zlibs/tt-gimage.o
TTHDRS := $(TLHDRS) user/zine/libs/tintui.h
define TTOBJ
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -DZINE_NOCX -DZINE_TINTUI -ffunction-sections -fdata-sections -c $< -o $@
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $@
endef
$(BUILD)/zlibs/tt-ggad.o $(BUILD)/zlibs/tt-gimage.o: $(BUILD)/zlibs/tt-%.o: user/zine/%.c $(TTHDRS) | $(BUILD)
	$(TTOBJ)
$(BUILD)/zlibs/tt-tintui.o $(BUILD)/zlibs/tt-twin.o $(BUILD)/zlibs/tt-zlibc.o: $(BUILD)/zlibs/tt-%.o: user/zine/libs/%.c $(TTHDRS) | $(BUILD)
	$(TTOBJ)
$(BUILD)/zlibs/tintui.library: $(TTOBJS) user/zine/libs/tintui.S user/zine/libs/libs.ld $(TTHDRS) tools/mkhunktest.py | $(BUILD)
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/tintui.S -o $(BUILD)/zlibs/tt-s.o
	$(TOOLPREFIX)ld -r -S --gc-sections -e _start -u tz_table -T user/zine/libs/libs.ld $(BUILD)/zlibs/tt-s.o $(TTOBJS) $(LIBGCC) -o $(BUILD)/zlibs/tintui.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/tintui.o $@
# the runtime's devices from files (17.6: clipboard.device), built as the libraries are
GUESTDEVS := clipboard console gameport
$(BUILD)/zlibs/%.device: user/zine/libs/%.c user/zine/libs/%.S user/zine/libs/zlib.h user/zine/libs/zlib.i user/zine/libs/zlibc.c user/zine/libs/libs.ld user/zine/zcf.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -c $< -o $(BUILD)/zlibs/$*-c.o $(DEPTO) $(BUILD)/zlibs/$*-c.o.dep
	$(CC) $(ZLCF) -c user/zine/libs/zlibc.c -o $(BUILD)/zlibs/$*-lc.o $(DEPTO) $(BUILD)/zlibs/$*-lc.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/$*-c.o
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/$*.S -o $(BUILD)/zlibs/$*-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/zlibs/$*-s.o $(BUILD)/zlibs/$*-c.o $(BUILD)/zlibs/$*-lc.o -o $(BUILD)/zlibs/$*.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/$*.o $@
$(BUILD)/zenix.hdf $(BUILD)/root-card.img $(BUILD)/pkg/list: $(GUESTDEVS:%=$(BUILD)/zlibs/%.device)
# DESIGN D141 (docs/d141-ahi.md): ahi.device's driver for audio.device, and the file with its modes
$(BUILD)/zlibs/zenix.audio: user/zine/libs/zenixaudio.c user/zine/libs/zenixaudio.S user/zine/libs/zlib.h user/zine/libs/zlib.i user/zine/libs/zlibc.c user/zine/libs/libs.ld user/zine/zcf.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -Wextra -c $< -o $(BUILD)/zlibs/zenixaudio-c.o $(DEPTO) $(BUILD)/zlibs/zenixaudio-c.o.dep
	$(CC) $(ZLCF) -c user/zine/libs/zlibc.c -o $(BUILD)/zlibs/zenixaudio-lc.o $(DEPTO) $(BUILD)/zlibs/zenixaudio-lc.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/zenixaudio-c.o
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/zenixaudio.S -o $(BUILD)/zlibs/zenixaudio-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/zlibs/zenixaudio-s.o $(BUILD)/zlibs/zenixaudio-c.o $(BUILD)/zlibs/zenixaudio-lc.o -o $(BUILD)/zlibs/zenixaudio.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/zenixaudio.o $@
$(BUILD)/zlibs/ZENIX: tools/mkahimode.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	python3 tools/mkahimode.py $@
$(BUILD)/pkg/list: tools/ahi-build.sh
# D140: ScummVM, an optional package (tools/scummvm-build.sh: fetched, patched and built outside the tree)
$(BUILD)/pkg/list: tools/scummvm-build.sh ports/scummvm/scummvm.diff ports/scummvm/opltables.c ports/scummvm/scummvm.app $(wildcard ports/scummvm/zenix/*) $(BUILD)/libc.a $(BUILD)/crt0.o
$(BUILD)/zenix.hdf $(BUILD)/root-card.img $(BUILD)/pkg/list: $(BUILD)/zlibs/zenix.audio $(BUILD)/zlibs/ZENIX
# diskfont (15.5): take-over's bfont.c built with ZFONT_LIB (its files through dos) and the desktop's font reader
$(BUILD)/zlibs/diskfont.library: user/zine/libs/diskfont.c user/zine/libs/dfhook.h user/zine/bfont.c display/server/amifont.c display/server/amifont.h user/zine/libs/diskfont.S user/zine/libs/zlib.h user/zine/libs/zlib.i user/zine/libs/zlibc.c user/zine/libs/libs.ld user/zine/zcf.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -c user/zine/libs/diskfont.c -o $(BUILD)/zlibs/diskfont-c.o $(DEPTO) $(BUILD)/zlibs/diskfont-c.o.dep
	$(CC) $(ZLCF) -DZFONT_LIB -Iuser/zine -c user/zine/bfont.c -o $(BUILD)/zlibs/diskfont-b.o $(DEPTO) $(BUILD)/zlibs/diskfont-b.o.dep
	$(CC) $(ZLCF) -c display/server/amifont.c -o $(BUILD)/zlibs/diskfont-a.o $(DEPTO) $(BUILD)/zlibs/diskfont-a.o.dep
	$(CC) $(ZLCF) -c user/zine/libs/zlibc.c -o $(BUILD)/zlibs/diskfont-lc.o $(DEPTO) $(BUILD)/zlibs/diskfont-lc.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/diskfont-c.o
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/diskfont-b.o
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/diskfont-a.o
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/diskfont.S -o $(BUILD)/zlibs/diskfont-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/zlibs/diskfont-s.o $(BUILD)/zlibs/diskfont-c.o $(BUILD)/zlibs/diskfont-b.o $(BUILD)/zlibs/diskfont-a.o $(BUILD)/zlibs/diskfont-lc.o -o $(BUILD)/zlibs/diskfont.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/diskfont.o $@
# /lib/zine/diskstart (docs/d138-adf.md 8.4): the AmigaOS program that starts a set of disks
$(BUILD)/diskstart: user/zine/diskstart.c user/zine/diskstart.S user/zine/libs/libs.ld tools/mkhunktest.py | $(BUILD)
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -Wextra -c user/zine/diskstart.c -o $(BUILD)/diskstart-c.o $(DEPTO) $(BUILD)/diskstart-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/diskstart-c.o
	$(CC) $(ASFLAGS) user/zine/diskstart.S -o $(BUILD)/diskstart-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/diskstart-s.o $(BUILD)/diskstart-c.o -o $(BUILD)/diskstart.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/diskstart.o $@
$(BUILD)/zenix.hdf $(BUILD)/root-card.img $(BUILD)/pkg/list: $(BUILD)/diskstart
# icon (23.11): the file manager's reader of colour pictures, with the inflater
$(BUILD)/zlibs/icon.library: user/zine/libs/icon.c display/zfiles/amicon.c display/zfiles/amicon.h user/miniz/miniz_tinfl.c user/zine/libs/icon.S user/zine/libs/zlib.h user/zine/libs/zlib.i user/zine/libs/zlibc.c user/zine/libs/libs.ld user/zine/zcf.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zlibs
	$(CC) $(ZLCF) -Idisplay/zfiles -c user/zine/libs/icon.c -o $(BUILD)/zlibs/icon-c.o $(DEPTO) $(BUILD)/zlibs/icon-c.o.dep
	$(CC) $(ZLCF) $(MINIZ_CFLAGS) -c display/zfiles/amicon.c -o $(BUILD)/zlibs/icon-a.o $(DEPTO) $(BUILD)/zlibs/icon-a.o.dep
	$(CC) $(ZLCF) $(MINIZ_CFLAGS) -DMINIZ_NO_MALLOC -c user/miniz/miniz_tinfl.c -o $(BUILD)/zlibs/icon-t.o $(DEPTO) $(BUILD)/zlibs/icon-t.o.dep
	$(CC) $(ZLCF) -c user/zine/libs/zlibc.c -o $(BUILD)/zlibs/icon-lc.o $(DEPTO) $(BUILD)/zlibs/icon-lc.o.dep
	for o in c a t; do TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zlibs/icon-$$o.o || exit 1; done
	$(CC) $(ASFLAGS) -Iuser/zine/libs user/zine/libs/icon.S -o $(BUILD)/zlibs/icon-s.o
	$(TOOLPREFIX)ld -r -T user/zine/libs/libs.ld $(BUILD)/zlibs/icon-s.o $(BUILD)/zlibs/icon-c.o $(BUILD)/zlibs/icon-a.o $(BUILD)/zlibs/icon-t.o $(BUILD)/zlibs/icon-lc.o -o $(BUILD)/zlibs/icon.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zlibs/icon.o $@
$(BUILD)/zenix.hdf $(BUILD)/root-card.img $(BUILD)/pkg/list: $(GUESTLIBS:%=$(BUILD)/zlibs/%.library)
GUESTTESTS := gregs gcgx gsock ghello gwin gblit gint ggels gpoke gpeek gfpu gmiss glof gneed gfall gdet ggad ggfx gcalls gasl gboopsi gfakemui gmui38 gcon gcdev gscreen gdbuf gsmore gplay gaud gahid gexe gopen gold13
$(BUILD)/zinetests/gold13: tools/tests/zine/ztlib.S
# ggad (13.8) in C: its sections joined into one (ggad.ld), then the same hunk writer
$(BUILD)/zinetests/ggad: tools/tests/zine/ggad.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/ggad.c -o $(BUILD)/zinetests/ggad-c.o $(DEPTO) $(BUILD)/zinetests/ggad-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/ggad-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/ggad-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/ggad-s.o $(BUILD)/zinetests/ggad-c.o -o $(BUILD)/zinetests/ggad.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/ggad.o $@
# ggfx (14.8) in C, built as ggad is (its start and lcall from ggadc.S)
$(BUILD)/zinetests/ggfx: tools/tests/zine/ggfx.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/ggfx.c -o $(BUILD)/zinetests/ggfx-c.o $(DEPTO) $(BUILD)/zinetests/ggfx-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/ggfx-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/ggfx-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/ggfx-s.o $(BUILD)/zinetests/ggfx-c.o -o $(BUILD)/zinetests/ggfx.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/ggfx.o $@
# gregs (29.5) in C, built as ggfx is, its call that gives all four registers back in gregsc.S
$(BUILD)/zinetests/gregs: tools/tests/zine/gregs.c tools/tests/zine/gregsc.S tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gregs.c -o $(BUILD)/zinetests/gregs-c.o $(DEPTO) $(BUILD)/zinetests/gregs-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gregs-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gregs-s.o
	$(CC) $(ASFLAGS) tools/tests/zine/gregsc.S -o $(BUILD)/zinetests/gregs-r.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gregs-s.o $(BUILD)/zinetests/gregs-c.o $(BUILD)/zinetests/gregs-r.o -o $(BUILD)/zinetests/gregs.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gregs.o $@
# gcalls (22.7) in C, built as ggfx is
$(BUILD)/zinetests/gcalls: tools/tests/zine/gcalls.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gcalls.c -o $(BUILD)/zinetests/gcalls-c.o $(DEPTO) $(BUILD)/zinetests/gcalls-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gcalls-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gcalls-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gcalls-s.o $(BUILD)/zinetests/gcalls-c.o -o $(BUILD)/zinetests/gcalls.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gcalls.o $@
# zdisks (d138 8.11) in C, built as ggfx is: put on a test's first disk
$(BUILD)/zinetests/zdisks: tools/tests/zine/zdisks.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/zdisks.c -o $(BUILD)/zinetests/zdisks-c.o $(DEPTO) $(BUILD)/zinetests/zdisks-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/zdisks-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/zdisks-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/zdisks-s.o $(BUILD)/zinetests/zdisks-c.o -o $(BUILD)/zinetests/zdisks.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/zdisks.o $@
# zboot (d138 9.8): a boot block and what it loads, the first sectors of a test disk that starts itself
$(BUILD)/zinetests/zboot: tools/tests/zine/zboot.c tools/tests/zine/zboot.S tools/tests/zine/zboot.ld tools/tests/zine/ggadc.S | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/zboot.c -o $(BUILD)/zinetests/zboot-c.o $(DEPTO) $(BUILD)/zinetests/zboot-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/zboot-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/zboot-g.o
	$(CC) $(ASFLAGS) tools/tests/zine/zboot.S -o $(BUILD)/zinetests/zboot-s.o
	$(TOOLPREFIX)ld --no-warn-rwx-segments -T tools/tests/zine/zboot.ld $(BUILD)/zinetests/zboot-s.o $(BUILD)/zinetests/zboot-g.o $(BUILD)/zinetests/zboot-c.o -o $(BUILD)/zinetests/zboot.elf
	$(TOOLPREFIX)objcopy -O binary $(BUILD)/zinetests/zboot.elf $@
# gsock (25) in C, built as ggfx is
$(BUILD)/zinetests/gsock: tools/tests/zine/gsock.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gsock.c -o $(BUILD)/zinetests/gsock-c.o $(DEPTO) $(BUILD)/zinetests/gsock-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gsock-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gsock-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gsock-s.o $(BUILD)/zinetests/gsock-c.o -o $(BUILD)/zinetests/gsock.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gsock.o $@
# gblit (23.21) in C, built as ggfx is
$(BUILD)/zinetests/gblit: tools/tests/zine/gblit.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gblit.c -o $(BUILD)/zinetests/gblit-c.o $(DEPTO) $(BUILD)/zinetests/gblit-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gblit-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gblit-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gblit-s.o $(BUILD)/zinetests/gblit-c.o -o $(BUILD)/zinetests/gblit.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gblit.o $@
# gint (29.16) in C, built as ggfx is; its instructions in gintc.S (64-bit multiplies and divides on purpose)
$(BUILD)/zinetests/gint: tools/tests/zine/gint.c tools/tests/zine/gintc.S tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gint.c -o $(BUILD)/zinetests/gint-c.o $(DEPTO) $(BUILD)/zinetests/gint-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gint-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gint-s.o
	$(CC) $(ASFLAGS) tools/tests/zine/gintc.S -o $(BUILD)/zinetests/gint-i.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gint-s.o $(BUILD)/zinetests/gint-c.o $(BUILD)/zinetests/gint-i.o -o $(BUILD)/zinetests/gint.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gint.o $@
# ggels (23.24) in C, built as ggfx is
$(BUILD)/zinetests/ggels: tools/tests/zine/ggels.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/ggels.c -o $(BUILD)/zinetests/ggels-c.o $(DEPTO) $(BUILD)/zinetests/ggels-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/ggels-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/ggels-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/ggels-s.o $(BUILD)/zinetests/ggels-c.o -o $(BUILD)/zinetests/ggels.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/ggels.o $@
# gcdev (22.9) in C, built as ggfx is
$(BUILD)/zinetests/gcdev: tools/tests/zine/gcdev.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gcdev.c -o $(BUILD)/zinetests/gcdev-c.o $(DEPTO) $(BUILD)/zinetests/gcdev-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gcdev-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gcdev-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gcdev-s.o $(BUILD)/zinetests/gcdev-c.o -o $(BUILD)/zinetests/gcdev.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gcdev.o $@
$(BUILD)/zinetests/gasl: tools/tests/zine/gasl.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gasl.c -o $(BUILD)/zinetests/gasl-c.o $(DEPTO) $(BUILD)/zinetests/gasl-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gasl-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gasl-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gasl-s.o $(BUILD)/zinetests/gasl-c.o -o $(BUILD)/zinetests/gasl.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gasl.o $@
# gcon (19.6): console windows, in C, built as gasl is
$(BUILD)/zinetests/gcon: tools/tests/zine/gcon.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gcon.c -o $(BUILD)/zinetests/gcon-c.o $(DEPTO) $(BUILD)/zinetests/gcon-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gcon-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gcon-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gcon-s.o $(BUILD)/zinetests/gcon-c.o -o $(BUILD)/zinetests/gcon.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gcon.o $@
# gscreen (20.9): custom screens, in C, built as gcon is
$(BUILD)/zinetests/gscreen: tools/tests/zine/gscreen.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gscreen.c -o $(BUILD)/zinetests/gscreen-c.o $(DEPTO) $(BUILD)/zinetests/gscreen-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gscreen-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gscreen-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gscreen-s.o $(BUILD)/zinetests/gscreen-c.o -o $(BUILD)/zinetests/gscreen.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gscreen.o $@
# gcgx (D137), gdbuf (21.1), gsmore (21.2-21.5) gplay (22) and gaud (23.27): built as gscreen is
$(BUILD)/zinetests/gcgx $(BUILD)/zinetests/gdbuf $(BUILD)/zinetests/gsmore $(BUILD)/zinetests/gplay $(BUILD)/zinetests/gaud $(BUILD)/zinetests/gahid $(BUILD)/zinetests/gexe $(BUILD)/zinetests/gopen: $(BUILD)/zinetests/%: tools/tests/zine/%.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/$*.c -o $(BUILD)/zinetests/$*-c.o $(DEPTO) $(BUILD)/zinetests/$*-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/$*-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/$*-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/$*-s.o $(BUILD)/zinetests/$*-c.o -o $(BUILD)/zinetests/$*.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/$*.o $@
# gmui38 (17.10) in C, built as gboopsi is
$(BUILD)/zinetests/gmui38: tools/tests/zine/gmui38.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gmui38.c -o $(BUILD)/zinetests/gmui38-c.o $(DEPTO) $(BUILD)/zinetests/gmui38-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gmui38-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gmui38-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gmui38-s.o $(BUILD)/zinetests/gmui38-c.o -o $(BUILD)/zinetests/gmui38.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gmui38.o $@
# gboopsi (16.10) in C, built as ggfx is
$(BUILD)/zinetests/gboopsi: tools/tests/zine/gboopsi.c tools/tests/zine/ggadc.S tools/tests/zine/ggad.ld tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) -m68020-60 -Os -ffreestanding -fno-builtin -fno-common -fno-pic -Wall -c tools/tests/zine/gboopsi.c -o $(BUILD)/zinetests/gboopsi-c.o $(DEPTO) $(BUILD)/zinetests/gboopsi-c.o.dep
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/zinetests/gboopsi-c.o
	$(CC) $(ASFLAGS) tools/tests/zine/ggadc.S -o $(BUILD)/zinetests/gboopsi-s.o
	$(TOOLPREFIX)ld -r -T tools/tests/zine/ggad.ld $(BUILD)/zinetests/gboopsi-s.o $(BUILD)/zinetests/gboopsi-c.o -o $(BUILD)/zinetests/gboopsi.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py -r $(BUILD)/zinetests/gboopsi.o $@
$(BUILD)/zinetests/g%: tools/tests/zine/g%.S tools/tests/zine/gt.i tools/mkhunktest.py | $(BUILD)
	@mkdir -p $(BUILD)/zinetests
	$(CC) $(ASFLAGS) -m68881 -Itools/tests/zine $< -o $(BUILD)/zinetests/g$*.o
	TOOLPREFIX=$(TOOLPREFIX) python3 tools/mkhunktest.py $(if $(filter hello,$*),-e) -r $(BUILD)/zinetests/g$*.o $@
$(BUILD)/zenix.hdf $(BUILD)/root-card.img: $(BUILD)/guest.zx $(GUESTTESTS:%=$(BUILD)/zinetests/%)
zine-tests: $(ZINETESTS:%=$(BUILD)/zinetests/%)
$(BUILD)/zenix.hdf $(BUILD)/root-card.img: $(BUILD)/zine.blob $(BUILD)/sp060 $(BUILD)/sp040 $(BUILD)/zine-null.blob $(BUILD)/zine-trace.blob $(ZINETESTS:%=$(BUILD)/zinetests/%) $(BUILD)/zinetests/big/zbig

# ---- programs with shared code (DESIGN D13, ZEX2: docs/d13-shared-code.md): one copy of the code for every process
# running it. Every object is compiled with -msep-data through tools/purecc.sh (the 16-bit table offsets) - libz and
# crt0 too, so a pure program has its own builds of them (.po) - and linked with link/pure.ld. NAME.pzx is the
# program; nothing in `all` uses one yet. ----
PULDFLAGS := -nostartfiles -T link/pure.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections
$(BUILD)/crt0-pure.o: user/crt0.S | $(BUILD)
	$(CC) $(ASFLAGS) -DZEX2 $< -o $@
$(BUILD)/%.po: user/%.c user/libz.h user/usys.h tools/purecc.sh | $(BUILD)
	tools/purecc.sh $(CC) $(UCFLAGS) -c $< -o $@
$(BUILD)/sh.po $(BUILD)/sh.uo: kernel/shebang.h     # the shell explains a refused #! line as the kernel reads it (D53)
$(BUILD)/%.puelf: $(BUILD)/%.po $(BUILD)/crt0-pure.o $(BUILD)/libz.po link/pure.ld
	$(CC) $(UCFLAGS) $(PULDFLAGS) $(BUILD)/crt0-pure.o $< $(BUILD)/libz.po $(LIBGCC) -o $@
$(BUILD)/%.pzx: $(BUILD)/%.puelf tools/mkzexe.py tools/check-68020-60.sh Makefile
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py $< $@ $(or $(STACK_$*),$(STACK_DEFAULT))
# login also links the user and password parts (pure builds of them: pw.po, sha.po)
$(BUILD)/login.puelf: $(BUILD)/login.po $(BUILD)/pw.po $(BUILD)/sha.po $(BUILD)/sha256.po $(BUILD)/zkr.po $(BUILD)/crt0-pure.o $(BUILD)/libz.po link/pure.ld
	$(CC) $(UCFLAGS) $(PULDFLAGS) $(BUILD)/crt0-pure.o $(BUILD)/login.po $(BUILD)/pw.po $(BUILD)/sha.po $(BUILD)/sha256.po $(BUILD)/zkr.po $(BUILD)/libz.po $(LIBGCC) -o $@
$(BUILD)/login.po $(BUILD)/pw.po $(BUILD)/sha.po: user/pw.h
$(BUILD)/login.po $(BUILD)/zkr.po: user/zkr.h user/krproto.h
# DESIGN D13 stage 1: these commands are installed as programs with shared code (one copy of sh's and login's code
# for every console's session; ssh: one copy for every ssh session, D21 3.5; tlspipe: one for every TLS connection).
# Nothing they do sends raw messages
# (limits.md); sh.c, login.c, ssh.c, tlspipe.c and tlstrust.c were checked with -Wwrite-strings: no write into a literal.
PUREAPPS := sh login ssh tlspipe
$(PUREAPPS:%=$(BUILD)/%.zx): $(BUILD)/%.zx: $(BUILD)/%.pzx
	cp $< $@

# ---- the box (DESIGN D25 revision 3, 2.2 and 10 step 1): the demo floppy's everyday commands linked into one ZEXE,
# each from its own unchanged object (tools/mkbox.sh renames its main), user/box.c picking one by argv[0]. Only the demo
# floppy installs it (its names as hard links, tools/mkroot.sh BOX=); `make BOX=1 BUILD/zenix.hdf` builds the full test
# image with the box in place of these commands (tools/box-test.sh). Its stack is the largest member's (gzip's 32 KB). ----
BOXAPPS := ls cat cp mv rm mkdir rmdir ln echo pwd ps free uname uptime date clear kill dmesg sleep true false env \
           hostname id whoami touch umount reboot head tail wc ifconfig route ping host netstat \
           df chmod stat du find xargs sed tr cut uniq seq which printf basename dirname tee cmp sort grep less man gzip \
           tar readlink expr pgrep tree cal time
BOXALIASES := more:less gunzip:gzip zcat:gzip pkill:pgrep bootamigaos:reboot halt:reboot poweroff:reboot shutdown:reboot \
              ifup:ifconfig ifdown:ifconfig
# the parts some members link besides libz, once for all of them
BOXEXTRA := $(BUILD)/regex.uo $(BUILD)/pw.uo $(BUILD)/miniz_tdef.uo $(BUILD)/miniz_tinfl.uo $(CLOCKOBJS)
STACK_box := 32768
$(BUILD)/box/stamp: $(BOXAPPS:%=$(BUILD)/%.uo) tools/mkbox.sh Makefile
	TOOLPREFIX=$(TOOLPREFIX) tools/mkbox.sh $(BUILD) "$(BOXAPPS)" "$(BOXALIASES)"
	touch $@
$(BUILD)/boxtab.h: $(BUILD)/box/stamp
$(BUILD)/box.uo: user/box.c $(BUILD)/boxtab.h user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Os -I$(BUILD) -c $< -o $@
$(BUILD)/box.uelf: $(BUILD)/box.uo $(BUILD)/box/stamp $(BOXEXTRA) $(BUILD)/crt0.o $(BUILD)/libz.uo link/user.ld
	$(CC) $(UCFLAGS) $(ULDFLAGS) $(BUILD)/crt0.o $(BUILD)/box.uo $(BOXAPPS:%=$(BUILD)/box/%.o) $(BOXEXTRA) \
	    $(BUILD)/libz.uo $(LIBGCC) -o $@
box: $(BUILD)/box.zx

# ---- the demo floppy (DESIGN D25 revision 3, 4.1 and 10 step 3; tools/mkdemo.sh): `make demo` builds the DD disk
# (zenix-demo.adf, 880 KB) and the HD one (zenix-demo-hd.adf, 1.76 MB: also what the DD one has no room for). Each
# is refused when it does not fit, saying by how much; every build says the space left. The commands in the box are
# its links (BOXAPPS); DEMOAPPS the separate programs. ----
DEMOAPPS := sh login init mount zdesk term files ahiru sumi ctop telnet rz sntp displayd-nortg dlogin netd drv-a2065 drv-genet drv-ne2000
DEMOAPPS_HD := $(DEMOAPPS) show wget ssh maki markdown zine drv-plipbox fdisk mkfs_ext2 fsck_ext2 mkfs_zenixfs fsck_zenixfs \
               dd sync zfsd fatd ffsd pfs3d
DEMODEPS := $(BUILD)/demoboot.bin $(BUILD)/demoload.zx $(BUILD)/tlspipe.zx $(BUILD)/kernel.bin $(BUILD)/box.zx $(USERZX) $(SBINZX) $(NETDRVZX) \
            $(BUILD)/displayd-nortg.zx $(BUILD)/cp437-8x8.psf $(BUILD)/zenix-8x8.zcf $(BUILD)/microknight7.zcf $(BUILD)/anchors $(BUILD)/zine.blob $(BUILD)/sp060 $(BUILD)/sp040 $(shell find rootfs tools/demo -type f) \
            tools/mkroot.sh tools/mkdemo.sh tools/mkdemo.py tools/mkman.py
$(BUILD)/zenix-demo.adf: $(DEMODEPS)
	tools/mkdemo.sh $(BUILD) dd $@ "$(filter-out $(BOXAPPS),$(DEMOAPPS))" "$(BOXAPPS)"
$(BUILD)/zenix-demo-hd.adf: $(DEMODEPS)
	tools/mkdemo.sh $(BUILD) hd $@ "$(filter-out $(BOXAPPS),$(DEMOAPPS_HD))" "$(BOXAPPS)"
demo: demo-dd demo-hd
demo-dd: $(BUILD)/zenix-demo.adf
demo-hd: $(BUILD)/zenix-demo-hd.adf

# ---- updates (DESIGN D15, docs/d15-self-updates.md): the packages of a build and the bundle zenixboot installs ----
# build/pkg/NAME.manifest + NAME.tgz for the standard packages (tools/mkzup.py says which files each holds: the base
# group, the families and base-man, DESIGN D22 8.4.4); the full
# root images get their manifests in /var/lib/zpkg (tools/mkroot.sh), so the first update knows what is installed.
packages: $(BUILD)/pkg/list
# the PC font (DESIGN D20 4.2: telnet's PC boards load it with CON_FONT): from Linux's font_8x8.c, on the full root
# images and in the base package as /usr/share/consolefonts/cp437-8x8.psf with its notice (tools/font_8x8.COPYING)
# the root certificates (DESIGN D21 8.1): /etc/ssl/anchors on the full images and in the base package
$(BUILD)/anchors: tools/certdata tools/mkanchors.py | $(BUILD)
	python3 tools/mkanchors.py $@ >/dev/null
$(BUILD)/cp437-8x8.psf: tools/font_8x8.c tools/mkpsf.py | $(BUILD)
	python3 tools/mkpsf.py tools/font_8x8.c $@
# the console's Unicode font (DESIGN D28 6, ZCF1), /usr/share/consolefonts/zenix-8x8.zcf on the full root images and in
# the base package: box drawing, blocks and braille generated, CP437's symbols from font_8x8.c, Zenix's own glyphs
# and stand-ins (tools/consolefont/); init loads it at boot (/etc/console's font line)
UFONT_SRC := tools/font_8x8.c tools/mkconfont.py $(wildcard tools/consolefont/*)
$(BUILD)/zenix-8x8.zcf: $(UFONT_SRC) | $(BUILD)
	python3 tools/mkconfont.py font $@
# the 7 x 7 one (DESIGN D133): MicroKnight as luNix drew it, with the same symbols for its cell
$(BUILD)/microknight7.zcf: $(UFONT_SRC) display/fonts/microknight7/7 | $(BUILD)
	python3 tools/mkconfont.py font7 $@
# DESIGN D105 9, D120 (docs/d120-js-module.md 3.3): zenith-web's JavaScript part built for the FPU (the package
# zenith-web-js-fpu, /usr/lib/fpu/zenith-web/js): made by netsurf.mk in $(BUILD)/fpu, held to tools/check-fpu.py
$(BUILD)/pkg/list: $(CARDFILES) $(BUILD)/zenith-sheet.zx $(BUILD)/zenith-office-pdf $(BUILD)/zenith-office-files $(BUILD)/zenith-office-filt $(BUILD)/zenith-office-chart $(BUILD)/zenith-office-functions display/office/sheet.app $(BUILD)/zenith-write.zx $(BUILD)/zenith-office-wpdf $(BUILD)/zenith-office-wfiles $(BUILD)/zenith-office-spell $(patsubst %,$(BUILD)/spell-%.zsd,sv_SE en_US) display/office/write.app $(BUILD)/zenith-mail.zx display/zmail/mail.app $(BUILD)/zenith-web.zx $(BUILD)/zenith-web-js.zx $(BUILD)/zenith-web-js-part $(BUILD)/zenith-web-js-fpu-part ports/netsurf/zenix/web.app $(BUILD)/zenith-player.zx display/zplayer/player.app $(BUILD)/zenith-transfer.zx display/ztransfer/transfer.app $(BUILD)/zenith-dev.staged $(BUILD)/zenith-lua.zx $(BUILD)/zenith-debug.zx $(BUILD)/displayd-zenith.zx $(BUILD)/libzt.1 $(BUILD)/zenith.zx $(BUILD)/zenith-files.zx $(BUILD)/zenith-view.zx $(BUILD)/zenith-term.zx $(BUILD)/zenith-settings.zx $(BUILD)/zenith-edit.zx $(wildcard display/edit/syntax/*) $(ZTOOLSZX) $(IMGDECS) display/server/zenith.svctab display/zenith/zenith.dlogin $(wildcard display/zenith/apps/*.app) display/ttf/go-medium.ttf display/ttf/go-mono.ttf $(shell find display/zt/themes display/zt/sample-themes -type f) $(BUILD)/dbg.kmod $(GAMESDATA) $(BUILD)/tlspipe.zx $(BUILD)/guest.zx $(BUILD)/devel/usr/lib/libc.a $(BUILD)/bootmenu $(BUILD)/zenixboot $(BUILD)/cp437-8x8.psf $(BUILD)/zine.blob $(BUILD)/sp060 $(BUILD)/sp040 $(BUILD)/zenix-8x8.zcf $(BUILD)/microknight7.zcf $(BUILD)/anchors $(USERZX) $(SBINZX) $(NETDRVZX) $(shell find rootfs/etc -type f) $(wildcard docs/man/*.txt) tools/mkzup.py tools/pkgseries tools/mkman.py tools/openmui-build.sh kernel/version.h
	@rm -rf $(BUILD)/openmui; if [ "$(ZENIX_OPENMUI)" = 0 ]; then echo "pkg/list: the optional package openmui is left out: ZENIX_OPENMUI=0"; \
	    else tools/openmui-build.sh --package $(BUILD)/openmui 2>$(BUILD)/openmui.why; r=$$?; \
	    if [ $$r = 2 ]; then rm -rf $(BUILD)/openmui; echo "pkg/list: the optional package openmui is left out: $$(tail -1 $(BUILD)/openmui.why)"; $(if $(RELEASE),echo "pkg/list: a release build (RELEASE=1) stops here: build openmui or leave it out on purpose with ZENIX_OPENMUI=0" >&2; exit 1;) \
	    elif [ $$r != 0 ]; then cat $(BUILD)/openmui.why >&2; exit 1; fi; fi
	@rm -rf $(BUILD)/installerlg; if [ "$(ZENIX_INSTALLERLG)" = 0 ]; then echo "pkg/list: the optional package installerlg is left out: ZENIX_INSTALLERLG=0"; \
	    else tools/installerlg-build.sh $(BUILD)/installerlg 2>$(BUILD)/installerlg.why; r=$$?; \
	    if [ $$r = 2 ]; then rm -rf $(BUILD)/installerlg; echo "pkg/list: the optional package installerlg is left out: $$(tail -1 $(BUILD)/installerlg.why)"; $(if $(RELEASE),echo "pkg/list: a release build (RELEASE=1) stops here: build installerlg or leave it out on purpose with ZENIX_INSTALLERLG=0" >&2; exit 1;) \
	    elif [ $$r != 0 ]; then cat $(BUILD)/installerlg.why >&2; exit 1; fi; fi
	@if [ "$(ZENIX_AHI)" = 0 ]; then r=3; echo "pkg/list: the optional package ahi is left out: ZENIX_AHI=0"; \
	    else tools/ahi-build.sh $(BUILD)/ahi 2>$(BUILD)/ahi.why; r=$$?; fi; echo $$r > $(BUILD)/ahi.rc; \
	    if [ $$r = 2 ]; then echo "pkg/list: the optional package ahi is left out: $$(tail -1 $(BUILD)/ahi.why)"; $(if $(RELEASE),echo "pkg/list: a release build (RELEASE=1) stops here: build ahi or leave it out on purpose with ZENIX_AHI=0" >&2; exit 1;) \
	    elif [ $$r != 0 ] && [ $$r != 3 ]; then cat $(BUILD)/ahi.why >&2; exit 1; fi
	@if [ "$(ZENIX_SCUMMVM)" = 0 ]; then r=3; echo "pkg/list: the optional package scummvm is left out: ZENIX_SCUMMVM=0"; \
	    else TOOLPREFIX=$(TOOLPREFIX) tools/scummvm-build.sh $(BUILD) $(BUILD)/scummvm 2>$(BUILD)/scummvm.why; r=$$?; fi; echo $$r > $(BUILD)/scummvm.rc; \
	    if [ $$r = 2 ]; then echo "pkg/list: the optional package scummvm is left out: $$(tail -1 $(BUILD)/scummvm.why)"; $(if $(RELEASE),echo "pkg/list: a release build (RELEASE=1) stops here: build scummvm or leave it out on purpose with ZENIX_SCUMMVM=0" >&2; exit 1;) \
	    elif [ $$r != 0 ] && [ $$r != 3 ]; then cat $(BUILD)/scummvm.why >&2; exit 1; fi
	@[ "$$(cat $(BUILD)/scummvm.rc)" != 0 ] || { tools/check-68020-60.sh $(BUILD)/scummvm/scummvm.elf && \
	    tools/mkzexe.py --split $(BUILD)/scummvm/scummvm.elf $(BUILD)/scummvm/scummvm.zx 131072; }
	NETDRVS="$(NETDRVS)" python3 tools/mkzup.py packages $(BUILD) "$(UAPPS)"
# the system bundle: the kernel and the base group only (DESIGN D22 3.1 and 4.4: everything else is installed live,
# zup -f; copied to BOOT:Zenix/zenix-update.zup, docs/man/zenixboot.txt)
# Signed (DESIGN D21 6.3, tools/zsign.py) into zenix-update.zup.sig: a test build's bundle carries the channel "test"
# and the TEST key's signature (build/sign-test, made when missing, never committed); with RELEASE=1 the channel
# CHANNEL (default testing) and the release key SIGNKEY (default zsign.py's, outside every repository).
BASEPKGS := zup base zpkg
CHANNEL ?= testing
SIGNKEY ?=
bundle: $(BUILD)/zenix-update.zup
$(BUILD)/zenix-update.zup: $(BUILD)/kernel.bin $(BUILD)/pkg/list tools/mkzup.py tools/zsign.py
	python3 tools/mkzup.py bundle $@ --base-only --kernel $(BUILD)/kernel.bin $(if $(RELEASE),--channel $(CHANNEL)) \
	    $(BUILD)/pkg $(BASEPKGS)
	k="$(if $(RELEASE),$(SIGNKEY),$$(python3 tools/zsign.py testkey | cut -d' ' -f1))"; \
	    [ -n "$(RELEASE)" ] || [ -n "$$k" ] || { echo "the test key is missing" >&2; exit 1; }; \
	    python3 tools/zsign.py sign $${k:+--key "$$k"} $@ >/dev/null

# root filesystem: ext2 (old revision 0 format), built from rootfs/ + the programs; 20 MB and 2,048 inodes (16 MB until
# the devel package's C library and headers, 3.2 MB, joined tcc there: the whole package or none, FA-7; 8 MB and
# 1,024 left 2.7 MB free on 2026-11-05, and a test filling it failed without a word on 2026-11-04; 512 inodes ran out
# with the network's files in D19 step 8: cmds2-test makes 150 files). The test images and zenix-boot.hdf's root only:
# the floppies, the demo floppies, the installer and the SD card's root-card.img are built apart and do not change.
# A test that installs much asks for more (zine-guest-test.sh part d: ROOTHD_SIZE=28M)
ROOTHD_SIZE := 20M
$(BUILD)/zenix.hdf: $(CARDFILES) $(IMGDECS) $(KMODS) $(BUILD)/devel/usr/lib/libc.a $(BUILD)/tlspipe.zx $(BUILD)/cp437-8x8.psf $(BUILD)/zenix-8x8.zcf $(BUILD)/microknight7.zcf $(BUILD)/anchors $(GAMESDATA) $(USERZX) $(SBINZX) $(NETDRVZX) $(TESTPZX) $(TESTLIBC) $(shell find rootfs -type f) tools/mkroot.sh tools/mkman.py $(BUILD)/pkg/list $(if $(BOX),$(BUILD)/box.zx)
	PKGDB=1 $(if $(BOX),BOX="$(BOXAPPS)") tools/mkroot.sh $@ $(BUILD) "$(UAPPS) $(SBINAPPS) $(NETDRVS:%=drv-%)" $(ROOTHD_SIZE) 2048

# the same disk wrapped in an RDB, as a real hard disk or CF card has it
$(BUILD)/zenix-rdb.hdf: $(BUILD)/zenix.hdf tools/mkrdb.py
	python3 tools/mkrdb.py $< $@

# the same root disk with ZenixFS as the root filesystem instead of ext2 (needs the host tool: make -C zenixfs build/zenixfs-tool)
$(BUILD)/zenix-zroot.hdf: $(USERZX) $(SBINZX) $(NETDRVZX) $(shell find rootfs -type f) tools/mkroot-zenixfs.sh tools/mkrdb.py tools/mkman.py $(wildcard zenixfs/*.c zenixfs/*.h zenixfs/tools/*.c)
	make -s -C zenixfs build/zenixfs-tool
	tools/mkroot-zenixfs.sh $@ $(BUILD) "$(UAPPS) $(SBINAPPS) $(NETDRVS:%=drv-%)" 16   # 12 MB no longer held block 7's programs (the full audit, FA-43)

# ---- booting without a floppy (zenixboot; docs/how-it-works.md, docs/pi-first-boot.md) ----
# The AmigaDOS boot volume Kickstart starts from: S/Startup-Sequence (one line), zenixboot, the kernel as "zenix".
# 33 RDB cylinders of 504 KB (16 heads x 63 sectors): the FFS volume fills its partition exactly.
BOOTFS_SIZE := 16632K
$(BUILD)/zenix-bootfs.img: $(BUILD)/zenixboot $(BUILD)/kernel.bin tools/mkffs.py
	printf 'SYS:zenixboot\n' > $(BUILD)/startup-sequence
	python3 tools/mkffs.py $@ $(BOOTFS_SIZE) ZenixBoot $(BUILD)/startup-sequence=S/Startup-Sequence \
	    $(BUILD)/zenixboot=zenixboot $(BUILD)/kernel.bin=zenix
# a hard disk / CF card of any Amiga: an RDB with the boot volume and the ext2 root (the same root as zenix.hdf)
$(BUILD)/zenix-boot.hdf: $(BUILD)/zenix-bootfs.img $(BUILD)/zenix.hdf tools/mkcard.py tools/mkrdb-multi.py
	python3 tools/mkcard.py ide $@ $(BUILD)/zenix-bootfs.img $(BUILD)/zenix.hdf
# the SD card of an Emu68 Amiga: MBR, p1 FAT for Emu68 (empty here), p2 0x76 RDB with the boot volume, p3 a 512 MB
# ext2 root with every program (written to a card by tools/write-card.sh)
$(BUILD)/root-card.img: $(CARDFILES) $(IMGDECS) $(KMODS) $(BUILD)/devel/usr/lib/libc.a $(BUILD)/cp437-8x8.psf $(BUILD)/zenix-8x8.zcf $(BUILD)/microknight7.zcf $(BUILD)/anchors $(GAMESDATA) $(USERZX) $(SBINZX) $(NETDRVZX) $(TESTPZX) $(TESTLIBC) $(shell find rootfs -type f) tools/mkroot.sh tools/mkman.py $(BUILD)/pkg/list
	PKGDB=1 tools/mkroot.sh $@ $(BUILD) "$(UAPPS) $(SBINAPPS) $(NETDRVS:%=drv-%)" 512M 8192
$(BUILD)/zenix-card.img: $(BUILD)/zenix-bootfs.img $(BUILD)/root-card.img tools/mkcard.py tools/mkrdb-multi.py
	python3 tools/mkcard.py sd $@ $(BUILD)/zenix-bootfs.img $(BUILD)/root-card.img

# boots in a window on this screen (for a person, never for a test; tools/fsuae_conf.py fills in the Kickstart directory,
# ZENIX_KICKSTART_DIR)
run: all
	ZENIX_BUILD=$(abspath $(BUILD)) python3 tools/fsuae_conf.py fsuae/a1200-020.fs-uae $(BUILD)/run.fs-uae
	fs-uae $(BUILD)/run.fs-uae

# the gate: build every image, run the host tests and then every strong emulator test (ZENIX_EMU_SLOTS at once), print a table, fail
# if anything failed (tools/check.sh; the last full run on record: 238 minutes, 2026-11-17; docs/README.md "Testing"). Uses build/ of this tree.
check:
	tools/check.sh
test: check

clean:
	rm -rf $(BUILD)

.SECONDARY:
.DELETE_ON_ERROR:           # a recipe that fails leaves no half-written target behind for the next make to trust
.PHONY: all run test check clean packages bundle install-floppies FORCE

# The headers every object was really made from, written by the compiler at the object's last compile (tools/depcc.sh:
# OBJECT.dep, each header also as a target of its own, so a deleted header is no error). A changed header rebuilds
# every object that read it, whatever the rules' own header lists say; those lists stay for the first build, when
# no .dep exists yet and a generated header must be made before its readers.
# (the empty rule: make must not try to remake these included files by its built-in rules, 4,000 searches a run)
%.dep: ;
-include $(shell find $(BUILD) -name '*.dep' 2>/dev/null)
