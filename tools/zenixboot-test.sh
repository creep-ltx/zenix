#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Booting without a floppy (zenixboot, docs/man/zenixboot.txt) in the emulator. No disk in the floppy drive: Kickstart
# boots the FFS partition of an RDB hard disk, its S:Startup-Sequence runs zenixboot, zenixboot starts the kernel, and
# Zenix mounts its ext2 root from the same disk. zenixboot's messages are copied to the serial port, so the AmigaOS
# side is checked on serial too.
#   a1200-31     A1200, 68EC020, 2 MB chip + 4 MB fast, Kickstart 3.1 (kicka1200.rom): build/zenix-boot.hdf as made
#   a1200-040    the same with a 68040 and 8 MB fast (the MMU and data-cache steps)
#   a1200-32     the same as a1200-31 with a Kickstart 3.2 ROM, if ZENIX_KICK32 names one (else SKIP)
#   a600-205     A600 with Kickstart 2.05 and a 68020, chip RAM only (the kernel at 0x40000), if ZENIX_KICK205 names
#                an A600 2.05 ROM (default $ZENIX_KICKSTART_DIR/kick205-a600.rom; else SKIP)
#   a600-68000   the same with its 68000: zenixboot refuses before doing anything (needs the 2.05 ROM too)
#   card-root    Zenix's side of the SD card image (build/zenix-card.img, which FS-UAE's Kickstart cannot boot: it has
#                no Emu68 driver for MBR 0x76): booted from the floppy, the disk server must list the FAT, the 0x76
#                container, the FFS partition inside it and the ext2 partition, and the root must be the ext2 one
#   bootmenu     A1200 3.1, the boot menu's disk: S:Startup-Sequence runs bootmenu, whose default entry (after 1 s)
#                runs zenixboot; Zenix's `reboot` goes through the menu again, and the second boot must show the first
#                as the previous one (`dmesg -p`): the menu takes the whole klog area, so the free-memory header exec
#                writes after an allocation never lands in a log slot (D15 step 0)
#   menu-serial  the boot menu on the serial port (DESIGN D131): noise, digits and Return choose nothing; whole lines
#                do (stop, menu, boot N, a burst, Backspace), after a failed command too; the port, its interrupt and
#                AmigaOS's rate given back before an entry runs; the menu, zenixboot and the kernel in one capture at
#                115200 baud (FS-UAE's log says the rates)
#   menu-noise   noise all through the countdown: it goes on, and the default starts
#   menu-no      "serial no" in S:BootMenu.conf; menu-busy: another program has the port (serhog): the menu without it
#   menu-left, menu-right   a mouse button held: AmigaOS's and Zenix's entries at once; menu-button: as the file says
#   bootconf     Zenix on such a disk: bootconf shows, changes and refuses, -e asks, -u brings the new menu program; the
#                volume is whole afterwards (ffsread.py check) and the menu goes by the changed file at the restart
#   menu-time    how long the menu takes with the port, menu-alone with no serial port at all: the same
#   errors       A1200 3.1, a Startup-Sequence that runs zenixboot six times: a missing kernel, a damaged one, two bad RAM disks
#                (each an error, back to AmigaOS), CHECK (loads, checks, returns), then RAM=ramdisk (Zenix with its
#                root in RAM); the last two with RTG (DESIGN D43), which finds no Picasso96 there, says so and goes on
#   dcache       A1200 3.1 with a 68060 and 64 MB of 32-bit fast RAM (DESIGN D37): zenixboot DCACHE=maybe is refused,
#                then DCACHE=WT boots with the data cache write-through (the root in RAM)
#   dcache-off   the same with DCACHE=OFF: the data cache stays off, and says why
#   a1200-030mmu A1200 3.1 with a 68030 and FS-UAE's MMU model: tools/tests/mmuleft.S leaves the 68030's translation on
#                (as Enforcer or CPU FASTROM would), then zenixboot: its hand-over must switch it off before the kernel
#                copies itself (audit 2026-11-12 A6-14), so the kernel finds nothing left on, and protection comes on
# usage: tools/zenixboot-test.sh [setup...]     (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}       # the build directory (make check gives every test a copy of its own)
make -s BUILD=$BD $BD/zenix-boot.hdf $BD/bootmenu $BD/zenix-card.img $BD/zenix.adf $BD/root-ram.img >/dev/null 2>&1 || { echo "FAIL build"; exit 1; }
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-zenixboot.XXXXXX)}; mkdir -p "$OUT"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zenixboot-serial}
KDIR=$(python3 -c 'import sys; sys.path.insert(0, "tools"); import fsuae_conf; print(fsuae_conf.kickstart_dir())')
K32=${ZENIX_KICK32:-$KDIR/kick32-a1200.rom}
K205=${ZENIX_KICK205:-$KDIR/kick205-a600.rom}
SETUPS="${*:-a1200-31 a1200-040 a1200-32 a600-205 a600-68000 card-root errors bootmenu menu-serial menu-noise menu-no menu-busy menu-left menu-right menu-button bootconf menu-time menu-alone dcache dcache-off a1200-030mmu}"
B=$(cd "$BD" && pwd)
pass=1
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
has() { grep -aq -- "$2" "$OUT/$1.log" && echo ok || echo bad; }

