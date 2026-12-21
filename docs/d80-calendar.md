# D80: Zenith Calendar (`zenith-calendar`) and its sync (`calsync`)

Revision 1, 2026-12-16, branch `d80-cal`: the design (sections 1-13) before the code; what was built and measured
follows in section 14. The partner's approval: docs/decisions.md 2026-12-15 "Clock, date and calendar" (a calendar
program with events, synced with CalDAV (iCloud, Nextcloud, Fastmail and others), Google, Microsoft 365 and read-only
.ics subscriptions) and 2026-12-14 "Order of the remaining Zenith work" step 3 (the network programs). The brief (the
main session's): step 1 is the program with month, week and day views and events added, changed and deleted; CalDAV
over HTTPS with discovery, ETags and the sync-token; subscriptions; import and export of .ics files; passwords in the
keyring (service `caldav`) with "Remember the password"; sync when the window opens, on a button and every N minutes
while it is open; a terminal tool for cron. Google and Microsoft 365 need OAuth2: not built now, section 11 says how
they would fit. Facts marked *read* come from the code on this branch.

Zenith's spirit holds (D70): small; open at once; nothing in the background; only what changed drawn again; every key
in a keys file; the three themes; the scales 1, 1.5 and 2; a ZEXL program on libzt.

## 1. In plain words

- **One window:** a month grid (each day with its first events), a week (seven columns of hours) or a day (one column
  of hours), chosen with three segments. Arrows and "Today" move through time; a click on a day chooses it, a double
  click on a free place makes a new event there, a click on an event opens it.
- **An event** has a title, a start and an end (or "All day" with a first and last day), a place, notes and a simple
  repeat (none, daily, weekly, monthly, yearly), and the calendar it belongs to. Delete asks once; a repeating event
  can lose one day only, or go whole.
- **The times are the panel clock's:** the clock's time zone (Settings, Date & time), its 12/24 hours, its first day
  of the week and its week numbers. An event made in another zone (a meeting from New York) is shown at its time here.
- **The same events as the clock's pop-up:** both read `~/.local/share/calendar` (D73's store). Nothing is copied.
- **Accounts:** "Add an account" asks for a server, a user name and a password. iCloud (caldav.icloud.com with an
  app-specific password), Nextcloud (the server's address) and other CalDAV servers find their calendars by
  themselves. A tick box "Remember the password" keeps it in the keyring (D75).
- **Subscriptions:** a read-only calendar from an address (`webcal://` or `https://`): holidays, a team's schedule.
- **Import and export:** an .ics file's events added to a calendar; a calendar written to one .ics file.
- **Sync** runs when the window opens, on the Sync button, after a change to a synced calendar, and every 15 minutes
  (a setting) while the window is open. Nothing runs when it is closed; `calsync` in the terminal (or cron) does the
  same work: one program, so the two can never disagree.

## 2. What is there (read)

- **D73's store and reader:** `~/.local/share/calendar/`, a folder a calendar (vdir: one `.ics` an event, the files
  `displayname` and `color` beside), `.ics` files right in the store too; names starting with a dot are skipped.
  display/zenith/ics.c reads VEVENTs, VTIMEZONEs, RRULE, EXDATE, RECURRENCE-ID into ~90-byte records and expands them
  for a range of days; zclock.c has the days, the zones (POSIX rules and ~40 names) and the clock's settings. The
  session's pop-up starts `/lib/zenith/calday` (ics.c + zclock.c in a classic program) while it is open, and shows
  "Open Calendar" when `/bin/zenith-calendar` exists, running it with `-d YYYY-MM-DD`.
- **D77's patterns** (zenith-mail): the kit's table, segments, inline bar, canvas, secret field; a first-run form that
  writes the shared settings file; the password asked in an inline row with "Remember the password"; the keyring's
  client `zkr` (`zkr_get`, `zkr_put`, service / user / host); a connection `user/mailconn.c` (zconnect and the TLS
  helper `/lib/tls/tlspipe`, a `wait` hook); the FS-UAE test's fake servers on free ports of the PC reached through
  slirp as 10.0.2.2, with a test CA made at the run and `rsa.test` in `/etc/hosts`.
