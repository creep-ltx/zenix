# D121: the time - a time server in the settings, daylight saving, the battery clock in local time

Revision 1, 2026-12-21, branch `d121-time`: the design (sections 1-8) before the code; what was built follows in
section 9. The partner's approval: docs/decisions.md 2026-12-21 "Time server and daylight saving" ("in the settings,
set up a time server connection, and the date/time settings need a daylight saving option"). Facts marked *read* come
from this branch's code; *measured* from its build; *verified* from a test that compares.

## 1. In plain words

- **The clock one hour ahead on the A1200 (the found bug).** AmigaOS keeps the battery clock in local time (Swedish
  winter time, UTC+1). Zenix read it as UTC, so `date` said 04:40 UTC at 03:40 UTC, and the panel added the zone's
  hour again: 05:40 on the panel at 04:40 in Sweden. Now a setting says what the battery clock keeps, **local time**
  (the default: an Amiga that also starts AmigaOS) or UTC, as Linux's `hwclock --localtime` and Windows do; the boot
  turns local time into UTC with the machine's zone. The same bug kept sntp from ever trusting its answers on that
  machine (its 10-minute check compared them with a clock an hour off): fixed by the same step.
- **Daylight saving:** Settings, Date & time, "Daylight saving": Automatic (the zone's rule, the default), Always on,
  Off.
- **A time server in the settings:** "Set the clock from the network" on or off, the servers (up to four, the first
  that answers wins; `pool.ntp.org` offered when none is named), how often (at the start and then every 1, 3, 6, 12 or
  24 hours, or only at the start), "Write the time into the battery clock" (off by default), and "Sync now".
- **One Date & time page:** the clock, the zone, daylight saving; the panel's clock (date, 12/24 hours, seconds,
  week); setting the clock by hand; the battery clock; the time servers.
- **Nothing runs in the background:** no daemon. init, which runs anyway, starts `sntp` when a sync is due (an alarm
  in the wait it already makes); `sntp` and the new `hwclock` are loaded only when used.

## 2. Today (*read*)

- **The kernel** (kernel/rtc.c, KINIT: freed after the boot) reads the battery clock once at boot (MSM6242 or RP5C01
  at $DC0000, after checking it is not a mirror of the custom chips and that its seconds tick) and sets the wall clock
  (`wclock`, UTC) from it as if it were UTC, marking `CLOCK_RTC`. Nothing ever writes the battery clock.
- **sntp** (user/sntp.c, net/sntp/: D21 8.3) exists: `/etc/sntp` "server HOST" lines (at most four), asked in order,
  10 s in all, the answer checked (our random stamp back, stratum, leap, kiss of death), the floor file
  `/var/lib/clock` raised only when the answer agrees within 10 minutes with the battery clock. `ifup -a` starts it
  when `/etc/sntp` exists. Once per boot; never again.
- **The zone** is the clock's only (D73): `time-zone` in `~/.config/zenith/settings`, else `/etc/zenith`; zclock.c's
  POSIX rules and its list of about 70 names. `date`, `ls` and the C library stay UTC (a system-wide zone is the main
  session's step, D73 10.3). There is no machine zone the boot could use.
- **Settings' Date & time** (display/settings/settings.c): the zone, the panel clock's rows, "Set the clock", one
  time-server field (`server` line of `/etc/sntp`) and "Set it from the network now".

## 3. The files

### 3.1 `/etc/clock` (new; root's; `setting value` lines, `#` comments)

| Line | Values (default first) | Meaning |
|---|---|---|
| `time-zone` | `UTC` \| a name \| a POSIX TZ rule | the machine's zone: the battery clock's, and every user's clock without its own `time-zone` line |
| `daylight-saving` | `auto` \| `on` \| `off` | with the zone above |
| `battery-clock` | `local` \| `utc` | what the battery clock keeps |

- The file is the machine's time settings, in one place, for text-only systems too (`/etc/zenith` is the desktop's).
  A system-wide zone for `date` and the C library, when the main session builds it, reads this file.
