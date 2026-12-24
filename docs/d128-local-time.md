# D128: local time everywhere

Revision 1, 2026-12-24, branch `d128-localtime`: the design (sections 1-7) before the code; what was built follows in
section 8. The approval: docs/decisions.md 2026-12-24 "Local time everywhere". *Read*: from this branch's code or the
named document; *measured*: from its build or an emulator; *verified*: by a test that compares.

## 1. In plain words

- With a time zone set, every date and time Zenix shows is that zone's local time, daylight saving and all: `date` and
  the panel's clock, `ls -l`, mail, the browser. Nothing says UTC unless it was asked for (`date -u`), and another
  place's time is shown only when asked for: `TZ=America/New_York date`.
- A time typed is local too (`date -s`).
- The kernel, the disks and the network keep UTC inside; a time is turned into local time where it is shown.
- A file dated in summer is shown with summer time, one dated in winter with winter time, whatever the season now.
- Files AmigaOS wrote show the time AmigaOS shows, and the other way round.

## 2. One lookup

The zone, first hit wins (the panel's order since D121, with `TZ` before it):

1. `TZ` in the environment: a name of the list or a POSIX rule, a leading `:` passed over; its daylight saving is the
   rule's. Something unknown (or empty) is UTC, as in the C libraries.
2. `~/.config/zenith/settings`, 3. `/etc/zenith`, 4. `/etc/clock`: `time-zone`, with the `daylight-saving` of the file
   it was read from or of a file before it (D121 3.1).

- `user/ztz.c` holds the lookup, the zone rules and the sums; it moved out of display/zenith/zclock.c, which now calls
  it. libz, the C library (`tzset`, so `localtime`, `mktime` and `strftime` too) and libzt.1 all carry this one source, so `date`
  and the panel cannot disagree.
- **The greeter** (nobody logged in): 3 and 4. **The machine's own time** (`hwclock`, `sntp`'s witness, and now the
  drivers of volumes that hold local time, section 5): 4 alone, the battery clock's zone.
- **Changes while programs run:** the lookup is kept per process with the three files' inode, date and size. A time
  shown five seconds or more after the last look costs three `stat` calls first; the files are read again only when one of
  them changed. So a zone chosen in Settings is in every program's next drawing, with no message, no signal and no cost for a program
  that shows no time. Not chosen: a message to every window (the text console's programs have none).

## 3. Size: what every tool pays

zclock.c is 8 KB in a program, half of it the table of zone names. Dozens of programs show a time. The ways weighed:

| Way | Each program | Against it |
|---|---|---|
| zclock.c linked into each | 8 KB | 240 KB of disk, and as much again in memory while they run |
| the rule worked out once, by login or Settings, in an environment variable or a file | ~1.5 KB | a stale copy: a shell started before the change, a file edited by hand; `date` and the panel then disagree |
| the zone in the kernel (one system call) | ~0.2 KB | resident memory on every machine, users with their own zones, the kernel stays UTC (the decision) |
| a loadable shared piece (ZLB1, D72) | ~0.3 KB | a library load for each `ls`, and a program that cannot start without it |
| **the code small and linked, the names in a file** | ~4.5 KB (planned 2.5), only the functions called | one more small file read, only for a zone given by name |

Chosen: the last. **`/lib/zones`** (package `base`, about 3 KB, text) holds the names and their rules, and is now the
only copy: Settings' list, the calendar's TZIDs and Outlook's names come from it too, so zclock.c's programs shrink by the table. A
line is `RULE<tab>NAME<tab>NAME...`; the names of lines starting with `-` are read but not offered in Settings; `#` starts a
comment. A missing file: a zone given as a rule still works, a name is UTC.

- **Speed:** the lookup is done once a run. The offset is kept with the stretch of time it holds for (from one change
  to the next), so a folder's files of one season cost a comparison and an addition each.
- **libzt.1** exports the functions, so the desktop's programs share one copy (new exports at the end of its list).

## 4. The calls (libz.h, and zenix.h for C library programs)

| Call | What |
|---|---|
| `zlocal(t)` | the UTC second `t` as local seconds, for `zdate`; `zldate(t, &d)` does both |
| `zutc(l)` | local seconds (a typed time) as UTC; a time that comes twice in autumn is the first, a skipped one in spring moves forward |
| `zlzone(t)` | the zone's letters then ("CET", "CEST", "+0530" when it has none) |
| `ztz_who(w)` | before the first use: whose zone (`ZTZ_USER`, `ZTZ_MACHINE` the greeter's, `ZTZ_CLOCK` /etc/clock's) |
| `ztz_gen()` | a number that changes when the zone did: programs with a `zc_cfg` of their own read it again then |

Dates are `u32` as `SYS_time`'s; before 1970 or past 2106 in local time is held at the end of the range.

## 5. File systems

| Volume | Stores | Before | Now |
|---|---|---|---|
| ext2, ZenixFS, NFS | UTC | UTC | the same |
| OFS/FFS (ffsd), PFS3 (pfs3d) | AmigaOS's local time | read and written as if UTC | turned from and into local time in the driver |
| FAT (fatd) | local time, no zone | as if UTC | the same as FFS |
| exFAT (exfatd) | local time with an offset from UTC | the offset obeyed; written as UTC, offset 0 | written as local time with its offset; a stamp without an offset is local time |
| ISO 9660 (iso9660d) | local time with an offset | the offset obeyed | the same |

- **The trap:** with only the display changed, AmigaOS's files would have been an hour or two late in Zenix (the
  driver called 14:00 local "14:00 UTC", shown as 16:00 in a Swedish summer). The conversion belongs in the driver:
  what it hands out is true UTC, for `ls`, `cp -p`, `make` and NFS alike.
