# D77: Zenith Mail (`zenith-mail`), e-mail in a window

Revision 1, 2026-12-16, branch `d77-mail`: the design (sections 1-7) before the code; what was built and measured
follows in section 8. The partner's order: docs/decisions.md 2026-12-14 "Order of the remaining Zenith work", step 3
(network programs: mail first). The brief (the main session's): a modern graphical mail program, small (tens of KB
plus the shared TLS helper), open at once, nothing in the background; the terminal `mail`'s protocol and MIME code
reused; a folder list, a message list and a reading pane (one pane with Back below 800 pixels); compose, reply, reply
to all, forward with attachments; a first-run account form; the password in the keyring (service `mail`); keys
configurable; the three themes; only what changed drawn again (D29); new mail looked for only while it is open.

## 1. In plain words

- **One window, three parts:** the folders on the left, the messages (unread in bold, the date, who, the subject, a
  mark for attachments) and below them the message read. On a screen or a window narrower than 800 pixels the
  window shows one part at a time with a Back button.
- **Writing:** Write, Reply, Reply all and Forward open a compose window: To, Cc, Subject, the text, the attachments
  (added through the kit's file dialog, removed with a click). Send sends it; a copy goes to the Sent folder.
- **First start:** a form asks for your name, your address and the password; the servers are guessed from the
  address (the big providers by name, else `imap.DOMAIN` and `smtp.DOMAIN`, ports 993 and 587) and can be changed. A
  tick box "Remember the password" keeps it in the keyring (D75), so the next start asks nothing.
- **The same account as the terminal's `mail`:** both read `~/.config/mail/config`. The form writes that file; `mail`
  then works too, and it also takes the password from the keyring.
- **Nothing in the background:** new mail is looked for every few minutes (a setting) only while the window is open;
  no notifications, no service.

## 2. What is reused (read from the code)

- **net/mail's core** (D59: `proto.c` IMAP/POP3/SMTP over a connection the program gives, `mime.c` the reader,
  `compose.c` the settings and the messages written) is already free of system calls and is linked as it is.
- **The connection** (a socket, the TLS helper `/lib/tls/tlspipe` started over it, also after STARTTLS; a password
  from a command) lives today inside `user/mail.c`. It moves to `user/mailconn.c` (`mailconn.h`), built twice as zkr.c
  is (`mailconn.uo` for `mail`, `mailconn.no` with `-ffixed-a5` for the Zenith program): one copy of the code (D13).
  Two hooks: `say` (the helper's `info` lines, "connecting to...") and `wait` (how to wait for the socket: `mail`
  polls; the window waits on the socket and the display's port together, so it keeps drawing while a 68020 does a
  minute of TLS). `mail` keeps its behaviour and its tests.
- **New in the core, tested on the PC:** a message with attachments (`mail_build2`: `multipart/mixed`, the text part
  as today, each file base64 in lines of 76, its name as RFC 2231 `filename*=UTF-8''...` when not ASCII, its type
  from its extension); the servers guessed from an address (`mail_guess`); a settings text with some settings set and
  the user's other lines and comments kept (`mail_cfg_set`).

## 3. The program

```
zenith-mail [-v] [-at X Y] [-size W H] [-c CONFIG]      zenith-mail -K
```

- **Files:** `display/zmail/zmail.c` (the window, the folders, the list, the reading pane, the account form, the
  session), `display/zmail/zmcomp.c` (the compose window and its text area). Linked against libzt (D72), net/mail's
  core, `mailconn.no` and `zkr.no`. The package `zenith-mail` (depends on `zenith` and `tls`): `/bin/zenith-mail` and
  its launcher entry `/usr/share/zenith/apps/mail.app` (the launcher lists what is installed).
- **Kit widgets:** the folders a `zt_list`, the messages a `zt_table` (a first narrow column for the attachment mark,
  From, Subject, Date; a click on a header sorts), the reading pane and the compose text `zt_canvas`es (the program's
  own drawing, only the damaged part), the toolbar buttons, an inline bar (`zt_infobar`) for progress, errors and
  questions (never a requester), the account form's fields with `zt_secret` for the password and a `zt_check`.
