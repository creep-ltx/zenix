# D139: the blitter, sprites and the joystick for ordinary programs

**Status: approved by the partner on 2026-12-31 ("Obviously programs should be allowed to use the hardware, in a safe
way."). Design; nothing built yet; one independent review before building.**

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
steps 1 to 4.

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
