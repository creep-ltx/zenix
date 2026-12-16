# D77: Zenith IRC, a graphical IRC client (`zenith-irc`)

Revision 1, 2026-12-16, branch `d77-irc`: the design (sections 1-8) before the code; what was built and measured
follows in section 9. The partner's order: docs/decisions.md 2026-12-14 "Order of the remaining Zenith work", step 3
(network programs: mail, IRC, FTP/SFTP), and 2026-12-15 "A keyring for passwords" (IRC named as a user). The
terminal client is D58 (docs/d58-irc.md); this note adds the desktop's client and moves what both need into shared
code. Facts marked *read* come from this branch's code, *measured* from its build; FS-UAE figures are an emulator's.

## 1. In plain words

- **`zenith-irc` is IRC in a Zenith window**, laid out as HexChat or Halloy, but lean: the networks and their
  channels and private talks in a tree on the left (each with its unread count, a highlight count in the accent
  colour), the conversation in the middle (the time, nicks in colours of their own, mIRC's colours and bold, links
  underlined), the channel's members on the right (hidden when the window is under 800 pixels wide), the topic on
  top, the input line at the bottom (Tab completes a nick, Up and Down walk the history).
- **Several networks at once**, each its own connection.
- **The first start asks** in a form in the window: the network (Libera.Chat ready-made, or your own server, port,
  TLS), the nick, the login (none, SASL, or a NickServ password), "Remember the password" (into the keyring, service
  `irc`), and the channels to join. Later networks are added and changed with the same form.
- **Your nick highlights** the line and counts in the tree; joins, parts and quits are written small and grey (the
  quiet mark) and never count as unread.
- **Its own package** `zenith-irc` (depending on `zenith` and `tls`), as Zenith Mail's (D77, docs/d77-zenith-mail.md,
  built beside it; both notes carry the number D77). The launcher's entry `display/zirc/irc.app` comes with it.
- **Small and quick:** the program is its own code over the shared kit library (`/lib/libzt.1`); TLS is the shared
  helper `/lib/tls/tlspipe`, started only while a TLS network is connected. Nothing runs when the window is closed.

## 2. Existing work first

D58 section 2 weighed the clients (sic, ii, kirc, catgirl, irssi): none fits Zenix's screen, keys or TLS, and the
protocol part is small. The graphical ones (HexChat: GTK, about 100,000 lines; Halloy: Rust and iced; KVIrc: Qt)
are far beyond a 68k. So zenith-irc is D58's own core (`net/irc/irc.c`) with a Zenith window around it: one parser,
one set of commands, one way of making a server's text safe, for both clients.

## 3. What is shared, and what changes in irc's core

- **The core stays the one protocol** (`net/irc/irc.[ch]`, no system calls, built on the PC too). It grows only by
  opt-in fields at the end of its structs, so the terminal `irc` behaves as before (its tests unchanged):
  - `keepfmt`: mIRC's format codes (^B ^C with colours ^O ^V ^] ^_ ^^ ^Q) kept in a window's text for a client that
    draws them; every other control character is still dropped. `irc` leaves it 0 (codes dropped, as D58 6).
  - `IRC_K_EVENT`, a line kind for joins, parts, quits, kicks of others and nick changes (was `IRC_K_INFO`): the
    terminal draws it in INFO's colour; Zenith draws it small and grey.
  - per window `unread` (messages since it was last shown) and `hilite` (highlights since then), cleared by
    `irc_select`; `away` per connection: the network is not the one on the screen, so its current window counts too.
  - `sasl_ok` (SASL's 903 seen), so a password is saved in the keyring only once the server took it.
- **The connection is shared code too:** the socket, the TLS helper and its first line, the paced send queue (a burst
  of five, then one line every 2 s; PONG and QUIT first), the time limits, the keepalive PING, the lost connection and
  the reconnect after 5, 10, 30, then every 60 s move from `user/irc.c` into `net/irc/ircnet.[ch]` (`struct ircnet`,
  one per network). `irc` and `zenith-irc` both call it; the queue's logic has no system calls and is tested on the PC.
- **D58's settings file stays irc's;** zenith-irc has its own files (section 5) and builds the core's settings text
  from them in memory (the same parser checks it).

## 4. The window

```
+----------------+-------------------------------------------------+------------+
| Libera.Chat    | #zenix: the topic                               |  @alice    |
|   #zenix   3   |-------------------------------------------------|   bob      |
|   #amiga  (1)  | 12:01 <alice> hello                             |   carol    |
|   bob      1   | 12:02 -> dave joined                  (small)   |            |
| Test net       | 12:03 <bob> amiga: look at https://example.org  |            |
|   #test        |                                                 |            |
+----------------+-------------------------------------------------+------------+
| [ message #zenix                                                            ] |
+-------------------------------------------------------------------------------+
```

- **Kit widgets where the kit has them:** the window is libzt's (`zt_window`): an inline bar on top (`zt_infobar`:
  connecting, errors, "the password was refused"), one canvas (`zt_canvas`) for the three panes, the input line a
  kit field (`zt_field`). The form is a second kit window of fields, radio buttons, a tick box and buttons, with the
  password field secret (`zt_secret`). The three panes are one canvas because the member list comes and goes with
  the width: the program places its panes at each size, the kit places the rest.
