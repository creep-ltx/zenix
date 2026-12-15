# D76: updates without waiting (packages live, one restart for a system, a confirmation that survives power-off)

The partner, 2026-12-15, on the PiStorm A1200: "Update all" in Software installed nothing and said
"ide0p3: Zenix/zenix-update.zup holds Zenix 2026121503, which zenixboot has not finished with ... restart, then zpkg
-Syu again". "Reboot three times to do an update, come on. On Linux I can update without a single reboot."

## 1. The cause (read from the code, 2026-12-15)

Three things together:

1. **Everything waited for the system.** `tools/mkrepo.py add` rewrote every changed package's `depends base` (and
   its bundle's minimum) to the channel's newest system. A release that also changed the kernel or base therefore
   made *every* changed package wait for that system, and zpkg (D22 amendment 3) then installed nothing live: it
   staged everything for the restart.
2. **A stale bundle blocked the whole run.** zpkg refused to write a new system while `Zenix/zenix-update.zup` was
   still there, and returned before installing anything.
3. **The confirmation lived in chip RAM only.** login and dlogin confirm a trial with the update note: 16 bytes in
   the klog area at the top of chip RAM (`kernel/serial.c updnote_set`). zenixboot reads it at the next start only
   if its `AllocAbs` of that area succeeds, and every kernel clears it in `klog_init`. A power-off (or a start in
   which AmigaOS reuses the top of chip RAM, as on 2 MB chip-only machines: knowledge base zenix-d15-updates-ffs.md)
   loses it. Without it zenixboot keeps the trial and retires it only after three starts (D15's fallback), handing
   the bundle over again at each, and zpkg kept refusing the next update meanwhile.

## 2. What changes

1. **Packages install live, always (zpkg).** `zpkg -Syu` installs every package the running system can run at once,
   with no restart, also while a system update is pending or cannot be placed. Only packages that wait for the
   new system are staged for the restart; zpkg says plainly: "N packages wait for the new system: restart to
   finish".
2. **What "needs the new system" means (the system interface level).** `kernel/version.h` gets `ZENIX_ABI`, the
   level of the interface between the system (kernel and base group) and every other package: the system calls,
   their structures and numbers, the servers' protocols, the C library's view of them. The kernel carries it in
   its version record (`ZABI` after `ZSRV`, `kernel/syscall.c`). `kernel/abi.sum` holds the level and a checksum of
   those headers with comments and spacing taken out (`tools/abi.py`); when the headers change, the check fails
   until the level is raised (`tools/abi.py update` after raising it). `mkrepo.py add` refuses a tree whose check
   fails. A changed package's `depends base` becomes the **oldest system in the pool whose level is at least the
   build's** (never newer than the channel's system), not the newest system. So a release with a new kernel but the
   same interface level installs every other package live; a release that raises the level makes its changed
   packages wait, as before. A system older than the first `ZABI` kernel counts as level 0 (so the first release
   with this change still makes everything wait once). Levels may never go down with a newer system (refused). The
   granularity is the build: no per-program analysis. libzt's own ABI marks are between packages (libzt is in a
   package, not the base) and work through ordinary dependencies.
3. **One restart for a system, the confirmation on the disk (zpkg, no zenixboot change).** Whenever zpkg touches
   the boot partition (`-Syu`, `--staged` at the first start of a new system) it judges what zenixboot left by what
   runs now:
   - the state file says `trial` (or `installing`) for the version the running kernel carries, and the base of that
     version is installed: the system evidently came up, so zpkg writes the state file anew with `phase confirmed`
     (the frozen format, every other line kept; `zp_boot_replace`: one header write), the durable form of login's
     note. zenixboot (any version since D15) then never asks about that version again, and "Zenix (previous)" is
     still in the menu (`zenix.old` stays);
   - a bundle whose version is lower than the running kernel's, or equal to it with its base installed, is done:
     zpkg deletes it and its `.sig` (`zp_boot_delete`: the one unlinking write) and goes on;
   - a bundle newer than what runs and not yet installed is replaced when the list has a newer system; one that
     zenixboot installed but that does not run (another kernel was chosen) is left alone, with a plain message;
   - the running kernel's version with its base *not* installed (the root half did not finish) keeps the bundle:
     "restart to finish the system update".
   zenixboot is not changed: the state file it reads is written in its own format, so the zenixboot on every card
   works with this as it is. Its three-start rule stays as the fallback for an update copied by hand.
4. **Plain words in Software.** zpkg's last lines are plain: "everything is up to date", "N packages installed",
   "N packages wait for the new system: restart to finish", "restart to finish the system update (Zenix S, V)".
   Software turns them into "Up to date", "Installed N updates", "Restart to finish the system update (Zenix S)"
   (with Later / Restart now); a failure says "The update did not finish" and Ctrl+L shows zpkg's lines.

## 3. A machine in the partner's state (the 03 bundle in trial, an old zpkg)

The old zpkg refuses `-Syu` while the bundle is there, so it never installs this fix itself, and zenixboot retires
the bundle only after its third start. But the old zpkg installs `zpkg-new` live (its `depends base` is pinned to
2026103000, D22 4.5's bootstrap) and `zpkg-new` is this build's zpkg. Once a release with this change is in the
channel, the partner types once, as root (or with sudo):

    zpkg -Sy zpkg-new
    zpkg-new -Syu

`zpkg-new -Syu` confirms the 03 trial on the disk, deletes the stale bundle, installs what can be installed live,
and places the new system; one restart, whenever convenient, installs it, and from then on the base's own zpkg is
the new one.

## 4. Tests

- `tools/host/zpkg-test.py repo`: the base floor by level (same level: the older system; a raised level: the new
  one; no `ZABI`: the new one; a lower level refused).
- `tools/abi.py check` against the tree.
- `tools/sysupdate-test.sh b`: a power-off after the trial boot (the note lost), then one cold start: `zpkg -Syu`
  confirms the trial and retires the bundle with no extra restart; the next update is written at once; a package
  changed with the same level installs live while the system waits on the boot partition; the summary lines.