# the disk of the "errors" setup: its own boot volume (the kernel, zenixboot, a RAM-disk image) and a longer script
cat >"$OUT/errors-ss" <<'EOF'
FailAt 21
SYS:zenixboot nosuchkernel
SYS:zenixboot badsum
SYS:zenixboot RAM=S/Startup-Sequence
SYS:zenixboot RAM=zenixboot
SYS:zenixboot CHECK RTG
SYS:zenixboot RAM=ramdisk RTG
EOF
# (audit 2026-12-24 DRV-18) a kernel with one byte of its relocation table changed: its header is right, its sum not
python3 - "$B/kernel.bin" "$OUT/badsum" <<'PY' || { echo "FAIL the damaged kernel"; exit 1; }
import struct, sys
d = bytearray(open(sys.argv[1], "rb").read())
assert d[-8:-4] == b"ZSUM", "kernel.bin does not end with its sum (tools/mkzexe.py --delta)"
d[struct.unpack(">I", d[20:24])[0] + 9] ^= 0x10
open(sys.argv[2], "wb").write(d)
PY
python3 tools/mkffs.py "$OUT/errors-ffs.img" 16632K ZenixBoot "$OUT/errors-ss=S/Startup-Sequence" \
    "$B/zenixboot=zenixboot" "$B/kernel.bin=zenix" "$B/root-ram.img=ramdisk" "$OUT/badsum=badsum" >/dev/null || { echo "FAIL mkffs"; exit 1; }
python3 tools/mkrdb-multi.py "$OUT/errors.hdf" "$OUT/errors-ffs.img:ffs:ZB0:boot" >/dev/null || { echo "FAIL mkrdb"; exit 1; }
if command -v xdftool >/dev/null; then       # a second opinion on the FFS writer where amitools is installed (dev only)
    xdftool "$B/zenix-boot.hdf" open part=ZB0 + read zenix "$OUT/zenix.back" >/dev/null 2>&1 && cmp -s "$OUT/zenix.back" "$B/kernel.bin" \
        && check "xdftool reads the kernel back from the FFS boot partition" ok || check "xdftool reads the kernel back from the FFS boot partition" bad
fi

# the disks of the "dcache" setups (DESIGN D37): the boot option, from AmigaOS
printf 'FailAt 21\nSYS:zenixboot DCACHE=maybe\nSYS:zenixboot RAM=ramdisk DCACHE=WT\n' >"$OUT/dcache-ss"
printf 'SYS:zenixboot RAM=ramdisk DCACHE=OFF\n' >"$OUT/dcache-off-ss"
for d in dcache dcache-off; do
    python3 tools/mkffs.py "$OUT/$d-ffs.img" 16632K ZenixBoot "$OUT/$d-ss=S/Startup-Sequence" "$B/zenixboot=zenixboot" \
        "$B/kernel.bin=zenix" "$B/root-ram.img=ramdisk" >/dev/null || { echo "FAIL mkffs ($d)"; exit 1; }
    python3 tools/mkrdb-multi.py "$OUT/$d.hdf" "$OUT/$d-ffs.img:ffs:ZB0:boot" >/dev/null || { echo "FAIL mkrdb ($d)"; exit 1; }
done

# the disk of the "a1200-030mmu" setup: mmuleft (assembled here, one code hunk) leaves the 68030's MMU on, then zenixboot
: "${TOOLPREFIX:=$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo $HOME/opt/m68k-elf/bin/m68k-elf-)}"
"${TOOLPREFIX}as" -m68030 -o "$OUT/mmuleft.o" tools/tests/mmuleft.S && "${TOOLPREFIX}objcopy" -O binary -j .text \
    "$OUT/mmuleft.o" "$OUT/mmuleft.bin" || { echo "FAIL assembling mmuleft"; exit 1; }
