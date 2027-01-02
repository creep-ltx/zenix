#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Build the ext2 root disk: rootfs/ plus the programs from build/*.zx as /bin/<name> (zup, zfsd, netd and wasabid
# as /sbin/<name>), and the licence notices of the code from other projects in /usr/share/licenses.
# usage: mkroot.sh out.hdf builddir "prog prog ..." [SIZE] [INODES]
# optional environment: ROOTFS=zenixfs  the same tree on a ZenixFS image (SIZE as 96M; INODES unused; DESIGN D34;
#                       ZFS_BSHIFT=12 its blocks 4 KB whatever the size, as on a big card: tools/ide-speed-test.sh);
#                       FSTAB_FILE=file  installed as /etc/fstab;  MOUNTDIRS="dir dir"  created in the root (mount points)
set -e
OUT="$1"; B="$2"; PROGS="$3"; SIZE="${4:-8M}"; INODES="${5:-512}"
T=$(mktemp -d)
# the image is built as a temporary file next to the output and moved into place only when mke2fs and e2fsck
# succeeded: a failure (the programs no longer fit, say) must not leave a half-written image that the next make
# takes for up to date. Any failure also removes the staging directory.
TMPOUT="$OUT.tmp.$$"
HELD="$TMPOUT.held"
trap 'rm -rf "$T" "$TMPOUT" "$HELD"' EXIT
cp -r "$(dirname "$0")/../rootfs/." "$T/"
# root's home (owner 2026-10-31): /root in a release build, / in a test build (tools/mkzup.py release_passwd)
[ -z "$ZENIX_RELEASE" ] || python3 "$(dirname "$0")/mkzup.py" release-passwd > "$T/etc/passwd"
[ -n "$NOTESTS" ] || mkdir -p "$T/root"
[ -n "$NOTESTS" ] && rm -rf "$T/tests"      # NOTESTS=1: leave the test scripts out (the small RAM-disk image)
if [ -n "$NOTESTS" ]; then                  # and the font folders (the desktop package brings them) and the
    rm -rf "$T/usr/share/fonts" "$T/usr/share/keymaps"     # keymaps (sysutils' with keymap, D70 stage 12), with
    rmdir "$T/usr/share" "$T/usr" 2>/dev/null || true       # the folders left empty
    case " $3 " in *" zdesk "*) ;; *) rm -rf "$T/etc/zdesk" ;; esac      # and the desktop's settings without the desktop
fi
# LEAN=1 (the mount tests' RAM disk, whose free blocks are the room those tests write into): no desktop settings
# (/etc/zdesk: there is no desktop on it, 13 blocks), and /lost+found in one block instead of mke2fs's twelve (below)
[ -z "$LEAN" ] || rm -rf "$T/etc/zdesk" "$T/etc/keymap"   # (and the keymap's file: keymap is not on it)
if [ -n "$LEAN" ]; then     # (nor files that set nothing, all comments: a missing one means the same; nor the login screen's without it)
    for f in screen colors daemons; do grep -qv '^[[:space:]]*\(#\|$\)' "$T/etc/$f" || rm -f "$T/etc/$f"; done
    case " $PROGS " in *" dlogin "*) ;; *) rm -f "$T/etc/dlogin" ;; esac
fi
# the eleven corrupt programs mem.sh feeds to the loader (tools/mkbadzexe.py), with the scripts, so mem.sh also runs on
# a real machine's card (2026-10-24: on the A1200 they were missing and the check passed for the wrong reason)
if [ -z "$NOTESTS" ] && [ -f "$B/hello.zx" ]; then
    python3 "$(dirname "$0")/mkbadzexe.py" "$B/hello.zx" "$T/tests" >/dev/null && chmod 755 "$T"/tests/badzexe*
fi
# programs with shared code for the D13 tests (tools/pure-test.sh), only in the test directory (not commands): hello
# and crash built as ZEX2 (and sigtest, for D16's handlers in shared code: tools/signal-test.sh), a second hello whose text says HELLO (an updated program), and the corrupt ZEX2 files
# (NOPURE=1: not these, the mount tests' small floppy has no room)
if [ -z "$NOTESTS" ] && [ -z "$NOPURE" ] && [ -f "$B/hello.pzx" ] && [ -f "$B/crash.pzx" ]; then
    cp "$B/hello.pzx" "$T/tests/hellopure"
    cp "$B/crash.pzx" "$T/tests/crashpure"
    [ -f "$B/sigtest.pzx" ] && cp "$B/sigtest.pzx" "$T/tests/sigtestpure" && chmod 755 "$T/tests/sigtestpure"   # D16: handlers in shared code
    python3 -c 'import sys; d = open(sys.argv[1], "rb").read(); assert d.count(b"hello from pid") == 1