- **Two small kit additions** (libzt.exports appended, `__zl_abi_3`): a table's cell font (`font(w, row, col)`, so
  unread rows are bold), and `zt_relayout(win)` (the single pane switching parts). And an icon `mail` in the three
  themes (tools/mkicons.py, `ZI_MAIL`), as D73 added the tools' icons.
- **The network without freezing the window:** every protocol step runs from the window's loop; while it waits for
  the server, the display's events are handled (drawing, resizing), clicks and keys other than Esc are held back
  (Esc cancels: the connection is dropped and made again at the next action), and the bar says what is going on. A
  draw that happens while the index is being read shows empty rows, never half-made ones.
- **Reading:** choosing a message (a click, the arrow keys: fetched after the choice rests a quarter of a second)
  fetches it whole up to 512 KB (D59's limits), marks it read, and shows its headers, its text (HTML made text by the
  core) wrapped to the pane, and its attachments as buttons: a click saves one through the file dialog (to
  `~/Downloads` by default).
- **Actions:** Check, Write, Reply, Reply all, Forward, Delete (moved to the trash folder when there is one, else
  `\Deleted` and expunged when the window closes), Unread, Back (single pane). A lost connection is made again at
  the next action, as `mail` does.
- **Keys** (`~/.config/zenith-mail/keys`, the one keys format, `zenith-mail -K` prints them): `check write reply
  reply_all forward delete unread back next prev quit help send attach save`; the defaults are in the manual page.
- **Settings** (`~/.config/zenith-mail/settings`, `setting value` lines): `check MINUTES` (0: never; default 5),
  `window W H` (kept at the end).

## 4. The account and the password

- The form shows when `~/.config/mail/config` has no `imap`/`pop` server or no `from`. Fields: name, address,
  password, the tick box, and under "Servers" (filled in from the address as it is typed, until the user edits them)
  the IMAP server, the SMTP server and the user name. Saved as `imap`, `tls on`, `user`, `smtp`, `smtp_tls
  starttls`, `from "Name <address>"`: other lines of an existing file are kept; mode 600 in a folder of mode 700, as
  `mail` writes it. No password is written into the file.