python3 -c '
import struct, sys
c = open(sys.argv[1], "rb").read(); c += bytes(-len(c) % 4); n = len(c) // 4
open(sys.argv[2], "wb").write(struct.pack(">6I", 0x3F3, 0, 1, 0, 0, n) + struct.pack(">2I", 0x3E9, n) + c + struct.pack(">I", 0x3F2))
' "$OUT/mmuleft.bin" "$OUT/mmuleft" || { echo "FAIL wrapping mmuleft"; exit 1; }
printf 'SYS:mmuleft\nSYS:zenixboot RAM=ramdisk\n' >"$OUT/mmu-ss"
python3 tools/mkffs.py "$OUT/a1200-030mmu-ffs.img" 16632K ZenixBoot "$OUT/mmu-ss=S/Startup-Sequence" "$OUT/mmuleft=mmuleft" \
    "$B/zenixboot=zenixboot" "$B/kernel.bin=zenix" "$B/root-ram.img=ramdisk" >/dev/null || { echo "FAIL mkffs (030mmu)"; exit 1; }
python3 tools/mkrdb-multi.py "$OUT/a1200-030mmu.hdf" "$OUT/a1200-030mmu-ffs.img:ffs:ZB0:boot" >/dev/null || { echo "FAIL mkrdb (030mmu)"; exit 1; }

# the disk of the "bootmenu" setup: the menu, its configuration (Zenix first, after 1 s), zenixboot, the kernel, the root
printf 'SYS:bootmenu\n' >"$OUT/bm-ss"
printf 'timeout 1\ndefault 1\nZenix = run SYS:zenixboot\nShell = shell\n' >"$OUT/bm-conf"
python3 tools/mkffs.py "$OUT/bm-ffs.img" 16632K ZenixBoot "$OUT/bm-ss=S/Startup-Sequence" "$OUT/bm-conf=S/BootMenu.conf" \
    "$B/bootmenu=bootmenu" "$B/zenixboot=zenixboot" "$B/kernel.bin=zenix" >/dev/null || { echo "FAIL mkffs (bootmenu)"; exit 1; }
python3 tools/mkcard.py ide "$OUT/bootmenu.hdf" "$OUT/bm-ffs.img" "$B/zenix.hdf" >/dev/null || { echo "FAIL mkcard (bootmenu)"; exit 1; }

