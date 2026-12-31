# D139: the blitter, sprites and the joystick for ordinary programs

**Status: approved by the partner on 2026-12-31 ("Obviously programs should be allowed to use the hardware, in a safe
way."). Built 2026-12-31, after one independent review (fifteen findings, section 11); what was built is
sections 12 to 14, and where they differ from sections 3 to 7, they hold.**

## 1. In plain words

- A program on the desktop can already have a screen of its own (D55): bitplanes in its own chip RAM, a checked Copper
  list, double buffering. It cannot use the blitter or the sprites, and no desktop program can read the joystick. On a
  68020 or 68030 that is the difference between a game and a slide show.
- **The rule from now on:** an ordinary program, without root, may use the machine's chips, through a call that checks
  what it asks for. Never the registers themselves: two programs writing them at once would corrupt each other's work,
  and a blit reaches any chip RAM.
- Death's Wager's native version is the first real user.

## 2. What is there already

| Piece | Where | Today |
|---|---|---|
| A checked blit | `kernel/chips.c` `blit()`, `reach()` (D69 4) | every byte must lie in *the caller's own* chip RAM; open to the display server only, and only with memory protection on |
| A sprite pointer | D69 5.3 | the kernel accepts one into a screen lent with `CON_HOLD` |
| The joystick | `kernel/input.c`, `SYS_input` | root and the shown console's foreground; zeros for others |

## 3. The blitter: `CON_BLIT` for every process

- `SYS_console` op 15 **without a descriptor** (the op word's fd part 0; -EBADF until now, so a growth): the same
  `struct ublit`, count and `CONB_WAIT`, the same answers. The memory is the caller's own (`memalloc` in chip RAM), a
  D55 screen's planes included: they stay the owner's while held.
- **The same checks**, on machines without memory protection too. There they are no wall (a program can write anywhere
  with the CPU), but a wrong modulo gives -EFAULT instead of a crash. So `blit()` and `reach()` move from the part of
  the kernel that is given back after boot to the resident part: about 1 KB, to be measured.
- **Sharing the blitter.** The kernel starts a record with interrupts masked, once the blitter is free, so records of
  two processes cannot mix, and memory that is freed under a running blit waits for it (`cblit_freed`): as today.
- **The display server without protection** writes the registers itself (D69 8). If it lost the CPU between its first
  register and `BLTSIZE`, a program's record would destroy its set-up. It gets a word that is set around those writes,
  named to the kernel at the grab (`struct ucongrab` grows at its end); while it is set, a program's record yields and
  looks again. An older server names none: then op 15 without a descriptor is -EOPNOTSUPP on such a machine.
- **Time.** A record is at most 32,768 words, and the scheduler is asked between records, so the display server, whose
  priority is better, gets in after one record.
- **Line mode** stays refused in the first step. Its reach is that of a line in a bitmap and needs a check of its own;
  built when a program asks for it.
- **In a window:** a program may blit in a chip RAM picture of its own and then send it (`DPY_IMAGE`, `DPY_CANVAS`), as
  it does with a picture made by the CPU.
- **On a fast CPU** the blitter is the slower way. libdisplay gets `dpy_blit()` and says in its documentation when a
  CPU copy wins, by figures from real machines only.

## 4. Sprites on a D55 screen: `SS_SPRITES`

- `DPY_SCR_SET` what 7: a[1] eight longs in the client's memory, each a sprite's offset in the screen's `planes` region
  or ~0 (empty). A flip, as `SS_PLANES`; needs the `DPYSF_SPRITES` flag at the screen's opening, which also makes room
  for the eight pointer pairs in the changing part of the list.
- An offset: even (a multiple of 8 on AGA), and the first control words inside `bytes`.
- **The sprite's data is the program's memory**, in the hardware's own layout. Moving one is writing its two control
  words after `dpy_vwait`: no call at all, which is what makes them cheap. Several on one sprite, attached pairs and
  re-use down the screen work as on a bare Amiga.
- **Safety:** sprite DMA only reads. A wrong stop line makes it read on through chip RAM and show it, the limit D69
  section 10 already names for bitplanes; nothing is written and no process gets to read it.
- **Colours** 16-31 (the screen's palette, `BPLCON4` as now). **Width** 16 pixels: the kernel requires `FMODE`'s sprite
  bits 0. Wider AGA sprites come later if a program needs them.
- With `DPYSF_POINTER` sprite 0 is the pointer; its entry must be ~0.
- `DPYSF_SCROLL` starts the planes' fetch earlier and takes the last sprites' slots: how many are left in each mode is
  measured, and a sprite that would not show is refused with -EINVAL, not left out silently.

## 5. The joystick: `DPY_JOY`

- Request 55: a[0] the port (1, the joystick's) -> bits: up, down, left, right, fire, second fire. Only for the client
  in front (its window has the keyboard, or its screen shows); others get 0, the rule keys follow. No events: a game
  reads it once a frame.
- displayd reads it from the kernel. `SYS_input` clears the mouse's movement when read, so it gets a way to ask for the
  joystick alone.

## 6. On a graphics card

A D55 screen is refused while the desktop is on a card (D55 section 9). The partner's own A1200 runs its desktop on the
PiStorm's card, so without more they could not see any of this in Zenith there. Step 5 looks at the ways: the card stepping
aside for the Amiga's own picture, as the text consoles do, or displayd showing the planes on the card, as it does for
ZINE's screens (D137), where sprites and the Copper would have to be drawn. It needs the real machine and is designed after
steps 1 to 4. (Done: section 13.)

## 7. What the first user needs (Death's Wager, from its own session)

- **Blits:** ascending, no line mode, no fill. Clear; A to D with a shift and masks; the masked pair `D = A | C` and `D = C & ~A`, also
  with A constant; `D = B & ~A`. Usually 2-6 words by 10-60 rows, 0-10 in a quiet frame and about 70 with five dice turning. So the cost
  of a *small* record decides, and records must go in batches (32 a call).
- **Sprites:** all eight, 16 wide, none attached, one used five times down the screen, some whose picture changes every few frames.
- **The Copper's time:** up to 7 colours at the start of one line. D55 writes an AGA colour with 4 moves (high nibbles, low nibbles,
  `BPLCON3` twice), so 14 moves a line hold 3. **Neighbouring `CO_COLOUR`s of one bank are to be written together:** all the high halves,
  `BPLCON3`, all the low halves, `BPLCON3`: 2n + 2 moves, 6 colours in the same time; and with no low halves at all when every colour of
  the group is a 12-bit one: n moves. `SS_COLOURS` changes values in place, so a group written without low halves keeps room or is built anew.
- `CO_PLANE` for a band with a double buffer of its own: exists.

## 8. Steps

1. `CON_BLIT` for every process, the display server's word, `dpy_blit()`, tests.
2. `SS_SPRITES`, `DPYSF_SPRITES`, tests.
3. `DPY_JOY`, the kernel's question for the joystick alone, tests.
4. The Copper's colours in groups (section 7).
5. Screens while the desktop is on a card (section 6): its own design.

## 9. Tests

- A test program blits in its own chip RAM (copy, masks and shifts, fill, descending) and compares with the CPU's result;
  each wrong record (odd, too big, another program's memory, one byte past the end, fast RAM) is refused and changes
  nothing. On a stock A1200, a 68030 with and without protection, and a 68040.
- Two programs and a window being dragged blit at the same time: every picture right at the end (the display server's
  word: the test fails with it left out).
- A program killed in the middle of its blits: its memory is back, the desktop goes on.
- Eight sprites at known places, pixel for pixel, an attached pair, one moved each frame; wrong offsets refused.
- The joystick reaches the program in front and nobody else.
- Speed: a masked 32 x 32 object, 4 planes, by blitter and by CPU, on the real machines when they are at hand.

## 10. Interfaces

Growths only: op 15 without a descriptor, a word at `struct ucongrab`'s end, `SS_SPRITES` 7, `DPYSF_SPRITES` 256,
`DPY_JOY` 55. To be claimed in claims.md and frozen-interfaces.md when built.


## 11. The review (one, independent, 2026-12-31)

| # | Finding | What was done |
|---|---|---|
| 1 | 32 records of 32,768 words stop everybody else for a second and more | a program's record is at most 4,096 words (`UBLIT_USER`), and others run while it waits for the blitter |
| 2 | the display server's word: who clears it when the server is killed, how long a program waits | it goes with the grab; a program sleeps a tick between looks, at most 50, then -ETIMEDOUT |
| 3 | with protection on, a grab without checks (an update's old server) could be mixed with | refused, -EOPNOTSUPP |
| 4 | a ZINE guest without memory protection writes the blitter's registers itself | -EBUSY while one runs; `dpy_blit()` then does the record with the CPU |
| 5 | planes and sprites in two flips are a frame apart | `SS_PLANES`' a[2] takes the sprites' table: one flip |
| 6 | a screen of 8 or 16 colours has no colours for sprites | with `DPYSF_SPRITES` the palette has at least 32 |
| 7 | which sprites the early fetch of `DPYSF_SCROLL` takes | a table from the slots, checked when the places are set |
| 8 | control words written in two halves show a torn sprite | `dpy_sprite_at()` gives both as one long |
| 9 | the pointers must be loaded before sprite DMA's first line | they stand before the palette in the list |
| 10 | memory handed to the display server or read by a system call while the program's blit still runs | the program's next system call waits for its own last blit |
| 11 | without a display (a machine at its serial line) | -ENODEV; `dpy_blit()` uses the CPU |
| 12 | the second fire button; the joystick while a text console is shown | read (POTGOR); 0 then |
| 13 | tests missing from section 9 | section 12's: the largest records beside a sleeper, the server stopped, a guest, `kill -9`, the joystick while a console is shown. Not tested: a root program at a better nice than displayd, `MMU=D41`, a `memfree` straight after a blit nobody waited for, planes and sprites flipped at every frame, sprites on NTSC |
| 14 | an interlaced screen shows the same sprite pointers in both fields, so a sprite moves in steps of two frame lines | written down as a limit; `SS_SPRITES`' a[2], kept for a second field's table, is refused when not 0 |
| 15 | simpler: one mechanism for the word and `blit_cpu`; the joystick as a call without a descriptor; section 6 out of this note | not taken: the first two work as they are and are small, section 6 stays as the pointer to step 5 |

## 12. As built (steps 1 to 4)

**The blitter.** `console` op 15 without a descriptor (`sys_blit`, user/usys.h; `kernel/chips.c` `cblit`), for every
process on every machine, no root. The answers: 0; k > 0: only the first k records started, the next one was refused (asked for
alone it says why); -EINVAL (line mode, an odd pointer or modulo, over 4,096 words), -EFAULT (a channel outside one
block of the caller's own chip RAM), -ENODEV, -EOPNOTSUPP, -EBUSY (section 11), -ETIMEDOUT, -EINTR. The code is resident,
no longer in the part given back at the boot; with the joystick the kernel grew by 0.9 KB (tools/ksize-budget).

`dpy_blit(records, n, wait)` (display/dblit.h, display/lib/dblit.c, a separate object: only a program that blits carries it)
cuts records over the limit into whole lines, sends 32 at a time and does a record with the CPU where the kernel
says -ENODEV, -EOPNOTSUPP or -EBUSY, so a program needs no second way of its own. Its limits are the header's: no line mode, no
shift of a constant B, and a fill reads at least one channel. With none,
FS-UAE's blitter gives another picture than the CPU's version; which of them a real chip gives has not been looked at.

**Sprites.** `DPYSF_SPRITES` 256 at `DPY_SCREEN`; `SS_SPRITES` 7: eight longs, the places in the screen's own memory or ~0. All eight
can be used without `DPYSF_SCROLL`. With it: OCS/ECS lores 0-6, hires all; AGA lores 0 alone, hires 0-4. The program moves
a sprite by writing its control long (`dpy_sprite_at(x, y, lines)`); for a picture without a torn frame it keeps two sets and flips
them with the planes.

**The joystick.** `DPY_JOY` 55 (`dpy_joy()`), `DPYJ_*`. The kernel's `CON_JOY` 18 gives it to the display server alone, without
touching the mouse. `SYS_input`'s fourth word has the second button as bit 5 now. `CONI_JOY` 3 is the tests' joystick (root).

**Colours together** (AGA; `cgroup` in display/server/screen.c, asked by the check and by the translation, so what is counted is
what is written). Neighbouring `CO_COLOUR`s of one bank of 32, none of them named twice, are one group: the high halves, `BPLCON3`,
the low halves, with one more `BPLCON3` before it where the moves before left another value: n colours take 2n + 2 moves at most, six fit a line's 14 where
three did. `CO_COLOUR12` 6 is a colour of 12 bits (the upper half of each part, shown doubled): one move, thirteen a line. The
program chooses it itself: whether all of a group's colours happen to be 12-bit ones was not made to decide, since
`SS_COLOURS` may give them others later. A colour named twice in a row starts a new group, so a list that changes one colour along a line
looks as before. Lists accepted before are accepted still, and need fewer moves.

**What stays.** The limit of section 4: a sprite with a wrong last line shows chip RAM that is not the program's; it reads,
never writes, and no process gets the bytes. On an interlaced screen a sprite moves in steps of two frame lines. Two programs that blit all the time share the blitter record by record, and
the display server waits in the same line: a record of theirs is about 5 ms with all four channels. Without memory
protection the checks catch mistakes, they are no wall.

**Tests.** tools/blit-test.sh (a stock A1200 with fast RAM, a 68030 and a 68040 with protection): copies, masks, shifts, both directions
and fills against the CPU's result, 63 checks on the first, 43 on the others; every wrong record refused with nothing changed; three
programs blitting while windows are raised and moved; the largest records and a sleeper's wake-up; the display server stopped;
a program killed in its blits and its chip RAM back; with a guest running the CPU's way. tools/screen-test.sh: eight sprites
at their places, a second set by a flip, six and thirteen colours at one line's start (seven and fifteen refused), sprite 0 beside a scrolling screen, bad tables refused; the joystick for the program
in front and nobody else. Not yet on a real Amiga.

## 13. Step 5: a program's screen while the desktop is on a card

**The way.** Of section 6's two, the monitor changes over: while a program's screen is in front it shows the Amiga's own picture, as the
text consoles and whole-machine Amiga programs have it already (D65's `view`: the HDMI of the Pi takes the chipset's captured picture, a
Picasso II opens its monitor switch). So sprites, the Copper and HAM are the real chips', nothing is converted, and the
CPU pays nothing. Drawing the planes on the card would have needed all three done again in software, every frame.

- **Asked for:** `DPYSF_OVERCARD` 512 at `DPY_SCREEN`. Without it the answer stays -ENODEV, because programs rely on it: `show` then
  draws in a window in the card's colours, and ZINE has its own ways for a card (D137). -ENODEV too where nothing can change the monitor
  over (a card AmigaOS set up, D43, that is not the Pi; a driver without `UCARDF_CHIP`: the Pi's when it does not know the
  chipset's list), -EINVAL from an older server.
- **Kernel:** `CON_CARD`'s request `CARD_GLASS` 11 on the grab's descriptor (w 1 the chipset's picture, 0 the desktop's): a flag
  `view_now()` looks at while the display server is shown. It ends with the grab. Another console, a panic and a halt show what they showed
  before.
- **displayd:** on a card it used to have a Copper list of a few moves. It now makes the lists it has on the chipset (`lists_up`), with
  a changing part that shows no planes, so section 12 and D55 work as they are. Without a checked grab that is 2.6 KB of chip RAM more
  on a machine with a card; if there is none, the short list stays and a program's screen is refused.
- **The pointer** moves in the units of the picture shown: the kernel's range is set anew at each change, at the same place on the
  glass; a screen with `DPYSF_POINTER` has the sprite. A record from before the change counts at the pointer's place now, and no
  event has a place outside the Amiga's picture. `RM_POINTER` is in the shown picture's units too.
- **The desktop's size or scale changed** meanwhile (screenprefs over the network): the desktop comes in front.
- `zintro` asks for it.

**Reviewed** independently: nine findings, all put right. The intro took its height from the card's desktop; a drag cut short by the
screen left its freed picture as the pointer; a driver that cannot show the chipset's picture was asked to; events outside the picture;
Zenith's hover reacting behind the screen; the kernel's hot spot not set again; records from before the change; `RM_POINTER`'s bounds;
the flag left set when a grab's memory was refused.

**Limits.** On the PiStorm the chipset's picture has the size and sharpness Emu68's capture gives it. A monitor may need a moment when
a Picasso II's switch changes the frequency.

**Tests.** tools/card-test.sh `glass` (a 68020) and `glass030` (memory protection) with FS-UAE's Picasso II+, whose monitor switch it
emulates: refused without the flag, shown with it, the consoles between, Left Amiga+N both ways, another desktop size, closed, the mouse
moved in between, `zintro`, the display server killed under it. Not yet on the PiStorm.

## 14. A program's own data in chip RAM

The blitter reads and writes chip RAM only, and a game's art and buffers are arrays in the program, addressed by name. AmigaOS puts
such a hunk into chip RAM as the program is loaded. Here the split record of D129 had a word to spare:

- `tools/mkzexe.py --chipdata` writes 1 into the record's last word, and the loader takes the data part's block (`.data` and `.bss`, in a
  `ZEXL` program the library's data too) from chip RAM. Relocations, the end of the program and memory protection are as for any
  split program. Too little chip RAM: -ENOMEM. A kernel from before it: -ENOEXEC.
- The loader reads the record only of a program of 64 KB or more in all, so mkzexe.py makes a smaller one's stack bigger.
- Code and constants stay in fast RAM. What the CPU alone uses should be `const` or come from `malloc`; art must be
  in `.data` (not `const`). A third part for chip data alone was not made: one word and 16 bytes of kernel do the job.
- **A screen on it** (asked for by a game whose pictures are arrays in assembler): `CON_HOLD` takes a base anywhere in the
  owner's data block as well as a region of its own, and answers the bytes from there to the block's end. So `dpy_screen`'s
  `planes` may be an array of the program's (aligned as ever: 8 bytes on AGA), sprites and other pictures after it are reached as
  offsets, and nothing is copied to be shown. When the program ends, killed or not, the whole data block goes to the
  display server and is freed when the last screen in it is off the glass. Earlier kernels answer -EINVAL.
- `zld` on the Amiga writes no split record, so programs built there copy their art into `sys_memalloc_chip` memory.

**Test.** tools/blit-test.sh's `chipdata` program: its arrays' places and contents, a blit from one to the other, constants refused. And its screen on such an array, closed, opened on another part of it, and killed while shown (three times, the chip RAM back).

## 15. A band's planes without a new list: `SS_COPPLANES`

Death's Wager swaps the pictures of one band of its screen. That is four `CO_PLANE`s in a list of some 440 instructions, and with
`SS_COPPER` the display server copied, checked and translated all of them for it.

- `SS_COPPLANES` 8 gives the next count `CO_PLANE`s from an instruction on new offsets, as `SS_COLOURS` does with colours. It is a
  flip. Alignment and every plane's fetch down the picture are checked as before (`reach()`, which `SS_COPPER`'s check uses too); lines and
  the Copper's time cannot change with an offset, so they are not looked at again. Refused, it changes nothing.
- A flip sends the kernel each run of pointers it wrote, no longer everything from the first to the last: `SS_PLANES` and `SS_SPRITES`
  gain from it too on a screen with pointers far down its list.

**Test.** tools/screen-test.sh: the mirrored half to the other picture and back, the upper half untouched, bad calls refused, and the
time of both calls (an emulator's, for comparing the two only). With 286 instructions on FS-UAE: `SS_COPPER` 34 ms and
`SS_COPPLANES` 7 ms on a 68020, 36 and 7 ms on a 68040 with memory protection (594 ms there before D69 18).

## 16. Two flips for one frame

On the A1200 with the PiStorm (2026-12-31) Death's Wager's swaps took 12 to 13 ms on average and 37 ms at most, on a processor that needs 1 ms for the
rest of the frame. It was a wait: its sprites (`SS_SPRITES`) and the band (`SS_COPPLANES`) are two flips, and a flip waited until the one before was on
view, up to a whole frame, because the buffer it writes is on view until then.

Now a flip that brings **another kind** of change (the planes, a band's planes, the sprites) for the frame the last one waits for goes into the same
buffer, which is not on view yet. Both are shown together and both calls name the same frame. **The same kind twice** still waits: a program that
flips picture after picture without waiting for the frame keeps its pace, and each picture is seen.

It needs: the last jump written below line 24, where the frame's own jump is behind it; time before the frame ends for twice what the last pointers and
colours took to write; the buffer's list as it is (after `SS_COPPER` the first flip builds); no interlace. Else it waits as before. A flip delayed so long that the
frame ends in the middle shows a mix of both for one frame; the words are checked ones either way.

**Test.** tools/screen-test.sh, `dpytest scrtwo`: both halves of a mirrored screen to the other picture by two calls, ten times; the picture, the frames the
calls name, and the second call's time.

**Measured** on the A1200 with the PiStorm (2026-12-31, 68040 with memory protection), the same hand of Death's Wager before and after: frames late in a
block of 250, 1 to 11 -> 0; a band's swap 2 ms, the sprites 0.8 ms a call; the longest time to show a frame 37 -> 4.4 ms. A whole list (`SS_COPPER`)
right after a flip is 40 to 45 ms there; the game needs it only in its fades.