open(sys.argv[2], "wb").write(d.replace(b"hello from pid", b"HELLO from pid"))' "$B/hello.pzx" "$T/tests/hellopure2"
    python3 "$(dirname "$0")/mkbadzexe.py" "$B/hello.pzx" "$T/tests" >/dev/null
    chmod 755 "$T"/tests/hellopure* "$T"/tests/crashpure "$T"/tests/badzex2*
fi
mkdir -p "$T/bin" "$T/tmp"
for p in $PROGS; do
    name=$(echo "$p" | sed 's/^mkfs_/mkfs./; s/^fsck_/fsck./')    # mkfs_ext2 -> mkfs.ext2
    dir=bin; case $p in zup|zfsd|netd|wasabid|nfscd|fatd|ffsd|pfs3d|iso9660d|exfatd|displayd|dlogin|sndd|usbd|gfxcard|keyringd) dir=sbin; mkdir -p "$T/sbin";; esac  # the updater (D15), the servers (D19)
    case $p in drv-*) dir=sbin/net; name=${p#drv-}; mkdir -p "$T/sbin/net";; esac   # the network's drivers (D19 step 7)
    case $p in displayd-nortg) dir=sbin; name=displayd; mkdir -p "$T/sbin";; esac   # the demo floppies' displayd without RTG (Makefile)
    cp "$B/$p.zx" "$T/$dir/$name"
    chmod 755 "$T/$dir/$name"
done
# the box (DESIGN D25 revision 3, 2.2; BOX="NAME ..." in the environment): those commands become hard links to one
# copy of build/box.zx, in /bin (the demo floppy; `make BOX=1` for the test image of tools/box-test.sh)
if [ -n "$BOX" ]; then
    first=""
    for n in $BOX; do
        rm -f "$T/bin/$n"
        if [ -z "$first" ]; then first=$n; cp "$B/box.zx" "$T/bin/$n"; chmod 755 "$T/bin/$n"
        else ln "$T/bin/$first" "$T/bin/$n"; fi
    done
fi
# the notices the licences of lwIP (BSD-3, in netd) and miniz (MIT, in gzip and zup) ask to travel with the programs
# (owner decision, DESIGN D19 2026-10-27): on every image that carries one of those programs; the base package
# carries them too (tools/mkzup.py)
lic() { mkdir -p "$T/usr/share/licenses"; cp "$(dirname "$0")/../$1" "$T/usr/share/licenses/$2"; }
case " $PROGS " in *" netd "*) lic net/lwip/COPYING lwIP;; esac
case " $PROGS " in *" gzip "*|*" zup "*) lic user/miniz/LICENSE miniz;; esac
case " $PROGS " in *" rz "*) lic user/xfer/LICENSE zmodem;; esac
# the TrueType font (DESIGN D51) with its notice (BSD-3), where the images keep the font folders (not the RAM disk's)
# MicroKnight 7/7 (by luNix), the desktop's font on the chipset when none is chosen, as the desktop package has it
if [ -d "$T/usr/share/fonts/amiga" ]; then cp -r "$(dirname "$0")"/../display/fonts/microknight7* "$T/usr/share/fonts/amiga/"; fi
if [ -d "$T/usr/share/fonts/truetype" ]; then cp "$(dirname "$0")/../display/ttf/go.ttf" "$T/usr/share/fonts/truetype/"
    lic display/ttf/gofont.LICENSE gofont; fi
