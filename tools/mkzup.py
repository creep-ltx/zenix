#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenix update bundles and packages (DESIGN D15, docs/d15-self-updates.md; the formats in docs/architecture.md
section 3, "Updates"). The bundle and the manifest are frozen formats (CLAUDE.md): they only grow, at the end.

  mkzup.py packages BUILD "UAPPS"        the standard packages from a build: BUILD/pkg/NAME.manifest + NAME.tgz
                                         (zup and base, the base group; the families of FAMILIES and base-man,
                                         DESIGN D22 8.4.4; the version from kernel/version.h, or ZVNUM/ZVSTR;
                                         the string: the base group's the system's, another package's its
                                         series x.y, tools/pkgseries or ZENIX_SERIES: mkrepo.py adds .z, D86)
  mkzup.py pkg OUTDIR NAME VNUM VSTR [--group G] [--dep NAME:VNUM]... [--desc TEXT] [--takes NAME]... ENTRY...
        one package from explicit entries (the tests): f:MODE:UID:GID:SRC:/PATH (a file), c:... (a config file the
        owner may edit), l:TARGET:/PATH (a symbolic link), d:MODE:UID:GID:/PATH (a directory)
  mkzup.py bundle OUT --kernel FILE [--version V --vstr S --date YYYYMMDD --channel C (default test; release channels: testing, stable) --min V] PKGDIR NAME...
        a bundle: the kernel as boot/zenix and the named packages (each pkg/NAME.manifest + pkg/NAME.tgz); the
        version defaults to the packages' and must be the one the kernel image carries (its "ZVER" record);
        --base-only refuses a package that is not in the group "base" (DESIGN D22 3.1: a system bundle carries the
        base group only; tools/mkrepo.py always asks for it)
  mkzup.py bundle OUT --no-kernel [--channel C --min V --date YYYYMMDD] PKGDIR NAME
        a package bundle (DESIGN D22 3.1): exactly one package, no kernel; the version and its string are the
        package's, the minimum base its "depends base" line's (else 0) unless --min says
  mkzup.py move PKGDIR /PATH FROM TO            tests: an entry and its bytes moved from package FROM to TO
  mkzup.py repack PKGDIR NAME /PATH=HOSTFILE...   rebuild package NAME with these files' contents (a new path is
                                         added as a file, mode 755) - for test bundles that change something
  mkzup.py check FILE                    every range and SHA-256 of a bundle; exit 1 with the reason if one is wrong
  mkzup.py list FILE                     the header and the parts
  mkzup.py stage FAMILY STAGE BUILD      a family's other files (FAMILY_EXTRA) into a staging tree, as its package
  mkzup.py installdb STAGE PKGDIR DEST   the manifests of the packages whose every entry is in the staging tree STAGE
                                         as the manifest says, into DEST (/var/lib/zpkg of a root image; mkroot.sh)

Manifest lines added by DESIGN D22 (growth; older readers ignore them): "desc TEXT" (one line, at most 72
printable characters) and "takes OTHER" (8.4.4), after the dependencies.

Bundle (big-endian): a 96-byte header ("ZUP1", format 1, header size 96, version number, version string[16], date,
minimum installed base version, channel[8], TOC offset, TOC entries, total size, flags 0, SHA-256 over header bytes
0-63 and the TOC), the TOC (80 bytes an entry: name[40], offset, size, SHA-256), then the parts, each at a 16-byte
boundary. Package: a manifest (text, "zpkg 1" first) and a tar.gz (ustar) of its files in manifest order.
"""
import gzip
import hashlib
import io
import os
import shutil
import re
import stat
import struct
import sys
import tarfile
import tempfile
import subprocess

HDR = 96
TOCE = 80
MAXPARTS = 64
MAXSIZE = 16 << 20                       # zenixboot refuses a bigger bundle
PATHMAX = 55                             # a path plus ".zup-new" fits zup's 63 (user/zpkgfmt.h, ZF_PMAX), which older zups have
NAME_RE = re.compile(rb'^(boot|pkg)/[A-Za-z0-9._-]+$')
PATH_RE = re.compile(r'^/[A-Za-z0-9._+/-]+$')
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def die(msg):
    sys.stderr.write("mkzup: %s\n" % msg)
    sys.exit(1)


def series():
    """x.y of every version string: kernel/version.h's ZENIX_SERIES (DESIGN D86)"""
    t = open(os.path.join(ROOT, "kernel", "version.h")).read()
    return re.search(r'#define ZENIX_SERIES "([0-9]+\.[0-9]+)"', t).group(1)


def version_h():
    """the number and string of kernel/version.h (the string: the series), unless ZVNUM / ZVSTR are set (a release's
    system string, tools/mkrepo.py nextsys; a test build's own)"""
    t = open(os.path.join(ROOT, "kernel", "version.h")).read()
    n = re.search(r'#define ZENIX_VNUM (\d+)u', t).group(1)
    return int(os.environ.get("ZVNUM") or n), os.environ.get("ZVSTR") or series()


SERIES_RE = re.compile(r'^[0-9]{1,5}\.[0-9]{1,5}$')


def pkg_series():
    """{package: x.y} from tools/pkgseries (DESIGN D86: a package's own series, decided on purpose); the others have
    the system's"""
    out = {}
    try:
        lines = open(os.path.join(HERE, "pkgseries")).read().split("\n")
    except OSError:
        return out
    for i, ln in enumerate(lines, 1):
        w = ln.split("#")[0].split()
        if not w:
            continue
        if len(w) != 2 or not NAME_PKG_RE.match(w[0]) or not SERIES_RE.match(w[1]):
            die("tools/pkgseries:%d: not \"NAME X.Y\"" % i)
        out[w[0]] = w[1]
    return out


def sha(data):
    return hashlib.sha256(data).hexdigest()


def check_path(p):
    if p == "/var/lib/random-seed":     # DESIGN D19 9.3: a seed shipped in a bundle would be every machine's
        die("refusing to put a random seed (%s) in a package" % p)
    if (not PATH_RE.match(p) or '//' in p or '/./' in p or '/../' in p or p.endswith('/') or p.endswith('/.') or
            p.endswith('/..') or len(p) > PATHMAX):
        die("bad path %r (absolute, [A-Za-z0-9._+/-], at most %d bytes)" % (p, PATHMAX))
    if p.endswith((".zup-new", ".new", ".save")):   # zup's own names beside a path (user/zpkgfmt.c zf_reserved)
        die("%s: .zup-new, .new and .save are names zup keeps for itself" % p)


# ---- packages ----
NAME_PKG_RE = re.compile(r'^[a-z0-9][a-z0-9.+-]{0,23}$')
DESC_RE = re.compile(r'^[\x20-\x7e]{1,72}$')
BASE_GROUP = "base"
# a package's most entries: zup makes at most 1024 changes in one install (user/zup.c MAXOPS; every installed zup has that
# limit), and a first install changes every entry, the manifest and a little more. (zenith had 1,597 with the Workbench
# themes: no new machine could install it, 2026-12-22 to 12-27, and 2,095 was over zpkg's 2048 entries of a manifest too)
MAXENTRIES = 1000


def make_package(outdir, name, vnum, vstr, entries, group=None, deps=(), desc=None, takes=()):
    """entries: (kind, mode, uid, gid, src or link target, path); kind f c l d. Writes NAME.manifest and NAME.tgz."""
    if not NAME_PKG_RE.match(name):
        die("bad package name %r" % name)
    lines = ["zpkg 1", "name %s" % name, "version %d %s" % (vnum, vstr)]
    if group:
        lines.append("group %s" % group)
    for d, v in deps:
        lines.append("depends %s %d" % (d, v))
    if desc is not None:
        if not DESC_RE.match(desc) or desc != desc.strip():
            die("%s: bad desc %r (one line, 1-72 printable characters, D22 3.3)" % (name, desc))
        lines.append("desc %s" % desc)
    for t in takes:
        if not NAME_PKG_RE.match(t) or t == name:
            die("%s: bad takes %r" % (name, t))
        if group == BASE_GROUP:
            die("%s: a base-group package never takes another's files (D22 8.4.4)" % name)
        lines.append("takes %s" % t)
    tbuf = io.BytesIO()
    tar = tarfile.open(fileobj=tbuf, mode="w", format=tarfile.USTAR_FORMAT)
    seen = set()
    if group != BASE_GROUP and len(entries) > MAXENTRIES:
        die("%s: %d files and directories, at most %d in a package (zup's limit of changes in one install): split it" %
            (name, len(entries), MAXENTRIES))
    for kind, mode, uid, gid, src, path in entries:
        check_path(path)
        if path.startswith("/etc/svctab.d/") and path != "/etc/svctab.d/" + name:   # D70 4.2: one drop-in, its own name
            die("%s: %s: a package's drop-in is /etc/svctab.d/%s" % (name, path, name))
        if path.startswith("/etc/dlogin.d/") and path != "/etc/dlogin.d/" + name:   # D70 stage 6: the same rule
            die("%s: %s: a package's drop-in is /etc/dlogin.d/%s" % (name, path, name))
        if path in seen:
            die("%s: %s twice" % (name, path))
        seen.add(path)
        if kind == 'd':
            lines.append("d %o %d %d %s" % (mode, uid, gid, path))
        elif kind == 'l':
            if not re.match(r'^[A-Za-z0-9._+/-]+$', src) or len(src) > PATHMAX - 1 or src == "-":
                die("bad link target %r" % src)
            lines.append("l %s %s" % (src, path))
        elif kind in 'fc':
            data = open(src, "rb").read()
            lines.append("%s %o %d %d %s %d %s" % (kind, mode, uid, gid, sha(data), len(data), path))
            ti = tarfile.TarInfo(path[1:])
            ti.size = len(data)
            ti.mode = mode
            ti.uid, ti.gid = uid, gid
            ti.uname = ti.gname = ""
            ti.mtime = 0
            tar.addfile(ti, io.BytesIO(data))
        else:
            die("unknown entry kind %r" % kind)
    tar.close()
    man = ("\n".join(lines) + "\n").encode()
    os.makedirs(outdir, exist_ok=True)
    with open(os.path.join(outdir, name + ".manifest"), "wb") as f:
        f.write(man)
    with open(os.path.join(outdir, name + ".tgz"), "wb") as f:
        with gzip.GzipFile(fileobj=f, mode="wb", compresslevel=9, mtime=0, filename="") as g:
            g.write(tbuf.getvalue())


