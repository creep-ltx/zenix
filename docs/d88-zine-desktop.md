# D88: ZINE's programs from the desktop (design note)

Status: **built 2026-12-17 on branch `d88-zine-desk`**, approved by the partner ("I want all zine programs runnable from
desktop", [decisions.md](decisions.md) 2026-12-17). Facts about Zenix are *read* from the branch's base (`2ae7a8c`);
*verified* means the FS-UAE test of section 6 passed, or the host test where it says so.

## 1. In plain words

Zenith gets **Amiga Programs** (`zenith-amiga`, in the launcher and the panel's Programs menu): a window that lists
every AmigaOS program ZINE knows and starts the chosen one. A program that runs in a window (ZINE's guest mode, D57)
starts at once. A program that takes over the whole machine (a demo, ZINE's take-over mode, D29) starts only after a
question that says plainly what happens: Zenix and every window pause; Ctrl-Amiga-Amiga comes back to Zenix by
restarting the machine, so unsaved work in other windows is lost; a program that ends by itself gives the desktop
back as it was. Before this, `zine` from Zenith failed twice over: the kernel refused anything that was not at a text
console (a terminal window is a pseudo-terminal), and it refused any hand-over while a display server had the screen.

## 2. Who may hand the machine over

**Why the check exists** (D29 7.2 step 1, owner answer 1 and question 1 of 2026-10-30): while an AmigaOS program
runs, all of Zenix is paused and the program owns the machine; a person logged in from elsewhere (ssh, telnet, the
serial line, `wasabi run`) must never take the machine away from whoever sits at it. So the kernel asks for proof of
place: the caller (root: `/bin/zine` is set-user-id and checks root or the group `zine` itself) holds the Amiga's own
console, with the caller in that console's foreground.

**The rule now:** standard input (descriptor 0) is a text console (`/dev/tty1`..`/dev/tty10`) with the caller in its
foreground. It was descriptors 0, 1 and 2. One console descriptor is the whole proof: only a process at the console
(or one its owner handed it to) can have one, and a holder could copy it to all three, so the narrower rule is
exactly as strong. It lets zine's output be a pipe, which the desktop needs to show zine's lines (5).

**The desktop's session passes, by construction:** init opens `/dev/tty1` for dlogin (descriptors 0-2), dlogin starts
the session through `login -f -s`, and every program the session starts (the panel, the launcher, the menus) inherits
console 1 as its standard input. Console 1 is the console the display server has grabbed: the Amiga's own screen,
keyboard and mouse, so the person at the desktop is physically there as at a text console. dlogin now sets console
1's foreground to nobody before a session (`SYS_setfg` 0): a text session chosen at the greeter before leaves its
shell's group there, which no desktop program belongs to.

**Still refused:** ssh, telnet and serial logins and `wasabi run` (no console descriptor); a shell in a terminal
window (`zenith-term`, `term`: a pseudo-terminal), with the message now pointing to Amiga Programs; a program whose
standard input was redirected (`zine X < /dev/null`, checked by the test). A remote login of the same user cannot use
the desktop's console: it cannot open `/dev/tty1`, and the desktop runs only what is picked with its own mouse and
keys. A remote user who could take over a desktop process (a debugger attached to it) could already do so with a text
console's shell; ZINE is root-equivalent for the group `zine` anyway (D29 9.5).

## 3. The screen: the display server lets go for the session

ZINE_GO refused any hand-over while a console was grabbed (`gcon_grabbed`, D38): the display server owns the Copper
list, the pointer sprite and the blitter, and a server preempted half way through setting up a blit would finish it
after the session with registers the program changed. Even `zine` at a text console was refused while the desktop
ran behind it. The kernel already has the safe way for exactly this: the console switch's handshake (Amiga+Fn), where
the server is told `GEV_RELEASE`, finishes its blit, stops using the blitter and answers `CON_GACK`, and is told
`GEV_ACQUIRE` when its console is shown again (its bitplanes are never touched; ZINE saves and restores Zenix's chip
RAM, D29 4.1).

**Built** (`kernel/gcon.c` `gcon_lend`, `kernel/zine.c` `go`): after the filesystems are synced, if the grabbed
console is shown, the kernel asks its server to let go as a switch does, with no console to switch to (target 0: the
grabbed console stays the one shown, under the kernel's own Copper list), and waits for the answer (at most 1 s,
`gcon_work`'s deadline, as for a switch). It comes last so that no console switch can come between it and the
hand-over (nothing sleeps after it). A server that did not answer (now, or at an earlier switch: `forced`) may still
be half way through a blit: ZINE refuses (-EBUSY, "the display did not let go of the screen"). After the session, or
after a refusal, `gcon_shown(con_cur)` gives the screen back (the server's Copper list and sprite, `GEV_ACQUIRE`); it
does nothing when another console is shown or nothing is grabbed. So `zine` at a text console with the desktop on
console 1 now runs too (the server let go at the switch already). No new system call, message or number: the
existing release protocol, used by the kernel itself.

**Cost:** kernel.bin 246,888 -> 247,008 bytes (+120: `gcon_lend` 92, zine.c +32 net, the old three-descriptor loop
gone). That is exactly the 800 bytes the build keeps free on the mount tests' floppy; that floppy's RAM disk cannot
give a block (at 636 KB its image cannot even be made: 11 blocks were free at 637), so the next kernel growth needs
room found elsewhere first. The RAM floppy has the same 800.

## 4. The catalogue: what ZINE already knows

ZINE has one list of installed programs: **the Amiga menu file** `~/.config/zdesk/amiga` (`LABEL = COMMAND` lines,
D57 15.2), which `zine install` writes (and `zine uninstall` cleans), zdesk shows as its Amiga menu, and a user may
edit by hand (a demo copied to the disk: `Arte = zine /home/demos/Arte/arte`). The system's `/etc/zdesk/amiga` is read
when the user has none (zdesk's `conf_file` rule). Amiga Programs reads the same file: no second catalogue. Each line
is read as sh reads its words (zine install quotes paths as `'a'\''b'`) and sorted into:
- **a guest** (`zine -g`, `zine -w`): started at once with `sh -c`, `ZINE_CONSOLE=window` set (as zdesk's menu);
- **the whole machine** (`zine PROGRAM`, `zine -t/-c/-l/-m ...`, or an AmigaOS program named alone, as the kernel
  would run it): `/bin/zine` with the line's words, after the question;
- **a command** (anything else, and every line that needs the shell: `; | & < > $` ...): `sh -c`, no question; never
  a hand-over.

`zine install` lists a demo with a tool icon as `zine -w`, which runs it as a guest (where it stops: "needs the whole
machine"); **Whole machine** (Ctrl+T) runs the chosen guest's program with `zine -t` after the question. **Other...**
(Ctrl+O) picks any file with the kit's chooser; an AmigaOS program (`00 00 03 F3`) is asked about and run with
`zine -t`. So every installed program and every AmigaOS program on a disk can be started from the desktop.

## 5. The launcher: `zenith-amiga`

`display/ztools/amiga.c`, kit widgets only (D72: a field, a list with icons per kind, a label saying what the chosen
line does, the inline bar, buttons Other..., Whole machine, Start), linked against libzt.1 like the other small tools;
`display/zenith/apps/amiga.app` (name Amiga Programs, icon floppy) puts it in the launcher and the panel's menu. The
field filters the list (letters in the label or path, any case): the picker for a long list. Keys from
`~/.config/zenith-amiga/keys` (Return start, Ctrl+T whole, Ctrl+O other, Esc/Ctrl+Q quit, F1/Help help; `-K` prints
them). zine is spawned with this program's standard input (console 1) and its output and error output on a pipe; the
pipe is read while the window is open, every line passed on to the error output, the last one shown when zine ends
(as an error when its status is not 0). A window closed while programs it started still run waits, without a window,
until they end, so they never write into a closed pipe.

**The question** (a kit window, "Hand over" the default button, Esc or the close gadget cancels):

    Hand the machine to NAME?
    NAME takes over the whole Amiga. Zenix and every window pause while it runs.
    Ctrl-Amiga-Amiga comes back to Zenix: it restarts the machine.
    Unsaved work in other windows is then lost. Save it first.
    If NAME ends by itself, the desktop comes back as it was.

The restart is decisions.md's of 2026-10-30 (answer 2: "a clean restart into Zenix (disks saved first, open programs
lost)"); `zine` itself says it again before it hands over.

## 6. Tests

`tools/zine-desk-test.sh` (FS-UAE, in `make check`'s list; an A1200 with a 68020 and 8 + 16 MB of fast RAM, a pretend
card of 800 x 600 x 32,
Zenith in Daylight, ztgallery driving the session on console 1 by keys): a catalogue of three lines (zhello for the
whole machine, ghello as a guest, `echo hi`); the list; the question cancelled with Esc and answered with Return; the
kernel's lines (the server let go without a forced switch, the sync, the hand-over, back with status 0); zhello's
"hello from an AmigaOS program" shown by Amiga Programs; the screen after the session against the screen before
(pixels); the guest started without a question; Ctrl+T on the guest asking with `zine -t`; `zine` with `/dev/null` as
standard input refused with the plain message and status 1. On the PC, `tools/ztools-host-test.sh` reads 19
catalogue lines through `amicat.c` (zine install's quoting, each kind, `--`, a file named by its hunk magic, the
shell's lines, too many words) under the sanitizers. The screenshots are kept (`ZD_SHOTS`). The existing ZINE
tests (zine-emu-test, zine-guest-test) cover the text console and guests unchanged.

## 7. Sizes

`/bin/zenith-amiga` 10,800 bytes (amiga.c and the catalogue reader amicat.c, which the PC's ztools-host-test also
builds; in the package zenith, loaded only when opened); kernel +120 bytes (3); dlogin +2 bytes (one system call); zine's
two messages longer.

## 8. Left, and why

- zdesk's Amiga menu starts its lines with standard input the console as well, so a take-over line there (one a user
  wrote; zine install writes only guests) now hands the machine over without a question. zdesk is the classic
  desktop, left as it is by this step; the same question there is a small follow-up.
- A terminal window stays refused (2): counting a pseudo-terminal as local needs the terminal program trusted as the
  desktop's, a rule with more ways to get wrong than it gives.
- **Fast RAM:** ZINE refuses while Zenix holds more than half of the fast RAM (D29 16.12), and puts its own blocks
  there. Zenith with a few programs holds over 4 MB: on an 8 MB A1200 the test saw "Zenix holds more than half of the
  fast RAM at the moment" (and, with the card's picture taking more, "ZINE needs fast RAM ... or ZINE's memory is not
  in fast RAM": its blocks fell into chip RAM). That is ZINE's own rule, shown plainly in the bar; the machines Zenith
  is for (the 1260's 64 MB, the PiStorm) have the room. `sys_memalloc` has no "fast RAM only" flag, so zine cannot
  say the second case more exactly yet.
- Not tried on a real card or the real A1200: the release handshake is the one console switches use there daily.