# Sumi, Maki, Markdown, Ahiru (ports/PROG): the notices of the owner's MIT code in them, their own and the text-UI library's
# (named as their packages name them, tools/mkzup.py FAMILY_LICENSES: one file one package)
case " $PROGS " in *" sumi "*) lic ports/sumi/upstream/LICENSE sumi; lic ports/tui/upstream/LICENSE tui;; esac
case " $PROGS " in *" maki "*) lic ports/maki/upstream/LICENSE maki; lic ports/tui/upstream/LICENSE maki-tui;; esac
case " $PROGS " in *" markdown "*) lic ports/markdown/upstream/LICENSE markdown; lic ports/tui/upstream/LICENSE markdown-tui;; esac
case " $PROGS " in *" ahiru "*) lic ports/ahiru/upstream/LICENSE ahiru; lic ports/tui/upstream/LICENSE ahiru-tui;; esac
case " $PROGS " in *" ctop "*) lic ports/ctop/upstream/LICENSE ctop; lic ports/tui/upstream/LICENSE ctop-tui;; esac
case " $PROGS " in *" lua "*) lic ports/lua/upstream/LICENSE lua;; esac
case " $PROGS " in *" make "*) lic ports/pdpmake/upstream/LICENSE make;; esac
case " $PROGS " in *" tcc "*) lic ports/tcc/upstream/COPYING tcc;; esac
# the games (ports/frotz, ports/bsdgames, games/; tools/mkzup.py's family games): their notices, and their data, score
# files and Lua games as the package holds them (mkzup.py stage), on an image with the games
case " $PROGS " in *" frotz "*) lic ports/frotz/upstream/COPYING frotz; lic ports/frotz/stories/README devours;; esac
case " $PROGS " in *" robots "*) lic ports/bsdgames/LICENSE bsdgames;; esac
# the TLS helper of irc, mail and wget (DESIGN D58, D59; audit 2026-11-23 OS-12), as its package tls holds it, on an
# image with any of them
case " $PROGS " in *" irc "*|*" mail "*|*" wget "*) python3 "$(dirname "$0")/mkzup.py" stage tls "$T" "$B";; esac
case " $PROGS " in *" frotz "*|*" robots "*) python3 "$(dirname "$0")/mkzup.py" stage games "$T" "$B";; esac
# the development package's C library, start-up code and headers (DESIGN D52 section 2) with tcc, zld, zas and zdb on
# the full images (PKGDB): the whole package, so zpkg owns and updates its files (the full audit, FA-7)
if [ -n "$PKGDB" ]; then case " $PROGS " in *" tcc "*) python3 "$(dirname "$0")/mkzup.py" stage devel "$T" "$B" || exit 1;; esac; fi
# the picture decoders (DESIGN D70 stage 10: the package desktop's /lib/img, show's JPEG, PNG and BMP) with show on the
# full images (PKGDB): as the package holds them
if [ -n "$PKGDB" ]; then case " $PROGS " in *" show "*) python3 "$(dirname "$0")/mkzup.py" stage desktop "$T" "$B" || exit 1;; esac; fi
# the C library's notice (picolibc, BSD-style licences file by file, DESIGN D27 3.2) on the full images, as the base
# package; and its test program in /tests
# (only the stanzas of the files Zenix builds and the licence texts they name, tools/picolibc-notice.py: 124 KB, not
# the 237 KB list of all of picolibc; on every image since the audit of 2026-12-24, on the demo floppies before)
if [ -z "$NOMAN" ]; then
    mkdir -p "$T/usr/share/licenses"
    python3 "$(dirname "$0")/picolibc-notice.py" "$(dirname "$0")/../libc/picolibc" "$T/usr/share/licenses/picolibc" || exit 1