def parse_manifest(text):
    """-> dict(name, vnum, vstr, group, deps[(name, v)], entries[(kind, mode, uid, gid, sha, size, path, target)])"""
    lines = text.decode().split("\n")
    if lines[0] != "zpkg 1":
        raise ValueError("not a zpkg 1 manifest")
    m = {"deps": [], "entries": [], "group": None, "desc": None, "takes": []}
    for ln in lines[1:]:
        if not ln:
            continue
        w = ln.split(" ")
        if w[0] == "name":
            m["name"] = w[1]
        elif w[0] == "version":
            m["vnum"], m["vstr"] = int(w[1]), w[2]
        elif w[0] == "group":
            m["group"] = w[1]
        elif w[0] == "depends":
            m["deps"].append((w[1], int(w[2])))
        elif w[0] == "desc":
            m["desc"] = ln[5:]
        elif w[0] == "takes":
            m["takes"].append(w[1])
        elif w[0] in ("f", "c"):
            m["entries"].append((w[0], int(w[1], 8), int(w[2]), int(w[3]), w[4], int(w[5]), w[6], None))
        elif w[0] == "d":
            m["entries"].append(("d", int(w[1], 8), int(w[2]), int(w[3]), None, 0, w[4], None))
        elif w[0] == "l":
            m["entries"].append(("l", 0o777, 0, 0, None, 0, w[2], w[1]))
        # other words: a later format's additions (append-only), ignored
    return m


# The standard packages (section 4 of the design note). Ownership and modes as tools/mkroot.sh gives them on the
# images (root owns everything; su, sudo, passwd and zine set-user-id root; /etc/passwd and /etc/group 644).
BASE_PROGS = ["init", "login", "sh", "mount"]
BASE_CONFIG = ["svctab", "passwd", "group", "fstab", "motd", "console", "hosts", "daemons", "colors"]   # /etc/autologin is the test images' own: never shipped
SETUID = {"su", "sudo", "passwd", "zine", "reboot"}
LINKS = [("less", "/bin/more"), ("gzip", "/bin/gunzip"), ("gzip", "/bin/zcat"), ("chown", "/bin/chgrp"),
         ("pgrep", "/bin/pkill"), ("reboot", "/bin/bootamigaos"), ("reboot", "/bin/halt"), ("reboot", "/bin/poweroff"), ("reboot", "/bin/shutdown"), ("ifconfig", "/bin/ifup"), ("ifconfig", "/bin/ifdown"),
         ("rz", "/bin/sz"), ("unlha", "/bin/unlzx"),
         ("screenprefs", "/bin/conprefs"), ("screenprefs", "/bin/deskprefs")]
SBIN = {"zup"}
OWN_PKG = {"zpkg"}                        # a base-group package of its own (DESIGN D22 step 5): /bin/zpkg, /etc/zpkg.conf
# The bootstrap (DESIGN D22 4.5, as built 2026-10-31): a base whose zpkg cannot write the boot partition (2026103000,
# the first one the owner runs) installs nothing of the base group live, so this build's zpkg also comes as a live
# package, zpkg-new (/bin/zpkg-new), pinned to that older base (tools/mkrepo.py keeps its "depends base"). In the
# repository (not in the build, so an image's database never names a package the image lacks) sysutils depends on it
# (BOOTSTRAP_DEP, added by tools/mkrepo.py add), so the old zpkg's -Syu brings it. Then "zpkg-new -Syu" writes the
# system update; after the restart the base's own /bin/zpkg can. NAME: the oldest base it must install on. Both go
# when no machine runs a base without the writer any more (the owner's word).
BOOTSTRAP = {"zpkg-new": 2026103000}
BOOTSTRAP_DEP = {"sysutils": "zpkg-new"}
# The packages by family (DESIGN D22 8.4.4, owner decision 2): every command outside the base group belongs to exactly
# one family (a program in UAPPS that none names is refused: add it here), with its links and its manual pages. Each
# family "takes" the old one-piece packages utils and man, so a machine installed before the split moves over one
# family at a time, live (zup -f), after the base-only system update that brought the takes-aware zup. The pages of
# the base group's programs and the pages of no program go to base-man (not in the base group: it takes from man).
FAMILIES = [
    ("coreutils", "basic file and directory commands", "ls cat cp mv rm mkdir rmdir touch ln readlink chmod chown stat "
                  "pwd basename dirname realpath mktemp du df tree"),
    ("findutils", "find files and run commands on lists of them", "find xargs"),
    ("archive", "tar and gzip archives, unpacking LhA and LZX", "tar gzip unlha"),
    ("grep", "search text (POSIX extended expressions)", "grep"),
    ("sed", "the stream editor", "sed"),
    ("awk", "pattern scanning and text processing (POSIX awk)", "awk"),
    ("textutils", "filters for text: sort, cut, head, wc and others", "sort uniq cut tr tee head tail tac rev nl wc "
                  "fold expand paste comm"),
    ("diffutils", "compare and dump files", "diff cmp hexdump"),
    ("hashutils", "checksums and encodings", "base64 md5sum sha256sum"),
    ("shellutils", "small commands for the shell and scripts", "echo printf seq yes expr true false env printenv which "
                   "sleep date cal clear time timeout watch"),
    ("sysinfo", "who and what: uname, id, hostname, uptime", "uname whoami id hostname uptime"),
    ("procps", "processes and memory: ps, kill, nice", "ps free kill pgrep nice renice"),
    ("sysutils", "console, kernel log, sync, restart, boot menu, keymap, battery clock",
                 "dmesg input beep sync reboot bootconf conmirror screenprefs keymap hwclock"),
    ("pager", "less and man, the pager and the manual reader", "less man"),
    ("edit", "the text editor", "edit"),
    ("sumi", "Sumi, a text editor: tabs, colours for code, undo, find and replace", "sumi"),
    ("maki", "Maki, a pager: colours, search, pipes, directories, line numbers", "maki"),
    ("markdown", "Markdown, a viewer and editor for Markdown files", "markdown"),
    ("ahiru", "Ahiru, a file manager: three columns, previews, archives, copy, move", "ahiru"),
    ("ctop", "ctop, a monitor in the way of btop: memory, disks, network, processes", "ctop"),
    ("lua", "Lua 5.4, the scripting language", "lua"),
    ("make", "make, the POSIX make (pdpmake, public domain)", "make"),
    ("devel", "tcc, zld, zas, zdb: compiler, linker, assembler, debugger, C library", "zld zas tcc zdb"),
    ("games", "games: Frotz, the BSD games, Lua games (gridrun), the Zenix intro",
              "frotz adventure arithmetic banner fortune hangman number rain robots tetris worm worms wump zintro"),
    ("shadow", "users and passwords: su, sudo, passwd, useradd, the keyring", "su sudo passwd useradd userdel gpasswd keyring"),
    ("disktools", "disks and filesystems: fdisk, lsblk, mkfs, fsck, dd, umount, eject", "dd fdisk lsblk mkfs_ext2 fsck_ext2 mkfs_zenixfs "
                  "fsck_zenixfs umount eject"),
    ("cu", "a terminal on another computer through the serial port", "cu"),
    ("zmodem", "receive and send files with Zmodem (rz, sz)", "rz"),
    ("nettools", "the network's interfaces, routes, ping, netstat, host", "ifconfig route ping netstat host"),
    ("telnet", "a terminal to another computer over the network", "telnet"),
    ("irc", "an IRC client: channels, private messages, TLS", "irc"),
    ("mail", "an e-mail client: IMAP, POP3 and SMTP, MIME, TLS", "mail"),
    ("tls", "TLS for irc, mail and wget: the helper /lib/tls/tlspipe", ""),
    ("ssh", "the secure shell, its keys and sftp", "ssh ssh-keygen sftp"),
    ("ftp", "an FTP client (FTPS with the package tls)", "ftp"),
    ("wget", "fetch files over HTTP and HTTPS", "wget"),
    ("sntp", "set the clock from the network", "sntp"),
    ("zine", "ZINE: AmigaOS programs on Zenix (zine PROGRAM)", "zine"),
    ("zinstall", "the installer: put Zenix on a disk; the boot partition's programs", "zinstall"),
    ("desktop", "Zenix Desktop: the display server, the window manager, the terminal", "zdesk term mouseprefs files show ttf2font pidisplay"),
    ("sound", "the sound server, play (WAV, 8SVX, AIFF), modplay (MOD, MED, S3M, XM)", "play modplay"),
    ("usb", "the USB server (USB sticks on a CM4 PiStorm, read-only) and lsusb", "lsusb"),
    ("zenith", "Zenith: the desktop for graphics cards (its display server and session)", ""),
    ("zenith-wb", "Zenith's Workbench themes: WB 1.3, WB 3.x and WB 4.x", ""),    # D122
    ("zenith-theme-w2k", "a Zenith theme in the look of Windows 2000", ""),    # (zenith-themes.md 7)
    ("zenith-theme-platinum", "a Zenith theme in the look of Mac OS 8", ""),
    ("zenith-theme-nextstep", "a Zenith theme in the look of NeXTSTEP", ""),
    ("zenith-theme-cde", "a Zenith theme in the look of CDE, the Unix workstations' desktop", ""),
    ("zenith-theme-gem", "a Zenith theme in the look of the Atari ST's GEM", ""),
    ("zenith-theme-warp", "a Zenith theme in the look of OS/2 Warp", ""),
    ("zenith-theme-beos", "a Zenith theme in the look of BeOS", ""),
    ("zenith-dev", "making Zenith programs: headers, zenith-new, zenith-lua, zenith-debug", ""),
    ("zenith-mail", "Zenith Mail: e-mail in a window (IMAP, POP3, SMTP, attachments)", ""),
    ("zenith-irc", "Zenith IRC: IRC in a window (several networks, TLS, SASL)", ""),
    ("zenith-transfer", "Zenith Transfer: files to and from a server (SFTP, FTP, FTPS)", ""),
    ("zenith-calendar", "Zenith Calendar: events in a window, CalDAV and .ics sync (calsync)", ""),
    ("zenith-sheet", "Zenith Sheet: a spreadsheet with exact decimal numbers", ""),    # D127
    ("zenith-budget", "Zenith Budget: a household's money, budgets, bank statements", ""),    # D127 6.2
    ("zenith-pixel", "Zenith Pixel: an editor for icons and bitmap fonts", ""),    # D134
    ("zenith-base", "Zenith Base: a database for a home, with templates and queries", ""),    # D127 19
    ("zenith-write", "Zenith Write: a word processor (pages, styles, .docx and .odt, PDF)", ""),    # D127
    ("zenith-spell-sv", "Swedish spelling for Zenith Office (Den stora svenska ordlistan)", ""),    # D127
    ("zenith-spell-en", "English spelling for Zenith Office (SCOWL's en_US list)", ""),    # D127
    ("zenith-player", "Zenith Player: ZMV videos (files, http streams), WAV/8SVX/AIFF sound", ""),
    ("zenith-web", "Zenith Web: the web browser (NetSurf's engine: http, https, CSS)", ""),
    ("zenith-web-js", "JavaScript for Zenith Web: its part loaded on demand (QuickJS-ng)", ""),
    ("zenith-web-js-fpu", "Zenith Web's JavaScript for the FPU: faster on 68881/2, 040/060, Emu68", ""),
    ("bench", "bench and deskbench: how fast the machine, Zenix and the desktop are", "bench deskbench"),    # D136
    ("zenix-tests", "Zenix's test programs and the start-up programs' copies", "hello spin crash badptr msgpingd msgping "
                    "socktestd socktest termtest priotest svctest sigtest ptytest gcontest dpytest nettest cryptotest boot diskd"),
]
BASE_SBIN = ["zfsd", "netd", "nfscd", "gfxcard"]              # not in UAPPS (not commands): build/NAME.zx, installed as /sbin/NAME
# the licence notices of the code from other projects (owner decision, DESIGN D19 2026-10-27), as tools/mkroot.sh
LICENSES = [("net/lwip/COPYING", "lwIP"), ("user/miniz/LICENSE", "miniz"), ("tools/font_8x8.COPYING", "font_8x8"),
            ("display/fonts/microknight7.COPYING", "microknight7"),
            ("user/xfer/LICENSE", "zmodem"), ("crypto/bearssl/LICENSE", "BearSSL"), ("crypto/monocypher/LICENCE", "Monocypher"),
            ("tools/certdata.COPYING", "certdata"), ("crypto/openssh/LICENCE", "OpenSSH-bcrypt"),
            ("libc/picolibc/COPYING.picolibc", "picolibc"),
            ("user/zine/msp/060/README", "kernel-m68060fpsp"), ("user/zine/msp/040/README", "kernel-m68040fpsp")]
