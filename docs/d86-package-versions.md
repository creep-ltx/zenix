# D86: package versions as x.y.z

Branch `d86-pkgver`, 2026-12-17. The partner's decision (docs/decisions.md, "2026-12-17: Package versions as
x.y.z"): every package said "0.2" whatever its build (`zpkg -Q zenith-web` -> `zenith-web 0.2`). Packages get
versions x.y.z: x.y changes only when we decide so, z rises every time a package's contents change in a release.
The release number (2026121708, the manifest's version number) stays what zpkg and zup order updates by; x.y.z is
the string people read (`zpkg -Q`, `-Qi`, `-Qu`, Software, About, zup's messages).

## 1. In plain words

The repository already knows which packages changed: `tools/mkrepo.py add` compares each package of a build with
the one the channel lists, its own version line and its dependencies' versions left out (D22 3.4), and only a
changed package gets the build's number and a new pool file. The third part rides on that same rule: a changed
package gets the string of the one it replaces with z + 1, an unchanged one keeps its pool file and its string. So
the counter lives in the published list itself (each package's `version VNUM X.Y.Z` line); no file to commit after
a release, nothing that can drift from what machines actually see, and a rebuild that changes nothing still changes
no string.

## 2. Where each part comes from

- **x.y of the system** is `ZENIX_SERIES` in kernel/version.h ("0.2"), the one place it is written.
- **x.y of a package** is the system's, unless `tools/pkgseries` names the package with its own (`NAME X.Y` per
  line; empty today). tools/mkzup.py writes it as the string of every package outside the base group (`version
  VNUM 0.2`), so a build that was never published says "0.2", as before.
- **z of a package** is given by `mkrepo add` (all channels):
  - a package new to the channel: x.y.0;
  - its listed string is x.y.z of the same x.y: z + 1 when it changed, else it keeps its pool file and string;
  - its listed string has another x.y (a decision in tools/pkgseries or version.h): x.y.0, republished even when
    its files are the same (the decision should show);
  - its listed string is not x.y.z at all (every package published before D86, "0.2"): the one-time move,
    below.
- **The system** (the kernel's ZVER string, `uname`, About, the system bundle's header) is x.y.z too, counted the
  same way over system releases. Its string is in the kernel image, so it must be known before the build:
  `tools/mkrepo.py nextsys REPO CHANNEL` prints it (the channel's system string with z + 1; x.y.0 for a new
  channel or series), and the release builds with `ZVSTR=` that. A base-group package (zup, zpkg, base) is part
  of the system bundle and carries the system's string; `mkrepo add` writes it into their manifests when it
  publishes a system. On a release channel (testing, stable) `mkrepo add` refuses a new system whose string is not
  the one `nextsys` gives, so a release script that forgets it stops instead of publishing "0.2" again; the test
  channel takes any string (the tests' builds).

Only the string decides nothing: a changed system or package still needs a release number above the listed one,
as before.

## 3. Compatibility

The string was always display-only. zpkg's list parser takes 1-15 printable characters (`ZP_VSTRMAX`, the bundle
header's `version string[16]`), zup and the installed database take any word; `0.2.133` is 7. mkrepo refuses a
string over 15 (x.y.z up to 99999.99999.999 fits). The manifest, list and bundle formats are unchanged (frozen):
the same `version VNUM VSTR` line with another word in it. A package bundle's header now carries the package's
own string (mkzup's docstring always said so; mkrepo wrote the system's, the same "0.2"). Older zpkg and zup on
machines read the new lists and manifests as they are and show the new strings.

Programs that print a version (`awk -version`, `zas`/`zld --version`, `zenith-lua --version`, every libz
program's `--version` through zhelp) print `ZENIX_SERIES` ("0.2") rather than `ZENIX_VSTR`: otherwise a new
system string would change their bytes and every package holding one would count as changed in every release.

## 4. The one-time move (the history)

Every package listed before D86 says "0.2". ~/zenix-repo kept every list of the testing channel (176 on
2026-12-17), so the number of releases in which a package changed is the number of distinct versions the channel
ever listed for it. When `mkrepo add` meets a listed string that is not x.y.z it reads that history once: z = (the
versions listed - 1) + 1 if it changed now; the first release counts as x.y.0, as a new package's does. The
package is republished with the build's number even if unchanged, so that every machine shows x.y.z after one
`zpkg -Syu`; the downloads are one release's worth of every package, once. The system the same: `nextsys` gives
x.y.(systems listed), and the move is a new system release in any case. With the testing channel of 2026-12-17:
the system 0.2.133 (133 systems), sysutils 0.2.131 or .132, zenith-web 0.2.4 (0.2.5 if it changed), openmui 0.2.0.
If the lists were pruned (`mkrepo prune` keeps two) the count is smaller but still rising; after the move the
history is never read again.

## 5. The release script

`~/.cache/zx-release.sh` (not in the tree) gains one line before the build and passes the string:

    V=$(tools/mkrepo.py nextsys ~/zenix-repo testing); echo "system $V"
    make -j8 RELEASE=1 BUILD=$D/build ZVNUM=$Z ZVSTR=$V ...

## 6. Tests

tools/host/zpkg-test.py's repo part: two releases where only one package changes and only its z rises (the
others keep string and pool file); a new package at x.y.0; a series bump in tools/pkgseries; the one-time move
from "0.2" lists (history counted, unchanged packages republished); `nextsys`; the release channel refusing a
system string other than `nextsys`'s; base-group manifests carrying the system's string.

## 7. As built (2026-12-17)

- **Found on the way: every release was a new system.** Of the 133 lists in the testing channel, 132 carried a new
  system. The kernel read `zver.vnum` for `SYS_update` INFO, and the compiler folded that constant record field into
  the code as an immediate, so two kernels of different release numbers differed outside the masked `ZVER` record
  and mkrepo saw a changed kernel every time (every machine was offered a system update and a restart with every
  release). kernel/syscall.c now reads the field through a volatile pointer. The tests never saw it: they make a
  second release by patching the `ZVER` record, not by building with another number.
- **And a second one it hid:** `mkrepo add` compared the base-group manifests only for a build without
  `kernel-zfs.bin` (the comparison sat in the `else` of the ZenixFS kernel's test), so a release (which has one)
  changing only base-group files would not have been a new system once the kernel stopped differing. The comparison
  now always runs (zpkg-test: "with kernel-zfs.bin ... base's files alone a new system"; sysupdate-test caught it).
- **mkzup.py move** (the tests' moved file) gave the moved file the bytes of the entry after it (temporary files
  named by the count of entries kept): zpkg-emu-test's /bin/rev was nl. Fixed; found running zpkg-emu-test.
- **A dry run against a copy of the published repository** (testing, 2026121708; three release builds with the
  release script's commands and a throwaway key): the first, the move, published everything with the history's
  strings (system 0.2.133, sysutils 0.2.132, zenith-web 0.2.4, openmui 0.2.0, ...); the second, with no change and
  `ZVSTR=0.2.134`, published nothing ("nothing changed"); the third, one manual page of sumi changed, published sumi
  0.2.14 alone, the system staying 0.2.133. `mkrepo check` passed.

## 8. The build date (2026-12-17, after the first releases)

Release 2026121711 (only zenith-web-js changed) still published a new system. The two system bundles differed in one
file: `/bin/zpkg`, in six bytes: the build date (D21 8.3, the clock and serial floor) twice, the commit times of
2ae7a8c9 and 9e61f5a5. The Makefile took the build date from the last commit's time to the second, so every commit
changed zpkg (base group: a new system) and reboot, sntp, tlspipe and wget (sysutils, sntp, tls, wget: they changed
in 132 of 133 lists). Now the build date is the first day of the commit's month: still never later than the truth,
which is all a floor needs. The cost: the first release of a month is a new system and new sysutils, sntp, tls and
wget even if nothing else changed (once a month instead of every time); the floor is up to a month older.
The test below found one more: zenith-web and zenith-web-js carried the compiler's `__DATE__` (NetSurf's
about:testament, ports/netsurf/zenix/testament.h), so they changed on every day they were built; the testament now
names the release instead. `tools/relsys-host-test.sh` checks the case: two full release builds of this tree as the release script makes them
(new ZVNUM, ZVSTR from nextsys), the second with one app file changed and a commit time ten days later; the second
release must change that app's package alone.
