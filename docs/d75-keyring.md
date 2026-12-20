# D75: the keyring - passwords kept encrypted, unlocked at login

Revision 1, 2026-12-15, branch `d75-keyring`: the design (sections 1-8) before the code; what was built and measured
follows in section 9. The partner's approval: docs/decisions.md 2026-12-15 "A keyring for passwords". Facts marked
*read* come from this branch's code, *measured* from its build; FS-UAE figures are an emulator's and labelled.

## 1. In plain words

- A user's saved passwords (network places now; later mail, calendar sync, SFTP, IRC) live in one encrypted file,
  `~/.local/share/keyring/store`. Without the user's login password it is noise.
- Logging in (the text login or the graphical one) unlocks it with the password just typed: connecting asks nothing.
  Logging out locks it again; another user never gets at it.
- Where a password is asked, a "Remember" tick box keeps it in the keyring (zenith-connect's question first).
- Settings has a page **Passwords**: what is saved (service, user, host; never a password) and a Remove button for
  each. The text console has the same in `keyring(1)`.
- Changing the password with `passwd` re-locks the keyring with the new one. If it was changed some other way (root,
  another machine's copy of the home), the keyring says so at the next login and offers to open it with the old
  password or to start a new one; it never throws the old one away silently (a reset keeps it as `store.old.N`, never over an older one).

## 2. The parts (and why each is where it is)

| Part | What | Where |
|---|---|---|
| `/sbin/keyringd` | the only process that ever holds a key: per user the 32-byte store key, unlocked at login, wiped at logout | a D11 service, port `keyring` in `/etc/svctab`, root's |
| `user/krstore.c` | the store format: Argon2i, the wrapped key, the sealed list (no system calls: the PC test builds it) | keyringd and tools/host/keyring-test.sh |
| `user/zkr.c` | the client: reads and writes the user's store file and asks keyringd (about 2 KB) | linked into login, dlogin, passwd, keyring, zenith-connect, zenith-settings |
| `keyring(1)` | the text console's page: status, list, remove, add, unlock with the old password, reset | `/bin/keyring` |

- **A service started on demand, not one agent a user:** a D11 service name is taken only by the process the kernel
  started for it (ipc.c `port_create`), so no user can put up a fake `keyring` port before another logs in; a port
  named per user (`keyring.1000`) could be taken by anyone first. One process serves every user; it ends 30 s after
  the last keyring is locked and the next call starts it again (sndd's way). Nothing runs while nobody is logged in.
- **keyringd never opens a user's file:** the client (running as the user) reads the store and hands its bytes over in
  the request; keyringd answers with the bytes to write. So a root process never writes into a home (no symbolic-link
  games), and keyringd needs no file access at all.
- **Who asks is the kernel's word:** every request's `uid` is set by the kernel (`struct umsg`, ipc.c); keyringd acts
  for that uid only. Root (uid 0) may in addition unlock, lock and ask the state for another uid (login and dlogin
  run as root around the login), never read another user's entries.
- **The client is a small separate object, not libzt:** the programs that need it are mostly not Zenith programs
  (login, dlogin, passwd, `keyring`, later mail, IRC, SFTP), and D73's rule holds: a program that saves no password
  pays nothing, libzt's slots stay as they are. Built twice, as zclock.c is: `zkr.uo` and, with `-ffixed-a5`, `zkr.no`.

## 3. The store file (frozen once shipped)

`~/.local/share/keyring/store`, mode 0600 in a folder of mode 0700; numbers big-endian.

```
+0    "ZKR1"
+4    u8 version 1, u8 lanes 1, u16 0
+8    u32 Argon2i memory in KiB (blocks)          the parameters travel with the file: a later version may raise
+12   u32 Argon2i passes                          them for new stores, old stores keep theirs
+16   salt[16]
+32   wrap nonce[24]
+56   the store key, sealed[32], +88 its tag[16]  XChaCha20-Poly1305 under Argon2i(password, salt); AD = bytes 0-31
+104  body nonce[24]                              new random bytes at every write
+128  u32 n, the body's length (at most 16,384)
+132  body, sealed[n], then its tag[16]           XChaCha20-Poly1305 under the store key; AD = bytes 0-131
```

- **The body:** entries one after another, each four NUL-terminated strings: service, user, host, password. Service
  1-31 bytes, user and host 0-63, password 1-127; no control characters in the first three. At most 64 entries.
  A service names its kind (`sudo`, `nfs`, `sftp`, `imap`, `irc`...), the host where it applies.
- **Two keys:** the password's key (Argon2i) only unwraps the store key, so a password change rewraps 48 bytes and
  the body is not touched; the store key never leaves keyringd.
- **Argon2i's parameters:** chosen by measuring (9): 24 KiB, 3 passes, about 2 s on FS-UAE's 68020. The memory is
  keyringd's, taken for the unlock and freed (wiped) after. A file may name at most four times today's memory and
  passes (`KR_KIB_MAX`, `KR_PASSES_MAX`): a hostile header cannot make keyringd take more.
- **Reading and writing (the client):** only "no such file" from lstat means "no store yet"; any other failure, a
  short read, a store that is not the user's own regular file (lstat; the opened file must have lstat's device and
  inode, so a link swapped in between is refused) is an error and nothing is changed. A change holds the lock
  `store.lock` (made with O_EXCL; one older than 60 s is a dead writer's and is taken over) from its read to its
  rename, and writes through `store.new.PID`, its own; two programs saving at once take turns instead of one
  undoing the other.
- **Random bytes:** zc_rng (D21 5) seeded from `/dev/random` without waiting. A fresh machine's pool fills only with
  typing (random(4)), and a login must never wait for it: until it is seeded a new keyring keeps the password's key
  and its salt (from `/dev/urandom`: a salt need only be new) and makes the store key at the first save; a save, a
  change or a repair before then answers -EAGAIN ("the system's random numbers are not ready yet").

## 4. The protocol (port `keyring`, `user/krproto.h`; claimed in docs/claims.md)

Every request is one `sys_callv` with its buffers declared (D60 5.5): `a[0]`, `a[1]` the input bytes, `a[2]`,
`a[3]` an output buffer (or, where said, numbers). "The file" in an input is a 32-bit length (0: none) and that many
bytes of the store. keyringd checks each buffer is the caller's (`SYS_peer`
`PEER_RD`/`PEER_WR`) before touching it, and every length and string before using it.

| Type | Request | Answer |
|---|---|---|
| 1 `KR_UNLOCK` | in: u8 length, password, the file (or its first 104 bytes; none: no store yet); a[2] uid, a[3] the session's pid | 0 open, 1 open and new (no file yet), -EACCES the password does not open it (the keyring is then *stale*) |
| 2 `KR_LOCK` | a[0] uid, a[1] pid (0: every session) | 0 |
| 3 `KR_STATE` | a[0] uid | 0 locked or none, 1 open, 2 stale (open needs the old password) |
| 4 `KR_GET` | in: the file, then service, user, host (NUL-ended); out: the password | its length, -ENOENT |
| 5 `KR_LIST` | in: the file; out: lines "service TAB user TAB host" | bytes |
| 6 `KR_PUT` | in: the file (or none), then service, user, host, password; out: the new file | its length |
| 7 `KR_DEL` | in: the file, then service, user, host; out: the new file | its length, -ENOENT |
| 8 `KR_CHANGE` | in: u8 length, old password, u8 length, new password, the file; out: the new file | its length, -EACCES |
| 9 `KR_REPAIR` | in: u8 mode (0 open with the old password, 1 a new keyring), u8 length, old password, the file; out: the new file | its length, -EACCES |

- Requests 4-8 need the caller's keyring open (-EACCES otherwise) and a file whose first 104 bytes are the ones it was
  opened with (-ESTALE: another copy was written meanwhile). No file is taken only while the keyring is new (no store
  written yet); a store that went away is -ESTALE, never silently a new empty one. `KR_CHANGE` with no file rewraps
  the new keyring's own header.
- **Root's unlock never touches an open keyring** of another user (-EBUSY): only the user's own unlock may replace
  theirs or make it stale.
- **Sessions:** an unlock names the session's process: the text login's shell, or dlogin itself for a graphical
  session. Each open keyring keeps up to 4 such pids; keyringd looks every 2 s whether they still run (`SYS_procinfo`;
  pids are never reused, proc.c) and wipes the key when none does. dlogin and a login run by hand also lock at once
  when the session ends. A second login of the same user adds a pid; the key goes with the last.
- **Stale:** when the login password does not open the store, keyringd keeps the password's new key (Argon2i over a
  fresh salt), never the password, and says *stale*. `KR_REPAIR` 0 then opens the store with the old password and
  wraps its key with that new key (the next login opens it); `KR_REPAIR` 1 makes a new empty store under it (the
  client renames the old file to the first free `store.old.N` first, and puts it back if the request fails). So neither step asks for the login password again.
- **passwd** (set-user-id root) gives up root before it touches the keyring, then `KR_CHANGE` with the old and new
  password; root changing someone else's password leaves that keyring stale (said by passwd).
- No password at login (an empty one, `-f`, autologin): nothing is unlocked; the keyring stays locked and the
  programs ask as before.

## 5. The programs

- **login** (text): after the shell is started, as the user, `zkr_unlock` with the shell's pid; a stale keyring is said
  in one line ("your keyring is locked with an older password: keyring unlock"). The password is wiped after.
- **dlogin:** keeps the password (it wiped it at once before) until `login` is started, unlocks for the user with its
  own pid, wipes it, and locks when the session ends. The file is read as root: it must be a regular file owned by the
  user (fstat), else it is not used.
- **zenith-connect:** when sudo asks, it first asks the keyring for `sudo` / the user / the machine's name; a saved
  password is answered without a question (a refused one is not tried again: the question comes with "The saved
  password was refused"). The question's bar gets a tick box **Remember the password** (off by default); ticked, a
  password is saved once sudo took it and the mount succeeded (sudo exited 0). (NFS places have no password of their own: the one asked is the user's own for
  sudo's mount. SFTP places will save theirs as `sftp` / user / host.)
- **zenith-settings, Passwords:** the state in a line (open, locked, stale with its two buttons), the entries as rows
  "service - user@host" with Remove; nothing shown can be a password.
- **keyring(1):** `keyring` (the state), `list`, `add SERVICE USER HOST` (asks), `remove SERVICE USER HOST`,
  `unlock` (stale: asks the old password), `reset`.
- **The tick box** lives in the tools' shared frame (display/ztools/zx.c: `struct zx_bar` grows `check`, `checked`);
  no libzt change, no ABI mark.

## 6. Secrets in memory

- Passwords and keys live in static or heap buffers wiped (`zc_wipe`) after use: the client's request buffers, login's
  and dlogin's password, keyringd's Argon2i area, its request copies, a locked keyring's key.
- Nothing secret is logged: keyringd's lines name uids, pids, states and times, never a password, key, service or
  host. Zenix writes no core files and has no swap (read: kernel/), so there is nowhere else for them to go.
- **Said openly:** without memory protection (no MMU, or D60 off) every process can read every other's memory, so an
  open keyring's key can be read by any program while it is open. The keyring protects the file (a stolen disk, a
  backup, another user's shell); with D60's full protection it also protects the open key from other users'
  programs. The user's own programs can always ask it for the user's passwords: that is what it is for.

## 7. Sizes (measured in 9)

Resident only while someone's keyring is open: keyringd's code and data; the Argon2i area only during an unlock or a
change. Each client program grows by the client (2-5 KB); login does no cryptography.

## 8. Tests

- **PC** (`tools/host/keyring-test.sh`): the format built natively: Argon2i's RFC 9106 vector; a store made, opened,
  entries put, got, listed, removed; a wrong password, a changed byte anywhere (header, nonce, body, tag), a cut file,
  over-long strings, 65 entries, a body over the limit: each refused; a password change keeps the entries; the file
  decrypted by an independent reader in Python (HChaCha20 + RFC 8439's AEAD from the `cryptography` package).
- **FS-UAE** (`tools/keyring-test.sh`): a user's password set; that user logs in on the text login (unlock, new
  keyring); `zenith-connect` asks sudo's question, Remember ticked: the entry saved; a second connect is answered
  from the keyring with no question; zenith-settings' Passwords page lists it (and nothing that is a password);
  Remove there; another user cannot read it; `passwd` changes the password and the next login opens the keyring
  with the new one; a change by root makes it stale, `keyring unlock` with the old one repairs it; logout locks it
  (keyringd's state from root) and keyringd ends after the last. Screenshots: the page and the question.

## 9. What was built (2026-12-15, branch d75-keyring)

As sections 1-8, with these findings:

- **The random pool on a fresh machine:** the first emulator run hung the login's unlock: keyringd read `/dev/random`,
  which waits until about 128 keys were typed on a machine without a seed file. keyringd now reads it without
  waiting and makes a new keyring's store key at its first save (3, "Random bytes"); a login never waits for the pool.
- **Argon2i's cost, measured** (keyringd's own line, `sys_hrtime`, FS-UAE's A1200 68020 with fast RAM: an
  emulator's figure, not hardware): 128 KiB x 3 passes 8,596 ms; **24 KiB x 3 passes 2,144 ms**, the choice for new
  stores (the header carries them: a faster Argon2i, say its rounds in assembler, may raise them later). This is
  weaker than a PC keyring's (Argon2's guidance is 64 MiB and up); said plainly: it is the same order as the login
  password's own hash in the world-readable /etc/passwd (1,000 SHA-256 rounds, passwd(1)), so the keyring does not
  make guessing the password easier than it already is. The unlock runs while the shell (or the desktop) starts.
- **Sizes** (this branch's build, bytes): `/sbin/keyringd` 38,596 on disk (about 37 KB code and data, 2 KB bss, an 8 KB
  stack), resident only while a keyring is open, plus during a request at most 24 KiB of Argon2i and three buffers
  of up to 17 KB (the store, its body, the answer), freed and wiped after. Monocypher is linked into keyringd with
  `BLAKE2_NO_UNROLLING` (BLAKE2b's 43 KB of unrolled -O2 code become 3 KB; Argon2i uses it only at its start and end).
  `/bin/keyring` 16,660. The client grows its programs: login 15,372 -> 17,568, passwd 14,328 -> 19,916, dlogin
  30,552 -> 33,076, zenith-connect 26,924 -> 32,900 (the tick box included), zenith-settings 60,484 -> 67,940 (the
  page included). The RAM floppy keeps 49 of 637 blocks free with this build.
- **Not done:** dlogin's unlock is in no emulator test yet (its code is login's call, with its own pid and an
  explicit lock when the session ends). Mail, calendar sync, SFTP and IRC do not use the
  keyring yet. The Settings page's old-password field is masked with `*`, one a byte.
- **The first review's fixes (2026-12-15):** the read rules and the change lock above; reset's `store.old.N` (never
  over one; a rename that fails stops the reset); the parameter caps; `KR_CHANGE` only from an open keyring, and for
  a new keyring with no store; root's unlock leaves another user's open keyring alone; zenith-connect saves only once
  sudo's command succeeded; a login run by hand locks its keyring when its shell ends; Settings wipes the old-password
  field when the page is left and its `-v` output names no service, user or host.

## 10. Store version 2: room for 256 entries (D110, 2026-12-19)

Saved web logins (docs/d110-web-options.md 6) would fill 64 entries shared by every program; the main session decided
(delegated, docs/decisions.md 2026-12-19) to raise the limit with a new store version, the old one still read.

- **The layout is unchanged** (section 3); only the version byte at +4 and the limits differ: version 2 holds at most
  **256 entries in a body of at most 32,768 bytes** (`KR_MAXENT`, `KR_BODYMAX`); version 1 keeps its 64 and 16,384
  (`KR_MAXENT1`, `KR_BODYMAX1`). A reader takes either; a version 1 file past version 1's limits is refused as
  before, so an old file means what it meant. Every new store and every rewrapped header (a password change, a repair)
  is version 2.
- **The upgrade at the unlock:** the version byte is in the wrap's AD (bytes 0-31), so a version 2 header needs the
  store key wrapped again, which needs the password's key: only the unlock has it. keyringd's unlock of a version 1
  store therefore makes, beside the file's header, a version 2 header (the same salt and Argon2i parameters, so the
  same password still opens it; the store key wrapped again with a new nonce: `kr_hdr_upgrade`) and keeps it with the
  open keyring. The file is not written at the unlock (keyringd writes no files, and a login should not pay a seal):
  the **next change** (`KR_PUT`, `KR_DEL`) is sealed with the version 2 header, and from then on the open keyring
  follows that header. Until then the version 1 file is used and checked as it is (-ESTALE rules unchanged). On a
  fresh machine whose random pool is not ready at the unlock no upgrade is made, and a change then stays within
  version 1's limits (`kr_fits`: past them -E2BIG, "the keyring is full"); the next unlock upgrades.
- **Rollback:** when the client (user/zkr.c) writes a version 2 answer over a version 1 file for the first time, it
  first keeps the version 1 bytes as `store.v1` (mode 600, never over an existing one). A system rolled back to a
  keyring that reads version 1 only refuses `store` at the login (its header's version: the keyring stays locked) and finds the old entries in
  `store.v1`, which `mv store.v1 store` brings back. Said in keyring(1).
- **Memory:** keyringd's buffers grow with the body: during a request at most about 33 KB of input, 33 KB of answer
  (a list: up to 41 KB) and the 32 KB body, freed and wiped after (before: 17 KB each). A list's answer is at most
  `ZKR_LISTMAX` (256 x 160 + 1 bytes); Settings, keyring(1) and zenith-web ask with that room. zenith-settings' list of
  entries is taken from the heap at the Passwords page (40 KB) instead of 10 KB of static space, and its page says how
  many entries did not fit its rows.
- **Tests:** tools/host/keyring-test.sh: 256 entries kept and the 257th refused; a version 1 header still read, 64
  entries opened, 65 refused under it (and `kr_fits` says so); the upgrade keeps the salt, the parameters and the store
  key; versions 0 and 3 refused; the independent reader reads version 2; `store.v1` kept once, mode 600, never replaced.