# the notices of code from other projects that only one family's programs carry (as tools/mkroot.sh puts them)
# (the text-UI library's notice once a package: sumi's is "tui" since it shipped first, the others' "PROG-tui"; two
# packages may not own one file, zpkg 4.3)
# files beside a family's programs, from the build directory (DESIGN D29: ZINE's blob, the small AmigaOS zine loads)
FAMILY_SBIN = {"disktools": ["fatd", "ffsd", "pfs3d", "iso9660d", "exfatd"], "desktop": ["displayd", "dlogin"], "sound": ["sndd"], "usb": ["usbd"], "shadow": ["keyringd"]}     # DESIGN D30, D31, D32, D44: mount's servers for a FAT volume, an OFS or FFS volume, a PFS3 volume, an ISO 9660 volume, D47: an exFAT volume; D75: the keyring's service
# (DESIGN D35: the two AmigaOS programs of a boot partition, what zinstall puts there)
# a family's own configuration files, from rootfs/ (kind "c": zup keeps a copy the owner changed, as for base's)
FAMILY_CONFIG = {"desktop": ["etc/dlogin", "etc/zdesk/keys", "etc/zdesk/menu", "etc/zdesk/icons", "etc/zdesk/mouse",
                             "etc/zdesk/bar", "etc/zdesk/themes/flat.theme", "etc/zdesk/themes/workbench.theme",
                             "etc/zdesk/themes/platinum.theme", "etc/zdesk/themes/wb13.theme",
                             "etc/zdesk/themes/w2k.theme", "etc/zdesk/themes/system7.theme",
                             "etc/zdesk/themes/nextstep.theme", "etc/zdesk/themes/cde.theme",
                             "etc/zdesk/themes/gem.theme", "etc/zdesk/themes/warp.theme",
                             "etc/zdesk/themes/beos.theme",
                             "etc/zdesk/pointers/arrow.pointer",
                             "etc/zdesk/pointers/slim.pointer", "etc/zdesk/pointers/cross.pointer",
                             "etc/zdesk/pointers/workbench.pointer", "usr/share/fonts/amiga/README",
                             "usr/share/fonts/truetype/README"]}
def theme_files(*themes):
    """Zenith's themes' files (tools/mkthemes.py's output): (file, installed path)..."""
    top = os.path.join(ROOT, "display/zt/themes")
    return [(os.path.relpath(os.path.join(d, f), ROOT), "/usr/share/themes/" + os.path.relpath(os.path.join(d, f), top))
            for t in themes for d, _, fs in sorted(os.walk(os.path.join(top, t))) for f in sorted(fs)]


# a family's data files from the source tree (DESIGN D51: the TrueType font the desktop ships)
FAMILY_DATA = {"desktop": [("display/ttf/go.ttf", "/usr/share/fonts/truetype/go.ttf"),
                           # MicroKnight 7/7 by luNix: the desktop's font on the chipset's screen (screenfile.h)
                           ("display/fonts/microknight7.font", "/usr/share/fonts/amiga/microknight7.font"),
                           ("display/fonts/microknight7/7", "/usr/share/fonts/amiga/microknight7/7"),
                           ("display/fonts/microknight7.COPYING", "/usr/share/fonts/amiga/microknight7.COPYING")],
               # DESIGN D70 stages 4-5: Go Medium (titles, buttons) and the three themes (tools/mkthemes.py's output)
               "zenith": [("display/ttf/go-medium.ttf", "/usr/share/fonts/truetype/go-medium.ttf"),
                          ("display/ttf/go-mono.ttf", "/usr/share/fonts/truetype/go-mono.ttf"),
                          # D112 step 8: the guide to making a theme (docs/zenith-themes.md 4.8.1)
                          ("docs/zenith-themes.md", "/usr/share/doc/zenith/themes.md"),
                          # D122: Classic, the Workbench themes' 8 x 8 face (tools/mkclassicfont.py)
                          ("display/zt/fonts/classic.font", "/usr/share/fonts/amiga/classic.font"),
                          ("display/zt/fonts/classic/8", "/usr/share/fonts/amiga/classic/8")] +
                         # (and its sample theme, display/zt/sample-themes: tools/mkthemes.py --sample)
                         [(os.path.relpath(os.path.join(d, f), ROOT),
                           "/usr/share/doc/zenith/themes/" + os.path.relpath(os.path.join(d, f), os.path.join(ROOT, "display/zt/sample-themes")))
                          for d, _, fs in sorted(os.walk(os.path.join(ROOT, "display/zt/sample-themes"))) for f in sorted(fs)] +
                         theme_files("daylight", "heritage", "undercity"),
               "zenith-wb": theme_files("wb13", "wb3", "wb4"),
               "zenith-theme-w2k": theme_files("w2k"),
               "zenith-theme-platinum": theme_files("platinum"),
               "zenith-theme-nextstep": theme_files("nextstep"), "zenith-theme-cde": theme_files("cde"),
               "zenith-theme-gem": theme_files("gem"), "zenith-theme-warp": theme_files("warp"),
               "zenith-theme-beos": theme_files("beos")}
# a family's tree staged in the build directory, every file under it at the same path (DESIGN D52 section 2: the
# development package's C library, start-up code and headers, tools/mkdevel.sh)
FAMILY_TREE = {"devel": "devel",
               # DESIGN D74 3.4: the Zenith developer kit's headers, start, import list, template, examples, guide
               # (tools/mkzenithdev.sh)
               "zenith-dev": "zenith-dev"}
FAMILY_FILES = {"zine": [("zine.blob", "/lib/zine/zine.blob"), ("sp060", "/lib/zine/sp060"), ("sp040", "/lib/zine/sp040")],
                "zinstall": [("bootmenu", "/lib/zinstall/bootmenu"), ("zenixboot", "/lib/zinstall/zenixboot")]}
FAMILY_LICENSES = {"zine": [("user/zine/msp/060/README", "m68060sp"), ("user/zine/msp/040/README", "m68040fpsp")],
                   "desktop": [("display/ttf/gofont.LICENSE", "gofont")],
                   "zenith-web": [("ports/netsurf/upstream/netsurf/COPYING", "netsurf"),
                                  ("ports/netsurf/upstream/libcss/COPYING", "netsurf-libcss"),
                                  ("ports/netsurf/upstream/libdom/COPYING", "netsurf-libdom"),
                                  ("ports/netsurf/upstream/libhubbub/COPYING", "netsurf-libhubbub"),
                                  ("ports/netsurf/upstream/libparserutils/COPYING", "netsurf-libparserutils"),
                                  ("ports/netsurf/upstream/libwapcaplet/COPYING", "netsurf-libwapcaplet"),
                                  ("ports/netsurf/upstream/libnsutils/COPYING", "netsurf-libnsutils"),
                                  ("ports/netsurf/upstream/libnsgif/COPYING", "netsurf-libnsgif"),
                                  ("ports/netsurf/upstream/libnsbmp/COPYING", "netsurf-libnsbmp"),
                                  ("ports/netsurf/upstream/libsvgtiny/COPYING", "netsurf-libsvgtiny"),     # (zenith-web's SVG part since D111/D113; zenith-web-js's before)
                                  ("display/ttf/zenix-symbols.LICENSE", "zenix-symbols")],     # (its symbols font, D116)
                   "zenith-web-js": [("ports/netsurf/upstream/quickjs/LICENSE", "quickjs")],     # (NetSurf's and netsurf-switch's GPL-2.0: zenith-web's)
                   "sumi": [("ports/sumi/upstream/LICENSE", "sumi"), ("ports/tui/upstream/LICENSE", "tui")],
                   "maki": [("ports/maki/upstream/LICENSE", "maki"), ("ports/tui/upstream/LICENSE", "maki-tui")],
                   "markdown": [("ports/markdown/upstream/LICENSE", "markdown"),
                                ("ports/tui/upstream/LICENSE", "markdown-tui")],
                   "ahiru": [("ports/ahiru/upstream/LICENSE", "ahiru"), ("ports/tui/upstream/LICENSE", "ahiru-tui")],
                   "ctop": [("ports/ctop/upstream/LICENSE", "ctop"), ("ports/tui/upstream/LICENSE", "ctop-tui")],
                   "lua": [("ports/lua/upstream/LICENSE", "lua")],
                   "make": [("ports/pdpmake/upstream/LICENSE", "make")],
                   "devel": [("ports/tcc/upstream/COPYING", "tcc")],
                   "games": [("ports/frotz/upstream/COPYING", "frotz"), ("ports/bsdgames/LICENSE", "bsdgames"),
                             ("ports/frotz/stories/README", "devours")]}