- **The zone is `/etc/clock`'s**, the battery clock's: the time AmigaOS had when it wrote the date. A user whose own
  zone is another one sees these files in his zone, rightly.
- **Existing datestamps are never rewritten.** Files Zenix itself wrote on such volumes before this change hold UTC;
  they show an hour (two in summer) early, as they always did in AmigaOS. Nothing marks them, so nothing can tell them apart.
- **Once a year:** AmigaOS does not move its clock by itself. A stamp inside the hour skipped in spring is shown an hour
  later; one in the hour that comes twice in autumn keeps its text.
- A driver reads `/etc/clock` at its start and looks again as section 2 says. The root file system's server never waits for
  these drivers, so the look cannot wait in a circle.

## 6. Archives, networks, AmigaOS programs

- **zip, LhA (levels 0 and 1), LZX:** local time inside, taken and written as such. **tar, gzip, LhA level 2 and its Unix
  date:** UTC, turned into local time in the listing. ZINE's programs and the ported AmigaOS ones (Ahiru, Sumi, Maki,
  Markdown) get AmigaOS datestamps in local time, as on AmigaOS; wasabid too.
- **Mail:** a message's date is shown in local time whatever zone its sender wrote; the `Date:` line sent carries local time
  and its offset. "All headers" shows the lines as they came.
- **FTP:** MLSD's times are UTC by its standard: shown local. LIST's are the server's own text in a zone it does not say. They are taken as UTC and shown
  local: lftp's default (its manual, `ftp:timezone`: "The default is GMT"). SFTP's are UTC.
- **Stay UTC or GMT inside:** HTTP and cookie dates, certificates, SNTP, the package list's dates, `/var/lib/clock`,
  the certificates' floor, calendars' `Z` times. Said to the person, they are local.
- **JavaScript:** `Date`'s local functions and `getTimezoneOffset` follow the C library.

## 7. Tests

- **PC, tools/ztz-host-test.sh** (new): `user/ztz.c` against the PC's own zoneinfo (Python's zoneinfo) for Stockholm,
  New York, Kolkata, Lord Howe and UTC, hour by hour around every change from 2007 to 2037 and by a stride between, both ways, with
  daylight saving auto, on and off; the lookup's order with real files; a change seen while it runs.
- **FS-UAE, tools/localtime-test.sh** (new; check.sh `localtime-test`): the zone set to Stockholm: `date`, `date -u`, `TZ=`, `ls -l` and `stat` of a summer
  and a winter file, `touch` after `date -s`, a PFS3, an FFS and a FAT volume with stamps AmigaOS's tools wrote, the C library through Lua, the panel's clock;
  then the zone changed while programs run.
- The programs' own tests grow where they show a time.

## 8. As built (2026-12-24)

- **As designed**, but the code is larger than planned: about 4.5 KB in each program that shows a time (the first form
  was 10-11 KB: malloc, the environment's store, printf and 64-bit sums came with it; it now reads its files by lines
  on the stack and counts in 32 bits). The stack it needs: about 2.5 KB.
- **Sizes** (*measured*, files on the disk, against main 52d94bad): `date` 7,904 -> 12,856 bytes, `ls` 26,896 -> 31,340,
  `stat` 4,644 -> 9,980, `cal`, `irc`, `mail`, `sftp`, `ftp`, `unlha`, `zpkg`, `zinstall`, `wasabid`, `tlspipe`, `zine` and the four
  drivers + 4.1 to 4.7 KB each; libzt.1 + 6.0 KB; the session, Settings, Mail and Calendar - 6.6 to 7.0 KB each,
  `zdesk`, `dlogin` and `hwclock` - 4.6 to 5.3 KB, `lua` - 2 KB, zenith-web + 2.9 KB and its scripts' part + 0.9 KB. All programs together
  + 62 KB, and `/lib/zones` 3.1 KB. The kernel is unchanged.
- **Speed** (FS-UAE's stock A1200 with fast RAM: an emulator's figures): `ls -l` of 500 files 1.98 -> 2.04 s, of one file
  0.10 -> 0.14 s: the lookup, once a run.
- **Found on the way:** a Date made from local fields in JavaScript was an hour off just after a change (patch 0045,
  now as Node), and `Intl` said the zone was UTC. Its `resolvedOptions().timeZone` now names a zone with the machine's winter and
  summer offsets, not always the very one set. A page's own `timeZone` option for a named place is still not followed
  (local time shown).
- **The interface level** (`ZENIX_ABI`, D76) is 6: a package built now needs a system with `/lib/zones` and libzt.1's new exports, so it
  waits for it instead of showing UTC on an older one. The size checks of `mail` (90 -> 96 KB) and `irc` (60 -> 62 KB) are raised.
- **Not converted, on purpose:** the package list's dates (`zpkg`, whole days in UTC, compared, not a time of day), mail's
  "all headers", the kernel's boot line with the battery clock's digits as they are, `date +%s`.
- **What the user sees change:** files Zenix wrote on FFS or FAT volumes with an older version (section 5; its exFAT
  stamps carried their offset, 0, and stay right).