fi
if [ -z "$NOTESTS" ] && [ -f "$B/libctest.zx" ]; then cp "$B/libctest.zx" "$T/tests/libctest" && chmod 755 "$T/tests/libctest"; fi
if [ -z "$NOTESTS" ] && [ -f "$B/libctest.pzx" ]; then cp "$B/libctest.pzx" "$T/tests/libctestpure" && chmod 755 "$T/tests/libctestpure"; fi
# Lua's stack probe build (DESIGN D52 9) beside the Lua test scripts
if [ -z "$NOTESTS" ] && [ -f "$B/lua-probe.zx" ] && [ -d "$T/tests/lua" ]; then cp "$B/lua-probe.zx" "$T/tests/lua/luaprobe" && chmod 755 "$T/tests/lua/luaprobe"; fi
# make's stack probe build (DESIGN D52 4) beside its test Makefiles
if [ -z "$NOTESTS" ] && [ -f "$B/make-probe.zx" ] && [ -d "$T/tests/make" ]; then cp "$B/make-probe.zx" "$T/tests/make/makeprobe" && chmod 755 "$T/tests/make/makeprobe"; fi
# DESIGN D65: the graphics cards' drivers (kernel code /sbin/gfxcard hands to the kernel at boot); not on the demo floppies
# (nor, NOCARD=1, on the RAM disks of the install, RAM-boot and mount-test floppies, which have no gfxcard to hand them over)
if [ -z "$DEMO$NOCARD" ] && ls "$B"/*.card >/dev/null 2>&1; then mkdir -p "$T/lib/card" && cp "$B"/*.card "$T/lib/card/"; fi
# DESIGN D68: the debugger's kernel part (base's /lib/zdb/dbg.kmod) wherever zdb is
case " $PROGS " in *" zdb "*)
    if [ -f "$B/dbg.kmod" ]; then mkdir -p "$T/lib/zdb" && cp "$B/dbg.kmod" "$T/lib/zdb/"
    else echo "mkroot: $B/dbg.kmod missing: zdb on this image has no kernel part (make $B/kernel.elf)" >&2; exit 1; fi ;;
esac
# DESIGN D105 step 2: the kernel's FPSP parts for a real 68040 or 68060 (base's; not on the floppies, whose root is a RAM
# disk on every machine), Motorola's notice with them
if [ -z "$DEMO$NOCARD" ] && [ -f "$B/fpsp040.kmod" ] && [ -f "$B/fpsp060.kmod" ]; then
    mkdir -p "$T/lib/fpu" && cp "$B/fpsp040.kmod" "$B/fpsp060.kmod" "$T/lib/fpu/"
    [ -z "$NOMAN" ] && lic user/zine/msp/060/README kernel-m68060fpsp && lic user/zine/msp/040/README kernel-m68040fpsp
fi
# ZINE (DESIGN D29): its blob, the small AmigaOS /bin/zine loads (only on images with /bin/zine), and on test images
# the null blob and the test programs (AmigaOS hunk executables written for the purpose) in /tests/zine
if [ -f "$B/zine.blob" ] && [ -f "$T/bin/zine" ]; then mkdir -p "$T/lib/zine" && cp "$B/zine.blob" "$T/lib/zine/"; fi
if [ -f "$B/guest.zx" ] && [ -f "$T/bin/zine" ]; then mkdir -p "$T/lib/zine" && cp "$B/guest.zx" "$T/lib/zine/guest" && chmod 755 "$T/lib/zine/guest"; fi   # D57: guest mode
if [ -d "$B/zlibs" ] && [ -f "$T/bin/zine" ]; then mkdir -p "$T/lib/zine/libs" && cp "$B"/zlibs/*.library "$B"/zlibs/*.device "$T/lib/zine/libs/"; fi   # D57 14.4: on demand (17.6: devices too)
if [ -f "$B/zlibs/zenix.audio" ] && [ -f "$T/bin/zine" ]; then mkdir -p "$T/lib/zine/ahi/AHI" "$T/lib/zine/ahi/AudioModes" && cp "$B/zlibs/zenix.audio" "$T/lib/zine/ahi/AHI/" && cp "$B/zlibs/ZENIX" "$T/lib/zine/ahi/AudioModes/"; fi   # D141: what ahi.device plays through
if [ -f "$B/zprefix.zx" ] && [ -f "$T/bin/zine" ]; then cp "$B/zprefix.zx" "$T/lib/zine/prefix" && chmod 755 "$T/lib/zine/prefix"; fi   # D57 15.3: zine install
if [ -f "$B/zneed.zx" ] && [ -f "$T/bin/zine" ]; then cp "$B/zneed.zx" "$T/lib/zine/need" && chmod 755 "$T/lib/zine/need"; fi   # D57 24: asks for a missing file
if [ -f "$B/diskstart" ] && [ -f "$T/bin/zine" ]; then cp "$B/diskstart" "$T/lib/zine/diskstart"; fi   # D138: starts a set of disks
# and its CPU support packages (d29 16.14: Motorola's 68060 and 68040 packages, their notice with them); not on the
# demo floppies, whose root is a RAM disk on every machine (102 KB more for the 68040/060 alone; zup adds them)
if [ -z "$DEMO" ] && [ -f "$B/sp060" ] && [ -f "$B/sp040" ] && [ -f "$T/bin/zine" ]; then
    cp "$B/sp060" "$B/sp040" "$T/lib/zine/"
    [ -z "$NOMAN" ] && lic user/zine/msp/060/README m68060sp && lic user/zine/msp/040/README m68040fpsp
fi
if [ -z "$NOTESTS" ] && [ -f "$B/zine-null.blob" ] && [ -d "$B/zinetests" ]; then
    mkdir -p "$T/tests/zine" && cp "$B/zine-null.blob" "$T/tests/zine/null.blob" && { [ ! -f "$B/zine-trace.blob" ] || cp "$B/zine-trace.blob" "$T/tests/zine/trace.blob"; } && cp "$B"/zinetests/z[a-z]* "$T/tests/zine/" && { ! ls "$B"/zinetests/g[a-z]* >/dev/null 2>&1 || cp $(ls "$B"/zinetests/g[a-z]* | grep -v '\.o$') "$T/tests/zine/"; }
    rm -f "$T"/tests/zine/*.o
    cp "$(dirname "$0")/tests/zine/null20" "$(dirname "$0")/tests/zine/zfix16" "$(dirname "$0")/tests/zine/zfix17" "$(dirname "$0")/tests/zine/zprep17" "$(dirname "$0")/tests/zine/zargu" "$(dirname "$0")/tests/zine/gprojicon" "$T/tests/zine/"
    cp "$B/zinetests/zexit" "$T/tests/zine/zexit-with-a-name-longer-than-31-bytes"   # the name in full (2026-10-31)
    if [ -d "$B/zinetests/big" ]; then mkdir -p "$T/tests/zinebig" && cp "$B"/zinetests/big/* "$T/tests/zinebig/"; fi   # d29 16.12
    # D57 step (c): freely licensed Aminet programs a test fetched into its own build folder (tools/aminet-fetch.sh;
    # never in the repository), in /tests/aminet
    if [ -d "$B/zinetests/aminet" ]; then mkdir -p "$T/tests/aminet" && cp -r "$B"/zinetests/aminet/. "$T/tests/aminet/"; fi
    if [ -d "$B/zinetests/lean" ]; then mkdir -p "$T/tests/zinelean" && cp "$B"/zinetests/lean/* "$T/tests/zinelean/"; fi   # d29 16.19
fi
# zinstall's boot partition programs (DESIGN D35) on the full images, as its package (the RAM disk of the install floppies has them on the set)
if [ -z "$NOMAN" ] && [ -f "$T/bin/zinstall" ] && [ -f "$B/zenixboot" ]; then
    mkdir -p "$T/lib/zinstall" && cp "$B/bootmenu" "$B/zenixboot" "$T/lib/zinstall/" && chmod 644 "$T"/lib/zinstall/*
fi
# the text-UI library's test program (ports/tui) and the notice of the owner's MIT code in it, which travels with it
if [ -z "$NOTESTS" ] && [ -f "$B/fputorture.zx" ]; then
    cp "$B/fputorture.zx" "$T/tests/fputorture" && chmod 755 "$T/tests/fputorture"    # D105: the FPU test
fi
if [ -z "$NOTESTS" ] && [ -f "$B/tuitest.zx" ]; then
    cp "$B/tuitest.zx" "$T/tests/tuitest" && chmod 755 "$T/tests/tuitest" && lic ports/tui/upstream/LICENSE tui
fi
# AmigaOS bitmap fonts made for the desktop's font test (tools/mkamifont.py: Zenix's own blocks, nobody else's
# font) in /tests/fonts, copied into /usr/share/fonts/amiga by tools/font-test.sh; only in images with the tests and
# the font folder (a few KB)
if [ -z "$NOTESTS" ] && [ -d "$T/usr/share/fonts/amiga" ]; then
    python3 "$(dirname "$0")/mkamifont.py" fonts "$T/tests/fonts"
fi
# pictures made for the picture viewer's test (tools/mkpics.py: blocks, ramps and dots worked out from numbers,
# nobody's pictures) in /tests/pics, read by tools/show-test.sh; in images with the tests and the desktop (show built)
if [ -z "$NOTESTS" ] && [ -f "$B/show.zx" ] && [ -d "$T/usr/share/fonts/amiga" ]; then
    python3 "$(dirname "$0")/mkpics.py" pics "$T/tests/pics"
    python3 "$(dirname "$0")/mkpics.py" ham8 "$T/tests/pics8"     # (D55: show -s, a HAM8 screen; its own folder)
fi
# the PC font (DESIGN D20 4.2) on the full images (those with manual pages), with its notice, as the base package;
# the Unicode font (DESIGN D28 6, made from the same font_8x8.c and Zenix's own glyphs) beside it
if [ -z "$NOMAN" ] && [ -f "$B/cp437-8x8.psf" ]; then
    mkdir -p "$T/usr/share/consolefonts"
    cp "$B/cp437-8x8.psf" "$T/usr/share/consolefonts/"
    lic tools/font_8x8.COPYING font_8x8
fi
for f in zenix-8x8 microknight7; do
    if [ -z "$NOMAN" ] && [ -f "$B/$f.zcf" ]; then
        mkdir -p "$T/usr/share/consolefonts"
        cp "$B/$f.zcf" "$T/usr/share/consolefonts/"
        [ $f = zenix-8x8 ] || lic display/fonts/$f.COPYING $f
    fi
done
# the root certificates (DESIGN D21 8.1) and the owner's own folder for more, on the full images, as the base package
if [ -z "$NOMAN" ] && [ -f "$B/anchors" ]; then
    mkdir -p "$T/etc/ssl/local"
    cp "$B/anchors" "$T/etc/ssl/anchors"
    lic tools/certdata.COPYING certdata
fi
case " $PROGS " in *" ssh "*|*" wget "*|*" cryptotest "*) lic crypto/bearssl/LICENSE BearSSL; lic crypto/monocypher/LICENCE Monocypher;; esac
case " $PROGS " in *" ssh "*|*" ssh-keygen "*) lic crypto/openssh/LICENCE OpenSSH-bcrypt;; esac
if [ -z "$NOMAN" ]; then          # NOMAN=1: leave the manual pages out (small install / test images)
    mkdir -p "$T/usr/man"
    cp "$(dirname "$0")/../docs/man/"*.txt "$T/usr/man/"      # the manual pages live in docs/man
    python3 "$(dirname "$0")/mkman.py" "$T/usr/man.gen" $PROGS
    for f in "$T"/usr/man.gen/*.txt; do b=$(basename "$f"); [ -e "$T/usr/man/$b" ] || cp "$f" "$T/usr/man/$b"; done
    rm -rf "$T/usr/man.gen"
fi
# a second name for a program, only where the program is on this image (a small image leaves some out: no dead links)
alias_of() { [ -e "$T/bin/$1" ] && ln -s "$1" "$T/bin/$2"; true; }
alias_of less more                                                 # more is less
alias_of gzip gunzip; alias_of gzip zcat; alias_of chown chgrp; alias_of pgrep pkill; alias_of reboot bootamigaos; alias_of reboot halt; alias_of reboot poweroff; alias_of reboot shutdown
alias_of ifconfig ifup; alias_of ifconfig ifdown                   # ifup and ifdown are ifconfig (DESIGN D19 6.4)
alias_of rz sz                                                     # sz is rz (DESIGN D20 5)
alias_of unlha unlzx                                               # one program, by its name (DESIGN D33)
alias_of screenprefs conprefs; alias_of screenprefs deskprefs     # the screen's settings before D62: other names of screenprefs
# the package database (DESIGN D15): the manifest of every package of this build (make packages) whose files this
# image holds exactly as the manifest says, so the first update knows what is installed (tools/mkzup.py installdb).
# PKGDB=1: the full images only (the Makefile sets it for zenix.hdf and root-card.img)
if [ -n "$PKGDB" ] && [ -f "$B/pkg/list" ]; then
    mkdir -p "$T/var/lib/zpkg" "$T/var/cache/zpkg"
    python3 "$(dirname "$0")/mkzup.py" installdb "$T" "$B/pkg" "$T/var/lib/zpkg"
    # the games' files are staged above from mkzup.py's own list: a mismatch would leave the package out unseen
    case " $PROGS " in *" frotz "*) [ -f "$T/var/lib/zpkg/games.manifest" ] ||
        { echo "mkroot.sh: the games package's files are not on the image as the package has them" >&2; exit 1; };; esac
    case " $PROGS " in *" tcc "*) [ -f "$T/var/lib/zpkg/devel.manifest" ] ||
        { echo "mkroot.sh: the devel package's files are not on the image as the package has them" >&2; exit 1; };; esac
fi
# the demo floppy's root (DESIGN D25 revision 3, 4.1 and 7.2; DEMO=dd or DEMO=hd, from tools/mkdemo.sh): no test
# files, the demo's own files over the tree (tools/demo/: /etc's differences, the session, the welcome), the manual
# pages of what is on this disk only, and on the DD disk no root certificates (no wget there)
if [ -n "$DEMO" ]; then
    rm -rf "$T/home/t" "$T/home/readme.txt" "$T/etc/autologin" "$T/root"
    cp -r "$(dirname "$0")/demo/." "$T/"
    mkdir -p "$T/root"
    if [ -d "$T/usr/man" ]; then
        for f in "$T"/usr/man/*.txt; do
            n=$(basename "$f" .txt)
            case " demo boot random " in *" $n "*) continue;; esac
            [ -e "$T/bin/$n" ] || [ -e "$T/sbin/$n" ] || [ -e "$T/sbin/net/$n" ] || rm -f "$f"
        done
    fi
    [ -e "$T/bin/wget" ] || rm -rf "$T/etc/ssl" "$T/usr/share/licenses/certdata"
    # the Zenix menu without the programs this disk lacks (screenprefs, D62; mouseprefs, D61)
    [ -e "$T/bin/screenprefs" ] || sed -i '/= *screenprefs/d' "$T/etc/zdesk/menu"
    [ -e "$T/bin/mouseprefs" ] || sed -i '/= *mouseprefs *$/d' "$T/etc/zdesk/menu"
    [ -e "$T/bin/files" ] || sed -i 's/= *files *$/= term -e ahiru/' "$T/etc/zdesk/menu" "$T/etc/zdesk/icons"
fi
# no image ever ships a random seed (DESIGN D19 9.3): every copy of it (a card, the demo floppy) would start with the
# same one. Boot writes the machine's own at its first start.
if [ -e "$T/var/lib/random-seed" ]; then echo "mkroot.sh: refusing to put a random seed (var/lib/random-seed) on an image" >&2; exit 1; fi
[ -z "$FSTAB_FILE" ] || cp "$FSTAB_FILE" "$T/etc/fstab"
for d in $MOUNTDIRS; do mkdir -p "$T/$d"; done
rm -f "$TMPOUT"
if [ "$ROOTFS" = zenixfs ]; then                # the same tree and modes on ZenixFS; the tool writes everything as uid 0
    Z="$(cd "$(dirname "$0")/.." && pwd)/zenixfs/build/zenixfs-tool"
    [ -x "$Z" ] || make -s -C "$(dirname "$0")/../zenixfs" build/zenixfs-tool
    mkdir -p "$T/home/user" "$T/home/guest"
    chmod 1777 "$T/tmp"
    [ ! -d "$T/root" ] || chmod 700 "$T/root"
    chmod 4755 "$T/bin/su" "$T/bin/sudo" "$T/bin/passwd" "$T/bin/reboot"
    [ ! -f "$T/bin/zine" ] || chmod 4755 "$T/bin/zine"
    chmod 644 "$T/etc/passwd" "$T/etc/group" "$T/etc/svctab" "$T/etc/daemons"
    "$Z" mkfs "$TMPOUT" "${SIZE%M}" -l zenix-root ${ZFS_BSHIFT:+-b $ZFS_BSHIFT} >/dev/null
    "$Z" put "$TMPOUT" -r "$T" /
    "$Z" chown "$TMPOUT" 1000 100 /home/user
    "$Z" chown "$TMPOUT" 1001 100 /home/guest
    "$Z" fsck "$TMPOUT" >/dev/null
    mv -f "$TMPOUT" "$OUT"
    echo "$OUT: ZenixFS root, $(echo $PROGS | wc -w) programs"
    exit 0
fi
# SIZE=auto (the demo floppy's RAM disk): what the tree takes in 1 KB blocks (each file's blocks once, hard links
# counted once, an indirect block past 12 KB and one more each 256 KB, a block a directory, the inode table), and
# FREE_K more (the visitor's room, default 256); INODES=auto: the tree's files and directories and 64 more
if [ "$SIZE" = auto ]; then
    used=$(find "$T" -type f -printf '%i %s\n' | sort -u | awk '{ b += int(($2 + 1023) / 1024); if ($2 > 12288) b += 1 + int($2 / 262144) } END { print b + 0 }')
    ndirs=$(find "$T" -type d | wc -l)
    nfiles=$(find "$T" | wc -l)
    [ "$INODES" != auto ] || INODES=$((nfiles + 64))
    SIZE=$(( (used + ndirs + INODES / 8 + 64 + ${FREE_K:-256} + 3) & ~3 ))K
fi
# revision 0: the original ext2, 128-byte inodes, no optional features
# ownership and modes under fakeroot, so the image holds uid 0 (not whoever runs the build): root owns everything,
# /tmp is sticky and open to all, a normal user has a home, su and passwd are set-user-id root
mkdir -p "$T/home/user" "$T/home/guest"
# The same files give the same image, byte for byte (audit 2026-12-24 SYS-13: zenix.hdf was the one output of the
# build that differed between two builds, in its ext2 times, volume id and hash seed). ZENIX_IMAGE_EPOCH (the
# Makefile's BUILD_DATE: the first day of the month of the newest commit) is every time in the image (mke2fs and
# debugfs take SOURCE_DATE_EPOCH for the filesystem's own times and for files newer than it, which all are); the
# volume id and the hash seed are made from the files' names and sizes. Without the variable: as before, now.
ID_OPTS=""; ID_SEED=""
if [ -n "$ZENIX_IMAGE_EPOCH" ] && [ "$ZENIX_IMAGE_EPOCH" != 0 ]; then
    SOURCE_DATE_EPOCH=$ZENIX_IMAGE_EPOCH; export SOURCE_DATE_EPOCH
    idsum=$( { echo "$SIZE $INODES"; (cd "$T" && find . -printf '%P %s %l\n' | LC_ALL=C sort); } | sha256sum)
    ID_OPTS="-U $(echo "$idsum" | sed 's/^\(.\{8\}\)\(.\{4\}\).\(.\{3\}\).\(.\{3\}\)\(.\{12\}\).*/\1-\2-4\3-8\4-\5/')"
    ID_SEED=",hash_seed=$(echo "$idsum" | sed 's/^.\{32\}\(.\{8\}\)\(.\{4\}\).\(.\{3\}\).\(.\{3\}\)\(.\{12\}\).*/\1-\2-4\3-8\4-\5/')"