# a family's other files: (kind, mode, source, path), the source from the source tree, "build:NAME" from the build
# directory, None an empty file; kind "c" is kept when changed (a score file). tools/mkroot.sh stages the same list
# (mkzup.py stage FAMILY ROOT BUILD), so an image holds what the package holds. The games: the Lua games as #!
# scripts (they need the package lua), the data the games read, the score files every user may write.
# DESIGN D58/D59: the TLS helper of irc and mail, a package of its own (two packages may not own one file); a family
# with no program, built for its files
FAMILY_EXTRA = {"tls": [("f", 0o755, "build:tlspipe.zx", "/lib/tls/tlspipe")],
                # DESIGN D70 stage 12: the keymaps (tools/mkkeymaps.py) and /etc/keymap, which init has keymap apply
                "sysutils": [("d", 0o755, None, "/usr/share/keymaps")] +
                            [("f", 0o644, "rootfs/usr/share/keymaps/" + f, "/usr/share/keymaps/" + f)
                             for f in sorted(os.listdir(os.path.join(ROOT, "rootfs/usr/share/keymaps")))] +
                            [("c", 0o644, "rootfs/etc/keymap", "/etc/keymap")],
                # DESIGN D70 stage 10: the picture decoders (display/img/imgdec.c), one program a format, started for
                # one picture by show, zenith-view and zenith-files' thumbnails (display/lib/imgload.c)
                "desktop": [("d", 0o755, None, "/lib/img")] +
                           [("f", 0o755, "build:img-%s.zx" % f, "/lib/img/" + f) for f in ("jpeg", "png", "bmp", "ilbm", "gif")],
                # DESIGN D70 4.1-4.2: the display server's Zenith build, and the drop-in that makes it the desktop's
                # (a config file: a user's edit, the line commented out, survives updates); never staged on an image
                "zenith": [("f", 0o755, "build:displayd-zenith.zx", "/sbin/displayd-zenith"),
                           ("d", 0o755, None, "/etc/svctab.d"),
                           ("c", 0o644, "display/server/zenith.svctab", "/etc/svctab.d/zenith"),
                           # D72: the kit as one shared library (every Zenith program below binds to it at load)
                           ("f", 0o755, "build:libzt.1", "/lib/libzt.1"),
                           # D70 stage 6: the session, its place in dlogin's list, the launcher's programs
                           ("f", 0o755, "build:zenith.zx", "/bin/zenith"),
                           ("f", 0o755, "build:zenith-files.zx", "/bin/zenith-files"),
                           # D70 stage 10: the picture viewer (its decoders are the package desktop's)
                           ("f", 0o755, "build:zenith-view.zx", "/bin/zenith-view"),
                           # D70 stage 11: the terminal
                           ("f", 0o755, "build:zenith-term.zx", "/bin/zenith-term"),
                           # D70 stage 12: the settings
                           ("f", 0o755, "build:zenith-settings.zx", "/bin/zenith-settings"),
                           # D71: the small tools (the screenshots read the server directly since D74: no grab helper)
                           ("f", 0o755, "build:zenith-calc.zx", "/bin/zenith-calc"),
                           ("f", 0o755, "build:zenith-monitor.zx", "/bin/zenith-monitor"),
                           ("f", 0o755, "build:zenith-shot.zx", "/bin/zenith-shot"),
                           ("f", 0o755, "build:zenith-software.zx", "/bin/zenith-software"),
                           ("f", 0o755, "build:zenith-mdview.zx", "/bin/zenith-mdview"),
                           ("f", 0o755, "build:zenith-help.zx", "/bin/zenith-help"),
                           # D112 4.7: the look
                           ("f", 0o755, "build:zenith-look.zx", "/bin/zenith-look"),
                           # D71 batch 2: archives, network places, the PDF viewer
                           ("f", 0o755, "build:zenith-archive.zx", "/bin/zenith-archive"),
                           ("f", 0o755, "build:zenith-connect.zx", "/bin/zenith-connect"),
                           ("f", 0o755, "build:zenith-pdf.zx", "/bin/zenith-pdf"),
                           # D88: Amiga Programs, ZINE's programs started from the desktop
                           ("f", 0o755, "build:zenith-amiga.zx", "/bin/zenith-amiga"),
                           ("d", 0o755, None, "/lib/zenith"),
                           ("f", 0o755, "build:calday.zx", "/lib/zenith/calday"),   # D73: the calendar's reader
                           # D70 stage 13: the editor and its syntax files (each read only when a file of it opens)
                           ("f", 0o755, "build:zenith-edit.zx", "/bin/zenith-edit"),
                           ("d", 0o755, None, "/usr/share/zenith-edit"),
                           ("d", 0o755, None, "/usr/share/zenith-edit/syntax")] +
                          [("f", 0o644, "display/edit/syntax/" + f, "/usr/share/zenith-edit/syntax/" + f)
                           for f in sorted(os.listdir(os.path.join(ROOT, "display/edit/syntax")))] + [
                           ("d", 0o755, None, "/etc/dlogin.d"),
                           ("c", 0o644, "display/zenith/zenith.dlogin", "/etc/dlogin.d/zenith"),
                           ("d", 0o755, None, "/usr/share/zenith"),
                           ("d", 0o755, None, "/usr/share/zenith/apps")] +
                          [("f", 0o644, "display/zenith/apps/" + f, "/usr/share/zenith/apps/" + f)
                           for f in sorted(os.listdir(os.path.join(ROOT, "display/zenith/apps")))],
                "zine": [("f", 0o755, "build:guest.zx", "/lib/zine/guest"),       # D57: guest mode
                         ("f", 0o755, "build:zprefix.zx", "/lib/zine/prefix"),     # 15.3: zine install
                         ("f", 0o755, "build:zneed.zx", "/lib/zine/need"),         # 24: asks for a missing file
                         ("f", 0o644, "build:diskstart", "/lib/zine/diskstart"),   # D138: starts a set of disks
                         ("f", 0o644, "build:zlibs/icon.library", "/lib/zine/libs/icon.library"),   # 14.4: on demand
                         ("f", 0o644, "build:zlibs/locale.library", "/lib/zine/libs/locale.library"),
                         ("f", 0o644, "build:zlibs/asl.library", "/lib/zine/libs/asl.library"),
                         ("f", 0o644, "build:zlibs/diskfont.library", "/lib/zine/libs/diskfont.library"),
                         ("f", 0o644, "build:zlibs/boopsi.library", "/lib/zine/libs/boopsi.library"),   # 16.4
                         ("f", 0o644, "build:zlibs/commodities.library", "/lib/zine/libs/commodities.library"),
                         ("f", 0o644, "build:zlibs/iffparse.library", "/lib/zine/libs/iffparse.library"),
                         ("f", 0o644, "build:zlibs/workbench.library", "/lib/zine/libs/workbench.library"),   # 17.5
                         ("f", 0o644, "build:zlibs/rexxsyslib.library", "/lib/zine/libs/rexxsyslib.library"),   # 17.6
                         ("f", 0o644, "build:zlibs/datatypes.library", "/lib/zine/libs/datatypes.library"),
                         ("f", 0o644, "build:zlibs/zcon.library", "/lib/zine/libs/zcon.library"),   # 19.4: console windows
                         ("f", 0o644, "build:zlibs/zscreen.library", "/lib/zine/libs/zscreen.library"),   # 20.4: custom screens
                         ("f", 0o644, "build:zlibs/zgels.library", "/lib/zine/libs/zgels.library"),   # 23.24: Bobs and AnimObs
                         ("f", 0o644, "build:zlibs/tlayers.library", "/lib/zine/libs/tlayers.library"),   # d29 16.25: zine -t's layers
                         ("f", 0o644, "build:zlibs/tintui.library", "/lib/zine/libs/tintui.library"),   # d29 16.73: zine -t's questions
                         ("f", 0o644, "build:zlibs/lowlevel.library", "/lib/zine/libs/lowlevel.library"),   # 23.53: ports and keys
                         ("f", 0o644, "build:zlibs/gameport.device", "/lib/zine/libs/gameport.device"),   # 23.55
                         ("f", 0o644, "build:zlibs/zenix.audio", "/lib/zine/ahi/AHI/zenix.audio"),   # D141: ahi.device's driver
                         ("f", 0o644, "build:zlibs/ZENIX", "/lib/zine/ahi/AudioModes/ZENIX"),
                         ("f", 0o644, "build:zlibs/clipboard.device", "/lib/zine/libs/clipboard.device")],
                # DESIGN D77: Zenith Mail and its launcher entry (the launcher lists what is installed)
                "zenith-mail": [("f", 0o755, "build:zenith-mail.zx", "/bin/zenith-mail"),
                                ("f", 0o644, "display/zmail/mail.app", "/usr/share/zenith/apps/mail.app")],
                # DESIGN D77: Zenith IRC and its launcher entry (its TLS through /lib/tls/tlspipe, the package tls)
                "zenith-irc": [("f", 0o755, "build:zenith-irc.zx", "/bin/zenith-irc"),
                               ("f", 0o644, "display/zirc/irc.app", "/usr/share/zenith/apps/irc.app")],
                # DESIGN D79: Zenith Transfer and its launcher entry
                "zenith-transfer": [("f", 0o755, "build:zenith-transfer.zx", "/bin/zenith-transfer"),
                                    ("f", 0o644, "display/ztransfer/transfer.app", "/usr/share/zenith/apps/transfer.app")],
                # DESIGN D80: Zenith Calendar, its sync calsync (also the terminal's) and its launcher entry
                "zenith-calendar": [("f", 0o755, "build:zenith-calendar.zx", "/bin/zenith-calendar"),
                                    ("f", 0o755, "build:calsync.zx", "/bin/calsync"),
                                    ("f", 0o644, "display/zcal/calendar.app", "/usr/share/zenith/apps/calendar.app")],
                # DESIGN D127: Zenith Office's spreadsheet and its launcher entry
                "zenith-base": [("f", 0o755, "build:zenith-base.zx", "/bin/zenith-base"),          # (D127 19; the parts files and pdf are zenith-sheet's)
                                ("f", 0o644, "build:zenith-office-sheets", "/usr/lib/zenith-office/sheets"),
                                ("f", 0o644, "display/office/base.app", "/usr/share/zenith/apps/base.app")],
                "zenith-sheet": [("f", 0o755, "build:zenith-sheet.zx", "/bin/zenith-sheet"),
                                 ("d", 0o755, None, "/usr/lib/zenith-office"),
                                 ("f", 0o644, "build:zenith-office-pdf", "/usr/lib/zenith-office/pdf"),   # (the PDF writer, loaded on demand)
                                 ("f", 0o644, "build:zenith-office-files", "/usr/lib/zenith-office/files"),   # (.xlsx and .ods)
                                 ("f", 0o644, "build:zenith-office-filt", "/usr/lib/zenith-office/filter"),   # (a filter's question)
                                 ("f", 0o644, "build:zenith-office-chart", "/usr/lib/zenith-office/chart"),   # (charts)
                                 ("f", 0o644, "build:zenith-office-functions", "/usr/lib/zenith-office/functions"),   # (the rarer functions)
                                 ("f", 0o644, "display/office/sheet.app", "/usr/share/zenith/apps/sheet.app")],
                # DESIGN D127 6.2: Zenith Office's home budget, its part that makes sheets and PDFs, its launcher entry
                "zenith-budget": [("f", 0o755, "build:zenith-budget.zx", "/bin/zenith-budget"),
                                  ("d", 0o755, None, "/usr/lib/zenith-office"),
                                  ("f", 0o644, "build:zenith-office-budget", "/usr/lib/zenith-office/budget"),   # (reports, loaded on demand)
                                  ("f", 0o644, "display/office/budget.app", "/usr/share/zenith/apps/budget.app")],
                # DESIGN D134: the icon and font editor
                "zenith-pixel": [("f", 0o755, "build:zenith-pixel.zx", "/bin/zenith-pixel"),
                                 ("f", 0o644, "display/ztools/pixel.app", "/usr/share/zenith/apps/pixel.app")],
                # DESIGN D127: Zenith Office's word processor and its launcher entry
                "zenith-write": [("f", 0o755, "build:zenith-write.zx", "/bin/zenith-write"),
                                 ("d", 0o755, None, "/usr/lib/zenith-office"),
                                 ("f", 0o644, "build:zenith-office-wpdf", "/usr/lib/zenith-office/wpdf"),   # (pages as a PDF, loaded on demand)
                                 ("f", 0o644, "build:zenith-office-wfiles", "/usr/lib/zenith-office/wfiles"),   # (.docx and .odt)
                                 ("f", 0o644, "build:zenith-office-spell", "/usr/lib/zenith-office/spell"),   # (the spelling checker; its dictionaries are packages of their own)
                                 ("f", 0o644, "display/office/write.app", "/usr/share/zenith/apps/write.app")],
                # a language's dictionary, packed by tools/mkspell.py from display/office/dict (its own licence beside it)
                "zenith-spell-sv": [("d", 0o755, None, "/usr/share/zenith-spell"),
                                    ("f", 0o644, "build:spell-sv_SE.zsd", "/usr/share/zenith-spell/sv.zsd"),
                                    ("d", 0o755, None, "/usr/share/doc/zenith-spell-sv"),
                                    ("f", 0o644, "display/office/dict/sv_SE.LICENSE", "/usr/share/doc/zenith-spell-sv/LICENSE")],
                "zenith-spell-en": [("d", 0o755, None, "/usr/share/zenith-spell"),
                                    ("f", 0o644, "build:spell-en_US.zsd", "/usr/share/zenith-spell/en.zsd"),
                                    ("d", 0o755, None, "/usr/share/doc/zenith-spell-en"),
                                    ("f", 0o644, "display/office/dict/en_US.LICENSE", "/usr/share/doc/zenith-spell-en/LICENSE")],
                # DESIGN D78: Zenith Player and its launcher entry (zenith-files opens sound and .zmv files with it)
                "zenith-player": [("f", 0o755, "build:zenith-player.zx", "/bin/zenith-player"),
                                  ("f", 0o644, "display/zplayer/player.app", "/usr/share/zenith/apps/player.app")],
                # DESIGN D82: Zenith Web, NetSurf's resources and its launcher entry (TLS through the package tls)
                "zenith-web": [("f", 0o755, "build:zenith-web.zx", "/bin/zenith-web"),
                               ("f", 0o755, "build:zenith-web-options.zx", "/bin/zenith-web-options"),
                               ("f", 0o755, "build:zenith-web-remote.zx", "/bin/zenith-web-remote"),    # (D119: external rendering's viewer)
                               ("f", 0o644, "build:zenith-web-svg", "/lib/zenith-web/svg"),    # (its SVG part, loaded on demand: d94-render.md 21)
                               ("f", 0o644, "display/ttf/zenix-symbols.ttf", "/usr/share/fonts/truetype/zenix-symbols.ttf"),   # (its symbols font, read at a page's first symbol: d94-render.md 23)
                               ("f", 0o644, "build:zenith-web-ttf", "/lib/zenith-web/ttf"),    # (the symbols font's rasteriser, loaded with it: d94-render.md 23)
                               ("f", 0o644, "ports/netsurf/gen/Messages", "/usr/share/zenith-web/Messages"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/default.css", "/usr/share/zenith-web/default.css"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/adblock.css", "/usr/share/zenith-web/adblock.css"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/quirks.css", "/usr/share/zenith-web/quirks.css"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/internal.css", "/usr/share/zenith-web/internal.css"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/welcome.html", "/usr/share/zenith-web/welcome.html"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/credits.html", "/usr/share/zenith-web/credits.html"),
                               ("f", 0o644, "ports/netsurf/upstream/netsurf/resources/licence.html", "/usr/share/zenith-web/licence.html"),
                               ("f", 0o644, "ports/netsurf/zenix/web.app", "/usr/share/zenith/apps/web.app")],
                # DESIGN D82 section 14, D120: JavaScript, zenith-web's part loaded at the first page with scripts
                "zenith-web-js": [("f", 0o644, "build:zenith-web-js-part", "/lib/zenith-web/js"),     # (D120: zenith-web's part, d120-js-module.md 9)
                                  ("f", 0o755, "build:zenith-web-js.zx", "/bin/zenith-web-js")],    # (the old name: zenith-web -j)
                # DESIGN D105 9, D120: the part built for the FPU (make FPU=1); zenith-web loads it where the kernel
                # keeps an FPU for processes
                "zenith-web-js-fpu": [("f", 0o644, "build:zenith-web-js-fpu-part", "/usr/lib/fpu/zenith-web/js")],
                # DESIGN D74: the developer kit's programs (its other files: FAMILY_TREE)
                "zenith-dev": [("f", 0o755, "display/dev/zenith-new", "/bin/zenith-new"),
                               ("f", 0o755, "build:zenith-lua.zx", "/bin/zenith-lua"),
                               ("f", 0o755, "build:zenith-debug.zx", "/bin/zenith-debug")],
                "games": [("f", 0o755, "games/gridrun.lua", "/bin/gridrun"),
                          ("f", 0o644, "build:bg/fortunes", "/usr/share/games/fortune/fortunes"),
                          ("f", 0o644, "build:bg/fortunes.dat", "/usr/share/games/fortune/fortunes.dat"),
                          ("f", 0o644, "ports/bsdgames/upstream/wump/wump.info", "/usr/share/games/wump.info"),
                          ("f", 0o644, "ports/frotz/stories/devours.z5", "/usr/share/games/frotz/devours.z5"),
                          ("f", 0o644, "games/words", "/usr/share/dict/words"),
                          ("d", 0o1777, None, "/var/games"),
                          ("c", 0o666, None, "/var/games/robots_roll"),
                          ("c", 0o666, None, "/var/games/tetris.scores")]}