- **The password:** the settings' `password` or `passcmd` when set (as `mail`), else the keyring: `zkr_get("mail",
  USER, IMAP-HOST)`; else asked in the inline bar (a secret field and the tick box). With the tick ticked, a password
  the server accepted is saved (`zkr_put`); one the server refused is never saved, and a saved one it refuses is
  asked again. Sending uses the same password unless `smtp_user` differs (then service `mail`, that user, the SMTP
  host). Kept in memory only while the program runs, wiped at the end.
- The terminal's `mail` looks in the keyring the same way before it asks (about 1 KB: `zkr.uo` linked into it).

## 5. Safety

Everything from a server is untrusted: the core's limits and cleaning (D59 5) hold; the text drawn is the core's clean
UTF-8; a folder's raw name is never shown. A saved attachment's name is the core's cleaned one, written only where
the user chose in the dialog. Nothing of a message is run or opened by itself. The compose window refuses a To or Cc
with a control character (no header smuggled in), and the core checks every address.

## 6. Size and speed budgets

The program's own code about 30-40 KB at -Os (the core 30 KB of it already exists in `mail`), libzt shared; memory as
`mail` plus the window. The window opens before any network work starts (the first check runs from the loop).

## 7. Tests

- **PC** (`tools/host/mail-test.sh`, grown): `mail_build2` (a text with two attachments, one with a non-ASCII name;
  the parts read back by the core's own MIME reader byte for byte), `mail_guess`, `mail_cfg_set` (lines replaced,
  comments and unknown order kept, settings added).
- **FS-UAE** (`tools/zmail-test.sh`, new; the fake IMAP/SMTP servers of `tools/mail-test.sh` in a namespace): a user
  logs in (the keyring opens), Zenith's session starts on a pretend card; zenith-mail shows the account form, the
  servers typed, the password with "Remember" ticked; the list (unread bold), a message read with its attachment
  saved, a reply and a new message with an attachment sent (the fake SMTP server's copy checked); zenith-mail started
  again asks no password (the keyring answered it); the terminal `mail` too; screenshots of the main window and the
  compose window.

## 8. As built (2026-12-16, branch `d77-mail`)

### 8.1 What differs from the design

- **The attachments in the compose window** are a row of buttons (a canvas: the file's name, its size and an x; a
  click takes it away), not a kit list: a list is at least six rows tall.
- **A server may carry its port** in the form (`HOST:PORT`, written as `port` / `smtp_port`): the test's fake servers
  listen on free ports of the PC; it is also how a provider with an unusual port is set up.
- **The sent folder** is the settings' `sent`, else the server's folder named Sent, Sent Items, Sent Messages or
  Sent Mail (the form writes no `sent`). The trash is a folder named Trash, Deleted Items or Deleted Messages.
- **Keys:** send is Ctrl+S (the kit reads Ctrl+Return as Return: keys_code has no code for it); `save` (Ctrl+D) saves
  the first attachment; no `split` setting (the list and the message share the right side equally).
- **A window asked for under 800 pixels** starts with one pane's parts hidden (its least width is theirs); one opened
  wide and made narrow switches when it is resized.
- **The connect itself waits through the hook** (`zconnect_begin` / `zconnect_end`, the window drawing meanwhile);
  only the name lookup (getaddrinfo) still holds the window, up to its own time limit.
- **libzt exports** for mail's core and its connection, appended to `libzt.exports`: `zslurpfd`, `isalpha`,
  `isdigit`, `recv`, `send`, `zconnect`, `zconnect_begin`, `zconnect_end` (the library's shared code 86,000 ->
  89,488 bytes: libz's socket helpers, which the IRC client will need too).

### 8.2 Sizes (68k, `make`; *measured*)

| | before | after | notes |
|---|---|---|---|
| `zenith-mail` | | 103,308 bytes (ZEXL, image 85 KB) | its own code 34.4 KB (zmail.c 21.4, zmcomp.c 8.8, zmform.c 4.2), mail's core 37.8 KB, the clock's time zones 9.1 KB (zclock.no: dates as the panel shows them), the keyring's client 4.9 KB, the connection 2.6 KB |
| `mail` | 86,908 | 91,844 bytes | the keyring's client and the connection's waiting hook (tools/host/mail-test.sh's limit is 92,160) |
| `/lib/libzt.1` | 90,912 | 94,688 bytes | the exports above, shared by every Zenith program |

mail's core is linked into both programs (it is not a shared library); a program of tens of KB of its own, as the
brief asked, plus the core that mail also carries.

### 8.3 Tests

- **PC** (`tools/host/mail-test.sh`, 2026-12-16, passed): the units grew by `mail_build2` (two files, one with a
  non-ASCII name and a quote, read back by the core's MIME reader byte for byte; no line over 78), `mail_mimetype`,
  `mail_guess` (a domain, a provider, no domain, odd characters), `mail_cfg_set` (replaced, removed, added, the rest
  kept, read back by `mail_config`; a line break refused); the sessions and mail's size unchanged in what they check.
- **FS-UAE** (`tools/zmail-test.sh`, new, 2026-12-16; an emulator's run): see section 7; it checks the program's -v
  lines, the fake servers' log (`\Seen`, `\Answered`, two APPENDs to Sent, `\Deleted` and EXPUNGE), the messages
  received (the reply's B-word subject, In-Reply-To, the text, note.txt in base64; the new message's lines), the
  attachment saved byte for byte, mail's settings (mode 600, no password), `keyring list`, the second start with the
  password from the keyring and nothing asked, the one-pane view at 700 pixels, and mail(1) sending with the keyring's
  password. Screenshots: the form, the main window, a message read, the compose window, after a delete, one pane.

- **mail's own tests** after the connection moved out: `tools/host/mail-test.sh` and `tools/mail-test.sh` (FS-UAE,
  2026-12-16) pass unchanged (mail with an index and a message read over TLS: 143 KB, tlspipe 182 KB, as before);
  `tools/zup-host-test.sh` passes with the package `zenith-mail` (optional on an image, as `zenith`).

### 8.4 What is left

- One account; no search, threads, server-side drafts, HTML written, S/MIME, PGP, OAuth2 (Gmail and Microsoft 365
  need OAuth2 or an app password).
- The compose text cannot be selected, copied or cut yet (no selection in the canvas editor); the reading pane's text
  cannot be selected either.
- The name lookup holds the window (above). A message list over a few hundred rows is sorted on the 68k at each read
  of the index (Shell's sort).
- Mouse wheel scrolling of the reading pane: the kit passes only the left button to a canvas.
- Never run on a real Amiga.
