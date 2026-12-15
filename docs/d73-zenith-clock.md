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