# Files that moved from one family to another (zup refuses a path another installed package owns unless the new owner
# "takes" from it, D22 8.4.4): D62 made deskprefs and its page another name of screenprefs, in sysutils
FAMILY_TAKES = {"sysutils": ["desktop"],
                "bench": ["zenix-tests"],           # (D136: a package of its own since 2026-12-29)
                "zenith-wb": ["zenith"],            # (the Workbench themes were in zenith until 2026122706)
                "zenith-web": ["zenith-web-js"]}    # (D113: libsvgtiny's licence moved from zenith-web-js to zenith-web)
FAMILY_DEPS = {"zenix-tests": ["bench"],                # (who had bench in zenix-tests keeps it)
               "games": ["lua"], "zine": ["archive"], "irc": ["tls"], "mail": ["tls"], "wget": ["tls"],
               "zenith": ["desktop", "zenith-wb"],      # (zenith-wb: who had the themes in zenith keeps them)
               "zenith-theme-w2k": ["zenith"], "zenith-theme-platinum": ["zenith"],
               "zenith-theme-nextstep": ["zenith"], "zenith-theme-cde": ["zenith"], "zenith-theme-gem": ["zenith"],
               "zenith-theme-warp": ["zenith"], "zenith-theme-beos": ["zenith"], "zenith-dev": ["zenith", "devel", "make"],
               "zenith-mail": ["zenith", "tls"], "zenith-irc": ["zenith", "tls"],
               "zenith-transfer": ["zenith", "ssh"], "zenith-calendar": ["zenith", "tls"],
               "zenith-sheet": ["zenith"],
               "zenith-budget": ["zenith", "zenith-sheet"],     # (Sheet's parts write its .xlsx, .ods and PDFs; Sheet opens its sheets)
               "zenith-pixel": ["zenith"],
               "zenith-base": ["zenith-sheet"],
               "zenith-write": ["zenith"],
               "zenith-player": ["zenith", "sound"], "zenith-web": ["zenith", "tls"], "zenith-web-js": ["zenith-web"],
               "zenith-web-js-fpu": ["zenith-web-js"]}


def extra_src(build, src):
    return os.devnull if src is None else os.path.join(build, src[6:]) if src.startswith("build:") else \
        os.path.join(ROOT, src)


def stage_extra(fam, stage, build):
    """tools/mkroot.sh: FAMILY_EXTRA's files of the family into the image's tree, as the package installs them; and a
    FAMILY_TREE's whole tree (the devel package's C library and headers on the full images, FA-7: the whole package or
    none of it), folders 755 and files 644 as std_packages makes them"""
    if fam in FAMILY_TREE:
        top = os.path.join(build, FAMILY_TREE[fam])
        if not os.path.isdir(top):
            die("%s: missing (tools/mkdevel.sh)" % top)
        for d, subs, fs in os.walk(top):
            rel = os.path.relpath(d, top)
            dd = stage if rel == "." else os.path.join(stage, rel)
            os.makedirs(dd, exist_ok=True)
            if rel != ".":
                os.chmod(dd, 0o755)
            for f in fs:
                shutil.copyfile(os.path.join(d, f), os.path.join(dd, f))
                os.chmod(os.path.join(dd, f), 0o644)
    for kind, mode, src, path in FAMILY_EXTRA.get(fam, []):
        p = stage + path
        if kind == "d":
            os.makedirs(p, exist_ok=True)
        else:
            os.makedirs(os.path.dirname(p), exist_ok=True)
            shutil.copyfile(extra_src(build, src), p)
        os.chmod(p, mode)
ANCHORS = "anchors"                       # DESIGN D21 8.1: build/anchors (tools/mkanchors.py) as /etc/ssl/anchors
FONT = "cp437-8x8.psf"                    # DESIGN D20 4.2: build/cp437-8x8.psf as /usr/share/consolefonts/cp437-8x8.psf
UFONT = "zenix-8x8.zcf"                   # DESIGN D28 6: the Unicode font init loads at boot (/etc/console's font line)
UFONT7 = "microknight7.zcf"               # DESIGN D133: MicroKnight 7 x 7 for the consoles on a chipset screen


def binname(p):
    return re.sub(r'^fsck_', 'fsck.', re.sub(r'^mkfs_', 'mkfs.', p))