fi
export ID_OPTS ID_SEED
# LEAN=1: one program waits until /lost+found is one block (below): mke2fs's own takes 12 KB while it fills the image,
# room the finished image has no use for (2026-12-31: the install floppy's RAM disk had 10 KB free and could not be made)
hold=""
if [ -n "$LEAN" ] && [ -f "$T/bin/fsck.ext2" ]; then hold=/bin/fsck.ext2; mv "$T$hold" "$HELD"; fi
fakeroot sh -c '
    chown -R 0:0 "$1"
    chown 1000:100 "$1/home/user"
    chown 1001:100 "$1/home/guest"
    chmod 1777 "$1/tmp"
    [ ! -d "$1/root" ] || chmod 700 "$1/root"
    for f in su sudo passwd reboot; do [ ! -f "$1/bin/$f" ] || chmod 4755 "$1/bin/$f"; done   # (a small image may lack them)
    [ ! -f "$1/bin/zine" ] || chmod 4755 "$1/bin/zine"     # root and the group zine (zine checks it)
    for f in passwd group svctab daemons; do [ ! -f "$1/etc/$f" ] || chmod 644 "$1/etc/$f"; done   # (LEAN: no daemons)
    mke2fs -q -t ext2 -E "revision=0$ID_SEED" $ID_OPTS -b 1024 -N "$2" -d "$1" -F "$3" "$4"