- **Redraw only what changed (D29, D72 6):** a new line in the window on the screen moves the lines above it with
  the server's copy (`dpy_copy`) and draws only the new line's rows; a line in another window draws only its tree
  row (the count); a join draws the member list; a topic draws the topic strip; a key draws the field. A window
  switch, a resize or a theme draws the canvas whole.
- **Text:** the UI font for the chat, bold for ^B and for highlights, `ZF_ITALIC` for ^], a line under ^_ and links;
  mIRC's 16 colours (and 99's first 16 only), reverse video by swapping; nick colours from eight hues by a hash,
  your own in the accent colour; a highlight line on a tint of the accent. Lines wrap at word boundaries with the
  time's indent. Joins, parts, quits and nick changes in the small font and the dim colour.
- **Keys** (`~/.config/zenith-irc/keys`, the one keys format, `zenith-irc -K` prints them): Return sends, Tab
  completes (again: the next match), Up/Down the history, Shift+Up/Down a page back and forward, Ctrl+N/Ctrl+P the
  next and previous window, Ctrl+X the next window with something new, Ctrl+W leaves the channel or closes the talk,
  Ctrl+O adds a network, Ctrl+E edits the current one, F1/Help the keys, Ctrl+Q quits. Alt+1..9 and Alt+0 go to the
  tree's windows 1-10 (the keys format has no names for Alt with a digit: `alt-numbers off` in the settings gives them
  back to the keymap). The mouse: a click on a tree row shows it, a double click on a member opens a private talk.
- **The menus** (the panel's): IRC (Add network, Edit network, Disconnect/Connect, Quit), Window (Next, Previous,
  Next with activity, Leave or close).
- **Commands** are D58's (`/join /part /msg /query /me /nick /topic /whois /close /quit ...`, `//text`): the core's.

## 5. Files

- `~/.config/zenith-irc/networks` (new; frozen once shipped): blocks of `setting value` lines, `#` comments, each
  block starting with `network NAME`: `server HOST`, `port N`, `tls on|off`, `nick NICK`, `user NAME`, `realname
  TEXT`, `login none|sasl|nickserv`, `account NAME` (SASL's or NickServ's, default the nick), `autojoin #a #b...`
  (up to 8), `highlight WORDS` (up to 8), `charset utf-8|latin1`, `connect on|off` (at start). Mode 600. **No
  password is ever written here.**