def std_packages(build, uapps):
    vnum, vstr = version_h()
    sysxy, own = series(), pkg_series()
    sx = lambda n: own.get(n, sysxy)    # a package outside the base group: its series (D86; tools/mkrepo.py adds .z)
    out = os.path.join(build, "pkg")
    zx = lambda p: os.path.join(build, p + ".zx")
    progs = uapps.split()
    for p in BASE_PROGS:
        if p not in progs:
            die("%s is not in UAPPS" % p)
    dirs = [("d", 0o755, 0, 0, None, d) for d in ("/var", "/var/lib", "/var/lib/zpkg", "/var/cache", "/var/cache/zpkg")]
    names = ["base"]
    if "zup" in progs:
        make_package(out, "zup", vnum, vstr, [("d", 0o755, 0, 0, None, "/sbin"),
                                              ("f", 0o755, 0, 0, zx("zup"), "/sbin/zup")], group="base",
                     desc="the installer of packages and system updates (zpkg runs it)")
        names.insert(0, "zup")
    if "zpkg" in progs:
        make_package(out, "zpkg", vnum, vstr, [("f", 0o755, 0, 0, zx("zpkg"), "/bin/zpkg"),
                                               ("c", 0o644, 0, 0, os.path.join(ROOT, "rootfs", "etc", "zpkg.conf"), "/etc/zpkg.conf")],
                     group="base", deps=[("zup", vnum)] if "zup" in progs else [],
                     desc="the package manager: install, update, remove, search")
    base = dirs + [("d", 0o700, 0, 0, None, "/root")] + [("f", 0o755, 0, 0, zx(p), "/bin/" + p) for p in BASE_PROGS]
    # the servers that live on the disk (DESIGN D19: /sbin/zfsd, which mount starts for a ZenixFS volume; /sbin/netd,
    # which the kernel starts at the first socket call)
    base += [("d", 0o755, 0, 0, None, "/sbin")] + [("f", 0o755, 0, 0, zx(p), "/sbin/" + p) for p in BASE_SBIN]
    # the network's drivers (DESIGN D19 step 7: the Makefile's NETDRVS, built as drv-NAME), /sbin/net/NAME
    drvs = os.environ.get("NETDRVS", "").split()
    if drvs:
        base += [("d", 0o755, 0, 0, None, "/sbin/net")] + [("f", 0o755, 0, 0, zx("drv-" + d), "/sbin/net/" + d) for d in drvs]
    # DESIGN D128: the time zones by name, which every program that shows a time may read
    base += [("d", 0o755, 0, 0, None, "/lib"), ("f", 0o644, 0, 0, os.path.join(ROOT, "rootfs", "lib", "zones"), "/lib/zones")]
    # DESIGN D65: the graphics cards' drivers, kernel code: with the base (the kernel's CARD_LAYOUT comes with it)
    cards = sorted(f for f in os.listdir(build) if f.endswith(".card"))
    if cards:
        base += [("d", 0o755, 0, 0, None, "/lib/card")]
        base += [("f", 0o644, 0, 0, os.path.join(build, f), "/lib/card/" + f) for f in cards]
    # DESIGN D68: the debugger's kernel part, pinned to this build's kernel by its hash: with the base, so it travels in
    # the system bundle with the kernel (one boot's transaction, the previous set too)
    if os.path.exists(os.path.join(build, "dbg.kmod")):
        base += [("d", 0o755, 0, 0, None, "/lib/zdb"), ("f", 0o644, 0, 0, os.path.join(build, "dbg.kmod"), "/lib/zdb/dbg.kmod")]
    # DESIGN D105 step 2: the kernel's FPSP parts for a real 68040 or 68060, pinned and travelling as the debugger's
    if os.path.exists(os.path.join(build, "fpsp060.kmod")):
        base += [("d", 0o755, 0, 0, None, "/lib/fpu")]
        base += [("f", 0o644, 0, 0, os.path.join(build, f), "/lib/fpu/" + f) for f in ("fpsp040.kmod", "fpsp060.kmod")]
    base += [("d", 0o755, 0, 0, None, d) for d in ("/usr", "/usr/share", "/usr/share/licenses")]
    # picolibc's notice cut to the files Zenix builds, as tools/mkroot.sh writes it (tools/picolibc-notice.py's head says
    # what the licences ask: 124 KB instead of the whole of picolibc's 237 KB list, a third of this package)
    notice = os.path.join(build, "picolibc.notice")
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/picolibc-notice.py"), os.path.join(ROOT, "libc/picolibc"), notice], check=True)
    base += [("f", 0o644, 0, 0, notice if n == "picolibc" else os.path.join(ROOT, f), "/usr/share/licenses/" + n) for f, n in LICENSES]
    base += [("d", 0o755, 0, 0, None, "/usr/share/consolefonts"),
             ("f", 0o644, 0, 0, os.path.join(build, FONT), "/usr/share/consolefonts/" + FONT),
             ("f", 0o644, 0, 0, os.path.join(build, UFONT), "/usr/share/consolefonts/" + UFONT),
             ("f", 0o644, 0, 0, os.path.join(build, UFONT7), "/usr/share/consolefonts/" + UFONT7)]
    base += [("d", 0o755, 0, 0, None, "/etc/ssl"), ("d", 0o755, 0, 0, None, "/etc/ssl/local"),
             ("f", 0o644, 0, 0, os.path.join(build, ANCHORS), "/etc/ssl/" + ANCHORS)]
    base += [("c", 0o644, 0, 0, os.path.join(ROOT, "rootfs", "etc", c), "/etc/" + c) for c in BASE_CONFIG]
    if os.environ.get("ZENIX_RELEASE"):
        rel = os.path.join(build, "passwd.release")
        with open(rel, "w") as f:
            f.write(release_passwd())
        base = [e[:4] + (rel, e[5]) if e[5] == "/etc/passwd" else e for e in base]
    make_package(out, "base", vnum, vstr, base, group="base", deps=[("zup", vnum)] if "zup" in names else [],
                 desc="the base system: init, login, the shell, mount, the servers, /etc")
    if "zpkg" in progs:
        names.append("zpkg")
    # the manual pages, as mkroot.sh installs them: docs/man, and a generated page for a program without one
    with tempfile.TemporaryDirectory() as t:
        subprocess.run([sys.executable, os.path.join(HERE, "mkman.py"), os.path.join(t, "gen")] + progs, check=True,
                       stdout=subprocess.DEVNULL)
        pages = {}
        for d in (os.path.join(t, "gen"), os.path.join(ROOT, "docs", "man")):
            for f in os.listdir(d):
                if f.endswith(".txt"):
                    pages[f] = os.path.join(d, f)
        mandirs = [("d", 0o755, 0, 0, None, "/usr"), ("d", 0o755, 0, 0, None, "/usr/man")]
        fam_of = {}
        for fam, _, members in FAMILIES:
            for p in members.split():
                if p in fam_of:
                    die("%s is in two families (%s, %s)" % (p, fam_of[p], fam))
                fam_of[p] = fam
        rest = [p for p in progs if p not in BASE_PROGS and p not in SBIN and p not in OWN_PKG and p not in fam_of]
        if rest:
            die("programs in no family (tools/mkzup.py FAMILIES): %s" % " ".join(rest))
        taken = set()
        for fam, desc, members in FAMILIES:
            mine = [p for p in members.split() if p in progs]
            if not mine and (members or not (fam in FAMILY_EXTRA or fam in FAMILY_DATA)):     # (a family of files only: tls)
                continue
            ents = [("f", 0o4755 if p in SETUID else 0o755, 0, 0, zx(p), "/bin/" + binname(p)) for p in mine]
            for p in FAMILY_SBIN.get(fam, []):           # a server beside the family's programs (not a command)
                if os.path.exists(zx(p)):
                    if not any(e[0] == "d" and e[5] == "/sbin" for e in ents):
                        ents.append(("d", 0o755, 0, 0, None, "/sbin"))
                    ents.append(("f", 0o755, 0, 0, zx(p), "/sbin/" + p))
            links = [(t, p) for t, p in LINKS if t in mine]
            ents += [("l", 0o777, 0, 0, t, p) for t, p in links]
            mypages = sorted({binname(p) + ".txt" for p in mine} | {os.path.basename(p) + ".txt" for t, p in links})
            mypages = [f for f in mypages if f in pages]
            taken.update(mypages)
            if mypages:
                ents += mandirs + [("f", 0o644, 0, 0, pages[f], "/usr/man/" + f) for f in mypages]
            if FAMILY_LICENSES.get(fam):
                have = {e[5] for e in ents}
                ents += [("d", 0o755, 0, 0, None, d) for d in ("/usr", "/usr/share", "/usr/share/licenses") if d not in have]
                ents += [("f", 0o644, 0, 0, os.path.join(ROOT, f), "/usr/share/licenses/" + n)
                         for f, n in FAMILY_LICENSES[fam]]
            for f, dst in FAMILY_FILES.get(fam, []):
                have = {e[5] for e in ents}
                parts = dst.split("/")[1:-1]
                ents += [("d", 0o755, 0, 0, None, d) for d in ("/" + "/".join(parts[:i + 1]) for i in range(len(parts)))
                         if d not in have]
                ents += [("f", 0o644, 0, 0, os.path.join(build, f), dst)]
            if fam in FAMILY_TREE:
                top = os.path.join(build, FAMILY_TREE[fam])
                if not os.path.isdir(top):
                    die("%s: missing (tools/mkdevel.sh)" % top)
                for d, subs, fs in sorted(os.walk(top)):
                    subs.sort()
                    rel = os.path.relpath(d, top)
                    if rel != ".":
                        have = {e[5] for e in ents}
                        if "/" + rel not in have:
                            ents.append(("d", 0o755, 0, 0, None, "/" + rel))
                    for f in sorted(fs):
                        ents.append(("f", 0o644, 0, 0, os.path.join(d, f), "/" + os.path.normpath(os.path.join(rel, f))))
            for f, dst in FAMILY_DATA.get(fam, []):
                have = {e[5] for e in ents}
                parts = dst.split("/")[1:-1]
                ents += [("d", 0o755, 0, 0, None, d) for d in ("/" + "/".join(parts[:i + 1]) for i in range(len(parts)))
                         if d not in have]
                ents += [("f", 0o644, 0, 0, os.path.join(ROOT, f), dst)]
            for kind, mode, src, dst in FAMILY_EXTRA.get(fam, []):
                have = {e[5] for e in ents}
                parts = dst.split("/")[1:-1]
                ents += [("d", 0o755, 0, 0, None, d) for d in ("/" + "/".join(parts[:i + 1]) for i in range(len(parts)))
                         if d not in have]
                if dst not in have:
                    ents.append((kind, mode, 0, 0, None if kind == "d" else extra_src(build, src), dst))
            for f in FAMILY_CONFIG.get(fam, []):
                have = {e[5] for e in ents}
                parts = f.split("/")[:-1]
                ents += [("d", 0o755, 0, 0, None, d) for d in ("/" + "/".join(parts[:i + 1]) for i in range(len(parts)))
                         if d not in have]
                ents += [("c", 0o644, 0, 0, os.path.join(ROOT, "rootfs", f), "/" + f)]
            make_package(out, fam, vnum, sx(fam), ents, deps=[("base", vnum)] + [(d, vnum) for d in FAMILY_DEPS.get(fam, [])],
                         desc=desc, takes=("utils", "man") + tuple(FAMILY_TAKES.get(fam, ())))
            names.append(fam)
        if "zpkg" in progs:                 # the bootstrap package (BOOTSTRAP above): this build's zpkg, under its own name
            # (its page goes with base-man: an image has the page but not this package, so it may not own it)
            ents = [("f", 0o755, 0, 0, zx("zpkg"), "/bin/zpkg-new")]
            make_package(out, "zpkg-new", vnum, sx("zpkg-new"), ents, deps=[("base", BOOTSTRAP["zpkg-new"])],
                         desc="zpkg that writes the system update itself, for a system older than that")
            names.append("zpkg-new")
        # the remote control daemon (DESIGN D24, /sbin/wasabid): a package of its own, off until root writes
        # /etc/wasabid.conf and its line in /etc/daemons; not a command (SBINAPPS), so in no family
        if os.path.exists(zx("wasabid")):
            ents = [("d", 0o755, 0, 0, None, "/sbin"), ("f", 0o755, 0, 0, zx("wasabid"), "/sbin/wasabid")]
            if "wasabid.txt" in pages:
                ents += mandirs + [("f", 0o644, 0, 0, pages["wasabid.txt"], "/usr/man/wasabid.txt")]
                taken.add("wasabid.txt")
            make_package(out, "wasabid", vnum, sx("wasabid"), ents, deps=[("base", vnum)],
                         desc="the remote control daemon (the Wasabi protocol), off by default",
                         takes=("utils", "man"))      # as every family: the split's rule (D22 8.4.4)
            names.append("wasabid")
        # OpenMUI for ZINE's guest mode (DESIGN D57, docs/d57-zine-guest.md 17.2): an optional package of the partner's
        # other project, its own licence, built by tools/openmui-build.sh --package into BUILD/openmui (the Makefile's
        # pkg/list rule, which says on a line when it is left out); never on an image, never in the base group
        om = os.path.join(build, "openmui")
        if os.path.exists(os.path.join(om, ".openmui-build")):
            names.append(openmui_package(out, om, vnum, sx("openmui")))
        ilg = os.path.join(build, "installerlg")    # the installer scripts' interpreter (d57 26.1), built the same way
        if os.path.exists(os.path.join(ilg, ".installerlg-build")):
            names.append(installerlg_package(out, ilg, vnum, sx("installerlg")))
        oa = os.path.join(build, "ahi")         # ahi.device for ZINE's programs (D141): there when .rc says 0
        if os.path.exists(oa + ".rc") and open(oa + ".rc").read().strip() == "0":
            names.append(ahi_package(out, oa, vnum, sx("ahi")))
        taken.add("scummvm.txt")                # ScummVM (D140), made the same way; its page is in its own package
        sv = os.path.join(build, "scummvm")
        if os.path.exists(sv + ".rc") and open(sv + ".rc").read().strip() == "0":
            names.append(scummvm_package(out, sv, vnum, sx("scummvm"), pages["scummvm.txt"]))
        rest = sorted(f for f in pages if f not in taken)
        make_package(out, "base-man", vnum, sx("base-man"), mandirs + [("f", 0o644, 0, 0, pages[f], "/usr/man/" + f) for f in rest],
                     deps=[("base", vnum)], desc="the manual pages of the base system and of what is not a command",
                     takes=("man",))
        names.append("base-man")
    for f in os.listdir(out):           # a package an older build made and this one does not (utils, man): gone
        n, ext = os.path.splitext(f)
        if ext in (".manifest", ".tgz") and n not in names:
            os.unlink(os.path.join(out, f))
    for n in names:                     # every package says what it is in zpkg -Ss (audit 2026-11-23 OS-39)
        if not any(ln.startswith("desc ") for ln in open(os.path.join(out, n + ".manifest"))):
            die("%s: no desc (every package of the system has one)" % n)
    open(os.path.join(out, "list"), "w").write(" ".join(names) + "\n")
    print("%s: packages %s, version %d (%s)" % (out, " ".join(names), vnum, vstr))


