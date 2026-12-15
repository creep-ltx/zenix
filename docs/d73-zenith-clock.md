# D73: the panel's clock with the date, a calendar pop-up, icons for the tools

Revision 1, 2026-12-15, branch `d73-clock`: the design (sections 1-9) before any code; what was built follows in
section 10. The partner's approval: docs/decisions.md 2026-12-15 "Clock, date and calendar" (the date setting and the
pop-up now; the calendar program and its sync later, with the network programs). The icons are d71 11.4's item 4 and
D72 10.8's "not done". Facts marked *read* come from the code on this branch; *measured* from this branch's build.

Zenith's spirit holds: a modern desktop, not bloated; small; instant; nothing running in the background; only what
changed drawn again; every key in a keys file; three themes; the scales 1, 1.5 and 2; a ZEXL program on libzt.

## 1. In plain words

- The panel's clock can show the date beside the time: off, short ("Tue 15 Dec") or long ("Tuesday 15 December
  2026"), the week number ("W51"), 24 or 12 hours, seconds or not. Settings, Date & time, has the choices; the panel
  follows at once.
- The clock shows the time of a time zone (a setting, UTC as before when none is set). Zenix keeps the system clock
  in UTC; the zone is applied when the time is shown. Summer time follows the zone's rule.
- A click on the clock opens a calendar under it: the month as a grid with the week numbers, today marked, the chosen
  day's events below. Arrows and buttons go to the previous and next month and year, "Today" comes back, the keys
  move by day and week. Esc, the clock again, or a click anywhere else closes it.
- Events come from `.ics` files (iCalendar, the format every calendar exports and CalDAV speaks) under
  `~/.local/share/calendar`. The calendar program and the sync with iCloud, Google, Microsoft and others (later)
  write the same files, so the pop-up shows them without change.
- The small tools get their own icons in each theme: calculator, system monitor, screenshots, software, help,
  Markdown, archives, PDF, and a calendar.

## 2. What is there (read)