- `~/.config/zenith-irc/settings` (zx's convention): `scrollback N` (20-5,000 lines a window, default 500), `quiet
  on|off` (joins and parts shown small, default on), `alt-numbers on|off`, `members on|off`, `window W H`.
- **The keyring** (D75): service `irc`, user the account, host the server. Saved when "Remember the password" is
  ticked and the server took the login (SASL's 903, or the welcome for a NickServ password); read at the next
  connect. Without a saved password and without the keyring the form asks again (the password is kept in memory
  only for the session, wiped when the network is removed or the program ends).

## 6. Safety

Everything from the server goes through the core's cleaning (D58 6): with `keepfmt` only the eight format codes
survive, and the canvas draws text, never interprets it; a colour number is range-checked (0-98, past 15 the
default colour). Links are only marked (underlined, accent), never opened by a click (no browser yet). The password
is in memory only while connecting (the core's settings text, wiped before it is freed), never in a log line, never
in the networks file, never shown in the window (the NickServ IDENTIFY line is sent directly, not echoed).

## 7. Sizes (budgets)

zenith-irc 40-60 KB on the disk (its own code over `/lib/libzt.1`), `/lib/tls/tlspipe` 107 KB only while a TLS network
is connected; memory: the scrollback (500 lines a window at about 80 bytes) plus the program's 60-90 KB.

## 8. Tests

- **PC** (`tools/host/irc-test.sh`, part `units` grown): `keepfmt` keeps the codes and still drops escapes; joins
  are `IRC_K_EVENT`; unread and highlight counts and `irc_select` clearing them; `away`; `sasl_ok`; the shared queue
  (PONG and QUIT ahead, the burst of five, the pacing); zenith-irc's format parser (`display/zirc/zfmt.c`: runs of
  colour, bold, italic, underline and reverse, links found) under the sanitizers. The `sessions` part (the core over
  sockets against the fake server, plain, SASL, TLS) runs as before.
- **FS-UAE** (`tools/zirc-test.sh`, the A1200 with 8 MB fast, the A2065 to the fake server in a namespace as
  irc-test, Zenith on a pretend card of 800 x 600 driven by `ztgallery -s`, as keyring-test): a user logs in (the
  keyring opens), zenith-irc starts with no settings: the first-run form (a custom server, a nick, SASL with a
  password, "Remember" ticked, a channel); it connects (TLS), SASL is taken, the channel joined; a line sent and one
  received; a highlight counted in the tree; a private message opens a talk; Ctrl+N and Ctrl+P switch; the program
  ends and starts again: the password comes from the keyring (the server's log shows SASL with it, no form). The
  irc terminal client's `tools/irc-test.sh` runs again on the shared connection code.

## 9. As built (2026-12-16, branch `d77-irc`)

- **Shared code:** the core's opt-ins as section 3 (`keepfmt`, `IRC_K_EVENT`, `unread`/`hilite`, `away`, `sasl_ok`);
  `net/irc/ircnet.c` holds the connection for both clients. `irc` behaves as before (its host units and sessions
  pass); *measured* `irc` 56,836 -> 57,236 bytes (the connection reached through a struct).
- **zenith-irc** (`display/zirc/zirc.c`, the text runs `display/zirc/zfmt.c`, the tools' frame `zx.c` for the settings
  file and its text helpers, the keyring's client `zkr.no`): *measured* 60,064 bytes on the disk (ZEXL over
  `/lib/libzt.1`), within section 7's budget at its top. libzt grew by one export, `zu8next` (Zenith Mail had brought the socket helpers into the library); its only kit
  change is the icon `chat` (`ZI_CHAT`, `__zl_abi_4`); no widget was added.
- **Window:** as section 4. The members pane needs a window 800 pixels wide; the emulator test's 800 x 600 card
  shows the window without it (an earlier run at 1024 x 768 showed it; that size left the 8 MB A1200 with about
  120 KB free and ztgallery's screen dump then hung in the file system, so the test stays at 800 x 600).
- **Start:** 3.3-3.7 s from the command to the first frame in FS-UAE's A1200 (68EC020 14 MHz, 8 MB): an
  emulator's figure, not a speed claim.
- **Tests:** `tools/host/irc-test.sh` (units: the opt-ins, the queue, `tools/host/zirc-fmt-test.c`; sessions as
  before) and `tools/zirc-test.sh` (FS-UAE, section 8): 21 checks pass, the root clean after. `tools/irc-ns.py`
  takes `IRC_FAKE_SASL` for SASL on both fake servers. Screenshots: OUT/zi-*.png.
- **Left for later:** a scroll bar and the mouse wheel's place (Shift+Up/Down read back); the member list beyond what
  fits ("and N more"); links opened (no browser yet); DCC, logs, IRCv3 extras; never on a real card.