OPENMUI_TOP = "/lib/zine/openmui"         # the package's place (docs/d57-zine-guest.md 16.2, frozen)


def openmui_package(out, om, vnum, vstr):
    """the package openmui from tools/openmui-build.sh --package's folder: its library, its class files, its licence"""
    libs = os.path.join(om, "Libs")
    classes = sorted(f for f in os.listdir(os.path.join(libs, "OpenMUI")) if f.endswith(".mui"))
    if not os.path.isfile(os.path.join(libs, "muimaster.library")) or not classes:
        die("%s: not a whole OpenMUI build (tools/openmui-build.sh --package)" % om)
    ver = open(os.path.join(om, "VERSION")).read().strip()
    if not re.match(r'^[0-9A-Za-z.]{1,12}$', ver):
        die("%s/VERSION: %r is not a version" % (om, ver))
    d = lambda p: ("d", 0o755, 0, 0, None, p)
    ents = [d("/lib"), d("/lib/zine"), d(OPENMUI_TOP), d(OPENMUI_TOP + "/Libs"), d(OPENMUI_TOP + "/Libs/OpenMUI"),
            ("f", 0o644, 0, 0, os.path.join(libs, "muimaster.library"), OPENMUI_TOP + "/Libs/muimaster.library")]
    ents += [("f", 0o644, 0, 0, os.path.join(libs, "OpenMUI", f), OPENMUI_TOP + "/Libs/OpenMUI/" + f) for f in classes]
    ents += [d("/usr"), d("/usr/share"), d("/usr/share/licenses"),
             ("f", 0o644, 0, 0, os.path.join(om, "LICENSE"), "/usr/share/licenses/openmui"),
             ("f", 0o644, 0, 0, os.path.join(om, "LEGAL"), "/usr/share/licenses/openmui-legal")]
    make_package(out, "openmui", vnum, vstr, ents, deps=[("base", vnum), ("zine", vnum)],
                 desc="OpenMUI %s, MUI for ZINE's guest mode (AROS Public License 1.1)" % ver,
                 takes=("utils", "man"))      # as every package outside the base group: the split's rule (D22 8.4.4)
    return "openmui"


INSTALLER_TOP = "/lib/zine/installer"     # the package's place (docs/d57-zine-guest.md 26.1, frozen)


def installerlg_package(out, ilg, vnum, vstr):
    """the package installerlg from tools/installerlg-build.sh's folder: the interpreter and its licence"""
    ver = open(os.path.join(ilg, "VERSION")).read().strip()
    if not re.match(r'^[0-9A-Za-z.]{1,12}$', ver):
        die("%s/VERSION: %r is not a version" % (ilg, ver))
    d = lambda p: ("d", 0o755, 0, 0, None, p)
    ents = [d("/lib"), d("/lib/zine"), d(INSTALLER_TOP),
            ("f", 0o644, 0, 0, os.path.join(ilg, "Installer"), INSTALLER_TOP + "/Installer"),
            d("/usr"), d("/usr/share"), d("/usr/share/licenses"),
            ("f", 0o644, 0, 0, os.path.join(ilg, "LICENSE"), "/usr/share/licenses/installerlg")]
    make_package(out, "installerlg", vnum, vstr, ents, deps=[("base", vnum), ("zine", vnum), ("openmui", vnum)],
                 desc="InstallerLG %s: runs AmigaOS installer scripts in ZINE (APL 1.1)" % ver,
                 takes=("utils", "man"))      # as every package outside the base group
    return "installerlg"


AHI_TOP = "/lib/zine/ahi"                 # DEVS:'s second folder (docs/d141-ahi.md, frozen)


def ahi_package(out, oa, vnum, vstr):
    """the package ahi from tools/ahi-build.sh's folder: ahi.device and its licence (the driver is zine's own)"""
    ver = open(os.path.join(oa, "VERSION")).read().strip()
    if not re.match(r'^[0-9A-Za-z.]{1,12}$', ver):
        die("%s/VERSION: %r is not a version" % (oa, ver))
    d = lambda p: ("d", 0o755, 0, 0, None, p)
    ents = [d("/lib"), d("/lib/zine"), d(AHI_TOP),
            ("f", 0o644, 0, 0, os.path.join(oa, "ahi.device"), AHI_TOP + "/ahi.device"),
            d("/usr"), d("/usr/share"), d("/usr/share/licenses"),
            ("f", 0o644, 0, 0, os.path.join(oa, "LICENSE"), "/usr/share/licenses/ahi")]
    make_package(out, "ahi", vnum, vstr, ents, deps=[("base", vnum), ("zine", vnum)],
                 desc="AHI (build %s): ahi.device, sound for programs in ZINE (LGPL 2)" % ver,
                 takes=("utils", "man"))      # as every package outside the base group
    return "ahi"


def scummvm_package(out, sv, vnum, vstr, page):
    """the package scummvm from tools/scummvm-build.sh's folder (docs/d140-scummvm.md 8); no game is in it"""
    d = lambda p: ("d", 0o755, 0, 0, None, p)
    f = lambda src, path, mode=0o644: ("f", mode, 0, 0, src, path)
    top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ents = [d("/bin"), f(os.path.join(sv, "scummvm.zx"), "/bin/scummvm", 0o755),
            d("/usr"), d("/usr/man"), f(page, "/usr/man/scummvm.txt"),
            d("/usr/share"), d("/usr/share/licenses"), f(os.path.join(sv, "LICENSE"), "/usr/share/licenses/scummvm"),
            d("/usr/share/scummvm"), f(os.path.join(sv, "sky.cpt"), "/usr/share/scummvm/sky.cpt"),
            d("/usr/share/zenith"), d("/usr/share/zenith/apps"),
            f(os.path.join(top, "ports/scummvm/scummvm.app"), "/usr/share/zenith/apps/scummvm.app")]
    make_package(out, "scummvm", vnum, vstr, ents, deps=[("base", vnum)],
                 desc="ScummVM 2.5.1, old adventure games: Beneath a Steel Sky (GPL 2)",
                 takes=("utils", "man"))      # as every package outside the base group
    return "scummvm"


# ---- bundles ----
def kernel_version(img):
    i = img.find(b"ZVER")
    while i >= 0:
        if i + 24 <= len(img):
            return struct.unpack(">I", img[i + 4:i + 8])[0], img[i + 8:i + 24].split(b"\0")[0].decode()
        i = img.find(b"ZVER", i + 1)
    return None, None


def kernel_abi(img):
    """the system interface level in a kernel's version record ("ZABI" after "ZSRV", DESIGN D76), 0 if it has none"""
    i = img.find(b"ZVER")
    while i >= 0:
        if i + 40 <= len(img) and img[i + 24:i + 28] == b"ZSRV" and img[i + 32:i + 36] == b"ZABI":
            return struct.unpack(">I", img[i + 36:i + 40])[0]
        if i + 24 <= len(img):
            return 0
        i = img.find(b"ZVER", i + 1)
    return 0


def make_bundle(out, kernel, pkgdir, names, vnum=None, vstr=None, date=None, channel="test", minv=None, nocheck=False,
                base_only=False):
    """kernel None: a package bundle (D22 3.1), exactly one package"""
    parts = []
    kimg = None
    if kernel is not None:
        kimg = open(kernel, "rb").read()
        parts.append((b"boot/zenix", kimg))
    elif len(names) != 1:
        die("a package bundle (--no-kernel) holds exactly one package (D22 3.1)")
    mans = []
    for n in names:
        man = open(os.path.join(pkgdir, n + ".manifest"), "rb").read()
        mans.append(parse_manifest(man))
        if base_only and kimg is not None and mans[-1]["group"] != BASE_GROUP:
            die("%s is not in the group base: a system bundle carries the base group only (D22 3.1)" % n)
        parts.append((("pkg/%s.manifest" % n).encode(), man))
        parts.append((("pkg/%s.tgz" % n).encode(), open(os.path.join(pkgdir, n + ".tgz"), "rb").read()))
    if kimg is None:
        m = mans[0]
        if vnum is None:
            vnum = m["vnum"]
        if vstr is None:
            vstr = m["vstr"]
        if minv is None:
            minv = dict(m["deps"]).get(BASE_GROUP, 0)
    if vnum is None:
        vnum = max([m["vnum"] for m in mans] or [version_h()[0]])
    if vstr is None:
        vstr = ([m["vstr"] for m in mans if m["vnum"] == vnum] or [version_h()[1]])[0]
    if kimg is not None:
        kv, _ = kernel_version(kimg)
        if kv != vnum and not nocheck:
            die("the kernel carries version %s, the bundle is %d (build it with the same version)" % (kv, vnum))
    if date is None:
        date = vnum // 100
    blob = bundle_bytes(parts, vnum, vstr, date, minv or 0, channel)
    with open(out, "wb") as f:
        f.write(blob)
    print("%s: bundle %d (%s), %d parts, %d bytes" % (out, vnum, vstr, len(parts), len(blob)))