- **The clock** (display/zenith/panel.c): `panel_draw` draws the whole panel; the clock is `HH:MM` of `sys_time() %
  86400` (UTC) in the bold font at the right; `panel_tick` (each pass of the session's loop, at most 0.5 s apart)
  draws **the whole panel** again when the minute changed. No time zone anywhere: `date` says "UTC; Zenix has no time
  zones yet", Settings' Date & time says "UTC (Zenix keeps the clock in UTC)", d70 28.8 lists time zones as not built.
- **The settings file** `~/.config/zenith/settings`, else `/etc/zenith`: "key value" lines; the session reads `drag`
  itself (zenith.c `settings_read`), the kit the rest (`zt_prefs`, whose size is frozen by D72 2.5: no new fields).
  zenith-settings writes a key's lines with `zt_settings_lines` (the other lines kept) and sends the session SIGHUP.
- **Pop-ups:** the panel's menus are `WK_BAR` windows drawn by the session with `zt_fill`, `zt_text`, `zt_part`
  (`ZP_MENU`, `ZP_MENUSEL`), their keys taken by a temporary grab (`grabs_set(1)`). `WK_OVERLAY` (D72 5): no frame, in
  front of everything, not managed, focused when it opens (its client gets the keys), one a client.
- **Clicks elsewhere** all reach the session: another window's press is `EV_WM_CLICK`, the desktop's and the panel's
  are their `EV_BUTTON`.
- **Keys:** the session's global keys are zdesk's format (display/zdesk/wmkeys.c, `A_*` actions); a program's own keys
  are display/keys.h's (`keys_load`: built-in text, then `~/.config/PROG/keys`, `PROG -K` prints them).
- **Icons:** tools/mkicons.py draws every icon from shapes in each theme's style; the names are libzt's `zt_iconname`
  (`ZI_*`, part of the theme format); the session publishes each at 16 and 32 at a theme's start; mkthemes.py packs
  them into `pack.1x`. The tools use stand-ins today: calculator `program`, monitor `screen`, screenshots `picture`,
  software `package`, help `info`, Markdown `document`.

## 3. The settings (the file's lines; zenith-settings writes them)

| Line | Values (default first) | Meaning |
|---|---|---|
| `clock-date` | `short` \| `long` \| `off` | the date beside the time: "Tue 15 Dec" / "Tuesday 15 December 2026" |
| `clock-order` | `dm` \| `md` | day before month ("15 Dec") or month before day ("Dec 15") |
| `clock-hours` | `24` \| `12` | "14:05" or "2:05 PM" |
| `clock-seconds` | `no` \| `yes` | seconds shown (the clock then changes every second) |
| `clock-week` | `no` \| `yes` | the week number in the panel ("W51"; long: "Week 51") |
| `week-start` | `monday` \| `sunday` \| `saturday` | the calendar's first column; Monday counts weeks by ISO 8601 (week 1 holds the first Thursday), the others by the week holding 1 January |
| `time-zone` | `UTC` \| a name \| a POSIX TZ string | the clock's zone: a name of the built-in list (`Europe/Stockholm`) or a rule (`CET-1CEST,M3.5.0,M10.5.0/3`) |

- **Defaults:** ISO 8601's (Monday, ISO weeks, 24 hours, day before month) and UTC: what the system knows without
  being told. Nothing names a country. The partner picks `Europe/Stockholm` once; a US user picks `sunday`, `12`, `md`.
- **The date shown by default** (`short`): the brief asks for the date as an option; a desktop of today shows it, and
  it costs 70-90 pixels at 1x. `off` gives the old clock exactly.
- Each line is read from the user's file, else `/etc/zenith` (the system's default, root's), line by line: a user
  who sets only the zone keeps the system's other choices.
- **The zone is the clock's, not the system's:** `date`, `ls`, the C library stay UTC. A system-wide zone (libz,
  libc's `localtime`, `date`) is the main session's step (shared files); it should read the same names and the same
  line, and the clock then follows it. Said in 10.
- **Shared code:** the formats, the zone rules and the week numbers are one file, display/zenith/zclock.c, built into
  the session and into zenith-settings (its Date & time pane shows the local time with the same code). Not in libzt:
  a program that shows no clock pays nothing, and libzt's slots stay as they are.

## 4. Time zones (display/zenith/zclock.c)

- **A rule** = POSIX TZ's: a standard offset, and optionally a summer offset with its start and end as "month, week
  (1-4, 5 = last), weekday, local time" (`Mm.w.d/time`); `Jn` and `n` day forms and `<+03>`-style names are read too.
  One parser for the setting, the built-in list and the .ics files' zones.
- **The built-in list** (about 40 names, 2 KB): the IANA names people pick and .ics files carry (Europe's capitals by
  their rule groups, the US and Canada, Latin America, Asia, Oceania, Africa's big ones) and Outlook's Windows names
  ("W. Europe Standard Time"), each to its current rule. Rules change rarely; a changed one is a line in this list. A
  zone with history (old rules) is not modelled: the current rule is used for every year (said in the pop-up's
  limits, 10). The list is also the Settings pane's choices.
- **utc -> local:** the offset at that UTC second (the summer start and end of that year computed, 30-40 operations);
  **local -> utc** (a .ics time with a TZID, the Settings pane's "set the clock" fields): the standard offset, then
  the summer one if the result falls in summer; a time that does not exist (the hour skipped in spring) moves forward
  by the hour, an hour that comes twice takes the first.
- **Range:** Zenix's clock is an unsigned 32-bit count of seconds from 1970 (to 2106). Days are signed counts from
  1970-01-01 (proleptic Gregorian), so dates before 1970 in .ics files (birthdays) work.

## 5. The panel's clock

- **Only the clock is drawn again:** its text is drawn into its own rectangle (its background filled, the text right
  aligned) in one batch, nothing else of the panel touched. The rectangle is as wide as the widest text since the
  panel was last drawn whole: when the text grows past it (a longer day name, "9:59" to "10:00" at 12 hours), the
  whole panel is drawn again once (the window buttons may need to give way); a narrower text stays right-aligned in
  the old rectangle.
- **When:** the minute's change (or the second's with seconds). The session's loop waits at most 50 ticks today; with
  seconds shown it waits until just after the next second is due (the tick of the last change seen + 100, then a tick
  at a time until it changes, so the wait settles on the second's edge): 2-3 wakes a second, nothing between. Without
  seconds the loop is as before. No timer, no thread.
- **The setting changes** (SIGHUP, as for the theme): the clock's lines read again, the panel drawn whole once.
- The clock is a hit area of the panel (`H_CLOCK`, named "Clock" in the panel's `WS_UI` lines for wasabid): a click
  opens or closes the calendar.

## 6. The calendar pop-up (display/zenith/cal.c)

### 6.1 The window

- A `WK_OVERLAY` window of the session: no frame, in front of every window and the panel's menus, given the keys
  when it opens. Placed under the panel at the clock's right edge, on the server's 8-pixel column, inside the screen;
  focus goes back to the window that had it when it closes. Not in the window list, not in the focus cycle.
- **Why not a kit window:** kit windows are `WK_NORMAL` (framed, managed, in the list); the panel's menus are drawn by
  the session the same way as this, with the theme's parts. No new kit widget is needed.
- Opening a menu, the launcher, a workspace change or a theme change closes it; the theme's change redraws nothing of
  it (it is gone).

### 6.2 What it shows

```
 +----------------------------------------+
 |  <<  <     December 2026      >  >>    |   header: year and month back and forward, the month's name
 |  Wk  Mo  Tu  We  Th  Fr  Sa  Su        |   the week-day initials from week-start
 |  49       1   2   3   4   5   6        |   six rows always (no jump in height between months)
 |  50   7   8   9  10  11  12  13        |   today: the accent's ring; the chosen day: the selection's fill;
 |  51  14 [15] 16  17  18  19  20        |   a day with events: a dot under its number; other months' days dim
 |  ...                                   |
 |  Tuesday 15 December         [Today]   |   the chosen day; "Today" (dim when the chosen day is today)
 |  10:00   Dentist                       |   the day's events: all-day ones first, then by time;
 |  All day Lucia                         |   "No events" when there are none; "+3 more" when they do not fit
 +----------------------------------------+
```

- **Sizes from the theme:** a cell is the UI font's widest two digits plus padding, at least `zt_px(6)` wide and the
  theme's row high; the header and the day line one row each; the events area three rows at 1x on a screen taller
  than 400 pixels, fewer down to one on 640 x 256 (the pop-up is cut to the room under the panel: the grid shrinks its
  rows to the font's height plus two before the events area goes below one line).
- **Buttons** are the theme's button picture (hover and pressed states), the arrows the UI font's `‹ ›` and `« »`.
- **"Open Calendar"** is shown only when `/bin/zenith-calendar` exists (checked when the pop-up opens): until the
  program comes the button is not there, and the area is not reserved.

### 6.3 Drawing only what changed

- Opening: the whole pop-up in one batch (its `EV_EXPOSE`), drawn before the events are read; the dots and the day's
  events follow in a second batch (6.5). An expose later draws only its rectangle.
- A day chosen in the same month: the old and the new cell and the events area. A month or year change: the title,
  the grid and the events area (the header's buttons and the frame stay). Hover: the button left and the button
  entered. "Today" in the same month: as a day chosen.

### 6.4 Keys (`~/.config/zenith-clock/keys`, the one keys format; `zenith -K` prints them)

| Key | Action | | Key | Action |
|---|---|---|---|---|
| Left, Right | `day -1`, `day 1` | | `t`, Return on the Today button | `today` |
| Up, Down | `week -1`, `week 1` | | Esc, `q` | `close` |
| Shift+Left, Shift+Right | `month -1`, `month 1` | | `?`, Help, F1 | `keys` (the key list in the events area) |
| Shift+Up, Shift+Down | `year -1`, `year 1` | | `o` | `open` (the calendar program, when there) |

The Amiga keyboard has no Page Up, Home or End: Shift with the arrows does their work. The desktop's keys file gets
an action `calendar` (wmkeys.c; zdesk says it is not used there, as for `launcher`), on Amiga+C when no line names it.

### 6.5 Events: the store and the reader

**The store (for the calendar program and the sync too):** `~/.local/share/calendar/`, one folder a calendar, one
`.ics` file an event (vdir, the layout vdirsyncer, khal and other CalDAV tools use):

```
~/.local/share/calendar/
    personal/                  a calendar (the folder's name is its id)
        displayname            optional: its name to show ("Personal")
        color                  optional: #RRGGBB (vdir's)
        2f1c...@example.org.ics    one event (VCALENDAR with a VEVENT, its VTIMEZONEs), named by its UID
    holidays.ics               a file of many events right in the folder (an imported or subscribed .ics)
```

The pop-up only reads. A sync tool writes one file an event (atomic renames), so a half-written file is never seen;
a file it cannot parse is skipped and counted ("1 file not read" in the events area).

**What is read** (display/zenith/ics.c, no system calls: built on the PC for its host test):
- Lines unfolded (a line starting with a space or tab continues the one before; CRLF or LF), property names and
  parameters case-insensitive, quoted parameter values, TEXT unescaped (`\n \, \; \\`), UTF-8 kept.
- `VEVENT`: `SUMMARY`, `DTSTART`, `DTEND` or `DURATION` (none: a timed event lasts 0, an all-day one its day),
  `RRULE`, `EXDATE` (up to 8 an event), `STATUS:CANCELLED` (skipped), `UID` (not kept), and `RECURRENCE-ID`
  overrides (shown as their own events; the occurrence they replace is skipped when its UID and date match).
- **Times:** `VALUE=DATE` (all-day; `DTEND` exclusive), `...Z` (UTC), `TZID=` (the file's `VTIMEZONE` of that name
  when there, else the built-in list's name, else the clock's own zone), and floating times (the clock's zone).
- **`VTIMEZONE`:** its `STANDARD` and `DAYLIGHT` parts' `TZOFFSETTO` and their yearly `RRULE` (`BYMONTH`, `BYDAY`
  `-1SU`/`2SU`...) become a rule of section 4; a zone without a rule takes its last part's offset.
- **`RRULE`:** `FREQ=DAILY|WEEKLY|MONTHLY|YEARLY`, `INTERVAL`, `COUNT`, `UNTIL`, `BYDAY` (weekly: the days; monthly and
  yearly: one day with its ordinal, `2TU`, `-1FR`), `BYMONTHDAY` (monthly: one day, negative from the end), `BYMONTH`
  (yearly). Others (`BYSETPOS`, `BYWEEKNO`, hourly) are read as the plain rule of their `FREQ` - best effort, said in
  10. Occurrences are made in the event's own zone (10:00 every Monday stays 10:00 across summer time) and shown in
  the clock's zone.
- **Bounds:** a file at most 512 KB (a bigger one is skipped and counted), at most 1,000 events in all, 64 folders,
  256 files a folder, 2,000 rule steps an event and range (a `COUNT` past them stops there). The parser never reads
  past its buffer, whatever the bytes (fuzzed, section 8).

**When:** when the pop-up opens (after its first drawing), never in the background. The events of the store are kept
only while the pop-up is open (about 90 bytes an event, malloc'd) and freed when it closes: nothing stays in the
session. A month change expands the rules for the grid's 42 days (the dots) from the kept events; no file is read
again. *Estimate:* a store of 100 events reads and parses in well under 0.1 s on a 68020 (a 50 KB text); measured in
10 on the emulator.

## 7. Icons (tools/mkicons.py, display/zt/theme.c)

Nine new names appended to `zt_iconname` (the theme format's list; old themes simply lack them): `calculator`,
`monitor`, `camera` (screenshots), `software`, `help`, `markdown`, `archiver`, `pdf`, `calendar`. Each drawn from
shapes on the 32-unit grid as the others, in each theme's style (Daylight's soft shading, Heritage's hard black edge
and flat fills, Undercity's dark glass with a teal edge), at 16, 32 and 64. The launcher's `.app` files of the tools on
this branch name them; `archive.app` and `pdf.app` are the tools helper's (branch d71-tools2): `icon archiver` and
`icon pdf` there at the merge. The editor keeps `editor` (it has its own already).

- **The library:** `zt_iconname` is exported data whose layout grows: `__zl_abi_2` is appended to libzt.exports
  (D72 2.5's rule), so a program built against the new list is refused by an older library.
- **The cost:** each icon is published at 16 and 32 at a theme's start: 9 x (1 + 4) KB = 45 KB more of the server's
  image memory at 1x (180 KB at 2x), and the packs grow (measured in 10).

## 8. Tests

- **Host** (`tools/zclock-host-test.sh`, ASan and UBSan, in check.sh's HOST list): days and weekdays against a
  model across 1600-2200; ISO and US week numbers against known years (2020-W53, 2021-W52, 2026-W53...); the zones:
  Stockholm's 2026 summer start and end to the second, New York's, Sydney's (south), a skipped and a repeated hour;
  the clock's texts for every setting; the .ics parser on fixture files (folded lines, escapes, all-day, UTC, TZID with
  and without VTIMEZONE, a Windows TZID, RRULEs of each kind with COUNT/UNTIL/INTERVAL/BYDAY/EXDATE, a cancelled
  event, a RECURRENCE-ID); then a **fuzz step**: 20,000 random mutations of the fixtures (bytes flipped, cut,
  repeated, lines swapped) through the parser and the expansion, nothing past a buffer (ASan) and no undefined
  behaviour (UBSan); with `ZCLOCK_FUZZ=N` longer.
- **FS-UAE** (`tools/zclock-test.sh`, new, the session as zsession-test runs it; 800 x 600 x 32, then 640 x 256):
  the clock set by `date -s`; the settings file with `time-zone Europe/Stockholm`, `clock-date long`, `clock-week yes`,
  `clock-seconds yes`: the session's -v line says the text it drew; a click on the clock opens the pop-up (its -v line:
  the month, today, the events read); an .ics file in the store with an event today is listed; Right, Down, Shift+Right
  move the day and month (the -v lines); `t` comes back; Esc closes it and focus goes back; a click on the clock opens
  it and a click on the desktop closes it; only the clock's rectangle changes between two seconds (two dumps compared:
  every differing pixel inside the clock's rectangle); screenshots of the open pop-up in the three themes and at 640 x
  256 (OUT/zc-THEME.png).
- zenith-settings: zsettings-test's part for Date & time is extended: the pane's new rows write their lines, and the
  session's clock follows (its -v line).
- Before reporting: the host tests, zt-test, zsession-test, zsettings-test, zenith-test.

## 9. Order of work (my hours)

1. This note (0.5 h). 2. zclock.c and ics.c with the host test and the fuzz step (3 h). 3. The panel's clock and the
settings' lines (1.5 h). 4. The pop-up (3 h). 5. Settings' rows (1 h). 6. The icons (1.5 h). 7. The FS-UAE test,
the suite, the sizes, section 10, the man pages, the Knowledge note (2 h).

## 10. As built (2026-12-15, branch `d73-clock`)

Built as sections 3-7 say; what differs or was found on the way:

- **Sizes** (*measured*, 68k bytes, against main a8ec9b1 built the same way):

  | Program | image before | image after | memory before | memory after | file before | file after |
  |---|---|---|---|---|---|---|
  | zenith (the session) | 31,416 | 59,780 | 71,416 | 104,000 | 39,144 | 72,648 |
  | zenith-settings | 39,092 | 49,180 | 64,156 | 74,344 | 48,852 | 60,484 |

  The session's growth is 27 KB of code: cal.c 8.7 KB, ics.c 9.5 KB, zclock.c 9.1 KB (3 KB of it the zone list's
  names and rules), and 3 KB of bss (the keys, the store's header). zenith-settings takes zclock.c for its Date & time
  pane (+10 KB). No 64-bit division is linked (`zc_day` divides by 128 and 675: two floors are one). **This is more
  than a clock should cost the always-resident session**; 10.3 names the cure that is left.
- **displayd-zenith:** a theme now names 145 shared images (59 parts, 41 icons at two sizes, the pointer, the
  wallpaper's); the server's name table held 128 and its image table 256 (a theme switch holds two themes' images
  until the old one is freed: 288). Found by zsession-test (38 of 41 icons found, Daylight's parts missing after
  three switches). `NSHARED` 128 -> 192 (displayd-zenith only) and `NIMG` 256 -> 320: +3.8 KB of the server's memory.
- **The desktop's art in strips:** after that, zsession-test's third theme switch (8 MB of fast RAM, 800 x 600 x 32)
  still lost Daylight's art: the server could not get one 344 KB block for it (-ENOMEM with 4 MB of the session's
  image allowance free: the memory was there, not in one piece). The session's desk.c now blends and uploads the art
  in strips of 32 rows (64 KB pieces at most, a strip buffer instead of the whole art in the session too) and says a
  refused strip. main's build passed the same test with 90 KB less in the switch: it was at the edge before.
- **The packs and icons:** Daylight's pack.1x 90,926 -> 105,805 bytes, Heritage's 25,622 -> 30,224, Undercity's
  147,732 -> 171,586; the nine icons' PNGs 32.6 KB, 7.3 KB, 47.4 KB (three sizes, a theme). The server's image memory
  at a theme's start grows by 45 KB at 1x, as 7 said.
- **The settings' SIGHUP no longer publishes the theme when only the clock's (or the drag's) lines changed:** the
  session keeps the `zt_prefs` it last published with and compares; a clock setting redraws the panel's clock only.
  Before, every Settings change made every Zenith program read the theme again (3.6-8 s in FS-UAE).
- **crt0-zl.S's version word** (`.long ZL_ABI`) after the entry code: `__zl_abi_2`'s slot disassembles as `asrw
  %a5@`, so mkzexe's a5 check refused every ZEXL program. The word has its own label `_zl_abi_ref`, which the check
  skips (it is data). Any later `__zl_abi_N` would have met this by chance.
- **Glyphs pass their advance:** the clock's area is filled 2 pixels wider on each side than its text before the new
  text is drawn (a seconds digit left a sliver of the one before at its right edge in Undercity).
- **The pop-up's inside** is filled with the field colour over the theme's menu picture (Heritage's and Undercity's
  menu pictures are a shade off the field colour: the events area showed as a box).
- **The header's buttons** are `«` `‹` `›` `»` (the year, the month) in the theme's bold font.
- **ztgallery -s without windows** is not ended by the session's logout (nothing of it to close): zclock-test's
  scripts end with `quit`.

### 10.1 Tests (2026-12-15, FS-UAE fast mode)

- `tools/zclock-host-test.sh` (in check.sh's HOST list): 152 checks and the fuzz step (20,000 mutated files and 5,000
  rule strings; 400,000 once by hand), ASan and UBSan clean.
- `tools/zclock-test.sh` (new, 15 checks): the clock "Tuesday 15 December 2026  Week 51  14:06:09" in Stockholm for
  13:06 UTC; a second later only pixels inside the clock's area changed; the pop-up opened by a click; the store read
  (2 files, 4 events, about 90 ms in the emulator); the 15th's three events, the 17th's one, the 24th's two; Shift+Right
  to January 2027, t back; Esc, a click on the desktop and the theme menu close it; screenshots in the three themes and
  at 640 x 256 (where it fits under the panel).
- zsettings-test: the Date & time pane's zone (five steps to Europe/Stockholm), long date, 12 hours and week written
  into the settings; the session's clock followed with "the theme's unchanged".
- The whole host list (check.sh host: all passed), zt-test, zsession-test (after the strips), zenith-test: passed;
  zsettings-test: all but its `flicker` part's hover check (89,304 of 312,800 pixels in the full run, the same as D72
  10.7 measured on main: the full run's timing).

### 10.2 Screenshots

zclock-test's `OUT/zc-daylight-800x600.png`, `zc-heritage-800x600.png`, `zc-undercity-800x600.png`,
`zc-daylight-640x256.png`.

### 10.3 What is left

- **The session's size: done (the main session's yes, 2026-12-15).** The .ics reader is `/lib/zenith/calday`
  (display/zenith/calday.c with ics.c and zclock.c; a classic program over libz, 25 KB file, 28.5 KB in memory),
  started by the session when the pop-up opens and ended when it closes. It reads the store once, says `s FILES EVENTS
  NOTREAD LEFTOUT MS`, then answers one request a line on its standard input: `m DAY0 N` (the grid's marks as N
  characters 0/1) and `d DAY MAX` (`d COUNT`, then `e ALLDAY START END SUMMARY` lines), DAY a day count in the clock's
  zone, given as its argument. The session waits at most 30 s for the first line and 5 s for an answer; a helper that
  is missing or silent shows "The calendars could not be read". The session keeps cal.c (drawing) and zclock.c (the
  clock's texts and its zone, which it needs at every minute). Against main (2026121504): zenith's image 31,416 ->
  51,708 bytes, its memory 71,416 -> 94,688 (+23.3 KB resident, was +32.6 KB with the reader inside).
- **A system-wide time zone** (libz, libc's `localtime`, `date`): the main session's (shared files); the clock reads
  the same names and would follow it.
- **The calendar program** (`zenith-calendar`, decisions 2026-12-15) and its sync; the pop-up's "Open Calendar"
  appears when `/bin/zenith-calendar` exists and runs it with `-d YYYY-MM-DD`.
- **The tools helper's apps:** `archive.app` and `pdf.app` (branch d71-tools2) should name `icon archiver` and `icon
  pdf` at the merge.
- Real hardware: nothing here ran on a real 68020; the times above are an emulator's.

## 11. zenith-view: a reduced screenshot blurry and blocky (the partner, PiStorm 68040/Emu68, 1600 x 1200 x 32)

**Found:** a 1600 x 1200 PNG fitted into a 1202 x 936 window (75 %) looked like a smaller decode stretched up: stepped
text edges, much worse than a Linux viewer. Three causes, read from the code and reproduced on the PC:
1. **The server's room for one client's pictures was 4 MB** (`IMG_ARGBMAX`): the fitted picture at its shown size,
   1202 x 901 x 4 = 4.3 MB, did not fit, so `base_wanted` shrank the decode by 7/8 steps (to about 1051 wide) and the
   server stretched it to 1202 nearest-pixel (O_NINE: every seventh column doubled). The idle refinement could never
   come: `idle_work` gives up on a sharper base that is larger than the room, and the detail (the view decoded at the
   shown size) needs the view's 4.5 MB.
2. **The reducer averaged only reductions by half or more;** between 1/2 and 1 it took the two nearest pixels each
   way (linear), which drops and doubles thin strokes unevenly. Measured on a text picture made 3/4: linear 32.1 dB
   against the exact area average, a half-size decode stretched nearest (what the partner saw) 18.1 dB.
3. A non-whole zoom above 100 % was the server's nearest stretch of the picture's own size (uneven pixels).

**Fixed:**
- displayd-zenith: a client's room is the larger of 4 MB and the screen's bytes and a quarter (1600 x 1200 x 32:
  9.6 MB), all clients together twice that; zenith-view still asks for no more than half the free fast RAM (an 8 MB
  machine keeps its 4 MB).
- imgscale.c: every reduction is the area average (exact against the PC's area average: 99 dB, img-host-test's new
  text check); made larger by a step that is not whole, linear between the pixels' centres (the old linear code,
  now only there); by a whole step, pixels repeated (crisp). Gamma-aware averaging was not done: Linux viewers
  (gdk-pixbuf, Qt) average sRGB values too, and a table per gun in the hot loop costs the 68020.
- zenith-view: with `smooth` (the default on a 68040, 68060 and Emu68) a zoom above 100 % that is not whole decodes
  at the shown size (the base, or the detail of the part on view; at most 4096 a side), so the decoder's linear, not
  the server's nearest, makes it larger; whole zooms keep the server's crisp pixels.
- **A screenshot opens at 100 %:** a PNG of exactly the screen's size (what zenith-shot makes) opens at 100 % from its
  top left when it is larger than the window; `w` fits it as any picture. Only the first header of a picture applies
  the rule (a later sharper decode does not undo the user's fit).
- **Cost:** reductions between 1/2 and 1 now do the area's work (the box path) instead of two taps: slower on a 68020
  (docs/d70-zenith.md's reducer note: the linear path was "a third of the work"); correct drawing first (the
  partner's rule).

**Tests:** img-host-test: the reducer's model (area for every reduction, linear for non-whole enlargements, two new
sizes), 2700 -> 4000 across exact, the text picture at 3/4 against the PC's exact area average (at least 40 dB).
zview-test's third run (640 x 256: the room for a detail on an 8 MB machine): `t/8-text.png` (560 x 400 of small text
and thin lines) fitted: decoded at the shown size and within 40 dB of the exact area average; `t/9-screen.png` (a
640 x 256 PNG, that screen's size) opened at 100 % at the area's top left, every pixel on view its own.
- **Measured cost** (FS-UAE's A1200, an emulator's figure): the 1600 x 1200 JPEG fitted to 624 x 468 (1/2, then
  800 -> 624 averaged) takes 54.0 s against 44.4 s in D70 stage 11's table (linear then): +22 % for the area's
  average on a 68020. Faster machines (the 060, Emu68) are where `smooth` is on by default.
- When the room only lets a smaller base than the zoom wants (an 8 MB machine at 100 %), the idle work no longer
  decodes a smaller base "sharper" (it looked worse); the detail of the part on view comes instead.
- A base the server refuses (-ENOMEM: an 8 MB machine's fast RAM in pieces) was decoded again at half its size,
  which at 100 % left too little room for the detail (the screenshot stayed a half-size stretch, seen once in three
  zview-test runs); now the new size is base_wanted's with the room found, which keeps the view's room for the
  detail. zenith-view -v says the room it counts with for each picture (the server's and half the free fast RAM).
