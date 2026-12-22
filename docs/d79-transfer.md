# D79: file transfer (`sftp`, `ftp`, Zenith Transfer)

Revision 1, 2026-12-16, branch `d79-ftp`: the design (sections 1-8) before the code; what was built and measured
follows in section 9. The partner's order: docs/decisions.md 2026-12-14 "Order of the remaining Zenith work", step 3
(network programs: mail, IRC, then FTP/SFTP); D21's question 8 (`scp`/`sftp` after ssh, approved 2026-10-27). The
brief (the main session's): an SFTP core over the existing ssh code as a small shared module; a terminal `sftp` with
OpenSSH's usual commands and a progress line; a terminal `ftp` (passive mode, explicit FTPS through tlspipe if it is
cheap); a Zenith program "Zenith Transfer" (package `zenith-transfer`) with a local and a remote pane, a connect form,
copying by buttons or by dragging, a progress bar, passwords from the keyring with "Remember the password" as
zenith-mail does, drawing while the network works and Esc to cancel. Optionally an SFTP place in Connect opens it.
Mounting SFTP in Files (D71 12.4's `sftpfsd`) is a later job.

## 1. In plain words

- **`sftp [user@]host`** works as OpenSSH's: `ls`, `cd`, `pwd`, `get`, `put`, `mkdir`, `rmdir`, `rm`, `rename`,
  `lcd`, `lls`, `lpwd`, `help`, `quit`; a copy shows a line with the bytes, the percentage and the speed. Your ssh
  key logs you in as ssh does; else the password is asked (and taken from the keyring when it is there).
- **`ftp [-s] host`** has the same commands over FTP (passive mode only), `-s` for explicit FTPS (`AUTH TLS`).
- **Zenith Transfer** is one window: your files on the left, the server's on the right, a toolbar (Connect, Upload,
  Download, New folder, Rename, Delete, Refresh), a progress bar under them. A first form asks for the protocol, the
  server, the user and the password with "Remember the password" (a connect bar at the window's top). Drag a file from one side to the other, or choose
  it and press Upload or Download. While it works the window keeps drawing; Esc cancels.
- **Nothing new in the background:** no service; the ssh program and the TLS helper run only while connected.

## 2. The decision: SFTP's transport is the `ssh` program (OpenSSH's own way)

OpenSSH's `sftp` does not carry ssh's code: it starts `ssh -s host sftp` and speaks SFTP through two pipes. Zenix
does the same, because:
- **No second copy of the crypto library.** `ssh` with its core and the library is about 100 KB and a pure program
  (D13, D21 3.5: its code shared by every ssh running). Linking net/ssh/ and the crypto library into `sftp`, and
  again (built with `-ffixed-a5`, D72) into the Zenith program, would put two more copies on the disk and in memory.
  The pipes cost a process switch a packet, nothing a user waits for next to chacha20-poly1305 on a 68020.
- **One place for host keys, identities and authentication:** known_hosts, `~/.ssh/id_ed25519`, the passphrase,
  keyboard-interactive, all of it stays in ssh, tested once (D21).
- **The same shape as TLS:** irc, mail and wget reach TLS through `/lib/tls/tlspipe` (audit 2026-11-23 OS-12: one TLS
  path); SFTP reaches SSH through `/bin/ssh`.

ssh grows two options:
- **`-s`**: the command is a subsystem name (OpenSSH's `-s`), sent as a `subsystem` channel request instead of
  `exec` (net/ssh/: a field `subsystem` at the end of the caller's part of `struct ssh`; no terminal is asked for).
- **`-Z`**: the program-pipe mode, for a program that asks the user itself. Before the session ssh writes lines on its
  output and reads the answers on its input, as tlspipe's first lines: `info TEXT` (what it is doing),
  `hostkey new|other FINGERPRINT` (an unknown host; answer `yes` or `no`), `password PROMPT`, `passphrase FILE`,
  `kbd 0|1 PROMPT` (keyboard-interactive, 1: echoed) (answer the text, an empty line gives the method up), then
  `ok` (the session is open: from here the stream both ways) or `error TEXT` (the end, status 255). A changed or
  revoked host key is refused as today (`error`), never asked. With `-Z` ssh never opens `/dev/tty`.
- In a pipe (no terminal) ssh reads its input in blocks of up to 2 KB and writes the session's output whole, not 256
  bytes a time (that rule is for the screen).

Both `sftp` and Zenith Transfer use `-Z` (one code path, user/fxconn.c): the terminal answers on `/dev/tty`, the
window in its inline bar; both look in the keyring first.

## 3. The modules

- **net/fx/** (no system calls; built for Zenix and for the PC tests):
  - `fx.h`, `list.c`: a directory listing (`struct fxlist`: entries with name, size, time, mode, kind; the names in
    one growing pool), names from a server cleaned (valid UTF-8, no control character; an entry with `/`, `.` or
    `..` is dropped from a listing), sorting (folders first, then by name).
  - `sftp.c`: SFTP version 3 (draft-ietf-secsh-filexfer-02, what OpenSSH serves) over the caller's read and write
    callbacks: INIT/VERSION, REALPATH, OPENDIR/READDIR/CLOSE, STAT/LSTAT, OPEN/READ/WRITE/CLOSE, MKDIR, RMDIR, REMOVE,
    RENAME. Copies keep up to 4 requests of 16 KB in flight both ways (latency hidden; 64 KB is ssh's channel window),
    a short read asked again for its rest, replies matched by id. A packet over 64 KB + 16 ends the session.
  - `ftp.c`: FTP (RFC 959, 2228, 2389, 3659, 4217) over the caller's control connection (the same callbacks as
    mail's `struct mconn`: read, write, starttls): the reply reader (multi-line replies), USER/PASS, AUTH TLS with
    PBSZ 0 and PROT P, TYPE I, FEAT (MLSD, SIZE, EPSV, UTF8), PWD/CWD/CDUP, EPSV then PASV (only the port is taken:
    the data connection goes to the control connection's host, never to an address the server names), MLSD or else
    LIST (the Unix `ls -l` lines parsed; others shown by name only), RETR/STOR, SIZE, DELE, MKD, RMD, RNFR/RNTO, QUIT.
    The data connection is opened by a callback (a socket, and TLS through tlspipe for PROT P).
- **user/fxconn.c** (`fxconn.h`; built as `fxconn.uo` and `fxconn.no` with `-ffixed-a5`, as mailconn): the
  connection for both programs: `struct fxc` with `open`, `list`, `cd`, `get`, `put`, `mkdir`, `rmdir`, `rm`,
  `rename`, `close` for either protocol; SFTP through `ssh -Z -s`, FTP through mailconn (the one connect helper, the
  TLS helper); the hooks `wait` (the window keeps drawing), `ask` (the questions of section 2), `say` and `progress`.
- **user/fxcli.c**: the terminal command loop shared by `sftp` and `ftp` (two small programs: `user/sftp.c` and
  `user/ftp.c` name the protocol and their options).
- **display/ztransfer/**: Zenith Transfer.

## 4. The terminal programs

```
sftp [-P PORT] [-i KEY] [-v] [-b FILE] [user@]host[:DIR]
ftp  [-s] [-P PORT] [-u USER] [-v] [-b FILE] host[:DIR]
```
- Commands: `ls [-l] [DIR]`, `cd DIR`, `pwd`, `get REMOTE [LOCAL]`, `put LOCAL [REMOTE]`, `mkdir`, `rmdir`, `rm`,
  `rename OLD NEW`, `lcd`, `lls [DIR]`, `lpwd`, `help` (`?`), `quit` (`bye`, `exit`). Names with spaces in double
  quotes. `-b FILE` (`-b -`: standard input) runs commands from a file and stops at the first that fails (status 1),
  as OpenSSH's; without a terminal on standard input the commands are read from it the same way.
- **The progress line** (on a terminal only): the name, the bytes so far, the percentage, the speed, updated twice a
  second with `\r`; the last state stays on the line when it ends.
- **Passwords:** the keyring first (`sftp`/`ftp`, the user, the host), then asked on `/dev/tty`; a password the server
  accepted is not saved by the terminal programs (as mail(1): the keyring is filled by the Zenith program or
  `keyring`); FTP's user `anonymous` or `ftp` sends `guest@` without asking.
- A get never writes outside the local folder: the local name is the remote name's last part, cleaned (a name a
  server sends with `/` or `..` is refused). A file that exists is overwritten, as OpenSSH's.
- Exit status: 0; 1 a command failed in batch mode or the connection failed; 2 usage.

## 5. Zenith Transfer (`zenith-transfer`)

```
zenith-transfer [-v] [-at X Y] [-size W H] [sftp://|ftp://|ftps://][USER@]HOST[:PORT][/DIR]
zenith-transfer -K
```
- **One window:** a toolbar, the inline bar (`zt_infobar`: progress words, errors, the questions: host key, password
  with "Remember the password"), two panes side by side, each a path line and a kit table (Name, Size, Date; folders
  first, a click on a header sorts), a progress bar with the file's name and the speed, a status line.
- **Connect form** (a second window, as zenith-mail's account form): protocol (segments SFTP / FTP / FTPS), server
  (`HOST[:PORT]`), user, password (secret field; may stay empty for SFTP with a key), "Remember the password". The
  last connection is kept in `~/.config/zenith-transfer/settings` (`last sftp USER@HOST:PORT/DIR`; never a password).
- **Copy:** Download (remote to the local folder), Upload (local to the remote folder), or drag a row from one table
  and drop it on the other. Folders are copied whole (at most 16 levels deep). A name that exists on the other side
  asks "Replace?" in the bar. Double click or Return opens a folder; Backspace goes up.
- **Keyring:** `zkr_get("sftp"|"ftp", USER, HOST)`; a password the server accepted with the tick on is saved
  (`zkr_put`), one refused is never saved and a saved one refused is asked again (zenith-mail's rule, D77 4).
- **Waiting:** every network step runs from the window's loop through fxconn's `wait` hook (zenith-mail's `gwait`:
  `sys_evwait` on the display's port and the pipe or socket); clicks and keys other than Esc are held back meanwhile;
  Esc cancels: an SFTP copy ends its ssh process (the connection is made again at the next action), an FTP copy closes
  its data connection (ABOR is not needed: the control connection is closed too and made again). A file cancelled
  half way is removed on the side it was copied to.
- **Keys** (`~/.config/zenith-transfer/keys`, the shared format, `-K` prints them): `connect upload download mkdir
  rename delete refresh up switch quit help`; defaults Ctrl+K, Ctrl+U, Ctrl+D, Ctrl+N, F2, Del, F5, Backspace, Tab,
  Ctrl+Q, F1.
- **Package `zenith-transfer`** (depends on `zenith` and `ssh`; FTPS also needs `tls`, said when missing): the program
  and its launcher entry `/usr/share/zenith/apps/transfer.app` with the themes' `network` icon (a new icon would grow
  `zt_iconname`, a libzt layout change and an ABI mark, for a picture: not worth it now).

## 6. Connect (optional, small)

zenith-connect today refuses an SFTP address ("SFTP places need an SFTP client"). It now starts `zenith-transfer
sftp://ADDRESS` for one, instead of storing a place (an SFTP place in Files' sidebar is `sftpfsd`'s job, D71 12.4).

## 7. Safety

- Everything from a server is untrusted: every length in an SFTP packet is checked against the packet, a listing's
  count against what arrived, FTP replies are lines of at most 1 KB (the rest read and dropped), MLSD/LIST lines are
  parsed with checked fields; names are cleaned before they are shown or used (section 3).
- No local path comes from the server: a download goes to the local folder under the remote name's cleaned last
  part; a folder copy refuses `.`/`..`/`/` in any name.
- FTP passive mode connects only to the control connection's host (no FTP bounce, RFC 2577); PORT is never used.
- Passwords live in memory only while needed and are wiped; never in a settings file, never on the console with -v.
  ssh's `-Z` answers go through a pipe only the parent holds.

## 8. Sizes, speed and tests

- **Budget:** the SFTP core about 5 KB, the FTP core about 5 KB, fxconn about 3 KB, `sftp` and `ftp` about 15-20 KB
  each, Zenith Transfer's own code about 25 KB (libzt shared). No libzt export is expected (mailconn's exports are
  there since D77); ssh grows by about 1 KB. Copies are limited by ssh's cipher on a 68020, not by the pipes.
- **PC** (`tools/host/fx-test.sh`): the SFTP core against the PC's own OpenSSH `sftp-server` through pipes (no sshd,
  no root): list, stat, mkdir, put and get of 1 MB byte for byte with requests in flight, rename, remove, errors; and
  damaged packets (lengths past the end, a huge count, a bad id) refused; the FTP core against `tools/host/ftp-fake.py`
  (passive, MLSD and LIST, multi-line replies, RETR/STOR byte for byte, errors), the LIST parser on a set of lines.
- **FS-UAE** (`tools/transfer-test.sh`, in tools/check.sh): an A1200 with 8 MB fast RAM and the A2065 through slirp;
  on the PC a private OpenSSH sshd as the user who runs the test (its own host key, `Port` a free one, public key only,
  `internal-sftp`) and `ftp-fake.py` (FTP and FTPS with a test CA, a made-up password) on free ports, reached as
  10.0.2.2. On the Amiga: `sftp -b` (ls, mkdir, put, get, rename, rm: the files checked byte for byte on the PC),
  `ftp -b` and `ftp -s -b`; Zenith Transfer connects by SFTP (the host key asked, yes), lists, downloads and uploads by
  keys; by FTP with the password typed and "Remember" ticked; started again it takes the password from the keyring.
  Screenshots of the form, both panes and a copy under way.

## 9. As built (2026-12-16, branch `d79-ftp`)

### 9.1 What differs from the design

- **The connect form is a bar at the window's top** in two rows (protocol, server, user; password, "Remember the
  password", Connect/Disconnect: a kit field is at least 40 units wide, and one row would not fit 800 pixels), not a
  second window: one window, and the last server is filled in from the
  settings (`last sftp://USER@HOST:PORT/DIR`) with the password field focused, so Return connects again.
- **News goes to the status line**, the inline bar holds only errors and questions: showing or hiding the bar lays
  the whole window out and draws all of it again (seconds on a 68020). Paths are shortened from the left with "…" to
  half the window, so both panes stay equal and the window's parts fit its width (checked at 960 and 800 pixels by
  zenith-transfer -v's layout line); a label or table whose content changes is cleared and drawn in the next pass.
- **Questions:** the host key and "Replace?" are asked in the inline bar with buttons, Return pressing the default
  (Trust it, Replace, Delete); a password, a passphrase, a new folder's name and a new name in a row under the bar
  (Return answers, Esc cancels). After a failed connect the password field has the focus (Return tries again).
- **The launcher's icon** is the themes' `network` (no new icon: a new one grows `zt_iconname`, a libzt layout change).
- **Folders** are copied whole both ways; inside a folder being uploaded the server is asked whether each name is
  there (a SIZE or STAT a file) before "Replace?".
- **Connect:** an SFTP address given to Add opens zenith-transfer there (`sftp://` added when missing); nothing is
  stored as a place.
- **ssh in a pipe** reads its input straight into its key buffer (2.5 KB, was 1 KB) up to 2 KB a read, and writes the
  session's output whole (256 bytes a write stays for a screen).
- **ztgallery** (the tests' driver) learnt `frameat X Y`, `clickin X Y [N]` and `dragin X1 Y1 X2 Y2`: places inside a
  program's window started with `-at X Y` (only the window manager may ask where another client's window is). `movein X Y`
  (2026-12-22) moves the pointer there only (a hover).
- **No libzt export** was needed: the cores use what libz already exports (mailconn's since D77); the local listing is
  `dir_list_some` + `sys_stat` (`dir_list_stat` is not exported).

### 9.2 Sizes (68k, `make`; *measured*)

| | before | after | notes |
|---|---|---|---|
| `ssh` (pure, `ssh.pzx`) | 108,288 bytes (shared code 105,536, a process's memory 26,352) | 109,640 bytes (shared 106,720, memory 27,984) | `-s`, `-Z`; the key buffer 1 KB -> 2.5 KB for a pipe's blocks |
| `sftp` | | 46,068 bytes (image 41,428; memory 52,192 + 82 KB malloc'd while connected: a 64 KB receive packet and the 17 KB send packet) | fxcli 7.1 KB, the SFTP core 6.9 KB, fxconn (SFTP only) about 4 KB, the list 1.8 KB, the keyring's client 4.9 KB, the rest libz |
| `ftp` | | 51,768 bytes (image 46,732; memory 57,500) | the FTP core 7.4 KB, mailconn 2.6 KB instead of the SFTP core |
| `zenith-transfer` | | 58,488 bytes (ZEXL image 48,984; memory 57,916) | its own code 18.2 KB, both cores 16.1 KB, fxconn 8.5 KB, mailconn 2.6 KB, the keyring's client 4.9 KB; libzt shared |
| `zenith-connect` | 32,900 bytes | 33,304 bytes | an SFTP address opens zenith-transfer |
| `/lib/libzt.1` | 94,688 bytes | unchanged | no export added |

The budget's 15-20 KB for `sftp` and `ftp` was too low: libz's printf, the UTF-8 width tables and the keyring's
client are most of the rest; each is still half of `mail` (91,844).

### 9.3 Tests

- **PC** (`tools/host/fx-test.sh`, in check.sh as `fx-host-test`; 2026-12-16, passed): 40 unit checks (the listing and
  the names, LIST and MLSD lines, SFTP against an in-process fake server: 4 requests in flight, short reads asked
  again, replies out of order, a NAME count past the packet, a 16 MB packet, a reply to a request not made, DATA longer
  than asked, a string past the end; FTP's multi-line replies, PWD's doubled quotes, a line break in a name refused,
  SIZE of 4 GB, a reply that is not FTP), 16 against OpenSSH's sftp-server through pipes (1 MB put and get byte for
  byte, 251 entries over several READDIRs, rename, refusals, an empty file) and 15 against `ftp-fake.py` (MLSD and
  LIST, EPSV and PASV, STOR/RETR 300 KB byte for byte, a wrong password, RNFR/RNTO, DELE/RMD), under ASan and UBSan.
- **FS-UAE** (`tools/transfer-test.sh`, in check.sh with STOCK speed; 2026-12-16, an emulator's run, stock A1200
  68EC020 with 8 MB fast): all 37 checks passed, among them the layout at 960 and at 800 pixels:
  the terminal sftp (the host key asked on the terminal, put/get/rename/ls -l byte for byte, a failing `-rm` that goes
  on), ftp (the password asked, the batch's status 1 at a failing get), FTPS (AUTH TLS, PROT P, a get and a put byte
  for byte over the TLS helper), Zenith Transfer by FTP (the password asked and kept, Return enters a folder, Ctrl+D,
  a row dragged onto the server's table uploaded byte for byte, F2 rename, Del delete with Return, a local folder),
  started again (the last server filled in, the password from the keyring), by SFTP (Esc cancels the first connect,
  the new host key asked in the bar and trusted with Return, the key logs in, a download byte for byte), then the
  terminal ftp with the password Zenith Transfer saved; the keyring's entry, the settings (no password), e2fsck clean.
  Screenshots: the FTP window, after a download, after the drag, the second start, the host key question, the SFTP
  listing, after the SFTP download.
- `tools/zup-host-test.sh` passes with the new packages (126 checks).

### 9.4 What is left

- Never run on a real Amiga; speeds above are an emulator's (sftp about 12-18 KB/s, FTP 20-100 KB/s, FTPS a TLS
  handshake per data connection).
- No wildcards, `-r` or resume in the terminal programs; one copy at a time in the window; no chmod; no SFTP
  places in Files (D71 12.4's sftpfsd).
- SFTP password logins are not tested in FS-UAE (a private sshd without root has no PAM): the password and keyring
  path is tested through FTP, ssh's `-Z` password lines by reading the code.
- The test's clicks are places inside the window computed from `-at` and the theme's frame: a theme or layout
  change moves them (the window manager also keeps a window below the panel).
- The FTP size probe inside a folder upload asks "Replace?" for every file on a server without SIZE.