- **Default local:** an Amiga's battery clock was set by AmigaOS (its Time preferences), which keeps local time. Without
  a `time-zone` line the zone is UTC and local = UTC: nothing changes on a machine nobody told its zone.
- zclock.c reads `time-zone` and `daylight-saving` from the user's file, else `/etc/zenith`, else `/etc/clock`.
  `daylight-saving` belongs to the zone it is read with: a file whose zone is taken also gives its `daylight-saving`
  (a user's zone without the line is `auto`, never the machine's choice for another zone).

### 3.2 The settings' new line (`~/.config/zenith/settings`, `/etc/zenith`)

`daylight-saving auto|on|off` (zclock's `ZCK_DST`), next to `time-zone`.

- **auto:** the zone's rule. **off:** the standard offset all year ("CET" in summer too). **on:** the summer offset
  all year ("CEST"; a zone without summer time: its offset plus one hour). Applied to the clock's zone only, never to a
  calendar file's own zones (an event at 10:00 New York time stays that).
- Done by changing the rule once when it is read (`zc_dst_mode`: the rule loses its summer part, its offset the one
  kept), so the clock's every-minute maths is unchanged and costs nothing more.

### 3.3 `/etc/sntp` grows (D21's frozen format: only new words, at the end of the list)

| Line | Values (default first) | Meaning |
|---|---|---|
| `server HOST` | at most four, as before | the servers, in order |
| `sync` | `on` \| `off` | set the clock from the network at the start and every `every` hours (off: only by hand, `sntp`, Sync now) |
| `every` | `24` \| 0-168 | hours between syncs; 0: only at the start |
| `write-battery-clock` | `no` \| `yes` | after an accepted answer, the battery clock is written (`hwclock -w`) |

- An older sntp reports the new words as unknown and ignores them (D21's rule): no harm.
- **The default server:** D21 8.3 (owner question 4) ships `/etc/sntp` only once the project's pool vendor zone exists.
  Until then Settings offers `pool.ntp.org` (the pool's general name) and writes it when sync is turned on with no
  server named; nothing is shipped.

## 4. The kernel (small: `SYS_settime` grows, one new call)

- **`SYS_settime`'s second argument 2** (*the local-time correction*): a1 is the boot's battery clock reading taken as
  local time and turned into UTC. Allowed once per boot, only while the time is still the battery clock's own
  (`CLOCK_RTC` set, `CLOCK_NET` not, no earlier correction, no hand-set time); keeps `CLOCK_RTC` and adds
  **`CLOCK_LOCAL` 4** (SYS_ticks 2). Otherwise -EALREADY (already corrected, or the clock was set since). Root only,
  as the call is. So `hwclock -s` run twice does not move the clock twice, and the trust the certificates lean on
  (D21 8.3) survives the correction.
- **`SYS_rtc` 105** `rtc(op, struct urtc *)`: op `RTC_READ` 0 fills the record (any process): the 13 digits in the
  MSM6242's order (kernel/rtcdigits.h), the chip's hour form (`h24`, the PM bit `pm`) and its kind; op `RTC_WRITE` 1
  (root) writes its digits (each masked to 4 bits). Both -ENODEV when the boot found no clock, -EFAULT for a bad
  pointer. **The kernel only moves the digits;** their meaning (decoding, encoding, the year's form, local time) is
  hwclock's and sntp's, so the resident part stays small (a first form that turned seconds into digits in the kernel
  cost 1.5 KB resident; this one 587 bytes).
- **What stays resident:** the boot's detection (the mirror check, the tick) stays KINIT and records the chip
  (`rtc_kind`: MSM6242, RP5C01); reading and writing the digits move out of KINIT (587 bytes, -Os).
- **Writing**, both chips, interrupts masked while the digits change (zine.c reads the minutes and seconds):
  - MSM6242: HOLD set and BUSY waited for (as the read), the digits written, HOLD cleared.
  - RP5C01: bank 0 with the timer stopped (as the read), the digits written, bank 1's leap-year counter (register 11)
    set to the year mod 4, the timer and the bank as they were.
  - The chip's 12/24-hour mode is kept (PM in the tens of hours when it counts 12). The weekday is written (0 Sunday).
  - **The year as the clock had it:** two digits, or years since 1900 (tens 10-15: FS-UAE's MSM6242 and, so it seems,
    Kickstart's own way): written the way the clock held it, so AmigaOS reads it back as it wrote it.
  - The digit maths is kernel/rtcdigits.h (no hardware, no system calls), tested on the PC (tools/rtc-host-test.c).
- Not tested in an emulator: FS-UAE ignores writes to the battery clock (knowledge base fuzix-on-amiga.md). So writing
  is off by default and said in the manual as not yet tried on real hardware.

## 5. The programs

### 5.1 `hwclock` (new, /bin/hwclock; Linux's name and options)

    hwclock [-r | -s | -w] [-v]

- `-r` (the default): the battery clock now, what it keeps and the UTC time it means: `hwclock: battery clock
  2026-12-21 04:40:12 (local time, Europe/Stockholm) = 03:40:12 UTC; the system clock 03:40:13 UTC`.
- `-s` (`--hctosys`): init's step before the network. With `battery-clock local` and a zone other than UTC: the
  boot's time (still the battery clock's) turned from local into UTC and set with `SYS_settime` 2. Nothing to do
  (UTC, or no battery clock at boot): exit 0 at once. Says one line on the console log: `hwclock: the battery clock
  keeps local time (Europe/Stockholm): the clock set to 03:40:12 UTC`.
- `-w` (`--systohc`, root): the system time written into the battery clock, in local time when it keeps local time.
- Reads only `/etc/clock` (the machine's settings) with zclock.c. About 14 KB, loaded at the boot for a moment and on
  demand.
- A local time that comes twice (the autumn hour) is taken as the first (summer time), as zclock does; a skipped one
  moves forward. Said in the manual: a boot in that hour may be an hour off until sntp.

### 5.2 `sntp` grows

- **The witness is the battery clock, read afresh** (found while designing the periodic sync): the guard compared an
  answer with `SYS_time`, which is the battery clock's time only until something sets the clock. With syncs every few
  hours, one false answer would set the clock and the next false answer would then "agree" with it and raise the floor
  (and write the battery clock). Now sntp reads the battery clock through `SYS_rtc`, turns it into UTC with
  `/etc/clock` (zclock.c linked in: sntp 18 -> 28 KB on the disk, loaded only while it runs) and judges against that;
  without a battery clock (or on an older kernel) as before.

- `sntp --auto` (ifup's and init's): does nothing (status 0, nothing said) when `/etc/sntp` says `sync off`; else as
  `sntp`. `sntp` by hand (and Settings' Sync now) always asks.
- After an accepted answer that raised the floor (the guard trusted it) and `write-battery-clock yes`: runs
  `hwclock -w` and says so. An answer the guard did not trust sets the clock but not the battery clock (one lying
  server must not reach AmigaOS's clock too): said, with the hint `hwclock -w`.

### 5.3 init: the periodic sync

- After `ifup -a`, if `/etc/sntp` exists: the next sync is due `every` hours after the boot. init's wait already takes
  an alarm (D24's daemons): the alarm is the nearer of the daemons' and the sync's, at most one hour (so a changed
  `every` or `sync` counts within the hour). At the alarm init reads `/etc/sntp` (one small file) with sntp's own
  parser (net/sntp/sntpconf.c, split out of sntp.c, no system calls) and starts `/bin/sntp --auto` when due, output
  to the kernel log, never waited for (its end taken in the loop like a daemon's).
- Before `ifup -a`: `/bin/hwclock -s` (waited for; it ends at once when there is nothing to do).

## 6. Settings, Date & time (display/settings/settings.c)

    [the clock: Monday 21 December 2026 04:40:12]
    Time zone            < Europe/Stockholm >
    Daylight saving      ( Automatic | Always on | Off )
    -- The panel's clock --  (as D73)
    -- Set the clock --      Date, Time, [Set the clock]   (also writes the battery clock when it is written)
    -- Battery clock --
    Keeps                ( Local time | UTC )        root; /etc/clock
    -- Time servers --
    From the network     [x]                          /etc/sntp sync
    Servers              [pool.ntp.org se.pool.ntp.org]   up to four, spaces between
    Every                ( At start | 1 h | 3 h | 6 h | 12 h | 24 h )
    Battery clock        [ ] Write the network's time into it
    [Sync now]

- The zone and daylight saving are the user's (their file, as D73); for root they are also the machine's
  (`/etc/clock`): the text under them says which. The battery clock and time-server rows are root's; for others they
  show the values and say "Only root changes the machine's clock".
- No new keys: the pane's rows use the pane's keys.

## 7. Cost

- Nothing when unused: no process, no timer when `/etc/sntp` is missing or says `sync off` and no `every`; the panel's
  clock code unchanged per minute.
- init: the parser (about 700 bytes) and the sync's few lines; hwclock 14 KB on disk, run once at boot (~0.1 s on a
  68020, an emulator's figure in 9); the kernel about 1 KB resident. All measured in 9.

## 8. Tests

- **PC:** tools/zclock-host-test.c grows: `daylight-saving` on/off/auto for Stockholm (summer and winter seconds,
  the names), a zone without summer time with `on`, the files' order (user zone without the line stays auto);
  tools/rtc-host-test.c (new): rtcdigits.h's encoding against `gmtime` for every day 1978-2099 and the 12-hour and
  years-since-1900 forms; tls-core-test's sntp part grows: `sync`, `every`, `write-battery-clock` lines and their
  limits.
- **FS-UAE** (tools/d121-test.sh, one emulator, stock speed: FS-UAE's MSM6242 keeps the PC's local time, exactly the
  A1200's case, and warp mode misses it): an SNTP server on the PC in a user and network namespace (tools/d121-ns.py,
  tools/host/tls-test.py's server on :123, reached as 10.0.2.2 through slirp), its answers switched by a control page;
  a test build whose "hour" is 10 s (UDIAG=-DDIAG_SYNC_HOUR=10) so init's periodic sync is seen. Checked: the clock
  after the boot is the PC's UTC (the server silent: hwclock's doing), hwclock's line in the kernel log, `-s` a second
  time moves nothing, init's sync (nobody runs sntp) takes a server an hour ahead but trusts it with neither the floor
  nor the battery clock, sntp by hand right again (trusted, the battery clock written), `sync off` stops init's syncs,
  `sntp --auto` then does nothing, `hwclock -w` runs.
- **FS-UAE, Settings** (tools/zsettings-test.sh's Date & time part): daylight saving set to Off by keys; the user's
  file and `/etc/clock` (root's zone and daylight saving are the machine's) checked; the page's screenshot.

## 9. As built (branch d121-time, 2026-12-21)

- **As designed**, with two changes found while building: `SYS_rtc` moves raw digits (`struct urtc`), not seconds
  (section 4: 587 bytes resident instead of 1.5 KB); sntp's witness is the battery clock read afresh (5.2).
- **Sizes** (*measured*, against main 6cd96b45): kernel.bin 250,860 -> 251,548 bytes (+688; rtc.o 2,083 of which 587
  resident, syscall + 100; tools/ksize-budget raised). init 22,379 -> 25,573 bytes in memory (+3.2 KB, resident: the
  parser 820 bytes, the sync's code, `struct sntp_conf` 1 KB of bss); sntp 20,014 -> 30,022 (zclock.c; only while it
  runs); zenith-settings 81,512 -> 87,324; the session (zenith) 96,060 -> 96,474 (zclock's new lines); hwclock new,
  22,356 bytes on the disk, 24,725 in memory while it runs (once at boot when the boot read a battery clock).
- **Tests run:** tools/rtc-host-test.sh (666,215 checks), tools/zclock-host-test.sh (165 + the fuzz step),
  tools/host/tls-test.sh units (189) and sntp (19), tools/d121-test.sh in FS-UAE at stock speed (11 checks: the
  battery clock's local time corrected at boot, hwclock -s's kernel-log line and its once-a-boot rule, init's periodic
  syncs, an hour-off server neither trusted nor written to the battery clock, sntp by hand trusted and the battery
  clock written, sync off, hwclock -w), tools/zsettings-test.sh's main part (the Date & time page by keys:
  daylight saving Off, /etc/clock written for root; its screenshot `t-und.png`).
- **Not tested:** writing the battery clock on any real chip (FS-UAE ignores the writes: the encoding is tested on the
  PC only), the RP5C01 at run time, anything on the A1200 (the partner's machine is the case this fixes: after the
  merge, `hwclock` there should say "local time" and `date` the real UTC), the full `make check`.
- **The default server** stays unshipped (D21 owner question 4); Settings offers `pool.ntp.org`.

## 10. Fix: the boot's sync before the network (2026-12-22)

- **Found on the A1200** (Zenix 0.2.147, 2026-12-21): after a reboot the clock stayed 35 s off; `/var/lib/clock` was
  older than the boot; a manual `sntp --auto` worked at once. *Cause (reproduced in FS-UAE):* `ifup -a --boot` does
  not wait for the network, so its `sntp --auto` ran before the interface had an address. lwIP has no name server
  until the DHCP lease brings one (`dns_gethostbyname` returns ERR_VAL: "non-recoverable failure in name resolution"),
  so every named server failed at once and sntp ended; the next sync came only `every` hours later. sntp's retry
  covered a send that could not be routed, never a name that could not be looked up. Its errors went to ifup's
  console, its report to /dev/null, so nothing was left to read afterwards. FS-UAE's boot missed it: slirp's lease
  comes in under a second, a real Ethernet link and DHCP take seconds.
- **Fix:** `sntp --auto` first waits (up to 2 minutes, `SNTP_NETWAIT`) for an interface that is up, not the
  loopback, has an address and carries the default route, and says how long it waited ("sntp: the network came up
  after 4.5 s"); then as before (10 s for the answers). ifup's sntp writes its report and errors to the kernel log
  (`dmesg`), as init's later syncs do. `sntp` by hand does not wait. sntp 28,060 -> 28,512 bytes on the disk,
  ifconfig 11,284 -> 11,364.
- **Test:** tools/d121-test.sh part b: `/etc/sntp` names `b.zenix.test`, a name only the lease's name server knows
  (tools/d121-ns.py's DNS server behind slirp's 10.0.2.3; lwIP caches names, so a new one), `ifdown -a`, then
  `sntp --auto` in the background and `ifup -a` 3 s later: the old sntp said "non-recoverable failure in name
  resolution" at once (FAIL), the new one waited 4.5 s and asked the server; b2: the syncs' lines are in `dmesg`.
  13 checks PASS at stock speed.
- **On the A1200 after the update:** reboot, then `dmesg | grep sntp` should show "the network came up after N s" and
  "the clock set from ..."; `ls -l /var/lib/clock` newer than the boot when the answer was trusted.

## 11. Fix: the clocks outside Zenith were still UTC (2026-12-24)

- **Found on the A1200:** the graphical login said 19:12, the desktop 20:12. *Cause:* only Zenith's programs read the
  zone; dlogin's greeter and zdesk's bar printed `SYS_time` modulo a day (both manual pages said "The clock is UTC").
- **Fix:** dlogin reads the machine's zone each time the greeter comes up (`zc_cfg_machine`: `/etc/zenith`, then
  `/etc/clock`; nobody has logged in, so never a user's file), zdesk the user's, as Zenith does (`zc_cfg_read`), when
  the desktop starts. Both link zclock.c: 8.1 KB more in memory each (dlogin 38,082 -> 46,160 bytes, zdesk 72,565 ->
  80,659).
- **Checked:** tools/dlogin-test.sh reads both clocks off the screenshots with the machine at UTC + 5:30.
- **Since D128 ([d128-local-time.md](d128-local-time.md)) all of this is local
  time.** Until then still UTC, as section 3.1 left them: `date`, `ls`, `cal`, `irc`,
  `mail`, the transfer clients' listings and the C library; in the desktop Zenith IRC's times and the files' dates in Zenith
  Files, View, Transfer, Archive and zdesk's `files`, and Screenshot's file names. No other place shows a time before
  a login: the text login and the boot's messages have none.