- **D79's pattern** (Zenith Transfer, branch d79-ftp): a window that runs a terminal program as its helper and talks to
  it in lines (`ssh -Z`), so the network code is loaded only while it is used.
- **net/http** (D22, D21): URLs, redirects (also relative ones), the response parser (status, Content-Length,
  chunked, keep-alive), host-tested and fuzzed. GET only, and it keeps no header but the ones zpkg needs.
- **Nothing reads XML yet.**

## 3. The pieces

```
zenith-calendar (ZEXL on libzt)            calsync (classic, libz)                 /lib/zenith/calday
  the window, views, editor, forms           the sync: CalDAV, subscriptions,        (D73, unchanged in use)
  ics.c + zclock.c: the store read             import, export; the keyring
  net/cal/ical.c: one event read/written     net/cal/: ical.c, dav.c, sync.c
        |   runs calsync -Z, lines both ways  user/mailconn.c + net/http: HTTP(S)
        +----------------------------------->  zkr: the passwords
```

- **`calsync`** (`user/calsync.c`) does every network step and every change to a synced calendar's state. The window
  runs it as a helper (`calsync -Z`, section 8) and shows what it says; the terminal and cron run it directly. *Why
  a helper, not linked in:* the network code (HTTP, XML, the sync, the keyring's client, about 30 KB) is in memory
  only while a sync runs (the golden path's "load on demand"), the window never freezes during a minute of TLS on a
  68020 (the helper waits, the window draws), Esc cancels by telling it to stop, and the terminal and the window run
  one implementation.
- **`net/cal/`** (no system calls; built on the PC for the host tests, as net/mail):
  - `ical.c`: one event's editable fields read from a file; a file's text changed in place (the managed properties
    replaced, every other line kept); a new event's file; a VTIMEZONE written from a zone's rule; an EXDATE added;
    a file of many events split by UID (import) and many files joined into one (export); line folding, escaping,
    UIDs. Linked into both programs.
  - `dav.c`: a small XML reader (elements, namespaces resolved, text, entities), the PROPFIND and REPORT bodies,
    the multistatus answer read into (href, status, properties), URLs and hrefs, Basic authorisation.
  - `sync.c`: the sync of one calendar and one account (section 7) over two sets of hooks the program gives: one
    HTTP exchange, and the files (read, write atomically, delete, list, stat). The PC's test gives it sockets and the
    host's files and runs it against a fake CalDAV server; Zenix gives it `mailconn` + net/http and libz.
- **The window links ics.c** (9.5 KB) instead of asking calday: a month of 42 days with each event's place, its file
  and full title needs a richer answer than calday's protocol, and calday's process (28.5 KB in memory) would run
  beside the window. One parser still: ics.c grows `ics_span` (every occurrence in a range with its event's number)
  and a source number on each event (`ics_ev.src`, set from `ics_store.src` while a file is parsed), which calday and
  the pop-up ignore.
- **net/http grows** a header hook (`http_resp.hdr`, set after `http_resp_init`, kept across 1xx answers): the program
  sees every header line (ETag, Content-Type, WWW-Authenticate); zpkg and wget leave it 0. The request line and
  headers are written by dav.c (any method, a body, `Depth`, `If-Match`, `If-None-Match`, `Authorization`).

## 4. Files and formats

### 4.1 The store (D73's, followed)

```
~/.local/share/calendar/
    personal/                      a local calendar (made at the first start when the store has no folder)
        displayname                "Personal"
        color                      "#3A7BD5"
        2f1c9e....@zenix.ics       one event a file, named by its UID (characters other than A-Z a-z 0-9 @ . _ -
                                   made _, a long or odd one by its hash)
    cloud-personal/                a CalDAV calendar: ACCOUNT-ID, ID the last part of its address on the server
        displayname, color         from the server (displayname, Apple's calendar-color)
        .caldav                    the sync state (4.2): skipped by every reader (a dot)
        .conflicts/                local versions the server's replaced (7.5), never read as events
        NAME.ics ...
    holidays/                      a subscription
        displayname, .caldav
        feed.ics                   the whole subscribed file, replaced at each change
    .acct-cloud                    an account's state: its calendar home's address (found once, section 7.1)
```

### 4.2 `.caldav`, a calendar's sync state (calsync's; the window reads `readonly` and `account`)

```
# calsync's state of this calendar (docs/d80-calendar.md 4.2): do not edit
caldav 1
account cloud
url https://cloud.example.org/remote.php/dav/calendars/alice/personal/
readonly 0
ctag 3145
token http://sabre.io/ns/sync/3145
i HREF ETAG FILE MTIME SIZE
```

`i` lines: one an event file that came from or went to the server: its address on the server (the href, escaped as
the server sent it), its ETag (`-` none known: fetched again), the file's name here, and the file's modification time
and size when they last matched the server (a different pair: changed here). A subscription's state has `kind
subscription`, the `url`, `etag` and `modified` (the Last-Modified answer). Written whole to `.caldav.new` and renamed.

### 4.3 The accounts (`~/.config/calendar/accounts`, calsync's and the window's; mode 600, its folder 700)

```
# the calendar's accounts and subscriptions (docs/man/calsync.txt)
past 365                           days back that the first sync fetches (later changes come whatever their date)
account cloud
    url https://cloud.example.org/
    user alice
account icloud
    url https://caldav.icloud.com/
    user someone@icloud.com
subscription holidays
    url webcal://example.org/holidays.ics
    name Holidays
```

`account NAME` and `subscription NAME` start a block (NAME of `[A-Za-z0-9_-]`, at most 23 bytes: it names the
folders); the lines under one belong to it: `url`, `user`, `passcmd COMMAND` (a command printing the password, for
cron without a keyring), `insecure yes` (allows `http://` with a password: a test server at home only), `name` (a
subscription's name shown). `#` comments; leading spaces do not matter. No password is ever written here. The window's
forms write this file with the other lines kept (as zenith-mail does mail's).

### 4.4 The window's settings and keys

- `~/.config/zenith-calendar/settings`: `sync MINUTES` (0: never by itself; default 15), `view month|week|day`,
  `calendar FOLDER` (where new events go), `hour H` (the first hour shown in week and day; default 8), `window W H`.
- `~/.config/zenith-calendar/keys` (the one keys format; `zenith-calendar -K` prints them): actions `day N`, `week N`
  (move the chosen day), `prev`, `next` (a month, week or day by the view), `today`, `month`, `weekview`, `dayview`,
  `new`, `edit`, `delete`, `sync`, `scroll N` (hours, week and day views), `quit`, `help`, and in the event window
  `save`, `cancel`. Defaults: Left/Right `day -1/1`, Up/Down `week -1/1` (month) or `scroll -1/1` (week, day),
  Shift+Left/Right `prev`/`next`, `t` today, `m` `w` `d` the views, Ctrl+N or `n` new, Return edit, Del delete, F5
  sync, Ctrl+Q quit, F1/Help help, Ctrl+S save, Esc cancel.

## 5. The window

```
 [ ‹ ] [Today] [ › ]  December 2026          [Month|Week|Day]  [New] [Sync]
 (inline bar: progress of a sync, errors, questions)
 (password row, hidden: "Password for alice on cloud.example.org: [*****] [x] Remember  [Log in]")
 +--------------------------------------------------------------------------------+
 | Mo      Tu      We      Th      Fr      Sa      Su                              |   the view: a kit canvas,
 | 30      1       2  ...                                                          |   drawn by the program
 | ...     • Dentist                                                               |
 +--------------------------------------------------------------------------------+
 3 calendars  -  synced 14:05                                                          the status line
```

- **Month:** six rows of seven days (the clock's week start; the ISO week number at the left when `clock-week yes`),
  each day its number and as many events as fit (a coloured mark in the calendar's colour, the time for a timed one,
  the title cut to the cell), "+N more" below; other months' days dim, today the accent's ring, the chosen day the
  selection's fill. A double click on a day opens the day view.
- **Week and day:** an all-day strip on top (one row an event, at most three, "+N"), then the hours as rows: as many
  as fit from `hour` (Up and Down scroll), each event a box in its calendar's colour with its time and title, events
  at the same time side by side. The day view is the week view with one column.
- **Drawing only what changed (D29):** a new month or week draws the view; a day chosen in the same month draws the old
  and new cells; an expose draws its rectangle. The events of the shown range are expanded once a range change
  (`ics_span`) and kept; the store is read when the window opens and after every save, delete, import and sync.
- **The editor** is a kit window: Title; All day (a tick); Starts and Ends (a date field `2026-12-16` and a time field
  `10:00` or `2:05 PM` by the clock's setting; the time fields hidden for all day); Repeat (five segments); Place;
  Notes (one line: a line break shows and is typed as `\n`, iCalendar's own way, so nothing is lost); Calendar (a
  button naming it; a click goes to the next writable calendar); Delete, Cancel, Save. Bad input (an end before the
  start, a date that is not one) is said in the editor's inline bar, never saved.
- **A repeating event:** the editor changes the whole series and shows its first start. A rule this window cannot show
  (a COUNT, BYDAY lists, an INTERVAL) is shown as its FREQ with "a repeat rule of its own: kept unless you change the
  repeat". Delete asks "Delete every one / Only this day / Cancel"; "only this day" adds an EXDATE.
- **Read-only calendars** (subscriptions, a server calendar without write rights): the editor opens with its fields off
  and says so; New never offers them.
- **Forms:** "Accounts" (the menu) lists the accounts and subscriptions with Add account, Add subscription, Remove;
  adding an account asks Name, Server, User name, Password and the tick; a subscription Name and Address. "Import" and
  "Export" use the kit's file chooser.
- **Below 640 pixels wide** the toolbar's Today and New lose their words to arrows and +; the month's cells show dots
  only when a cell is under four text lines high (the 640 x 256 screen).

## 6. Events written (net/cal/ical.c)

- **Changed in place:** an event's file is read as logical lines; in its master VEVENT (the one without RECURRENCE-ID)
  the properties the editor changed (SUMMARY, LOCATION, DESCRIPTION; DTSTART, DTEND, DURATION together; RRULE) are
  taken out and written again before END:VEVENT; DTSTAMP and LAST-MODIFIED are set to now, SEQUENCE grows by one.
  Every other line (alarms, attendees, categories, other components, the overrides) stays as it was. A property not
  changed keeps its exact old line (a custom RRULE survives an edit of the title).
- **Times:** all day as `VALUE=DATE` (DTEND the day after the last); a timed event in the clock's zone: UTC as `...Z`;
  a named zone as `TZID=Europe/Stockholm` with a VTIMEZONE written from the zone's rule (STANDARD and DAYLIGHT with
  their yearly RRULE: what every client and server understands) when the file has none of that name; a POSIX rule as
  the TZID `"Zenix POSIX-RULE"` with its VTIMEZONE.
- **New:** the same path from a skeleton (VCALENDAR 2.0, `PRODID:-//Zenix//Zenith Calendar//EN`, a VEVENT with a new
  UID: 16 random bytes in hex `@zenix`). Lines folded at 75 bytes (never inside a UTF-8 character), CRLF.
- **Written** to `NAME.ics.new` and renamed over (the readers never see half a file).

## 7. Sync

### 7.1 Finding the calendars (RFC 6764, RFC 4791)

1. The account's `url`. When its path is `/` (or empty), `/.well-known/caldav` is asked with PROPFIND (redirects
   followed, also to another host: iCloud's) for `current-user-principal`; else the URL itself is asked.
2. The principal: PROPFIND `calendar-home-set`. The home's address is kept in `.acct-NAME`; the next sync starts at
   step 3 and goes back to 1 only when the home answers 404, 301 or 403.
3. The home: PROPFIND Depth 1 for `resourcetype`, `displayname`, `calendar-color`, `supported-calendar-component-set`,
   `current-user-privilege-set`, `getctag` and `sync-token`: every calendar that holds VEVENTs (or says nothing) is a
   folder `ACCOUNT-ID`; a calendar gone from the server is said, its folder kept (the user removes it).

### 7.2 What changed on the server (one calendar)

- **Nothing:** the home's answer already has each calendar's sync-token and ctag; equal to the state's and no local
  change: nothing more is asked. A sync of an unchanged account is two requests over one TLS connection.
- **With a sync-token** (RFC 6578; Nextcloud and iCloud have it): REPORT `sync-collection` from the state's token,
  `getetag` asked: changed hrefs with their ETags, removed ones as 404. An answer 403/409 (`valid-sync-token`) drops the
  token: a full listing follows.
- **Full listing** (the first sync, a server without tokens, a token refused): REPORT `calendar-query` with a
  `time-range` from `past` days back to 2100 (`getetag` only), and PROPFIND Depth 1 `getetag` (every href, so a
  removed event is told from one outside the range). An href in the state but not listed was removed.
- **Fetched:** the changed and new hrefs by REPORT `calendar-multiget` (20 a request, `getetag` and `calendar-data`);
  a server that refuses it: GET each. A body over 512 KB (the readers' limit) is skipped and said.

### 7.3 What changed here

- A file in the folder with no `i` line: new here: PUT to the calendar's URL + the file's name with `If-None-Match: *`.
- A file whose time or size differs from its `i` line: changed here: PUT with `If-Match: ETAG`.
- An `i` line whose file is gone: deleted here: DELETE with `If-Match: ETAG`.
- The answer's ETag is kept; none (a server that changed the text, as allowed): `-`, and the next sync fetches it.

### 7.4 The order

Server changes first, then local ones; `.caldav` written after each calendar (and every 20 changes on the way, so a
cancelled sync never repeats much). A cancel (Esc in the window: `stop` on the helper's input; Ctrl-C in the terminal)
ends at the next request's end, the state written.

### 7.5 Conflicts: the server wins

An event changed both here and on the server, a PUT answered 412 (Precondition Failed), or a DELETE answered 412: the
server's version is fetched and written; the local one is kept in the calendar's `.conflicts/` folder and said ("1
change here was replaced by the server's: kept in ..."). An event deleted on the server but changed here: deleted, its
local version kept in `.conflicts/`. *Why:* a 68k at home is the device most likely to be behind; a merge needs a
user's judgement; nothing is ever lost.

### 7.6 Subscriptions

GET of the address (`webcal://` read as `https://`) with `If-None-Match` and `If-Modified-Since`; 304: nothing; 200:
the body must be a VCALENDAR (checked by ics.c) of at most 512 KB, written to `feed.ics`. Read-only.

### 7.7 Import and export

`calsync import FILE FOLDER`: the file's VEVENTs grouped by UID (a series and its overrides stay together) with the
file's VTIMEZONEs, each group one file `UID.ics` in the folder (an existing one of that UID is replaced: an updated
invitation); a synced calendar uploads them at its next sync. `calsync export FOLDER FILE`: every event of the folder
in one VCALENDAR, each VTIMEZONE once.

## 8. `calsync`

```
calsync [-v] [-q] [NAME...]                   sync every account and subscription, or the ones named
calsync import FILE FOLDER                    calsync export FOLDER FILE
calsync -Z [NAME...]                          the window's helper: lines both ways
```

- Exit statuses: 0 all synced, 1 something failed (said), 2 usage. Progress on standard error ("cloud: Personal: 2
  in, 1 out"), `-v` every request, `-q` only errors (cron).
- **The password:** `passcmd`, else the keyring (`caldav` / the user / the account URL's host), else asked on the
  terminal (no echo) when standard input is one, else the account is skipped with "no password (zenith-calendar's
  Remember the password, or passcmd)". A typed password the server took is kept in the keyring when the user says
  yes; one it refused is never kept.
- **`-Z`** (the window's): standard output lines `info TEXT`, `password NAME USER HOST` (asks; answered on standard
  input `password 0|1 TEXT`, 1: remember it, or `skip`), `refused NAME` (then asked again), `calendar NAME FOLDER`
  (found), `done NAME IN OUT GONE CONFLICTS`, `error NAME TEXT`, and `end FAILED`; `stop` on its input ends it at the
  next request's end. Nothing of a password is ever written to its output.
- A lock file `~/.local/share/calendar/.lock` (the pid) keeps two syncs apart; a stale one (its pid gone) is taken.

## 9. Passwords and safety

- The keyring's entry: service `caldav`, the account's user, the host of its `url` (as zenith-mail's). Basic
  authorisation over TLS; refused over plain `http://` unless `insecure yes`. Digest is not spoken (Nextcloud,
  iCloud, Fastmail, Radicale and Baïkal take Basic over TLS).
- **Everything from a server is untrusted:** the XML reader keeps at most 64 levels and a fixed number of answers a
  request, every text cut to its room; an href must stay on the calendar's host and under its path (a server cannot
  make calsync write or delete outside the calendar's folder: file names are made here, never taken whole from the
  server); a body has a limit (512 KB an event, 4 MB a multistatus answer); a redirect never from https to http.
- Local files from the store are untrusted too (any program may write them): ics.c's limits hold.

## 10. Sizes and speed (budgets, measured in 14)

- zenith-calendar: its own code 30-40 KB (the views, the editor, the forms), ics.c 9.5 KB, zclock.c 9.1 KB, ical.c
  about 6 KB; libzt shared.
- calsync: about 40 KB (the sync and XML 15 KB, ical.c, net/http 4 KB, the connection 2.6 KB, the keyring's client
  4.9 KB, libz), in memory only while a sync runs; its TLS is the shared helper's.
- A month of a few hundred events expands in well under a tenth of a second on a 68020 (D73's estimate); measured in
  the emulator in 14.

## 11. Google and Microsoft 365 (not built; how they would fit)

Both refuse a password: a program signs in with OAuth 2.0 and sends `Authorization: Bearer TOKEN`.

- **The sign-in on an Amiga: the device flow** (RFC 8628). calsync asks the provider for a code, the window shows
  "Go to google.com/device (or microsoft.com/devicelogin) on your phone and type ABCD-EFGH"; calsync polls until the
  user has said yes, and gets an access token (an hour) and a refresh token (months). The refresh token goes to the
  keyring (service `caldav-oauth`, the account, the provider); every sync trades it for a fresh access token (one more
  HTTPS request). No browser is needed on the Amiga.
- **Google Calendar:** Google's CalDAV endpoint (`https://apidata.googleusercontent.com/caldav/v2/CALENDAR-ID/events`)
  with the bearer token: the same sync as section 7 (no discovery: the calendar list comes from Google's CalDAV
  principal or the Calendar API's calendarList), so only the sign-in is new (about 3-4 KB in calsync: the device
  flow's two requests, a small JSON reader, the refresh).
- **Microsoft 365 / Outlook.com:** no CalDAV. Microsoft Graph (`https://graph.microsoft.com/v1.0/me/calendars`,
  `/me/calendars/{id}/events/delta` for changes, POST/PATCH/DELETE for ours) speaks JSON events, not iCalendar: a second
  back end in sync.c that maps Graph's event (subject, start/end with their timeZone, isAllDay, location, body,
  recurrence pattern) to and from our .ics files. About 10-12 KB more in calsync, plus a JSON reader shared with the
  Google sign-in.
- **What the partner would have to register:** (1) Google: a project in the Google Cloud Console, the CalDAV API
  enabled, an OAuth client of type "TVs and Limited Input devices", the consent screen (app name, a support address,
  a privacy-policy page), the scope `https://www.googleapis.com/auth/calendar`; this scope is "sensitive": until
  Google verifies the app (a review), at most 100 test users the partner lists by hand, each warned "unverified app".
  (2) Microsoft: an app registration in Microsoft Entra ID (the Azure portal), "Accounts in any organizational
  directory and personal Microsoft accounts", "Allow public client flows" on (the device code flow), the delegated
  permissions `Calendars.ReadWrite` and `offline_access`; no secret is needed for a public client; organisations may
  require their admin's consent. The client ids are not secret and would ship in calsync; the partner owns them and
  their terms (Google's and Microsoft's API terms, the privacy policy page).

## 12. Tests

- **PC** (`tools/cal-host-test.sh`, ASan and UBSan, in check.sh's HOST list): `units`: ical.c (a new event read back
  by ics.c: all day, UTC, a named zone with its written VTIMEZONE, each repeat; an edit keeping every other line
  (VALARM, ATTENDEE, a custom RRULE) byte for byte; line folding at 75 bytes with UTF-8, CRLF, escapes; EXDATE in each
  DTSTART form; split by UID with overrides and VTIMEZONEs; join with one VTIMEZONE each), dav.c (Nextcloud's and
  iCloud's real answer shapes: prefixes, default namespaces, CDATA, entities, 404 propstats, sync-collection with
  removals; hostile XML: deep, long, unclosed, cut at every byte), the requests' bytes; a fuzz step over the XML and
  ical readers. `sessions`: `tools/host/cal-client.c` (sync.c over sockets and the host's files) against
  `tools/host/caldav-fake.py` (a small CalDAV server: well-known redirect, principal, home on a second path, ETags,
  If-Match, sync-tokens, multiget, a calendar without sync-token, a subscription with ETag/304): first sync, a change
  each way, a conflict, a deletion each way, a refused token, a wrong password.
- **FS-UAE** (`tools/calendar-test.sh`, new; the fake server over TLS with a test CA on a free port of the PC, reached
  through slirp as `rsa.test`; no root, no namespaces): a user logs in (the keyring opens), Zenith's session starts on a
  1024 x 640 pretend card; zenith-calendar -v makes `personal`, shows the month; an account is added in the form (the
  password with Remember ticked): discovery, two calendars fetched; an event made in the editor (a weekly repeat, a
  place) and saved: uploaded (the fake server's copy checked: the TZID, the VTIMEZONE, the RRULE); an event changed on
  the server: fetched at Sync; one deleted in the window: DELETE with If-Match; week and day views; a subscription
  added; the second start asks nothing (the keyring); then `calsync` in the terminal syncs with the keyring's password,
  and `calsync export` writes a file. Screenshots at 1024 x 640 and at 800 x 600 (each view, the editor, the form):
  OUT/zcal-*.png.

## 13. Order of work (my hours)

1. This note (1 h). 2. ics.c's span and source; ical.c with its units (3 h). 3. dav.c, the XML reader, its units and
fuzz (3 h). 4. sync.c and calsync with the host client and the fake server (5 h). 5. The window: views (4 h), the
editor (2 h), the forms and the helper (2 h). 6. The FS-UAE test, the sizes, the man pages, section 14, the Knowledge
note (3 h).

## 14. As built (2026-12-16, branch `d80-cal`)

Built as sections 3-8 say; what differs or was found on the way:

- **Sizes** (*measured*, 68k, `make`):

  | Program | file | image | memory | notes |
  |---|---|---|---|---|
  | `zenith-calendar` | 76,764 bytes (ZEXL) | 64,420 | 90,504 | its own code 37 KB (zcal.c 22.4, zcedit.c 7.5, zcform.c 7.2), ics.c 10 KB, zclock.c 9.1 KB, ical.c and the accounts file's code from dav.c about 9 KB; libzt shared, no new export |
  | `calsync` | 71,580 bytes | 64,512 | 87,312 | in memory only while a sync runs: the sync 15 KB, dav.c 11 KB, ical.c's split and join, net/http 4.5 KB, the connection 2.6 KB, the keyring's client 4.9 KB, libz's sockets and printf; 22 KB of bss (the XML reader's state, the response parser's 4 KB line, a 4 KB read buffer) |
  | `/lib/zenith/calday` | 25,240 bytes | | 28,428 | unchanged in use (ics.c grew by `ics_span`, not linked there) |

  calsync is above section 10's 40 KB estimate: the XML reader and the multistatus builder came to 5.6 KB, the sync
  with its state file 15 KB. It is never resident.
- **No libzt export was needed** (no `__zl_abi_5`): every libz function the window uses was exported already.
- **The program's names start `zk_`:** zclock.h already owns `zc_` (`zc_keys` clashed).
- **The editor keeps names, not indexes:** a sync that ends while the event window is open reads the store again.
- **`cal_mkdirs`** (dav.c): a fresh home has no `~/.local/share`; the first FS-UAE run found no calendar and calsync's
  lock failed until the folders were made whole.
- **The Calendars window** (key `c`) carries the account and subscription forms and import/export (they act on the
  calendar chosen there); its keys `n i e a s r q`. Del in the event window asks; Del again says yes.
- **net/http's header hook** (`http_resp.hdr`) is the only change to a shared core (zpkg-test core passed).
- **D73's ics.c**: a summary cut inside a UTF-8 character read a byte not yet written; now the whole character goes.
- **Found by calendar-test:** calsync overflowed its 16 KB stack (net/http's `struct http_url` is 1.3 KB and a sync
  held several, the state 1.8 KB): the big locals are static now, the scratch of three functions shared (deepest
  frame 1.8 KB; calsync's memory while syncing 87 -> 119 KB); a second Del in the event window went into the title's
  field (the question now focuses the Delete button); at 780 pixels the week's title ran into the view's segments
  (shorter titles below 900 pixels); the week's last column left a strip at the right edge.

### 14.1 Tests (2026-12-16)

- `tools/cal-host-test.sh` (in check.sh's HOST list): units 68 checks and 20,000 fuzzed files (ASan, UBSan);
  sessions against tools/host/caldav-fake.py (discovery, the first sync, one request when nothing changed, changes
  both ways with If-Match / If-None-Match, a conflict, a refused token, a subscription's 304 and change, a wrong
  password, one calendar only, a stale calendar home); the sizes. Passed.
- `tools/calendar-test.sh` (FS-UAE A1200 020, 8 MB fast, stock speed, 59 minutes): 32 checks passed: the account
  form, discovery and the first sync over TLS, the password from the form kept in the keyring, an event made and sent
  (TZID Europe/Stockholm with its VTIMEZONE, weekly, the place), the server's changes fetched at Sync, a delete sent
  with If-Match, the week and day views, a subscription, the second start at 780 pixels with the keyring's password,
  calsync in the terminal, calsync export, the clock pop-up's reader (calday) seeing the new event, the screenshots,
  the image clean (e2fsck). Also passed after the rebase on main: zup-host-test (126), zpkg-test core, docs-check.
- Screenshots: OUT/zcal-{empty,form,month,editor,month2,week,day,cals,subform,month800,week800,day800}.png.
- 2026-12-21: calendar-test failed 14 checks on main ("the password could not be kept in the keyring: out of
  memory", then "sudo: cannot start /bin/zenith-calendar: out of memory"). Not a leak in the calendar, calsync, the
  keyring or the kernel's freeing at exit: the C library's allocator gave the desktop's server a 1.4 MB chunk (twice
  its heap, its last regions) of the 2.1 MB left when the calendar's window opened. A chunk over 256 KB now takes at
  most half the memory free (docs/d27-c-library.md, the allocator); 32 checks pass again. `CAL_MEM=1` adds
  ztgallery's `mem all` (every process's memory) after each screenshot and during the first sync; with a kernel built
  `DIAG=-DMEM_MAP` each of those also prints the kernel's whole map with each block's owner.

### 14.2 What is left

- Google Calendar and Microsoft 365 (section 11; the partner's registrations first).
- Reminders (VALARM shown or fired), invitations, tasks; one day of a repeating event changed alone (only deleted);
  notes on more than one line in the event window; a search.
- Removing an account leaves its folders and its keyring entry (Settings' Passwords page removes the entry).
- Digest authorisation; a calendar's colour chosen here; the server's calendars created or renamed from here.
- Never run on a real Amiga; the times above are an emulator's.