' sh "$T" "$INODES" "$TMPOUT" "$SIZE"
# LEAN=1: mke2fs makes /lost+found 12 KB so that e2fsck need not grow it; fsck.ext2 grows a directory as any write
# does (and makes /lost+found when it is missing), so one block serves (11 blocks back on the small image)
if [ -n "$LEAN" ]; then
    debugfs -w -R "rmdir lost+found" "$TMPOUT" >/dev/null 2>&1
    debugfs -w -R "mkdir lost+found" "$TMPOUT" >/dev/null 2>&1
    debugfs -w -R "sif lost+found mode 040700" "$TMPOUT" >/dev/null 2>&1
    [ "$(debugfs -R "stat lost+found" "$TMPOUT" 2>/dev/null | grep -c 'Size: 1024')" = 1 ] ||
        { echo "mkroot.sh: LEAN: /lost+found was not remade in one block" >&2; exit 1; }
    if [ -n "$hold" ]; then     # (debugfs answers 0 whatever happens: the file is read back)
        debugfs -w -R "write $HELD $hold" "$TMPOUT" >/dev/null 2>&1
        for f in "mode 0100755" "uid 0" "gid 0"; do debugfs -w -R "sif $hold $f" "$TMPOUT" >/dev/null 2>&1; done
        debugfs -R "cat $hold" "$TMPOUT" 2>/dev/null | cmp -s - "$HELD" ||
            { echo "mkroot.sh: LEAN: $hold did not fit the image ($SIZE)" >&2; exit 1; }
    fi
fi
e2fsck -fn "$TMPOUT" >/dev/null
mv -f "$TMPOUT" "$OUT"
echo "$OUT: ext2 root, $(echo $PROGS | wc -w) programs, $(dumpe2fs -h "$OUT" 2>/dev/null | awk -F: '/^Free blocks/ { f = $2 } /^Block count/ { n = $2 } END { printf "%d of %d blocks free", f, n }')"