# the disks of the "menu-*" setups (DESIGN D131, the menu on the serial port): serchk says who has the port and the
# receive interrupt, serhog takes the port and keeps it (tools/tests/serchk.S)
prog() {    # name [as options]: serchk.S as a one-hunk AmigaOS program $OUT/name
    local n=$1; shift
    "${TOOLPREFIX}as" -m68020 "$@" -o "$OUT/$n.o" tools/tests/serchk.S && "${TOOLPREFIX}objcopy" -O binary -j .text \
        "$OUT/$n.o" "$OUT/$n.bin" && python3 -c '
import struct, sys
c = open(sys.argv[1], "rb").read(); c += bytes(-len(c) % 4); n = len(c) // 4
open(sys.argv[2], "wb").write(struct.pack(">6I", 0x3F3, 0, 1, 0, 0, n) + struct.pack(">2I", 0x3E9, n) + c + struct.pack(">I", 0x3F2))
' "$OUT/$n.bin" "$OUT/$n" || { echo "FAIL building $n"; exit 1; }
}
prog serchk; prog serhog --defsym HOG=1; prog lmb --defsym HOLD=1; prog rmb --defsym HOLD=2
menudisk() {    # setup startup-sequence BootMenu.conf (printf texts)
    printf "$2" >"$OUT/$1-ss"; printf "$3" >"$OUT/$1-conf"
    python3 tools/mkffs.py "$OUT/$1-ffs.img" 16632K ZenixBoot "$OUT/$1-ss=S/Startup-Sequence" "$OUT/$1-conf=S/BootMenu.conf" \
        "$OUT/serchk=serchk" "$OUT/serhog=serhog" "$OUT/lmb=lmb" "$OUT/rmb=rmb" "${ZENIX_BOOTMENU:-$B/bootmenu}=bootmenu" "$B/zenixboot=zenixboot" "$B/kernel.bin=zenix" \
        >/dev/null || { echo "FAIL mkffs ($1)"; exit 1; }
    python3 tools/mkcard.py ide "$OUT/$1.hdf" "$OUT/$1-ffs.img" "$B/zenix.hdf" >/dev/null || { echo "FAIL mkcard ($1)"; exit 1; }
}
MZ='Zenix = run SYS:zenixboot\nFails = run SYS:zenixboot nosuchkernel\nCheck = run SYS:serchk\nShell = shell\n'
menudisk menu-serial 'FailAt 21\nSYS:serchk\nSYS:bootmenu\n' "timeout 60\ndefault 1\n$MZ"
menudisk menu-noise 'SYS:bootmenu\n' "timeout 12\ndefault 4\n$MZ"
menudisk menu-no 'SYS:serchk\nSYS:bootmenu\nSYS:serchk\n' "timeout 40\nserial no\ndefault 4\n$MZ"
menudisk menu-busy 'SYS:serchk\nSYS:serhog\nSYS:bootmenu\nSYS:serchk\n' "timeout 40\ndefault 4\n$MZ"
MB='timeout 60\ndefault 3\nZenix = run SYS:zenixboot\nAmiga = partition NOSUCH\nShell = shell\n'
menudisk menu-left 'SYS:lmb\nSYS:bootmenu\n' "$MB"
menudisk menu-right 'SYS:rmb\nSYS:bootmenu\n' "$MB"
menudisk menu-button 'SYS:lmb\nSYS:bootmenu\n' "LMB 3\n$MB"
# (an older menu under the names bootmenu and bootzenix, to be replaced; nothing under bootamigaos)
printf 'timeout 2\n# a comment = kept\ndefault 1\nSerial console = shell\nZenix = run SYS:zenixboot\nAmiga = partition NOSUCH\n' >"$OUT/bc-conf"
sed -i 's/^default 1/default 2/' "$OUT/bc-conf"; printf 'SYS:bootmenu\n' >"$OUT/bc-ss"
python3 -c 'import sys; d = open(sys.argv[1], "rb").read(); i = d.index(b"$VER: bootmenu ") + 15; j = d.index(b" ", i)
open(sys.argv[2], "wb").write(d[:i] + b"0.1b9".ljust(j - i, b" ")[:j - i] + d[j:])' "$B/bootmenu" "$OUT/bc-old"
python3 tools/mkffs.py "$OUT/bc-ffs.img" 16632K ZenixBoot "$OUT/bc-ss=S/Startup-Sequence" "$OUT/bc-conf=S/BootMenu.conf" "$OUT/bc-old=bootmenu" \
    "$OUT/bc-old=bootzenix" "$B/zenixboot=zenixboot" "$B/kernel.bin=Zenix/zenix" >/dev/null || { echo "FAIL mkffs (bootconf)"; exit 1; }
python3 tools/mkcard.py ide "$OUT/bootconf.hdf" "$OUT/bc-ffs.img" "$B/zenix.hdf" >/dev/null || { echo "FAIL mkcard (bootconf)"; exit 1; }
menudisk menu-time 'Echo >SYS:t0 a\nSYS:bootmenu\n' 'timeout 5\nMark = run Echo >SYS:t1 b\n'
cp "$OUT/menu-time.hdf" "$OUT/menu-alone.hdf"

FLOPPY=; HDTYPE=
conf() {    # name model rom cpu fast hdf (FLOPPY, HDTYPE: extra lines)
    local cpu=""; [ -n "$4" ] && cpu="uae_cpu_model = $4"
    cat >"$OUT/$1.fs-uae" <<EOF
[fs-uae]
accuracy = 1
amiga_model = $2
kickstart_file = $3
chip_memory = 2048
fast_memory = $5
$cpu
$FLOPPY
floppy_drive_speed = 0
serial_port = /tmp/zenix-serial
uae_serial_direct = true
hard_drive_0 = $6
hard_drive_0_controller = ide0
$HDTYPE
joystick_port_0 = none
joystick_port_1 = none
EOF
}

run() {     # name seconds [keyscript] (run-test.sh waits for a free emulator slot)
    tools/run-test.sh "$OUT/$1.fs-uae" "$2" $3 >"$OUT/$1.log" 2>&1
}