def bundle_bytes(parts, vnum, vstr, date, minv, channel):
    """parts [(name bytes, data)] -> the bundle's bytes (the layout in the module's text)"""
    if len(vstr.encode()) > 15 or len(channel.encode()) > 7:
        die("version string %r or channel %r too long" % (vstr, channel))
    toc_size = TOCE * len(parts)
    off = (HDR + toc_size + 15) & ~15
    toc = b""
    body = b""
    for name, data in parts:
        if len(name) >= 40:
            die("part name too long: %s" % name)
        toc += struct.pack(">40sII32s", name, off, len(data), hashlib.sha256(data).digest())
        pad = (-len(data)) & 15
        body += data + b"\0" * pad
        off += len(data) + pad
    total = (HDR + toc_size + 15) & ~15
    total += len(body)
    head = struct.pack(">4sIII16sII8sIIII", b"ZUP1", 1, HDR, vnum, vstr.encode(), date, minv, channel.encode(),
                       HDR, len(parts), total, 0)
    assert len(head) == 64
    digest = hashlib.sha256(head + toc).digest()
    blob = head + digest + toc
    blob += b"\0" * (((HDR + toc_size + 15) & ~15) - len(blob)) + body
    assert len(blob) == total
    if total > MAXSIZE:
        die("the bundle is %d bytes, more than %d" % (total, MAXSIZE))
    return blob


def read_bundle(data):
    """parse and check everything (the same checks as zup and zenixboot); -> (header dict, [(name, data)])"""
    if len(data) < HDR:
        raise ValueError("shorter than the header")
    magic, fmt, hsz, vnum, vstr, date, minv, chan, tocoff, ntoc, total, flags = struct.unpack(">4sIII16sII8sIIII", data[:64])
    if magic != b"ZUP1" or fmt != 1 or hsz != HDR:
        raise ValueError("not a ZUP1 bundle (format 1)")
    if total != len(data) or total > MAXSIZE:
        raise ValueError("the size is %d, the header says %d" % (len(data), total))
    if tocoff != HDR or ntoc < 1 or ntoc > MAXPARTS:
        raise ValueError("a bad table of contents (offset %d, %d entries)" % (tocoff, ntoc))
    tend = HDR + TOCE * ntoc
    if tend > total:
        raise ValueError("the table of contents goes past the end")
    if hashlib.sha256(data[:64] + data[HDR:tend]).digest() != data[64:96]:
        raise ValueError("the table of contents' SHA-256 does not match")
    parts = []
    for i in range(ntoc):
        name, off, size, digest = struct.unpack(">40sII32s", data[HDR + TOCE * i:HDR + TOCE * (i + 1)])
        if b"\0" not in name:
            raise ValueError("part %d: its name is not terminated" % i)
        name = name.split(b"\0")[0]
        if not NAME_RE.match(name) or b".." in name:
            raise ValueError("part %d: a bad name %r" % (i, name))
        if off < tend or off > total or size > total - off:
            raise ValueError("%s: outside the bundle" % name.decode())
        if hashlib.sha256(data[off:off + size]).digest() != digest:
            raise ValueError("%s: SHA-256 does not match" % name.decode())
        parts.append((name.decode(), data[off:off + size]))
    hdr = {"vnum": vnum, "vstr": vstr.split(b"\0")[0].decode(), "date": date, "min": minv,
           "channel": chan.split(b"\0")[0].decode(), "total": total}
    return hdr, parts


# ---- the package database of an image ----
def installdb(stage, pkgdir, dest):
    os.makedirs(dest, exist_ok=True)
    got = []
    for f in sorted(os.listdir(pkgdir)):
        if not f.endswith(".manifest"):
            continue
        man = open(os.path.join(pkgdir, f), "rb").read()
        m = parse_manifest(man)
        ok = True
        for kind, mode, uid, gid, digest, size, path, target in m["entries"]:
            p = stage + path
            if kind == 'd':
                ok = os.path.isdir(p)
            elif kind == 'l':
                ok = os.path.islink(p) and os.readlink(p) == target
            else:
                ok = os.path.isfile(p) and not os.path.islink(p) and sha(open(p, "rb").read()) == digest
            if not ok:
                break
        if ok:
            open(os.path.join(dest, f), "wb").write(man)
            got.append(m["name"])
    return got


def repack(pkgdir, name, repl):
    m = parse_manifest(open(os.path.join(pkgdir, name + ".manifest"), "rb").read())
    tar = tarfile.open(fileobj=io.BytesIO(gzip.decompress(open(os.path.join(pkgdir, name + ".tgz"), "rb").read())))
    with tempfile.TemporaryDirectory() as t:
        ents = []
        for kind, mode, uid, gid, digest, size, path, target in m["entries"]:
            src = target
            if kind in "fc":
                src = repl.pop(path, None)
                if src is None:
                    src = os.path.join(t, str(len(ents)))
                    open(src, "wb").write(tar.extractfile(path[1:]).read())
            ents.append((kind, mode, uid, gid, src, path))
        for path, src in repl.items():
            ents.append(("f", 0o755, 0, 0, src, path))
        make_package(pkgdir, name, m["vnum"], m["vstr"], ents, m["group"], m["deps"], m["desc"], m["takes"])


def move(pkgdir, path, frm, to):
    """tests (D22 amendment 3): the entry PATH of package FRM moved, with its bytes, to the end of package TO"""
    def load(name):
        m = parse_manifest(open(os.path.join(pkgdir, name + ".manifest"), "rb").read())
        tar = tarfile.open(fileobj=io.BytesIO(gzip.decompress(open(os.path.join(pkgdir, name + ".tgz"), "rb").read())))
        return m, tar
    with tempfile.TemporaryDirectory() as t:
        out = {}
        moving = None
        for name in (frm, to):
            m, tar = load(name)
            ents = []
            for i, (kind, mode, uid, gid, digest, size, p, target) in enumerate(m["entries"]):
                src = target
                if kind in "fc":                # one name per entry (by len(ents), the entry after PATH took its file)
                    src = os.path.join(t, "%s.%d" % (name, i))
                    open(src, "wb").write(tar.extractfile(p[1:]).read())
                if name == frm and p == path:
                    moving = (kind, mode, uid, gid, src, p)
                    continue
                ents.append((kind, mode, uid, gid, src, p))
            out[name] = (m, ents)
        if moving is None:
            die("%s: %s is not in it" % (frm, path))
        out[to][1].append(moving)
        for name, (m, ents) in out.items():
            make_package(pkgdir, name, m["vnum"], m["vstr"], ents, m["group"], m["deps"], m["desc"], m["takes"])


def release_passwd():
    """/etc/passwd as released: root's home is /root (owner 2026-10-31). rootfs/ keeps / for the test builds, whose
    scripts wait for the prompt zenix:/# (ZENIX_RELEASE, set by the Makefile's RELEASE=1; users-test checks this line)."""
    with open(os.path.join(ROOT, "rootfs", "etc", "passwd")) as f:
        return f.read().replace("root::0:0:root:/:", "root::0:0:root:/root:", 1)

def main(a):
    if a == ["release-passwd"]:
        sys.stdout.write(release_passwd())
    elif len(a) >= 3 and a[0] == "packages":
        std_packages(a[1], a[2])
    elif len(a) >= 5 and a[0] == "pkg":
        out, name, vnum, vstr = a[1], a[2], int(a[3]), a[4]
        group, deps, ents, desc, takes = None, [], [], None, []
        i = 5
        while i < len(a):
            if a[i] == "--group":
                group = a[i + 1]; i += 2; continue
            if a[i] == "--desc":
                desc = a[i + 1]; i += 2; continue
            if a[i] == "--takes":
                takes.append(a[i + 1]); i += 2; continue
            if a[i] == "--dep":
                d, v = a[i + 1].split(":"); deps.append((d, int(v))); i += 2; continue
            w = a[i].split(":")
            if w[0] in ("f", "c"):
                ents.append((w[0], int(w[1], 8), int(w[2]), int(w[3]), w[4], w[5]))
            elif w[0] == "d":
                ents.append(("d", int(w[1], 8), int(w[2]), int(w[3]), None, w[4]))
            elif w[0] == "l":
                ents.append(("l", 0o777, 0, 0, w[1], w[2]))
            else:
                die("bad entry %r" % a[i])
            i += 1
        make_package(out, name, vnum, vstr, ents, group, deps, desc, takes)
    elif len(a) == 5 and a[0] == "move":
        move(a[1], a[2], a[3], a[4])
    elif len(a) >= 3 and a[0] == "repack":
        repack(a[1], a[2], dict(x.split("=", 1) for x in a[3:]))
    elif len(a) >= 2 and a[0] == "bundle":
        out, kernel, opts, rest = a[1], None, {}, []
        i = 2
        while i < len(a):
            if a[i] in ("--kernel", "--version", "--vstr", "--date", "--channel", "--min"):
                opts[a[i][2:]] = a[i + 1]; i += 2
            elif a[i] in ("--no-version-check", "--no-kernel", "--base-only"):
                opts[a[i][2:]] = 1; i += 1
            else:
                rest.append(a[i]); i += 1
        if ("kernel" in opts) == ("no-kernel" in opts) or not rest:
            die("bundle OUT --kernel FILE PKGDIR NAME...  or  bundle OUT --no-kernel PKGDIR NAME")
        make_bundle(out, opts.get("kernel"), rest[0], rest[1:], int(opts["version"]) if "version" in opts else None,
                    opts.get("vstr"), int(opts["date"]) if "date" in opts else None, opts.get("channel", "test"),
                    int(opts["min"]) if "min" in opts else None, "no-version-check" in opts, "base-only" in opts)
    elif len(a) == 2 and a[0] in ("check", "list"):
        try:
            hdr, parts = read_bundle(open(a[1], "rb").read())
        except ValueError as e:
            print("%s: refused: %s" % (a[1], e))
            sys.exit(1)
        if a[0] == "list":
            print("bundle %d (%s), %d, channel %s, for base %d or newer, %d bytes" %
                  (hdr["vnum"], hdr["vstr"], hdr["date"], hdr["channel"], hdr["min"], hdr["total"]))
            for n, d in parts:
                print("  %-28s %8d %s" % (n, len(d), sha(d)))
        else:
            print("%s: ok" % a[1])
    elif len(a) == 4 and a[0] == "stage":
        stage_extra(a[1], a[2], a[3])
    elif len(a) == 4 and a[0] == "installdb":
        got = installdb(a[1], a[2], a[3])
        print("package database: %s" % (" ".join(got) or "none"))
    else:
        sys.stderr.write(__doc__)
        sys.exit(2)


if __name__ == "__main__":
    main(sys.argv[1:])