booted() {  # name: the whole chain, from the Startup-Sequence to a shell on the IDE root
    local n=$1
    check "$n: Kickstart ran the Startup-Sequence, zenixboot loaded the kernel" "$(has $n 'zenixboot [0-9.b]*: loading zenix (')"
    check "$n: the kernel started" "$(has $n 'kernel: [0-9]* bytes at')"
    check "$n: fdisk lists the FFS boot partition and the ext2 root" \
        "$(grep -aq '^ide0p1 *ZB0 .*other boot' "$OUT/$n.log" && grep -aq '^ide0p2 *ZR0 .*ext2 mounted' "$OUT/$n.log" && echo ok || echo bad)"
    check "$n: the root is the ext2 partition (ide0p2)" "$(has $n '^ide0p2 */ *ext2')"
    check "$n: a shell prompt" "$(has $n '^zbok$')"
    check "$n: no panic" "$(grep -aq 'panic' "$OUT/$n.log" && echo bad || echo ok)"
}

for s in $SETUPS; do
    case $s in
    a1200-31)  conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$B/zenix-boot.hdf"; run $s 120 tools/tests/zenixboot-test.txt; booted $s ;;
    a1200-040) conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' 68040 8192 "$B/zenix-boot.hdf"; run $s 120 tools/tests/zenixboot-test.txt; booted $s
               check "$s: the CPU is a 68040" "$(has $s '^cpu: 68040')" ;;
    a1200-32)
        if [ ! -f "$K32" ]; then echo "SKIP $s (no Kickstart 3.2 ROM: set ZENIX_KICK32)"; continue; fi
        conf $s A1200 "$K32" "" 4096 "$B/zenix-boot.hdf"; run $s 120 tools/tests/zenixboot-test.txt; booted $s ;;
    a600-205)
        if [ ! -f "$K205" ]; then echo "SKIP $s (no Kickstart 2.05 A600 ROM: set ZENIX_KICK205)"; continue; fi
        conf $s A600 "$K205" 68020 0 "$B/zenix-boot.hdf"; run $s 150 tools/tests/zenixboot-test.txt; booted $s
        check "$s: chip RAM only: the kernel runs at 0x40000" "$(has $s 'kernel: [0-9]* bytes at 0x0*40000')" ;;
    a600-68000)
        if [ ! -f "$K205" ]; then echo "SKIP $s (no Kickstart 2.05 A600 ROM: set ZENIX_KICK205)"; continue; fi
        conf $s A600 "$K205" "" 0 "$B/zenix-boot.hdf"; run $s 40
        check "$s: zenixboot refuses a 68000" "$(has $s 'zenixboot: Zenix needs a 68020 or better')"
        check "$s: and starts nothing" "$(grep -aq 'kernel: ' "$OUT/$s.log" && echo bad || echo ok)" ;;
    card-root)
        # hard_drive_0_type = rdb: FS-UAE shows the file as it is (it starts with an MBR, not an RDB)
        FLOPPY="floppy_drive_0 = $B/zenix.adf" HDTYPE="hard_drive_0_type = rdb" conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$B/zenix-card.img"
        run $s 120 tools/tests/zenixboot-test.txt
        check "$s: the FAT, the 0x76 container, the FFS boot partition in it and the ext2 root are listed" \
            "$(grep -aq '^ide0p1 .*other' "$OUT/$s.log" && grep -aq '^ide0p2 .*other' "$OUT/$s.log" && grep -aq '^ide0p3 *ZB0 .*other boot' "$OUT/$s.log" && grep -aq '^ide0p4 .*ext2 mounted' "$OUT/$s.log" && echo ok || echo bad)"
        check "$s: the root is the ext2 partition (ide0p4), not anything inside the RDB" "$(has $s '^ide0p4 */ *ext2')"
        check "$s: a shell prompt" "$(has $s '^zbok$')" ;;
    errors)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/errors.hdf"; run $s 150 tools/tests/zenixboot-test.txt
        check "$s: a missing kernel is an AmigaOS error, back to the shell" "$(has $s 'zenixboot: nosuchkernel: AmigaOS error 205')"
        check "$s: a kernel file whose checksum is wrong is not started (DRV-18)" "$(has $s 'zenixboot: badsum is damaged (its checksum is wrong): not started')"
        check "$s: a RAM disk that is too small is refused" "$(has $s 'S/Startup-Sequence is too small to be a RAM-disk image')"
        check "$s: a RAM disk that is not ext2 is refused after loading (the screen comes back)" "$(has $s 'zenixboot is not an ext2 filesystem image')"
        check "$s: CHECK loads and checks everything and returns" "$(has $s 'CHECK: everything is loaded and checked')"
        check "$s: RTG without Picasso96 says so (twice: CHECK and the boot), the desktop stays on the chipset" \
            "$([ "$(grep -ac 'zenixboot: RTG: no Picasso96 (Picasso96API.library): the desktop stays on the chipset' "$OUT/$s.log")" = 2 ] && echo ok || echo bad)"
        check "$s: then RAM=ramdisk boots Zenix with its root in RAM" \
            "$(grep -aq 'and the RAM disk ramdisk' "$OUT/$s.log" && grep -aq '^ram0  .* mounted' "$OUT/$s.log" && echo ok || echo bad)"
        check "$s: a shell prompt" "$(has $s '^zbok$')" ;;
    bootmenu)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/bootmenu.hdf"; run $s 300 tools/tests/bootmenu-test.txt
        tr -d '\r' <"$OUT/$s.log" | sed 's/\x1b\[[0-9;:]*[mK]//g' >"$OUT/$s.txt"
        check "$s: two boots through the menu" "$([ "$(grep -ac 'zenixboot [0-9.b]*: loading zenix (' "$OUT/$s.txt")" -ge 2 ] && echo ok || echo bad)"
        check "$s: the second boot is boot 2 and shows boot 1 as the previous one, ended with reboot" \
            "$(grep -aq '^klog: boot 2, ' "$OUT/$s.txt" && grep -aq '^=== previous boot (1) ended here with reboot' "$OUT/$s.txt" && echo ok || echo bad)"
        check "$s: no damaged log reported" "$(grep -aq 'damaged' "$OUT/$s.txt" && echo bad || echo ok)"
        check "$s: dmesg -p has boot 1's whole log (its kernel line)" "$(grep -aq '^prevkernel=1$' "$OUT/$s.txt" && echo ok || echo bad)"
        check "$s: a shell prompt" "$(has $s '^zbok$')" ;;
    menu-serial)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/$s.hdf"
        mkdir -p "$OUT/$s.logs"; echo "logs_dir = $OUT/$s.logs" >>"$OUT/$s.fs-uae"     # FS-UAE's own log: the rates
        run $s 400 tools/tests/menu-serial.txt
        L=$OUT/$s.log
        check "$s: the menu is printed, with its entries, the default and the countdown" \
            "$(grep -aq '^ \* 1  Zenix$' $L && grep -aq '^   4  Shell$' $L && grep -aq '^Entry 1 (\*) starts in 60 s\.$' $L && echo ok || echo bad)"
        check "$s: noise and digits with Return choose nothing; a wrong line gets the hint" \
            "$([ "$(grep -a '^Starting ' $L | head -1)" = "Starting 3  Check..." ] && grep -aq '^Not understood: boot 1-4' $L && echo ok || echo bad)"
        check "$s: nothing about another CPU on a machine that has only its own" "$(grep -aq '^CPU: \|^cpu WORDS' $L && echo bad || echo ok)"
        check "$s: what is typed is echoed; a burst arrives whole" "$(has $s '^stop$')"
        check "$s: the entries started are the ones asked for, in order (Backspace edits the line)" \
            "$([ "$(grep -a '^Starting ' $L | tr '\n' ' ')" = "Starting 3  Check... Starting 2  Fails... Starting 1  Zenix... " ] && echo ok || echo bad)"
        check "$s: a command that fails is said there, and the menu can be used on" "$(has $s 'nosuchkernel ended with code 20')"
        # (exec's SetIntVector with no interrupt, as there was none, fills the vector's data and code with -1)
        check "$s: before an entry runs, the port, the interrupt and its vector are given back" \
            "$([ "$(grep -ac '^serchk: port free bits free rbf 0 vector [0-9A-F]* [0-9A-F]* 0$' $L)" = 2 ] && echo ok || echo bad)"
        # the rate at each SERPER write: serchk (9600), the menu, back to AmigaOS's, ... zenixboot, the kernel
        rates=$(grep -ah 'SERIAL: period=' "$OUT/$s.logs"/* | sed 's/.*baud=\([0-9]*\).*/\1/' | uniq | tr '\n' ' ')
        check "$s: the menu, zenixboot and the kernel at 115200, AmigaOS's 9600 in between ($rates)" \
            "$(case "$rates" in "9600 115200 "*" 115200 ") echo ok ;; *) echo bad ;; esac)"
        check "$s: one capture: the menu, zenixboot, the kernel, a shell prompt" \
            "$([ "$(has $s 'zenixboot [0-9.b]*: loading zenix (')$(has $s 'kernel: [0-9]* bytes at')$(has $s '^zbok$')" = okokok ] && echo ok || echo bad)"
        ;;
    menu-noise)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/$s.hdf"; run $s 120 tools/tests/menu-noise.txt
        check "$s: the countdown goes on through noise and starts the default" \
            "$([ "$(grep -a '^Starting ' "$OUT/$s.log" | tr '\n' ' ')" = "Starting 4  Shell... " ] && ! grep -aq 'countdown is stopped' "$OUT/$s.log" && echo ok || echo bad)"
        ;;
    menu-no|menu-busy)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/$s.hdf"; run $s 120 tools/tests/$s.txt
        check "$s: nothing of the menu on the serial port, typed lines do nothing, the default starts after the countdown" \
            "$(! grep -aq 'Boot menu\|Starting\|Not understood' "$OUT/$s.log" && [ "$(grep -ac '^serchk: ' "$OUT/$s.log")" = 2 ] && echo ok || echo bad)"
        [ $s = menu-busy ] && check "$s: the port stays the other program's" "$(has $s '^serchk: port taken bits free')"
        ;;
    bootconf)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/bootconf.hdf"; run $s 400 tools/tests/bootconf-test.txt
        tr -d '\r' <"$OUT/$s.log" | sed 's/\x1b\[[0-9;:?]*[a-zA-Z]//g' >"$OUT/$s.txt"
        check "$s: it shows the settings and the entries" "$(grep -aq '^  default     2   Zenix$' "$OUT/$s.txt" && grep -aq '^  LMB         amigaos$' "$OUT/$s.txt" &&
            grep -aq '^  1  Serial console$' "$OUT/$s.txt" && grep -aq '^The boot menu on ide0p1 (bootmenu 0.1b9)$' "$OUT/$s.txt" && echo ok || echo bad)"
        check "$s: wrong values and settings are refused (2, 2, 2)" "$(has $s '^rc 2 2 2$')"
        check "$s: changed, and the older menu named" "$(grep -aq '^RMB 1$' "$OUT/$s.txt" && grep -aq '^Saved: it counts' "$OUT/$s.txt" && grep -aq 'older than LMB and RMB' "$OUT/$s.txt" && echo ok || echo bad)"
        check "$s: -e asks again after a wrong answer" "$(has $s 'a number of seconds, 0 to 600, please')"
        check "$s: -u brings the new menu, twice does nothing" "$(grep -aq '^bootmenu: 0.1b9 -> ' "$OUT/$s.txt" && grep -aq '^bootzenix: 0.1b9 -> ' "$OUT/$s.txt" && grep -aq '^bootmenu: .* already$' "$OUT/$s.txt" && echo ok || echo bad)"
        check "$s: the restarted menu counts down from the new time" "$(has $s '^Entry 2 (\*) starts in 7 s')"
        python3 tools/ffsread.py "$OUT/bootconf.hdf" --part ZB0 get S/BootMenu.conf "$OUT/bc-new"
        python3 tools/ffsread.py "$OUT/bootconf.hdf" --part ZB0 get bootmenu "$OUT/bc-menu"
        printf 'timeout 7\n# a comment = kept\ndefault 2\nLMB menu\nRMB 1\nSerial console = shell\nZenix = run SYS:zenixboot\nAmiga = partition NOSUCH\n' >"$OUT/bc-want"
        check "$s: only the settings' lines changed" "$(sort "$OUT/bc-want" | cmp -s - <(sort "$OUT/bc-new") && [ "$(tail -n 3 "$OUT/bc-new")" = "$(tail -n 3 "$OUT/bc-want")" ] && echo ok || echo bad)"
        check "$s: the menu program is the new one, byte for byte" "$(cmp -s "$B/bootmenu" "$OUT/bc-menu" && echo ok || echo bad)"
        check "$s: the volume is whole" "$([ "$(python3 tools/ffsread.py "$OUT/bootconf.hdf" --part ZB0 check | tail -1)" = "ok, 0 leaked blocks" ] && echo ok || echo bad)"
        ;;
    menu-left|menu-right|menu-button)
        case $s in menu-left) E="2  Amiga";; menu-right) E="1  Zenix";; *) E="3  Shell";; esac
        printf 'wait Starting [0-9]  [A-Z] 90\nsleep 1\nstop\nsleep 1\n' >"$OUT/$s.txt"
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/$s.hdf"; run $s 120 "$OUT/$s.txt"
        check "$s: the button held starts entry $E, no menu" \
            "$([ "$(grep -a '^Starting ' "$OUT/$s.log" | head -1)" = "Starting $E..." ] && ! grep -aq 'Boot menu' "$OUT/$s.log" && echo ok || echo bad)"
        ;;
    menu-time|menu-alone)       # (alone: no serial port in the emulator at all; the two times are compared below)
        conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' "" 4096 "$OUT/$s.hdf"
        [ $s = menu-alone ] && sed -i '/^serial_port\|^uae_serial/d' "$OUT/$s.fs-uae"
        [ $s = menu-time ] && T=tools/tests/menu-time.txt || T=
        # the run ends 2 s after the entry's file is on the disk (no fixed time: the PC may be busy)
        ( for _ in $(seq 240); do sleep 1; python3 tools/ffsread.py "$OUT/$s.hdf" --part ZB0 ticks t1 >/dev/null 2>&1 && break; done
          sleep 2; touch "$ZENIX_SERIAL.stop" ) &
        W=$!; run $s 240 $T; kill $W 2>/dev/null; wait $W 2>/dev/null; rm -f "$ZENIX_SERIAL.stop"
        t0=$(python3 tools/ffsread.py "$OUT/$s.hdf" --part ZB0 ticks t0) t1=$(python3 tools/ffsread.py "$OUT/$s.hdf" --part ZB0 ticks t1)
        dt=$((${t1:-0} - ${t0:-0}))
        echo "$s: $dt ticks (1/50 s) from before the menu to its entry"; echo $dt >"$OUT/$s.dt"
        check "$s: the 5 s countdown starts the entry" "$([ $dt -ge 250 ] && [ $dt -le 400 ] && echo ok || echo bad)"
        [ -f "$OUT/menu-time.dt" ] && [ -f "$OUT/menu-alone.dt" ] && check "the menu takes the same time with and without a serial port (within 0.2 s)" \
            "$(d=$(($(cat "$OUT/menu-time.dt") - $(cat "$OUT/menu-alone.dt"))); [ ${d#-} -le 10 ] && echo ok || echo bad)"
        ;;
    dcache|dcache-off)
        HDTYPE="uae_mbresmem_size = 64
uae_mmu_model = 68060" conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' 68060 0 "$OUT/$s.hdf"
        run $s 150 tools/tests/zenixboot-test.txt
        if [ $s = dcache ]; then
            check "$s: an unknown DCACHE word is refused before anything is loaded" "$(has $s 'zenixboot: DCACHE=maybe: say OFF, WT')"
            check "$s: DCACHE=WT: the data cache write-through for the 32-bit RAM" \
                "$(has $s '^cache: 68060 (superscalar, branch cache, store buffer), data cache write-through for 0x8000000-0xbffffff, the rest uncached')"
        else
            check "$s: DCACHE=OFF: the data cache stays off" "$(has $s '^cache: instruction cache on, data cache off: DCACHE=OFF')"
        fi
        check "$s: the self-test or nothing, never chip RAM cached" "$(grep -aq 'chip RAM cached' "$OUT/$s.log" && echo bad || echo ok)"
        check "$s: a shell prompt" "$(has $s '^zbok$')"
        check "$s: no panic" "$(grep -aq 'panic' "$OUT/$s.log" && echo bad || echo ok)" ;;
    a1200-030mmu)
        HDTYPE="uae_mmu_model = 68030
uae_fpu_model = 68882" conf $s A1200 '$ZENIX_KICKSTART_DIR/kicka1200.rom' 68030 8192 "$OUT/$s.hdf"
        run $s 150 tools/tests/zenixboot-test.txt
        check "$s: zenixboot loaded the kernel after mmuleft" "$(has $s 'zenixboot [0-9.b]*: loading zenix (')"
        check "$s: the CPU is a 68030" "$(has $s '^cpu: 68030')"
        check "$s: the hand-over switched the translation off: the kernel found none left on" \
            "$(grep -aq "translation was left on" "$OUT/$s.log" && echo bad || echo ok)"
        check "$s: memory protection on (the default, the 68030's MMU passes the probe)" \
            "$(has $s '^mmu: memory protection on: 68030')"
        check "$s: a shell prompt" "$(has $s '^zbok$')"
        check "$s: no panic" "$(grep -aq 'panic' "$OUT/$s.log" && echo bad || echo ok)" ;;
    *) echo "FAIL unknown setup $s" ; pass=0 ;;
    esac
done
echo "logs in $OUT"
exit $((1 - pass))
